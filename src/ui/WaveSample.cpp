#include "ui/WaveSample.h"
#include "dsp/ArcTables.h"
#include "model/Project.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace ghovlz {

namespace {
std::string fileLabel(const std::filesystem::path& file) {
    auto utf8=file.u8string();
    return {utf8.begin(),utf8.end()};
}
int spread(int i,int count,int last) {
    if(count<=1) return 0;
    return int((int64_t(i)*last+(count-1)/2)/(count-1));
}
}

bool WaveSample::load(const std::filesystem::path& file) {
    WaveSample next;
    if(!waveReadSource(file,next.source,next.rate,error)) return false;
    if(next.source.size()<2 || next.rate<1) {error="Choose a longer WAV";return false;}
    next.path=fileLabel(file);
    next.name=fileLabel(file.filename());
    next.last=int(next.source.size());
    next.fit(false);
    next.window=std::min(next.window,next.last);
    if(next.last<=2048) next.mode=SliceMode::Single;
    else if(next.last%2048==0 && next.last<=256*2048) {
        next.mode=SliceMode::Fixed;
        next.count=next.last/2048;
    } else next.mode=SliceMode::Pitch;
    if(!next.rebuild() && next.mode==SliceMode::Pitch) {
        next.mode=SliceMode::Sliding;
        next.seam=true;
        next.rebuild();
    }
    *this=std::move(next);
    return true;
}
void WaveSample::trim(int begin,int end) {
    if(source.size()<2) return;
    first=std::clamp(begin,0,int(source.size())-2);
    last=std::clamp(end,first+2,int(source.size()));
    dirty=true;
}
void WaveSample::fit(bool selection) {
    viewStart=selection?first:0;
    viewEnd=selection?last:int(source.size());
}
void WaveSample::zoom(int direction) {
    if(source.empty()) return;
    const int length=viewEnd-viewStart;
    const int width=std::min(int(source.size()),direction>0?std::max(2,length/2):length*2);
    const int centre=std::clamp((first+last)/2,viewStart,viewEnd);
    viewStart=std::clamp(centre-width/2,0,int(source.size())-width);
    viewEnd=viewStart+width;
}
int WaveSample::limit() const {return std::max(2,std::min(16384,last-first));}

bool WaveSample::rebuild() {
    candidate={};starts.clear();error.clear();dirty=false;
    if(rate<1 || first<0 || last>int(source.size()) || first+2>last) {
        error="Select two or more samples";return false;
    }
    const int length=last-first;
    count=std::clamp(count,1,256);
    cursor=std::clamp(cursor,0,255);
    window=std::clamp(window,2,limit());
    if(mode==SliceMode::Pitch) {
        const std::vector<float> region(source.begin()+first,source.begin()+last);
        auto pitched=wavePitchTable(region,rate);
        if(pitched.keys.empty()) {error="No stable pitch. Try Sliding or Fixed.";return false;}
        const int available=int(pitched.keys.size()),n=std::min(count,available);
        for(int i=0;i<n;++i) {
            auto it=std::next(pitched.keys.begin(),spread(i,n,available-1));
            candidate.keys.emplace(spread(i,n,255),std::move(it->second));
        }
    } else {
        const int span=mode==SliceMode::Single?length:window;
        const int available=mode==SliceMode::Fixed?length/span:length-span+1;
        const int n=std::min(count,available);
        for(int i=0;i<n;++i) {
            int start=first+spread(i,n,available-1)*(mode==SliceMode::Fixed?span:1);
            starts.push_back(start);
            candidate.keys.emplace(spread(i,n,255),waveResample(source.data()+start,span));
        }
    }
    for(auto& [_,cycle]:candidate.keys) {
        if(align) processWaveFrame(cycle,WaveOp::Align,1);
        if(seam) processWaveFrame(cycle,WaveOp::Seam,.16f);
        if(normalize) processWaveFrame(cycle,WaveOp::Normalize,1);
    }
    return !candidate.keys.empty();
}

void WaveSample::histogram(int columns) {
    if(columns<=0 || viewStart<0 || viewEnd>int(source.size()) || viewEnd<=viewStart) return;
    columns=std::min(columns,4096);
    if(int(bins.size())==columns && viewStart==cachedFrom && viewEnd==cachedTo) return;
    cachedFrom=viewStart;cachedTo=viewEnd;
    bins.resize(columns);
    for(int i=0;i<columns;++i) {
        auto index=[&](int x){return viewStart+int(int64_t(viewEnd-viewStart)*x/columns);};
        const int from=index(i),to=std::max(from+1,index(i+1));
        float lo=source[from],hi=lo;
        double energy=0;
        for(int j=from;j<to;++j) {
            const float v=source[j];
            lo=std::min(lo,v);hi=std::max(hi,v);
            energy+=v*v;
        }
        bins[i]={lo,hi,float(std::sqrt(energy/(to-from)))};
    }
}
std::shared_ptr<Media> WaveSample::preview(bool table,int sampleRate) const {
    if(source.empty() || sampleRate<8000 || sampleRate>384000 ||
       rate<1 || first<0 || first+2>last || last>int(source.size())) return {};
    if(table && (dirty || candidate.keys.empty())) return {};
    auto sound=std::make_shared<Media>();
    sound->sampleRate=sampleRate;sound->channels=2;
    const int n=table?sampleRate*2:std::max(1,int(std::min(4.*sampleRate,(last-first)*double(sampleRate)/rate)));
    sound->interleaved.resize(2*n);
    auto emit=[&](int i,float v) {
        const float fade=std::min(1.f,std::min(i,n-1-i)/(sampleRate*.004f));
        sound->interleaved[i*2]=sound->interleaved[i*2+1]=std::clamp(v,-1.f,1.f)*.42f*fade;
    };
    if(table) {
        // Monitor a dry A2 sweep using ARC's own mipmaps and interpolation.
        WaveSet bank;
        bank[0]=candidate;
        auto encoded=encodeWaveTables(bank);
        if(encoded.empty()) return {};
        ArcTablePlayback reader;
        reader.prepare();
        if(!reader.replace(encoded)) return {};
        reader.begin(arcCustomTable,0,0);
        float phase=0,delta=55.f/sampleRate;
        for(int i=0;i<n;++i) {
            float position=float(i)/(n-1);
            float sample=0;
            for(int j=0;j<2;++j) {
                sample+=reader.read(0,phase,delta,position,0,0);
                phase+=delta;
                if(phase>=1) phase-=1;
            }
            emit(i,sample*.5f);
        }
        reader.end();
    } else {
        for(int i=0;i<n;++i) {
            const double pos=std::min(double(last-1),first+double(i)*rate/sampleRate);
            const int a=int(pos);
            emit(i,std::lerp(source[a],source[std::min(a+1,last-1)],float(pos-a)));
        }
    }
    return sound;
}
} // namespace ghovlz
