#include "dsp/Tuner.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace ghovlz {
namespace {
class Tuner final : public Device {
    // About 115 ms for the lowest bass notes. Keep channels independent
    // until analysis so a polarity-reversed or single input still works.
    static constexpr int N=1024;
    struct Window {
        float samples[2][N]{};
        int next=0,count=0;
    } ring,slots[3];
    int decimation=1,phase=0,hop=0;
    float filtered[2][3]{},rate=0,alpha=0,fade=1,step=1;
    mutable std::atomic<int> reading{-1};
    std::atomic<int> published{0};
public:
    Tuner() {
        type="tuner"; name="Tuner";
        auto add=[&](const char* id,const char* label,float lo,float hi,float v) {
            auto& p=params.emplace_back();p.id=id;p.name=label;
            p.minV=lo;p.maxV=hi;p.value=p.smoothed=v;p.target.store(v);
        };
        add("reference","A4",415,466,440);
        add("floor","Gate",-84,-28,-64);
        add("mute","Output",0,1,0);
        params.back().choices={"Thru","Mute"};
    }
    size_t workingBytes() const override {return sizeof(*this)+controlBytes();}
    void prepare(double sr,int) override {
        sr=std::max(8000.,sr);
        decimation=std::max(1,int(std::ceil(sr/9600.)));
        rate=float(sr/decimation);alpha=1-std::exp(-float(2*3.14159265*2450/sr));
        ring={};phase=hop=0;step=float(1./(.004*sr));
        for(auto& ch:filtered)for(auto& stage:ch) stage=0;
        for(auto& slot:slots)slot={};
        published.store(0);
        fade=params[2].effectiveTarget()>=.5f?0:1;
    }
    void process(AudioBuffer& b,MidiBuffer&) override {
        if(!b.channels || effectivelyBypassed())return;
        const float target=params[2].effectiveTarget()>=.5f?0.f:1.f;
        for(int i=0;i<b.frames;++i) {
            for(int c=0;c<2;++c) {
                float x=b.ch(std::min(c,b.channels-1))[i];
                for(auto& pole:filtered[c]) {pole+=alpha*(x-pole);x=pole;}
            }
            if(++phase==decimation) {
                phase=0;
                for(int c=0;c<2;++c)ring.samples[c][ring.next]=filtered[c][2];
                ring.next=(ring.next+1)%N;ring.count=std::min(N,ring.count+1);
                if(++hop>=128) {
                    hop=0;
                    int slot=0;const int busy=reading.load(),last=published.load();
                    while(slot==last || slot==busy)++slot;
                    slots[slot]=ring;published.store(slot);
                }
            }
            fade+=std::clamp(target-fade,-step,step);
            if(fade!=1) for(int c=0;c<b.channels;++c)b.ch(c)[i]*=fade;
        }
    }
    TunerReading detect() const {
        if(effectivelyBypassed() || rate<1)return {};
        int slot;
        do {slot=published.load();reading.store(slot);}while(slot!=published.load());
        const auto w=slots[slot];reading.store(-1);
        const int n=w.count;
        if(n<256)return {};
        auto sample=[&](int c,int i){return w.samples[c][(w.next+N-n+i)%N];};
        const int recent=std::min(n,int(rate*.042f));
        double power[2]{};
        for(int c=0;c<2;++c) {
            double sum=0;
            for(int i=n-recent;i<n;++i){float x=sample(c,i);sum+=x;power[c]+=x*x;}
            power[c]-=sum*sum/recent;
        }
        const int ch=power[1]>power[0];
        const float gate=dbToGain(params[1].effectiveTarget());
        if(power[ch]<recent*gate*gate)return {};
        std::array<float,N> x;
        double mean=0;
        for(int i=0;i<n;++i)mean+=sample(ch,i);
        for(int i=0;i<n;++i)x[i]=sample(ch,i)-float(mean/n);
        // Normalized autocorrelation over equal-length windows. Prefer
        // the first strong periodic peak over its octave submultiples.
        std::array<double,N/2+1> score{};
        const int maxLag=std::min(n/2,int(rate/26.f)+1);
        const int minLag=std::max(2,int(rate/1450.f));
        const int width=n-maxLag;
        double best=0,base=0;
        for(int i=maxLag;i<n;++i)base+=x[i]*x[i];
        for(int lag=minLag-1;lag<=maxLag;++lag){
            double dot=0,energy=0;
            for(int i=0;i<width;++i) {
                const float v=x[maxLag+i-lag];
                dot+=v*x[maxLag+i];energy+=v*v;
            }
            score[lag]=dot/std::sqrt(std::max(1e-20,base*energy));
            if(lag>minLag && score[lag-1]>=score[lag-2] && score[lag-1]>score[lag])
                best=std::max(best,score[lag-1]);
        }
        if(best<.78)return {};
        for(int k=minLag;k<maxLag;++k) {
            const auto a=score[k-1],b=score[k],c=score[k+1];
            if(b<a || b<=c)continue;
            const double offset=.5*(a-c)/(a-2*b+c);
            if(b+.25*(c-a)*offset<best-.045)continue;
            const float hz=float(rate/(k+offset));
            if(hz<26 || hz>1450)continue;
            const float key=69+12*std::log2(hz/std::clamp(params[0].effectiveTarget(),415.f,466.f));
            const int midi=int(std::round(key));
            return {hz,100*(key-midi),float(b),midi};
        }
        return {};
    }
};
}
std::unique_ptr<Device> createTuner(){return std::make_unique<Tuner>();}
TunerReading readTuner(const Device& d) {
    if(auto* tuner=dynamic_cast<const Tuner*>(&d))return tuner->detect();
    return {};
}
}
