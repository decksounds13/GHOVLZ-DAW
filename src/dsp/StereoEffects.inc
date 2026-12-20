// Included in Devices.cpp's anonymous namespace.
class ImagerDevice final : public Device {
    struct Diffuser {
        float coefficient=0, history=0;
        float tick(float x) {
            const float y=history+coefficient*x;
            history=x-coefficient*y;
            return y;
        }
    } low,high;
    float sr=48000, energyAlpha=0;
    float ic1=0,ic2=0;
    double ll=0,rr=0,lr=0;
    std::atomic<float> correlation{0},midLevel{0},sideLevel{0};
    // Independent scatter points. Pack the mid and side of each sample
    // together so a repaint never sees a pair from two different frames.
    std::array<std::atomic<uint32_t>,96> points{};
    int index=0, interval=1, remaining=0;

    void measure(float l,float r) {
        ll+=energyAlpha*(double(l)*l-ll);
        rr+=energyAlpha*(double(r)*r-rr);
        lr+=energyAlpha*(double(l)*r-lr);
        if (--remaining>0) return;
        remaining=interval;
        auto pack=[](float v) {
            return uint32_t(int(std::clamp(v,-3.999f,3.999f)*8192)+32768);
        };
        const uint32_t point=pack(.5f*(r-l)) | (pack(.5f*(l+r))<<16);
        points[index].store(point,std::memory_order_relaxed);
        index=(index+1)%int(points.size());
    }
    float control(int i) {
        const float x=at(i);
        return std::isfinite(x)?std::clamp(x,params[i].minV,params[i].maxV):params[i].minV;
    }
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    ImagerDevice() {
        type="imager";
        name="Stereo Imager";
        params={P("width","Width",0,2,1),P("bass","Mono bass",0,500,0,.55f),
                P("spread","Spread",0,1,0),P("balance","Balance",-1,1,0),
                Choice("listen","Listen",{"Stereo","Mid","Side","Swap"},0),
                P("output","Output",-24,12,0),P("mix","Mix",0,1,1)};
        prepare(48000,0);
    }
    void prepare(double sampleRate,int) override {
        sr=std::isfinite(sampleRate)?float(std::clamp(sampleRate,8000.,768000.)):48000.f;
        auto diffuser=[&](float hz) {
            const float g=std::tan(kPi*hz/sr);
            return Diffuser{(g-1)/(g+1),0};
        };
        low=diffuser(370);high=diffuser(2700);
        ic1=ic2=0;
        ll=rr=lr=0;
        energyAlpha=coeff(120,sr);
        correlation=midLevel=sideLevel=0;
        index=remaining=0;
        interval=std::max(1,int(std::round(sr/6400)));
        for (auto& point:points) point.store(0x80008000u,std::memory_order_relaxed);
    }
    // 0 correlation, 1/2 mid and side RMS, then 96 pairs from 4 onward.
    float reading(int i) const {
        if (i==0) return correlation.load(std::memory_order_relaxed);
        if (i==1) return midLevel.load(std::memory_order_relaxed);
        if (i==2) return sideLevel.load(std::memory_order_relaxed);
        if (i<4 || i>=4+2*int(points.size())) return 0;
        const auto packed=points[(i-4)/2].load(std::memory_order_relaxed);
        return (int((packed>>(16*(i&1)))&65535u)-32768)/8192.f;
    }
    void process(AudioBuffer& a,MidiBuffer&) override {
        if (effectivelyBypassed() || a.channels<1 || a.frames<1) return;
        const float width=control(0),bass=control(1),spread=control(2),balance=control(3);
        const int listen=int(std::round(control(4)));
        const float gain=dbToGain(control(5)),mix=control(6);
        const float left=gain*(1-std::max(0.f,balance)),right=gain*(1+std::min(0.f,balance));
        const float g=std::tan(kPi*bass/sr), k=1.41421356f, inv=1/(1+g*(g+k));
        const bool neutral=width==1 && bass==0 && spread==0 && listen==0;
        float* l=a.ch(0);
        float* r=a.channels>1?a.ch(1):l;
        for (int i=0;i<a.frames;++i) {
            const float x=std::isfinite(l[i])?l[i]:0, y=std::isfinite(r[i])?r[i]:0;
            const float mid=.5f*x+.5f*y;
            // Opposite polarity injection widens a mono source while keeping
            // its fold-down intact. The two all-passes cancel at DC.
            const float diffuse=.5f*(low.tick(mid)-high.tick(mid));
            float side=.5f*x-.5f*y+spread*diffuse;
            if (bass>0) {
                // State-variable high pass on side alone, 12 dB per octave.
                const float band=(ic1+g*(side-ic2))*inv;
                const float lp=ic2+g*band;
                ic1=2*band-ic1;
                ic2=2*lp-ic2;
                side-=k*band+lp;
            } else ic1=ic2=0;
            side*=width;
            float wl=neutral?x:mid+side,wr=neutral?y:mid-side;
            if (listen==1) wl=wr=mid;
            if (listen==2) wl=wr=side;
            if (listen==3) std::swap(wl,wr);
            if (a.channels>1) {
                l[i]=x*(1-mix)+wl*left*mix;
                r[i]=y*(1-mix)+wr*right*mix;
            } else {
                l[i]=x*(1-mix)+(listen==2?0.f:x)*gain*mix;
            }
            measure(l[i],r[i]);
        }
        const double divisor=std::sqrt(ll*rr);
        correlation.store(divisor>1.e-12?float(std::clamp(lr/divisor,-1.,1.)):0,std::memory_order_relaxed);
        midLevel.store(float(.5*std::sqrt(std::max(0.,ll+rr+2*lr))),std::memory_order_relaxed);
        sideLevel.store(float(.5*std::sqrt(std::max(0.,ll+rr-2*lr))),std::memory_order_relaxed);
    }
};

