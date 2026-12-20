#include "dsp/WaveModifiers.h"
#include "host/LegacyPlugin.h" // bounded base64 helpers shared by project state
#include "io/WavFile.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace ghovlz {
namespace {
namespace fs=std::filesystem;
constexpr int width=2048,slots=256;
constexpr int maxSource=4*1024*1024;
constexpr std::string_view prefix="GHWT1:";
constexpr std::string_view layeredPrefix="GHWT2:";
constexpr size_t layerBytes=16;
constexpr size_t maxBinary=3*(3+slots*(2+width*4)+2+layerBytes*waveLayerLimit)+4;
constexpr size_t maxText=prefix.size()+((maxBinary+2)/3)*4;
static_assert(sizeof(float)==4 && std::numeric_limits<float>::is_iec559);

bool validSample(float v) {return v>=-1.f && v<=1.f;}
bool validKeys(const std::map<int,WaveFrame>& keys) {
    if(keys.size()>slots) return false;
    for(const auto& [pos,f]:keys)
        if(pos<0 || pos>=slots || !std::all_of(f.begin(),f.end(),validSample)) return false;
    return true;
}
bool validTable(const WaveTable& t) {
    if(t.morph<0 || t.morph>3 || !validKeys(t.keys) || !validWaveModifiers(t)) return false;
    if(t.modifiers.empty()) return !t.editSource && t.sourceKeys.empty();
    return !t.keys.empty() && (!t.editSource || t.sourceKeys.empty()) && validKeys(t.sourceKeys);
}
void writeWord(std::string& out,uint32_t n,int bytes) {
    for(int i=0;i<bytes;++i) out.push_back(char((n>>(8*i))&255));
}
uint32_t readWord(const char* p,int bytes) {
    uint32_t v=0;
    for(int i=0;i<bytes;++i) v|=uint32_t(uint8_t(p[i]))<<(8*i);
    return v;
}
uint32_t checksum(std::string_view bytes) {
    static constexpr auto lut=[] {
        std::array<uint32_t,256> result{};
        for(uint32_t i=0;i<256;++i) {
            auto x=i;
            for(int b=0;b<8;++b) x=(x>>1)^((x&1)?0xedb88320u:0u);
            result[i]=x;
        }
        return result;
    }();
    uint32_t crc=~0u;
    for(unsigned char c:bytes) crc=(crc>>8)^lut[(crc^c)&255u];
    return ~crc;
}

// Per key: index, encoding, payload. Prefer the smallest *exact* representation.
// Positive full scale and the signed zero bit are preserved in float frames.
enum Encoding { Repeat=0,Constant=1,Pcm16=2,Pcm24=3,Float32=4 };
Encoding format(const WaveFrame& f,const WaveFrame* prev) {
    if(prev && !std::memcmp(f.data(),prev->data(),width*sizeof(float))) return Repeat;
    if(std::all_of(f.begin(),f.end(),[&](float v) {
        return std::bit_cast<uint32_t>(v)==std::bit_cast<uint32_t>(f.front());
    })) return Constant;
    auto enc=Pcm16;
    for(float v:f) {
        const auto scaled=v*8388608.f;
        if(v==1 || (v==0 && std::signbit(v)) || std::trunc(scaled)!=scaled) return Float32;
        if(int32_t(scaled)%256) enc=Pcm24;
    }
    return enc;
}
} // namespace

