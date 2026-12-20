// Included by Devices.cpp in the anonymous device namespace.
class AnalogDevice final : public Device {
    enum Control { LowX, HighX, LowDrive, LowFlavor, MidDrive, MidFlavor,
                   HighDrive, HighFlavor, Tolerance, Drift, Speed, React,
                   Mix, Output, LowMotion, MidMotion, HighMotion,
                   Bands, MidX, UpperDrive, UpperFlavor, UpperMotion,
                   LowSpread, LowLean, LowRate, MidSpread, MidLean, MidRate,
                   UpperSpread, UpperLean, UpperRate, HighSpread, HighLean, HighRate };

    // A smooth random walk with repeatable knots. The shared movement and
    // the component mismatch wander independently, at different rates.
    struct Wander {
        unsigned seed = 1;
        double phase = 0;
        float start = 0, end = 0;
        float random() {
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            return float(seed >> 8) / 8388608.f - 1.f;
        }
        void reset(unsigned s) {
            seed=s; phase=0;
            start=random(); end=random();
        }
        float next(double step) {
            phase += step;
            if (phase >= 1) {
                phase -= 1;
                start=end; end=random();
            }
            const float t=float(phase);
            return start+(end-start)*t*t*(3-2*t);
        }
    };
    struct Movement { float common=0, difference=0, level=0; };
    struct Band {
        Wander shared, stereo;
        float envelope=0;
        Movement current;
        // Only small control signals cross the audio/UI boundary. The graph
        // can still recompute the transfer on knob edits while stopped.
        std::atomic<float> common{}, difference{}, level{};
        void publish() {
            common.store(current.common,std::memory_order_relaxed);
            difference.store(current.difference,std::memory_order_relaxed);
            level.store(current.level,std::memory_order_relaxed);
        }
        Movement snapshot() const {
            return {common.load(std::memory_order_relaxed),
                    difference.load(std::memory_order_relaxed),
                    level.load(std::memory_order_relaxed)};
        }
    } bands[4];

    struct Shape {
        float gain, makeup, amount, knee, skew, mismatch, wander, reaction;
        float lean, speedRatio;
        bool classic;
        float residual(float x,int channel,const Movement& m) const {
            // Two unequal rails create even harmonics without adding an
            // input bias. The knee controls rounding independently of skew.
            const float sag = reaction*m.level;
            const float side = channel ? -1.f : 1.f;
            const float split = side*mismatch;
            float asym, softness, headroom;
            if(classic) {
                // The original three-band sound coupled mismatch and motion.
                const float motion = wander*m.common;
                const float offset = split*(.16f+.13f*wander*m.difference);
                asym = skew+offset+.14f*motion+.08f*sag;
                softness = knee*(1.f+.33f*motion-.28f*split+.45f*sag);
                headroom = 1.f-.24f*sag;
            } else {
                // At full spread, sum and difference of two independent
                // walks give decorrelated movement. Lean shifts the onset of
                // saturation toward one side without panning quiet signals.
                const float motion=wander*((1.f-.4f*mismatch)*m.common+.6f*split*m.difference);
                const float emphasis=-side*lean;
                asym=skew+.17f*split+.23f*motion+.08f*sag;
                softness=knee*(1.f+.30f*motion-.28f*split+.45f*sag-.15f*emphasis);
                headroom=(1.f-.24f*sag)*(1.f-.32f*emphasis-.13f*motion);
            }
            const float rail = headroom*(1.f+(x<0 ? -asym : asym));
            const float u = x*gain/rail;
            const float square = u*u;
            const float shaped = x*makeup/std::sqrt(std::sqrt(1.f+square*(softness+square)));
            return amount*(shaped-x);
        }
    };

