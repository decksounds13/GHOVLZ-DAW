// Shared sidechain utilities for the two linked dynamics processors.
class ShapeEffect : public Device {
protected:
    float sr=48000;
    Biquad side[2];
    std::atomic<float> gainDb{0}, detectorDb{-160}, sampleRate{48000};
    void resetDetector(double rate) {
        sr=std::isfinite(rate) ? float(std::clamp(rate,8000.,768000.)) : 48000.f;
        for(auto& filter:side) filter.reset();
        sampleRate.store(sr,std::memory_order_relaxed);
        publish(1,0);
    }
    void configure(const Biquad& proto) {
        for(auto& filter:side) {
            const float a=filter.z1, b=filter.z2;
            filter=proto;
            filter.z1=a;
            filter.z2=b;
        }
    }
    float control(int index) const {
        const auto& p=params[index];
        const float v=p.effectiveTarget();
        return std::isfinite(v) ? std::clamp(v,p.minV,p.maxV) : p.minV;
    }
    static float clean(float x) { return std::isfinite(x) ? x : 0.f; }
    void publish(float applied,float level) {
        gainDb.store(gainToDb(applied),std::memory_order_relaxed);
        detectorDb.store(gainToDb(level),std::memory_order_relaxed);
    }
public:
    // Applied gain in dB (before output trim), detector dBFS, sample rate.
    float reading(int i) const {
        if(i==0) return gainDb.load(std::memory_order_relaxed);
        if(i==1) return detectorDb.load(std::memory_order_relaxed);
        if(i==2) return sampleRate.load(std::memory_order_relaxed);
        return 0;
    }
};

class DeEsserDevice final : public ShapeEffect {
    enum { Freq, Q, Threshold, Range, Attack, Release, Mode, Listen, Mix };
    float detector=0, gain=1;
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    DeEsserDevice() {
        type="deesser"; name="De-esser";
        params={P("freq","Frequency",1500,14000,6500,.6f),P("q","Q",.5f,6,1.6f,.6f),
                P("threshold","Threshold",-60,0,-26),P("range","Range",0,24,8),
                P("attack","Attack",.1f,15,.6f,.4f),P("release","Release",10,400,80,.5f),
                Choice("mode","Mode",{"Split","Wide"},0),
                Choice("listen","Listen",{"Off","Detector"},0),P("mix","Mix",0,1,1)};
    }
    void prepare(double rate,int) override {
        resetDetector(rate);
        detector=0;
        gain=1;
    }
    void process(AudioBuffer& a,MidiBuffer&) override {
        if(effectivelyBypassed() || a.channels<1 || a.frames<1) return;
        const int count=std::min(a.channels,2);
        configure(Biquad::bandPass(sr,std::min(control(Freq),.46f*sr),control(Q)));
        const float threshold=dbToGain(control(Threshold)), floor=dbToGain(-control(Range));
        const float attack=coeff(control(Attack),sr), release=coeff(control(Release),sr);
        const float decay=coeff(3.f,sr), mix=control(Mix);
        const bool listen=control(Listen)>=.5f, wide=control(Mode)>=.5f;
        for(int i=0;i<a.frames;++i) {
            float dry[2]{}, band[2]{};
            for(int c=0;c<count;++c) {
                dry[c]=clean(a.ch(c)[i]);
                band[c]=side[c].tick(dry[c]);
            }
            // Peak hold bridges carrier zero crossings. The stronger channel
            // commands the same attenuation on both channels.
            const float peak=std::max(std::abs(band[0]),std::abs(band[1]));
            detector=std::max(peak,detector+decay*(peak-detector));
            if(detector<1.e-20f) detector=0;
            const float target=detector>threshold ? std::max(floor,threshold/detector) : 1.f;
            gain+=(target-gain)*(target<gain ? attack : release);
            gain=std::max(floor,gain);
            // Split subtracts only the filtered component. Listen solos
            // the raw detector signal, independent of range and dry/wet.
            for(int c=0;c<count;++c)
                a.ch(c)[i]=listen ? band[c] : dry[c]+mix*(gain-1.f)*(wide ? dry[c] : band[c]);
        }
        publish(1.f+mix*(gain-1.f),detector);
    }
};