std::string encodeWaveTables(const WaveSet& waves) {
    size_t count=0;
    bool layered=false;
    for(const auto& table:waves) {
        if(!validTable(table)) return {};
        count+=table.sourceKeys.empty()?table.keys.size():table.sourceKeys.size();
        layered|=!table.modifiers.empty();
    }
    if(!count) return {};
    std::string payload;
    payload.reserve(13+count*(2+width*4));
    for(const auto& table:waves) {
        // Only source and recipe travel with the project. Never save rendered
        // keys as editable source, which would compound effects on every load.
        const auto& keys=table.sourceKeys.empty()?table.keys:table.sourceKeys;
        writeWord(payload,table.morph,1);
        writeWord(payload,uint32_t(keys.size()),2);
        if(layered) {
            writeWord(payload,uint32_t(table.modifiers.size()),1);
            writeWord(payload,table.editSource?1:0,1);
            for(const auto& m:table.modifiers) {
                writeWord(payload,uint32_t(m.type),1);
                writeWord(payload,m.enabled?1:0,1);
                writeWord(payload,m.first,1);
                writeWord(payload,m.last,1);
                for(float v:{m.start,m.end,m.mix}) writeWord(payload,std::bit_cast<uint32_t>(v),4);
            }
        }
        const WaveFrame* prev=nullptr;
        for(const auto& [index,f]:keys) {
            const auto enc=format(f,prev);
            writeWord(payload,index,1);
            writeWord(payload,enc,1);
            if(enc==Constant) writeWord(payload,std::bit_cast<uint32_t>(f.front()),4);
            else if(enc==Float32) for(float s:f) writeWord(payload,std::bit_cast<uint32_t>(s),4);
            else if(enc==Pcm16 || enc==Pcm24) {
                const float scale=enc==Pcm16?32768.f:8388608.f;
                for(float s:f) writeWord(payload,uint32_t(int32_t(s*scale)),int(enc));
            }
            prev=&f;
        }
    }
    writeWord(payload,checksum(payload),4);
    return std::string(layered?layeredPrefix:prefix)+encodePluginState(payload.data(),payload.size());
}

bool decodeWaveTables(const std::string& text,WaveSet& out) {
    if(text.empty()) {out=WaveSet{};return true;}
    const bool layered=text.starts_with(layeredPrefix);
    if(text.size()>maxText || (!layered && !text.starts_with(prefix))) return false;
    const auto bytes=decodePluginState(text.substr(prefix.size()));
    if(bytes.size()<13 || bytes.size()>maxBinary) return false;
    std::string_view rest(bytes.data(),bytes.size()-4);
    if(checksum(rest)!=readWord(rest.data()+rest.size(),4)) return false;
    WaveSet decoded;
    size_t total=0;
    for(auto& table:decoded) {
        if(rest.size()<3) return false;
        table.morph=uint8_t(rest[0]);
        const auto count=readWord(rest.data()+1,2);
        if(table.morph>3 || count>slots) return false;
        rest.remove_prefix(3);
        if(layered) {
            if(rest.size()<2) return false;
            const int layers=uint8_t(rest[0]),edit=uint8_t(rest[1]);
            rest.remove_prefix(2);
            if(layers>waveLayerLimit || (layers && !count) || edit>1 || (!layers && edit) ||
               rest.size()<layers*layerBytes) return false;
            table.editSource=edit!=0;
            for(int i=0;i<layers;++i) {
                if(uint8_t(rest[1])>1) return false;
                WaveModifier m{WaveLayer(uint8_t(rest[0]))};
                m.enabled=rest[1]!=0;
                m.first=uint8_t(rest[2]);
                m.last=uint8_t(rest[3]);
                m.start=std::bit_cast<float>(readWord(rest.data()+4,4));
                m.end=std::bit_cast<float>(readWord(rest.data()+8,4));
                m.mix=std::bit_cast<float>(readWord(rest.data()+12,4));
                table.modifiers.push_back(m);
                rest.remove_prefix(layerBytes);
            }
            if(!validWaveModifiers(table)) return false;
        }
        total+=count;
        int last=-1;
        for(uint32_t i=0;i<count;++i) {
            if(rest.size()<2) return false;
            const int key=uint8_t(rest[0]),enc=uint8_t(rest[1]);
            rest.remove_prefix(2);
            if(key<=last || enc>Float32 || (enc==Repeat && last<0)) return false;
            const size_t n=enc==Constant?4:enc*width;
            if(rest.size()<n) return false;
            auto& f=table.keys[key];
            if(enc==Repeat) f=table.keys.at(last);
            else if(enc==Constant) f.fill(std::bit_cast<float>(readWord(rest.data(),4)));
            else for(int j=0;j<width;++j) {
                const auto v=readWord(rest.data()+j*enc,enc);
                if(enc==Float32) f[j]=std::bit_cast<float>(v);
                else {
                    const int32_t sign=enc==Pcm16?32768:8388608;
                    f[j]=float(int32_t(v^uint32_t(sign))-sign)/float(sign);
                }
            }
            if(!std::all_of(f.begin(),f.end(),validSample)) return false;
            rest.remove_prefix(n);
            last=key;
        }
    }
    if(!total || !rest.empty()) return false;
    if(layered) for(auto& table:decoded) if(!renderWaveModifiers(table)) return false;
    out=std::move(decoded);
    return true;
}