class AutoPanDevice final : public Device {
    double cursor=0,sr=48000;
    float slew=0,level[2]{1,1};
    bool initial=true;
    std::atomic<float> phaseMeter{0},leftMeter{1},rightMeter{1};
    float control(int i) {
        const float x=at(i);
        return std::isfinite(x)?std::clamp(x,params[i].minV,params[i].maxV):params[i].minV;
    }
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    AutoPanDevice() {
        type="autopan";
        name="Auto Pan";
        params={Choice("wave","Wave",{"Sine","Triangle","Ramp","Square"},0),
                P("rate","Rate",.02f,20,1,.35f),P("depth","Depth",0,1,.65f),
                P("phase","Phase",0,360,180),P("offset","Offset",-180,180,0),
                P("shape","Shape",0,1,0),P("output","Output",-24,12,0),P("mix","Mix",0,1,1)};
        prepare(48000,0);
    }
    void prepare(double sampleRate,int) override {
        sr=std::isfinite(sampleRate)?std::clamp(sampleRate,8000.,768000.):48000.;
        cursor=0;
        slew=coeff(.75f,sr);
        initial=true;
        phaseMeter=0;
        leftMeter=rightMeter=level[0]=level[1]=1;
    }
    float reading(int i) const {
        if (i==0) return phaseMeter.load(std::memory_order_relaxed);
        if (i==1) return leftMeter.load(std::memory_order_relaxed);
        if (i==2) return rightMeter.load(std::memory_order_relaxed);
        return 0;
    }
    void process(AudioBuffer& a,MidiBuffer&) override {
        if (effectivelyBypassed() || a.channels<1 || a.frames<1) return;
        const int wave=int(std::round(control(0)));
        const double step=control(1)/sr;
        const float depth=control(2),phase=control(3)/360,offset=control(4)/360,shape=control(5);
        const float output=dbToGain(control(6)),mix=control(7);
        auto gain=[&](float t) {
            t-=std::floor(t);
            float v=wave==0?std::sin(2*kPi*t):wave==1?1-4*std::abs(t-.5f):
                    wave==2?2*t-1:t<.5f-.42f*shape?1.f:-1.f;
            v*= (1+6*shape)/(1+6*shape*std::abs(v));
            return std::sqrt(std::max(0.f,1-depth*v));
        };
        for (int i=0;i<a.frames;++i) {
            // Complementary waves 180 degrees apart yield constant total
            // power. Equal phases turn the same oscillator into tremolo.
            for (int c=0;c<2;++c) {
                const float v=gain(float(cursor)+offset+c*phase);
                // Slew discontinuities on ramps and pulses to avoid clicks.
                if (initial || wave<2 || depth==0) level[c]=v;
                else level[c]+=slew*(v-level[c]);
                if (c<a.channels) {
                    float& x=a.ch(c)[i];
                    x=std::isfinite(x)?x*(1-mix+level[c]*output*mix):0.f;
                }
            }
            initial=false;
            cursor+=step;
            if (cursor>=1) --cursor;
        }
        phaseMeter.store(float(cursor),std::memory_order_relaxed);
        leftMeter.store(level[0],std::memory_order_relaxed);
        rightMeter.store(level[1],std::memory_order_relaxed);
    }
};