class TransientDevice final : public ShapeEffect {
    enum { Attack, Body, Length, Release, Sensitivity, Hpf, Mix, Output };
    float fast=0, slow=0, gain=1;
    // Keep the strongest gain excursion every 5 ms, independent of the
    // host callback size. The UI takes a single cursor snapshot per redraw.
    std::array<std::atomic<float>,128> history{};
    std::atomic<int> cursor{0};
    int ticks=0, interval=240;
    float excursion=1;
    void trace(float applied) {
        if(std::abs(applied-1.f)>std::abs(excursion-1.f)) excursion=applied;
        if(++ticks<interval) return;
        const int i=cursor.load(std::memory_order_relaxed);
        history[i].store(gainToDb(excursion),std::memory_order_relaxed);
        cursor.store((i+1)%128,std::memory_order_release);
        ticks=0;
        excursion=1;
    }
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    TransientDevice() {
        type="transient"; name="Transient Shaper";
        params={P("attack","Attack",-18,18,4),P("body","Body",-18,18,-2),
                P("length","Length",2,100,18,.5f),P("release","Release",20,800,160,.5f),
                P("sensitivity","Sensitivity",0,1,.5f),P("hpf","Detector HP",20,2000,80,.35f),
                P("mix","Mix",0,1,1),P("output","Output",-18,12,0)};
    }
    void prepare(double rate,int) override {
        resetDetector(rate);
        fast=slow=0;
        gain=excursion=1;
        interval=int(std::round(.005f*sr));
        ticks=0;
        for(auto& point:history) point.store(0,std::memory_order_relaxed);
        cursor.store(0,std::memory_order_release);
    }
    float reading(int i) const {
        if(i==3) return float(cursor.load(std::memory_order_acquire));
        if(i>=4 && i<132) return history[i-4].load(std::memory_order_relaxed);
        return ShapeEffect::reading(i);
    }
    void process(AudioBuffer& a,MidiBuffer&) override {
        if(effectivelyBypassed() || a.channels<1 || a.frames<1) return;
        const int count=std::min(a.channels,2);
        configure(Biquad::highPass(sr,control(Hpf)));
        const float attack=dbToGain(control(Attack)), body=dbToGain(control(Body));
        const float rise=coeff(control(Length),sr), fall=coeff(control(Release),sr);
        const float instant=coeff(.15f,sr), decay=coeff(7,sr), smooth=coeff(.2f,sr);
        const float floor=dbToGain(-30-50*control(Sensitivity));
        const float mix=control(Mix), output=dbToGain(control(Output));
        for(int i=0;i<a.frames;++i) {
            float dry[2]{}, peak=0;
            for(int c=0;c<count;++c) {
                dry[c]=clean(a.ch(c)[i]);
                peak=std::max(peak,std::abs(side[c].tick(dry[c])));
            }
            // Contrast a peak follower with a slower estimate of the body.
            // A relative threshold ignores normal ripple on sustained notes.
            fast+=(peak-fast)*(peak>fast ? instant : decay);
            slow+=(fast-slow)*(fast>slow ? rise : fall);
            if(fast<1.e-20f) fast=0;
            if(slow<1.e-20f) slow=0;
            const float onset=std::clamp((fast-1.08f*slow)/(.85f*fast+floor),0.f,1.f);
            const float sustain=slow/(slow+floor);
            const float bed=1.f+sustain*(body-1.f);
            const float target=bed+onset*(attack-bed);
            gain+=smooth*(target-gain);
            const float applied=1.f+mix*(gain-1.f);
            trace(applied);
            for(int c=0;c<count;++c) a.ch(c)[i]=dry[c]*applied*output;
        }
        publish(1.f+mix*(gain-1.f),fast);
    }
};