namespace {
std::string pathText(const fs::path& f) {
    const auto u=f.u8string();
    return {u.begin(),u.end()};
}

int spacedIndex(int i,int count,int last) {
    return count==1?0:int(std::lround(double(i)*last/(count-1)));
}

// Periodic resampling avoids blending unrelated frames at a cell boundary.
// Downsampling widens the window to keep energy above the output Nyquist
// frequency out of the new wave. The direct 2048-sample path is bit exact.
WaveFrame resample(const float* cycle,int length) {
    WaveFrame out;
    if(length==width) {
        std::copy_n(cycle,width,out.begin());
        return out;
    }
    constexpr int taps=6,steps=1024;
    static const auto kernel=[] {
        std::array<double,taps*steps+1> k{};
        k[0]=1;
        for(int i=1;i<taps*steps;++i) {
            const double x=std::numbers::pi*i/steps;
            k[i]=std::sin(x)/x*(.42+.5*std::cos(x/taps)+.08*std::cos(2*x/taps));
        }
        return k;
    }();
    const double scale=std::min(1.,double(width)/length);
    const double radius=taps/scale;
    for(int i=0;i<width;++i) {
        const double pos=double(i)*length/width;
        const int lo=int(std::ceil(pos-radius)),hi=int(std::floor(pos+radius));
        double sum=0,weight=0;
        for(int j=lo;j<=hi;++j) {
            const int ix=std::min(taps*steps,int(std::abs(pos-j)*scale*steps+.5));
            const int s=j<0 || j>=length?((j%length)+length)%length:j;
            sum+=kernel[ix]*cycle[s];
            weight+=kernel[ix];
        }
        out[i]=float(std::clamp(sum/weight,-1.,1.));
    }
    return out;
}

// Estimate each cycle locally. Work at <=12 kHz for a bounded search even
// on high-rate recordings. The actual wave always comes from the source.
struct PitchTrack {
    const std::vector<float>& source;
    std::vector<double> analysis;
    int stride,minLag,maxLag;
    explicit PitchTrack(const std::vector<float>& data,int rate):source(data) {
        stride=(rate+11999)/12000;
        analysis.reserve(data.size()/stride);
        for(int start=0;start+stride<=int(data.size());start+=stride) {
            double sum=0;
            for(int j=0;j<stride;++j) sum+=data[start+j];
            analysis.push_back(sum/stride);
        }
        minLag=std::max(3,rate/(stride*2000));
        maxLag=std::min(int(analysis.size()/2),rate/(stride*30));
    }

    double period(int at) const {
        if(maxLag<16 || minLag>=maxLag) return 0;
        // Compare two windows symmetrically about this position. A normalized
        // difference score tolerates volume changes and rejects silence.
        const int span=std::min(256,maxLag);
        const int centre=std::clamp(at/stride,0,int(analysis.size())-1);
        const int base=std::clamp(centre-(span+maxLag)/2,0,int(analysis.size())-span-maxLag);
        double mean=0;
        for(int j=base;j<base+span+maxLag;++j) mean+=analysis[j];
        mean/=span+maxLag;
        std::array<double,401> score{};
        double best=0;
        for(int lag=minLag-1;lag<=maxLag;++lag) {
            const int first=std::clamp(centre-(span+lag)/2,0,int(analysis.size())-span-lag);
            double energy=0,product=0;
            for(int i=0;i<span;++i) {
                const double a=analysis[first+i]-mean,b=analysis[first+i+lag]-mean;
                energy+=a*a+b*b;
                product+=a*b;
            }
            score[lag]=energy>1e-12*span?2*product/energy:0;
        }
        auto peak=[&](int lag) {
            return score[lag]>score[lag-1] && (lag==maxLag || score[lag]>=score[lag+1]);
        };
        for(int lag=minLag;lag<=maxLag;++lag) if(peak(lag)) best=std::max(best,score[lag]);
        // Use the earliest strong peak to avoid picking a multiple of the
        // fundamental. Fit a parabola to minimize sample-rate quantization.
        for(int lag=minLag;lag<=maxLag;++lag) {
            if(!peak(lag) || score[lag]<std::max(.65,.9*best)) continue;
            double offset=0;
            if(lag<maxLag) {
                const double a=score[lag-1],b=score[lag],c=score[lag+1];
                offset=std::clamp(.5*(a-c)/(a-2*b+c),-.5,.5);
            }
            return (lag+offset)*stride;
        }
        return 0;
    }

