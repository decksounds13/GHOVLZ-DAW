#include "engine/VocalPitch.h"
#include <array>
#include <cmath>
#include <numbers>

namespace ghovlz {
namespace {
float middle(std::vector<float> v) {
    if(v.empty())return 0;
    auto mid=v.begin()+v.size()/2;
    std::nth_element(v.begin(),mid,v.end());
    return *mid;
}
// A normalized difference function at ~8 kHz. Reject breath and unstable
// transients. The first clear minimum avoids choosing a multiple of the period.
float fundamental(const float* x,double hz) {
    int lo=std::max(3,int(hz/1100)),hi=int(hz/68);
    const int length=int(hz*.024);
    std::array<float,260> score{};
    if(hi+2>=int(score.size()))return 0;
    double power=0,mean=0;
    for(int i=0;i<length;++i){mean+=x[i];power+=double(x[i])*x[i];}
    if(power-mean*mean/length<length*1e-7)return 0;
    float sum=0;int best=0;
    for(int lag=1;lag<=hi+1;++lag) {
        float d=0;
        for(int i=0;i<length;++i){const float a=x[i]-x[i+lag];d+=a*a;}
        sum+=d;
        score[lag]=sum>1e-18f?d*lag/sum:1;
        if(lag>lo && score[lag-1]<.16f && score[lag]>=score[lag-1]){best=lag-1;break;}
        if(lag>=lo && lag<=hi && (!best || score[lag]<score[best]))best=lag;
    }
    if(!best || score[best]>.265f)return 0;
    const float l=score[best-1],m=score[best],r=score[best+1];
    const float fine=std::clamp(.5f*(l-r)/std::max(1e-7f,l+r-2*m),-.5f,.5f);
    return float(69+12*std::log2(hz/(best+fine)/440.));
}
}
VocalLayer detectVocal(const Media& m,InputSource source,int first,int end,const std::atomic<bool>* cancel) {
    VocalLayer result;
    if(m.channels<1 || m.channels>2 || m.sampleRate<8000 || m.sampleRate>384000)return result;
    const int rate=m.sampleRate, step=std::max(1,rate/8000), hop=std::lround(rate*.01);
    const double hz=double(rate)/step;
    first=std::max(first,0);end=std::min(end,int(m.interleaved.size()/m.channels));
    if(end-first<6*hop)return result;
    const int count=(end-first)/hop;
    const int pad=int(hz*.021)+4;
    std::vector<float> data((end-first)/step+2*pad+4);
    for(int i=0;i<(end-first)/step;i++) {
        if((i&4095)==0 && cancel && cancel->load())return {};
        float value=0;
        for(int k=0;k<step;k++) {
            auto f=&m.interleaved[size_t(first+i*step+k)*m.channels];
            float a=inputSample(source,f,m.channels,0),b=inputSample(source,f,m.channels,1);
            value+=std::isfinite(a+b)?(a+b)*.5f:0.f;
        }
        data[pad+i]=value/step;
    }
    std::vector<float> f0(count);
    for(int i=0;i<count;i++){
        if(cancel && cancel->load())return {};
        f0[i]=fundamental(data.data()+pad+(i*hop+hop/2)/step-int(hz*.019),hz);
    }
    for(int i=1;i<count-1;i++){
        const float l=f0[i-1],r=f0[i+1];
        if(l>0 && r>0 && std::abs(l-r)<.65f && std::abs(f0[i]-.5f*(l+r))>.8f)f0[i]=.5f*(l+r);
    }
    auto finish=[&](int a,int b) {
        if(b-a<6)return;
        VocalNote note;
        note.first=first+a*hop;note.end=first+b*hop;
        note.line.assign(f0.begin()+a,f0.begin()+b);note.center=middle(note.line);
        result.notes.push_back(std::move(note));
    };
    for(int i=0;i<count;) {
        if(!f0[i]){++i;continue;}
        int a=i++;
        while(i<count && f0[i]) {
            if(i-a>=6 && i+3<count && f0[i+3]>0) {
                const float prev=middle({f0[i-4],f0[i-3],f0[i-2],f0[i-1]});
                const float next=middle({f0[i],f0[i+1],f0[i+2],f0[i+3]});
                if(std::abs(next-prev)>.83f && std::abs(f0[i]-prev)>.5f)break;
            }
            ++i;
        }
        finish(a,i);
    }
    return result;
}
float vocalPitchAt(const VocalNote& n,float u) {
    if(n.line.empty())return n.center;
    const float x=std::clamp(u*float(n.line.size())-.5f,0.f,float(n.line.size()-1));
    const size_t i=size_t(x);
    return n.line[i]+(x-float(i))*(n.line[std::min(i+1,n.line.size()-1)]-n.line[i]);
}
static float corrected(const VocalNote& n,double frame) {
    const float p=vocalPitchAt(n,float((frame-n.first)/std::max(1,n.end-n.first)));
    return p+n.cents*.01f+std::clamp(n.center-p,-1.5f,1.5f)*n.steady;
}
VocalBlend vocalBlend(const VocalNote& a,const VocalNote& b,int rate,float ms) {
    const double gap=b.first-a.end;
    if(gap<0 || gap>rate*.12 || !(ms>0 && ms<=500))return {};
    const double radius=std::min({rate*ms*.0005,(a.end-a.first)*.49,(b.end-b.first)*.49});
    if(radius<1)return {};
    double begin=a.end-radius, end=b.first+radius;
    return {begin,end,corrected(a,begin),corrected(b,end)};
}
static bool validVoice(const Media& m,const VocalNote& n){
    return m.channels>=1 && m.channels<=2 && m.sampleRate>=8000 && m.sampleRate<=384000 &&
        n.first>=0 && n.end>n.first && size_t(n.end)<=m.interleaved.size()/m.channels &&
        n.center>=30 && n.center<=90 && std::abs(n.cents)<=600 && n.steady>=0 && n.steady<=1 &&
        n.blendMs>=0 && n.blendMs<=500;
}
// Time-domain pitch-synchronous overlap-add. Follow the singer's varying
// period, re-space the cycles, retain duration and use shared marks for stereo.
// Contiguous notes share one phase clock. A breath or silence always breaks
// the clock and its samples stay dry, even if the visual bridge crosses it.
static bool renderRange(const Media& m,std::vector<VocalNote>& notes,int first,int last){
    const int origin=notes[first].first;
    const int count=notes[last].end-origin;
    const auto* src=m.interleaved.data()+size_t(origin)*m.channels;
    auto out=std::make_shared<std::vector<float>>(size_t(count)*m.channels);
    std::vector<float> weights(count);
    std::vector<VocalBlend> joins(last-first+2);
    for(int i=std::max(first,1);i<=last+1 && i<int(notes.size());++i)
        joins[i-first]=vocalBlend(notes[i-1],notes[i],m.sampleRate,notes[i].blendMs);
    int index[2]={first,first};
    auto period=[&](double t,bool target){
        double frame=origin+t;
        auto& i=index[int(target)];
        while(i<last && frame>=notes[i].end)++i;
        while(i>first && frame<notes[i].first)--i;
        const auto& n=notes[i];
        float p=vocalPitchAt(n,float((frame-n.first)/(n.end-n.first)));
        if(target){
            p=corrected(n,frame);
            for(int k:{i-first,i-first+1}){
                const auto& glide=joins[k];
                if(glide.end>glide.first && frame>=glide.first && frame<=glide.end)p=glide.at(frame);
            }
        }
        if(!std::isfinite(p))p=n.center;
        return m.sampleRate/(440.*std::exp2((std::clamp(p,29.f,96.f)-69.)/12.));
    };
    double mark=0;
    for(double t=0;t<count;t+=period(t,true)){
        double next=mark+period(mark,false);
        while(next<count && next-t<t-mark){mark=next;next+=period(mark,false);}
        const double radius=period(mark,false)*1.25;
        int left=std::max(0,int(t-radius)),right=std::min(count,int(t+radius)+1);
        for(int i=left;i<right;i++) {
            double delta=i-t;double pos=mark+delta;
            if(pos<0||pos>=count-1||std::abs(delta)>=radius)continue;
            int a=int(pos);
            float k=float(.5+.5*std::cos(std::numbers::pi*delta/radius));
            weights[i]+=k;
            for(int ch=0;ch<m.channels;ch++){
                const auto j=size_t(a)*m.channels+ch;
                (*out)[size_t(i)*m.channels+ch]+=k*(src[j]+float(pos-a)*(src[j+m.channels]-src[j]));
            }
        }
    }
    const int fade=std::max(1,std::min(count/4,m.sampleRate/100));
    for(int i=0;i<count;i++){
        const float wet=weights[i]>.01f?std::min(1.f,float(std::min(i,count-1-i))/fade):0;
        for(int ch=0;ch<m.channels;ch++){
            const size_t j=size_t(i)*m.channels+ch;
            float& v=(*out)[j];v=src[j]+wet*(v/std::max(.01f,weights[i])-src[j]);
            if(!std::isfinite(v))v=0;
        }
    }
    if(first==last)notes[first].pcm=std::move(out);
    else for(int i=first;i<=last;i++){
        auto& n=notes[i];
        n.pcm=std::make_shared<std::vector<float>>(out->begin()+size_t(n.first-origin)*m.channels,
                                                out->begin()+size_t(n.end-origin)*m.channels);
    }
    return true;
}
bool renderVoiceEdits(const Media& m,VocalLayer& layer,int changed){
    auto& notes=layer.notes;
    for(int i=0;i<int(notes.size());i++){
        if(!validVoice(m,notes[i])||(i&&notes[i-1].end>notes[i].first))return false;
    }
    for(int i=0;i<int(notes.size());){
        const int a=i;
        while(i+1<int(notes.size()) && notes[i].end==notes[i+1].first && notes[i+1].blendMs>0)++i;
        const int b=i++;
        if(changed>=0 && (changed<a-1||changed>b+1))continue;
        const bool linked=(a>0&&notes[a].blendMs>0)||(b+1<int(notes.size())&&notes[b+1].blendMs>0);
        if(a==b && !linked && std::abs(notes[a].cents)<.01f && notes[a].steady==0)
            notes[a].pcm.reset();
        else if(!renderRange(m,notes,a,b))return false;
    }
    return true;
}
bool renderVocal(const Media& m,VocalNote& n){
    VocalLayer one{{n}};
    if(!renderVoiceEdits(m,one))return false;
    n.pcm=one.notes[0].pcm;return true;
}
}
