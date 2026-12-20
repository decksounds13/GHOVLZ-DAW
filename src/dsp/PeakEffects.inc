// 4x polyphase interpolation and decimation. Only the nonlinear difference
// passes back through the low-pass filter, preserving clean signals exactly.
class ClipperDevice final : public Device {
    float kernel[33]{},decay=0;
    struct History {
        float base[9]{},delta[33]{};
        int write=0;
    } stereo[2];
    std::atomic<float> reduction{},peak{};
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    ClipperDevice() {
        name="Clipper";type="clipper";
        params={P("drive","Drive",0,30,3),P("ceiling","Ceiling",-24,0,-1),
                P("knee","Softness",0,1,.22f),P("mix","Mix",0,1,1)};
        prepare(48000,0);
    }
    int latency() const override {return 8;}
    float reading(int i) const {
        if(effectivelyBypassed()) return 0;
        return i==0?reduction.load(std::memory_order_relaxed):i==1?peak.load(std::memory_order_relaxed):0;
    }
    void prepare(double sr,int) override {
        for(auto& ch:stereo) ch={};
        reduction=peak=0;
        decay=1.f/float(std::max(8000.,sr)*.24);
        for(int phase=0;phase<4;++phase) {
            float dc=0;
            for(int i=phase;i<33;i+=4) {
                float x=(i-16)*kPi/4;
                const float window=.42f-.5f*std::cos(kPi*i/16)+.08f*std::cos(kPi*i/8);
                kernel[i]=i==16?1.f:phase==0?0.f:window*std::sin(x)/x;
                dc+=kernel[i];
            }
            for(int i=phase;i<33;i+=4) kernel[i]/=dc;
        }
    }
    void process(AudioBuffer& a,MidiBuffer&) override {
        if(effectivelyBypassed() || a.frames<1) return;
        const float gain=dbToGain(at(0)),ceiling=dbToGain(at(1)),knee=at(2),mix=at(3);
        float hottest=0;
        for(int ch=0;ch<std::min(2,a.channels);++ch) {
            auto& s=stereo[ch];
            for(int i=0;i<a.frames;++i) {
                auto& sample=a.ch(ch)[i];
                for(int j=8;j>0;--j) s.base[j]=s.base[j-1];
                s.base[0]=std::isfinite(sample)?sample:0;
                float difference=0;
                for(int phase=0;phase<4;++phase) {
                    float up=0;
                    for(int t=phase;t<33;t+=4) up+=kernel[t]*s.base[t/4];
                    const float x=up*gain;
                    hottest=std::max(hottest,std::abs(x));
                    s.delta[s.write]=clipSample(x,ceiling,knee)-x;
                    if(!phase) {
                        int at=s.write;
                        for(int t=0;t<33;++t) {
                            difference+=kernel[t]*s.delta[at];
                            if(--at<0) at=32;
                        }
                    }
                    if(++s.write==33) s.write=0;
                }
                const float wet=std::clamp(s.base[8]*gain+.25f*difference,-ceiling,ceiling);
                sample=(1-mix)*s.base[8]+mix*wet;
            }
        }
        const float fall=std::exp(-decay*a.frames);
        const float cut=hottest>0?gainToDb(hottest)-gainToDb(clipSample(hottest,ceiling,knee)):0.f;
        reduction.store(std::max(cut,reduction.load(std::memory_order_relaxed)*fall),std::memory_order_relaxed);
        peak.store(std::max(hottest,peak.load(std::memory_order_relaxed)*fall),std::memory_order_relaxed);
    }
};

class CrusherDevice final : public Device {
    float hold[2]{},tone[2]{},rate=48000;
    unsigned rng=1;
    int ticks=0;
    float random() {
        rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
        return float(rng>>8)/16777216.f;
    }
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    CrusherDevice() {
        name="Bitcrusher";type="crusher";
        params={P("bits","Bits",2,16,10),P("hold","Hold",1,64,4),
                P("cutoff","Filter",200,20000,12000),P("dither","Dither",0,1,0),
                P("mix","Mix",0,1,.55f),P("output","Output",-24,12,0)};
    }
    void prepare(double sr,int) override {
        rate=float(std::max(8000.,sr));ticks=0;rng=0x72adff01;
        for(int c=0;c<2;++c) hold[c]=tone[c]=0;
    }
    void process(AudioBuffer& a,MidiBuffer&) override {
        if(effectivelyBypassed()) return;
        const float scale=float(1u<<(std::clamp(int(std::round(at(0))),2,16)-1));
        const int period=std::clamp(int(std::round(at(1))),1,64);
        const float alpha=1-std::exp(-2*kPi*std::min(.46f,at(2)/rate));
        const float noise=at(3)/scale,mix=at(4),gain=dbToGain(at(5));
        for(int i=0;i<a.frames;++i) {
            if(ticks>=period) ticks=0;
            for(int c=0;c<std::min(2,a.channels);++c) {
                float& v=a.ch(c)[i];
                if(!std::isfinite(v)) v=0;
                if(ticks==0) {
                    const float u=random(),w=random();
                    hold[c]=crushSample(v+(u-w)*noise,scale);
                }
                tone[c]+=alpha*(hold[c]-tone[c]);
                v=gain*((1-mix)*v+mix*tone[c]);
            }
            ++ticks;
        }
    }
};