    WaveFrame extract(int centre,double length) const {
        const int size=int(source.size());
        const int samples=std::clamp(int(std::lround(length)),2,size);
        const int start=std::clamp(centre-samples/2,0,size-samples);
        double mean=0;
        for(int i=0;i<samples;++i) mean+=source[start+i];
        mean/=samples;
        // Phase-align the start of each key at a nearby rising crossing
        // and refine its length with the following crossing when possible.
        auto crossing=[&](double near,double radius,int last) {
            const int lo=std::max(0,int(std::floor(near-radius)));
            const int hi=std::min({last,size-2,int(std::ceil(near+radius))});
            double best=0,result=near;
            for(int j=lo;j<=hi;++j) {
                const double a=source[j]-mean,b=source[j+1]-mean;
                if(a>0 || b<=0) continue;
                const double pos=j-a/(b-a);
                const double weight=(b-a)/(1+std::abs(pos-near)/radius);
                if(weight>best) {best=weight;result=pos;}
            }
            return result;
        };
        const double first=crossing(start,length,size-int(std::ceil(length)));
        const double end=crossing(first+length,std::max(2.,length*.12),size-2);
        const double duration=std::abs(end-first-length)<length*.15?end-first:length;
        std::vector<float> cycle(samples);
        for(int i=0;i<samples;++i) {
            const double at=std::clamp(first+i*duration/samples,0.,double(size-1));
            const int j=int(at);
            const double f=at-j;
            const float a=source[std::max(0,j-1)],b=source[j],c=source[std::min(j+1,size-1)],
                        d=source[std::min(j+2,size-1)];
            const double value=b+.5*f*(c-a+f*(2*a-5*b+4*c-d+f*(3*(b-c)+d-a)));
            cycle[i]=float(std::clamp(value,-1.,1.));
        }
        return resample(cycle.data(),samples);
    }

    void fill(WaveTable& out) const {
        // Sample every part of the recording, including a quiet onset followed
        // by pitched material. Skip unvoiced windows instead of copying noise.
        std::vector<double> probes;
        const int size=int(source.size());
        for(int i=0;i<17;++i) {
            const double p=period(spacedIndex(i,17,size-1));
            if(p>0) probes.push_back(p);
        }
        if(probes.empty()) return;
        std::sort(probes.begin(),probes.end());
        const double median=probes[probes.size()/2];
        const int count=std::clamp(int(std::lround(size/median)),1,slots);
        std::vector<std::pair<int,double>> voiced;
        for(int i=0;i<count;++i) {
            const int centre=int((i+.5)*size/count);
            const double p=period(centre);
            if(p>0) voiced.emplace_back(centre,p);
        }
        for(int i=0;i<int(voiced.size());++i)
            out.keys.emplace(spacedIndex(i,int(voiced.size()),slots-1),extract(voiced[i].first,voiced[i].second));
    }
};

std::vector<float> readSource(const fs::path& file,WaveImport mode,int cycle,int& rate) {
    if(!fs::is_regular_file(file) || fs::file_size(file)>64u*1024*1024)
        throw std::runtime_error("Choose a WAV file up to 64 MiB");
    WavData data;
    const auto path=pathText(file);
    int length=0;
    if(!readWavPrefix(path,data,0,length) || length<2)
        throw std::runtime_error("Choose a mono or stereo PCM or float WAV file");
    if(length>maxSource) throw std::runtime_error("Trim the source to 4,194,304 samples per channel or less");
    if(mode==WaveImport::Table && (length%width || length>width*slots))
        throw std::runtime_error("Table expects 1 to 256 frames of 2048 samples. Try Pitch, Cycle or Single.");
    if(mode==WaveImport::Cycle && (cycle<2 || cycle>length))
        throw std::runtime_error("Cycle length must be between 2 samples and the length of the recording");
    rate=data.sampleRate;
    int frames=0;
    if(!readWavPrefix(path,data,(maxSource+rate-1)/rate,frames) || frames!=length ||
       data.sampleRate!=rate || data.interleaved.size()!=size_t(length)*data.channels)
        throw std::runtime_error("Could not read the complete waveform");
    for(int i=0;i<length;++i) {
        double v=data.interleaved[i*data.channels];
        if(data.channels==2) v=.5*(v+data.interleaved[i*2+1]);
        data.interleaved[i]=float(std::clamp(v,-1.,1.));
    }
    data.interleaved.resize(length);
    return std::move(data.interleaved);
}

void writeTable(const fs::path& file,const std::vector<float>& samples) {
    std::ostringstream stream(std::ios::binary);
    if(!writeWav24(stream,samples.data(),1,int(samples.size()),48000))
        throw std::runtime_error("Could not encode wavetable");
    const auto bytes=std::move(stream).str();
    auto tmp=file;
    tmp+="."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".tmp";
    FILE* out=nullptr;
#ifdef _WIN32
    _wfopen_s(&out,tmp.c_str(),L"wbx");
#else
    out=std::fopen(tmp.c_str(),"wbx");
#endif
    if(!out) throw std::runtime_error("Cannot write WAV in this folder");
    const auto written=std::fwrite(bytes.data(),1,bytes.size(),out);
    std::error_code ec;
    if(!std::fclose(out) && written==bytes.size()) {
        fs::rename(tmp,file,ec);
        if(!ec) return;
    }
    fs::remove(tmp,ec);
    throw std::runtime_error("Could not replace wavetable file");
}
} // namespace