    float control(int i) const {
        const auto& p=params[i];
        const float v=p.effectiveTarget();
        return std::isfinite(v) ? std::clamp(v,p.minV,p.maxV) : p.minV;
    }
    Shape shape(int b,bool four) const {
        // Tube, transformer, console, diode. Lower coefficients flatten
        // the pass region and produce a progressively sharper knee.
        constexpr float knee[]={2.f,.58f,4.4f,.045f};
        constexpr float skew[]={.18f,-.055f,.025f,-.28f};
        constexpr int drives[]={LowDrive,MidDrive,UpperDrive,HighDrive};
        constexpr int motions[]={LowMotion,MidMotion,UpperMotion,HighMotion};
        const int i=(!four && b==2) ? 3 : b;
        const int flavor=int(control(drives[i]+1)+.5f);
        const float drive=control(drives[i]);
        const float motion=control(motions[i]);
        const float tolerance=control(Tolerance);
        const float spread=four ? control(LowSpread+3*i) : motion;
        return {dbToGain(drive),dbToGain(.5f*drive),std::min(1.f,drive/6.f),
                knee[flavor],skew[flavor],spread*tolerance,
                motion*control(Drift),control(React),
                four ? control(LowLean+3*i)*tolerance : 0.f,
                four ? control(LowRate+3*i) : 1.f,!four};
    }

