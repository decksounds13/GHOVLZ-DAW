// Included inside Devices.cpp's anonymous namespace.
class TapeDevice final : public Device {
    struct Channel {
        float prior=0, remanence=0, dc=0;
        float hissBass=0, hissTreble=0, patch=0, patchTarget=0;
        Biquad head, loss, antiAlias;
        uint32_t random=1;
        std::vector<float> history;

        float noise() {
            random^=random<<13;
            random^=random>>17;
            random^=random<<5;
            return float(random>>8)*(1.f/8388608.f)-1.f;
        }
        static void tune(Biquad& filter,Biquad next) {
            next.z1=filter.z1;
            next.z2=filter.z2;
            filter=next;
        }
        void configure(const TapeTone& tone) {
            tune(head,tone.head);
            tune(loss,tone.loss);
            tune(antiAlias,tone.antiAlias);
        }
        float record(float x,const TapeTransfer& curve,float memory,float relaxation) {
            const float instant=curve(x);
            // A bounded play operator keeps a different flux on rising and
            // falling excursions. Relaxation releases residual flux at rest.
            const float gap=.085f*memory;
            remanence=std::clamp(remanence,instant-gap,instant+gap);
            remanence+=relaxation*(instant-remanence);
            const float flux=instant+.55f*memory*(remanence-instant);
            return antiAlias.tick(loss.tick(flux));
        }
        float transport(int write,float delay) const {
            // Four causal Lagrange taps, including the current sample.
            const int steps=int(delay);
            const float f=delay-steps;
            int pos=write-steps;
            const int cap=int(history.size());
            if (pos<0) pos+=cap;
            auto read=[&]() {
                const float v=history[pos];
                if (--pos<0) pos=cap-1;
                return v;
            };
            const float a=read(),b=read(),c=read(),d=read();
            return (1-f)*(2-f)*(3-f)*a/6 + f*(2-f)*(3-f)*b/2
                - f*(1-f)*(3-f)*c/2 + f*(1-f)*(2-f)*d/6;
        }
    };
    std::array<Channel,2> state;
    float sr=48000, relaxation=0, patchSlew=0, bass=0, treble=0, motionSlew=0;
    int write=0, untilPatch=0;
    double wowPhase=0, flutterPhase=0;
    float wowDepth=0, flutterDepth=0;
    bool first=true;

    float control(int i) {
        const float target=at(i);
        return std::isfinite(target)?std::clamp(target,params[i].minV,params[i].maxV):0.f;
    }
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes()+(state[0].history.capacity()+state[1].history.capacity())*sizeof(float); }
    TapeDevice() {
        type="tape";
        name="Tape";
        params={Choice("speed","Speed",{"7.5 ips","15 ips","30 ips"},1),
                P("drive","Drive",0,24,3),P("bias","Bias",-1,1,0),P("memory","Memory",0,1,.25f),
                P("bump","Bump",0,6,1),P("loss","Loss",0,1,.2f),
                P("wow","Wow",0,1,0),P("flutter","Flutter",0,1,0),
                P("wear","Wear",0,1,0),P("hiss","Hiss",0,1,0),
                P("output","Output",-24,12,0),P("mix","Mix",0,1,1)};
    }
    void prepare(double sampleRate,int) override {
        sr=std::isfinite(sampleRate)?float(std::clamp(sampleRate,8000.,768000.)):48000.f;
        for (int c=0;c<2;++c) {
            state[c]=Channel{};
            state[c].random=c?0xeef972bbu:0x82f4b705u;
            state[c].history.assign(int(std::ceil(sr*.006f))+4,0);
        }
        write=untilPatch=0;
        wowPhase=flutterPhase=0;
        wowDepth=flutterDepth=0;
        first=true;
        relaxation=coeff(.18f,2*sr);
        patchSlew=coeff(6,sr);
        motionSlew=coeff(35,sr);
        bass=1-std::exp(-2*kPi*1800/sr);
        treble=1-std::exp(-2*kPi*14000/sr);
    }
    void process(AudioBuffer& a,MidiBuffer&) override {
        if (effectivelyBypassed() || a.frames<=0 || a.channels<1 || state[0].history.empty()) return;
        const int speed=int(std::round(control(0)));
        const float drive=control(1),bias=control(2),memory=control(3);
        const float bump=control(4),loss=control(5),wow=control(6),flutter=control(7);
        const float wear=control(8),hiss=control(9),output=dbToGain(control(10)),mix=control(11);
        const TapeTransfer curve(drive,bias);
        const TapeTone tone(sr,speed,bias,bump,loss,wear);
        for (auto& ch:state) ch.configure(tone);
        const int channels=std::min(a.channels,2);
        constexpr float speeds[]={.72f,1.f,1.42f};
        const double slow=.57*speeds[speed]/sr, fast=7.23*speeds[speed]/sr;
        if (first) {wowDepth=wow;flutterDepth=flutter;first=false;}
        for (int i=0;i<a.frames;++i) {
            // A shared capstan preserves the stereo image. Only motion adds
            // a variable wet-path delay, with no fixed lookahead or pre-roll.
            wowDepth+=motionSlew*(wow-wowDepth);
            flutterDepth+=motionSlew*(flutter-flutterDepth);
            float delay=0;
            if (wowDepth>1.e-6f)
                delay+=.00235f*wowDepth*(1+.8f*std::sin(2*kPi*float(wowPhase))+
                    .2f*std::sin(6*kPi*float(wowPhase)));
            if (flutterDepth>1.e-6f)
                delay+=.00023f*flutterDepth*(1+.72f*std::sin(2*kPi*float(flutterPhase))+
                    .28f*std::sin(4*kPi*float(flutterPhase)));
            delay*=sr;
            wowPhase+=slow;
            flutterPhase+=fast;
            if (wowPhase>=1) --wowPhase;
            if (flutterPhase>=1) --flutterPhase;
            if (--untilPatch<=0) {
                untilPatch=int(.047f*sr/speeds[speed]);
                for (auto& ch:state) {
                    const float v=std::max(0.f,ch.noise());
                    ch.patchTarget=v*v*v*v;
                }
            }
            for (int c=0;c<channels;++c) {
                auto& ch=state[c];
                float& x=a.ch(c)[i];
                const float dry=std::isfinite(x)?x:0.f;
                const float input=std::clamp(dry,-32.f,32.f);
                // Interpolate the record head to double rate, low-pass both
                // substeps before decimation and take the current phase.
                ch.record(.5f*(input+ch.prior),curve,memory,relaxation);
                ch.prior=input;
                float y=ch.head.tick(ch.record(input,curve,memory,relaxation));
                ch.dc+=tone.dcAlpha*(y-ch.dc);
                ch.patch+=patchSlew*(ch.patchTarget-ch.patch);
                y=(y-ch.dc)*(1-.82f*wear*wear*ch.patch);
                ch.history[write]=y;
                if (delay>0) y=ch.transport(write,delay);
                const float noise=ch.noise();
                ch.hissBass+=bass*(noise-ch.hissBass);
                ch.hissTreble+=treble*(noise-.88f*ch.hissBass-ch.hissTreble);
                y+=.014f*hiss*hiss*ch.hissTreble;
                x=dry*(1-mix)+y*output*mix;
            }
            if (++write==int(state[0].history.size())) write=0;
        }
    }
};