bool waveReadSource(const std::filesystem::path& path,std::vector<float>& samples,int& rate,std::string& error) {
    error.clear();
    try {samples=readSource(path,WaveImport::Single,0,rate);return true;}
    catch(const std::exception& e) {error=e.what();return false;}
}
WaveFrame waveResample(const float* samples,int size) {
    if(!samples || size<2 || size>maxSource) return {};
    return resample(samples,size);
}
WaveTable wavePitchTable(const std::vector<float>& source,int rate) {
    WaveTable table;
    if(source.size()>=2 && source.size()<=size_t(maxSource) && rate>0) PitchTrack(source,rate).fill(table);
    return table;
}

bool importWaveFile(const fs::path& file,WaveImport mode,int cycleSamples,WaveTable& out,std::string& error) {
    error.clear();
    try {
        int rate=0;
        const auto samples=readSource(file,mode,cycleSamples,rate);
        WaveTable next;
        if(mode==WaveImport::Pitch) {
            PitchTrack(samples,rate).fill(next);
            if(next.keys.empty()) throw std::runtime_error("No stable pitch found. Try Cycle or Single.");
        } else {
            int length=0;
            switch(mode) {
                case WaveImport::Table: length=width;break;
                case WaveImport::Single: length=int(samples.size());break;
                case WaveImport::Cycle: length=cycleSamples;break;
                default: throw std::runtime_error("Unknown wave import mode");
            }
            const int cycles=int(samples.size())/length;
            const int count=std::min(cycles,slots);
            for(int i=0;i<count;++i) {
                const int source=spacedIndex(i,count,cycles-1);
                next.keys.emplace(spacedIndex(i,count,slots-1),resample(samples.data()+source*length,length));
            }
        }
        if(!validTable(next)) throw std::runtime_error("Invalid WAV samples");
        out=std::move(next);
        return true;
    } catch(const std::exception& e) {error=e.what();return false;}
}

bool exportWaveFile(const fs::path& file,const WaveTable& table,int frame,std::string& error) {
    error.clear();
    try {
        if(!validTable(table) || table.keys.empty() || frame< -1 || frame>=slots)
            throw std::runtime_error("Choose a valid wavetable or frame before exporting");
        std::vector<float> samples;
        samples.reserve(width*(frame<0?slots:1));
        for(int i=0;i<(frame<0?slots:1);++i) {
            const int key=frame<0?i:frame;
            const auto found=table.keys.find(key);
            const auto wave=found!=table.keys.end()?found->second:sampleWaveFrame(table,key);
            for(float v:wave) {
                if(!std::isfinite(v)) throw std::runtime_error("Invalid wave sample");
                samples.push_back(std::clamp(v,-1.f,1.f));
            }
        }
        writeTable(file,samples);
        return true;
    } catch(const std::exception& e) {error=e.what();return false;}
}
} // namespace ghovlz