    // Polyphase 17-tap Blackman-windowed half-band FIR. The even phase
    // is a pure delay, the odd phase needs just four multiplies.
    struct History {
        float x[8]{};
        float push(float v) {
            const float out=x[7];
            for(int i=7;i>0;--i) x[i]=x[i-1];
            x[0]=v;
            return out;
        }
        float odd() const {
            return .59708228f*(x[3]+x[4])-.11764955f*(x[2]+x[5])
                 + .02189682f*(x[1]+x[6])-.00132955f*(x[0]+x[7]);
        }
    };
    struct Channel {
        History input, even, odd;
        double dc=0;
        float state[3]{};
        // Complementary one-pole splits. Only the nonlinear residual is
        // resampled, so the dry component never passes through a filter.
        float split(int i,float x,float coefficient) {
            const float v=(x-state[i])*coefficient;
            const float low=state[i]+v;
            state[i]=low+v;
            return low;
        }
    } channels[2];
    float rate=48000, attack=0, release=0, dcCoeff=0;

public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    AnalogDevice() {
        type="analog"; name="Analog";
        const std::vector<std::string> flavors={"Tube","Transformer","Console","Diode"};
        params={P("lowX","Low split",40,800,180,.45f),
                P("highX","High split",1000,12000,3200,.5f),
                P("lowDrive","Low drive",0,30,5),Choice("lowFlavor","Low flavor",flavors,1),
                P("midDrive","Low mid drive",0,30,7),Choice("midFlavor","Low mid flavor",flavors,0),
                P("highDrive","High drive",0,30,3),Choice("highFlavor","High flavor",flavors,2),
                P("tolerance","Tolerance",0,1,.25f),P("drift","Drift",0,1,.2f),
                P("speed","Speed",.03f,4,.33f,.4f),P("react","React",0,1,.35f),
                P("mix","Mix",0,1,1),P("output","Output",-24,12,0),
                P("lowMotion","Low motion",0,1,.3f),P("midMotion","Low mid motion",0,1,.7f),
                P("highMotion","High motion",0,1,1),
                Choice("bands","Bands",{"Classic 3","Four"},1),
                P("midX","Mid split",100,9000,850,.4f),
                P("upperDrive","High mid drive",0,30,6),Choice("upperFlavor","High mid flavor",flavors,2),
                P("upperMotion","High mid motion",0,1,.85f),
                P("lowSpread","Low spread",0,1,.15f),P("lowLean","Low lean",-1,1,0),P("lowRate","Low rate",.25f,4,1),
                P("midSpread","Low mid spread",0,1,.55f),P("midLean","Low mid lean",-1,1,0),P("midRate","Low mid rate",.25f,4,1),
                P("upperSpread","High mid spread",0,1,.75f),P("upperLean","High mid lean",-1,1,0),P("upperRate","High mid rate",.25f,4,1),
                P("highSpread","High spread",0,1,.9f),P("highLean","High lean",-1,1,0),P("highRate","High rate",.25f,4,1)};
        prepare(48000,0);
    }
    int latency() const override { return 8; }
    void prepare(double sr,int) override {
        rate=std::isfinite(sr) ? float(std::clamp(sr,8000.,768000.)) : 48000.f;
        attack=coeff(5,rate*2);
        release=coeff(140,rate*2);
        dcCoeff=1-std::exp(-2*kPi*11/rate);
        for(auto& ch:channels) ch={};
        for(int b=0;b<4;++b) {
            auto& band=bands[b];
            band.shared.reset(0x47c04b63u+0x31c4a595u*b);
            band.stereo.reset(0x91aa78f5u+0x03ace2d5u*b);
            band.envelope=0;
            band.current={band.shared.start,band.stereo.start,0};
            band.publish();
        }
    }
    float curve(int band,int channel,float input) const {
        const bool four=control(Bands)>=.5f;
        if(band<0 || band>=(four ? 4 : 3) || channel<0 || channel>=2) return input;
        return input+shape(band,four).residual(input,channel,bands[band].snapshot());
    }
    void process(AudioBuffer& a,MidiBuffer&) override {
        if(effectivelyBypassed() || a.channels<1 || a.frames<1) return;
        const int count=std::min(a.channels,2);
        const bool four=control(Bands)>=.5f;
        const int numBands=four ? 4 : 3;
        Shape shapes[4];
        double sharedStep[4], stereoStep[4];
        const float mix=control(Mix), output=dbToGain(control(Output));
        const double step=control(Speed)/(2.*rate);
        for(int b=0;b<numBands;++b) {
            shapes[b]=shape(b,four);
            const double s=step*shapes[b].speedRatio;
            sharedStep[b]=s*(.83+.17*b);
            stereoStep[b]=s*(1.37-.23*b);
        }
        auto pole=[&](float hz) {
            const float g=std::tan(kPi*std::min(hz,.46f*rate)/(2*rate));
            return g/(1+g);
        };
        const float low=control(LowX), high=control(HighX);
        const float mid=std::clamp(control(MidX),low*1.1f,high/1.1f);
        const float split[]={pole(low),pole(four ? mid : high),pole(high)};
        for(int i=0;i<a.frames;++i) {
            float dry[2]{};
            for(int c=0;c<count;++c) {
                const float v=a.ch(c)[i];
                dry[c]=channels[c].input.push(std::isfinite(v) ? v : 0);
            }
            for(int phase=0;phase<2;++phase) {
                float part[4][2]{}, residual[2]{};
                for(int c=0;c<count;++c) {
                    auto& ch=channels[c];
                    float rest=phase ? ch.input.odd() : ch.input.x[4];
                    for(int b=0;b<numBands-1;++b) {
                        part[b][c]=ch.split(b,rest,split[b]);
                        rest-=part[b][c];
                    }
                    part[numBands-1][c]=rest;
                }
                for(int b=0;b<numBands;++b) {
                    auto& band=bands[b];
                    // Stereo-linked detector avoids pulling the image toward
                    // one speaker on a transient.
                    const float peak=std::max(std::abs(part[b][0]),std::abs(part[b][1]));
                    auto& env=band.envelope;
                    env+=(peak-env)*(peak>env ? attack : release);
                    band.current={band.shared.next(sharedStep[b]),band.stereo.next(stereoStep[b]),
                                  env/(.22f+env)};
                    for(int c=0;c<count;++c)
                        residual[c]+=shapes[b].residual(part[b][c],c,band.current);
                }
                for(int c=0;c<count;++c) {
                    auto& ch=channels[c];
                    if(!phase) {
                        ch.even.push(residual[c]);
                    } else {
                        const float delta=.5f*(ch.even.x[4]+ch.odd.odd());
                        ch.odd.push(residual[c]);
                        ch.dc+=(delta-ch.dc)*dcCoeff;
                        a.ch(c)[i]=output*(dry[c]+mix*float(delta-ch.dc));
                    }
                }
            }
        }
        for(auto& band:bands) band.publish();
    }
};
