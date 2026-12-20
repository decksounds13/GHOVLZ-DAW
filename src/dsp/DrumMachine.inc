// Eight original synthesized percussion voices. A kit changes the resonances,
// envelopes, pitch sweep and noise path while the MIDI assignments stay put.
class DrumMachine final : public Device {
    enum Pad {Kick, Snare, Closed, Open, Rack, Floor, Crash, Ride, Count};
    enum Control {Kit, Level, Tune, Decay, Snap, Drive, Width, Color, Gain0, Note0=Gain0+Count};
    struct Model {
        float kick, snare, tom, bend, sweep, beater, wires, metal, brightness;
        float times[Count]; // body time to approximately -60 dB, seconds
    };
    static constexpr Model models[]={
        {48,182,137,2.9f,.012f,.17f,.95f,.90f,.91f, {1.55f,.36f,.092f,.58f,.75f,.92f,2.0f,1.3f}},
        {53,196,149,4.6f,.010f,.48f,1.10f,.44f,1.03f,{.76f,.40f,.085f,.49f,.59f,.68f,1.8f,1.4f}},
        {64,225,173,1.4f,.008f,.27f,.72f,1.13f,1.10f,{.47f,.29f,.062f,.44f,.54f,.61f,1.2f,1.1f}},
        {56,171,156,1.9f,.019f,.39f,.91f,.47f,.74f,{.70f,.68f,.105f,.68f,.77f,.93f,1.9f,1.6f}},
        {58,208,161,2.1f,.014f,.86f,1.33f,.42f,1.05f,{.54f,.48f,.088f,.67f,.75f,.91f,2.9f,2.1f}}
    };

    // Damp the inharmonic partials independently. A two-term resonator avoids
    // evaluating six trigonometric functions per sample on a long ride tail.
    struct Mode {
        float a{}, b{}, y{}, prev{};
        void start(float hz,float sr,float gain,float decay) {
            const float angle=2*kPi*std::min(.46f,hz/sr);
            a=2*std::cos(angle)*decay; b=-decay*decay;
            y=0; prev=-gain*std::sin(angle);
        }
        float tick() {
            const float v=a*y+b*prev;
            prev=y;y=v;return v;
        }
    };
    struct Strike {
        int pad=0, age=0, gate=0;
        bool gated=false;
        float env=0, fall=0, attack=0, slope=0, click=0, bleed=0, gain=0, pan=0;
        float angle=0, base=0, bend=0, sweep=0, shell=0, stick=0, air=0;
        unsigned seed=0;
        Biquad high,low;
        Mode modes[6];
        float noise() {
            seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
            return float(seed>>8)*(1.f/8388608.f)-1.f;
        }
        float tick() {
            if(gated && age==gate) fall=std::min(fall,slope);
            ++age;
            const float n=low.tick(high.tick(noise()));
            float v=0;
            if(pad==Kick || pad==Snare || pad==Rack || pad==Floor) {
                angle+=base+bend;
                if(angle>=2*kPi) angle-=2*kPi;
                bend*=sweep;
                const float body=std::sin(angle)+modes[0].tick()+modes[1].tick();
                v=body*shell+n*(air+stick*click);
                if(pad==Snare) {
                    // A second, faster membrane yields a pitched centre under
                    // the broadband wire decay.
                    shell*=bleed;
                    v+=modes[2].tick()*click;
                }
            } else {
                float metal=0;
                for(auto& mode:modes) metal+=mode.tick();
                v=metal*shell+n*(air+stick*click);
            }
            if(gated) v=std::round(v*1024)*(1.f/1024);
            const float out=v*gain*env*(1-attack);
            env*=fall;attack*=slope;click*=bleed;
            if(env<.0007f) env=0;
            return out;
        }
    };
    std::array<Strike,24> voices{};
    std::array<std::atomic<float>,Count> lights{};
    std::atomic<unsigned> preview{0};
    std::atomic<bool> panic{false};
    float sr=48000;
    unsigned hitCount=0;
    float tap[Count]{};
    int map[Count]{};
    float tune=1, decay=1, snap=.5f, color=.5f;
    int model=1;

    void trigger(int pad,float velocity) {
        // Monophonic skins and shared hat choke use a short release. Cymbal
        // tails remain polyphonic, with the quietest voice stolen first.
        Strike* slot=&voices.front();
        for(auto& v:voices) {
            if(v.env && ((v.pad==pad && pad<Crash) ||
               ((pad==Closed || pad==Open) && (v.pad==Open || v.pad==Closed))))
                v.fall=std::min(v.fall,std::exp(-1.f/(sr*.0014f)));
            if(v.env*v.gain<slot->env*slot->gain) slot=&v;
        }
        *slot=Strike{};
        auto& v=*slot;
        const auto& k=models[model];
        v.pad=pad;
        v.seed=0xd76aa478u+(++hitCount)*0x9e3779b9u;
        if(!v.seed) v.seed=1;
        const float variation=1+v.noise()*(model==4?.018f:.004f);
        const float pitch=tune*variation;
        const float time=k.times[pad]*decay*(.87f+.13f*velocity);
        const float accent=.45f+.55f*velocity;
        const float bright=(.55f+.9f*color)*k.brightness*(.8f+.2f*velocity);
        auto mult=[&](float t){return std::exp(-1.f/(sr*t));};
        v.attack=1;v.env=1;
        v.slope=mult(pad==Crash?.0018f:.00024f);
        v.fall=mult(time/6.91f);
        v.gated=model==3;
        v.gate=int(.42f*time*sr);
        v.bleed=mult(pad==Snare?.018f:pad==Ride?.065f:.007f);
        v.click=1;
        constexpr float pan[]={0,.04f,-.3f,-.3f,-.32f,.42f,-.64f,.61f};
        v.pan=pan[pad];
        v.gain=velocity*(.74f+.26f*velocity);
        auto noiseBand=[&](float lo,float hi,float q) {
            v.high=Biquad::highPass(sr,std::min(.34f*sr,lo*bright),q);
            v.low=Biquad::lowPass(sr,std::min(.45f*sr,hi*bright));
        };
        if(pad==Kick || pad==Snare || pad==Rack || pad==Floor) {
            const bool kick=pad==Kick, snare=pad==Snare;
            const float hz=(kick?k.kick:snare?k.snare:pad==Rack?k.tom:k.tom*.639f)*pitch;
            v.base=2*kPi*hz/sr;
            v.bend=v.base*(kick?k.bend:snare?.4f:.27f)*accent;
            v.sweep=mult(kick?k.sweep:snare?.006f:.031f);
            v.shell=kick?.93f:snare?.58f:.70f;
            v.modes[0].start(hz*(kick?2.f:1.59f),sr,kick?.13f:.31f,mult(kick?.029f:.054f));
            v.modes[1].start(hz*(kick?3.1f:2.23f),sr,model==4?.26f:.11f,mult(.034f));
            v.modes[2].start(1080*pitch,sr,.15f*accent,mult(.013f));
            if(kick) {
                noiseBand(1800,5200,1.12f);
                v.stick=k.beater*(.24f+1.45f*snap)*accent;
            } else if(snare) {
                noiseBand(960,9950,.87f);
                v.air=k.wires*(.44f+.67f*snap)*accent;
                v.stick=.70f*snap*accent;
            } else {
                noiseBand(560,6300,.72f);
                v.stick=(model==4?.92f:.56f)*snap*accent;
                v.air=model==4?.11f:.025f;
            }
        } else {
            const bool hat=pad==Closed || pad==Open;
            noiseBand(hat?5660:pad==Ride?3680:2100,15100,hat?1.12f:.78f);
            constexpr float partials[]={1,1.328f,1.739f,2.153f,2.639f,3.34f};
            const float fundamental=(hat?3440.f:pad==Ride?1156.f:1770.f)*std::sqrt(pitch)*k.brightness;
            for(int j=0;j<6;++j) {
                const float amp=pad==Ride && j==0?.14f:.065f;
                v.modes[j].start(fundamental*partials[j]*(1.f+.007f*v.noise()),sr,
                    (j%2?-amp:amp),mult(time*(.56f-.068f*j)));
            }
            v.shell=k.metal*(hat?.77f:pad==Ride?1.67f:.63f);
            v.air=(hat?.44f:pad==Ride?.21f:.48f)*accent;
            v.stick=snap*(pad==Ride?.64f:.43f)*accent;
        }
        tap[pad]=std::max(tap[pad],velocity);
    }

public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    DrumMachine() {
        type="beatbox"; name="Drum Machine";
        params={
            Choice("kit","Kit",{"808","909","606","Gated","Steel"},1),
            P("level","Level",0,1,.82f),P("tune","Tune",-12,12,0),P("decay","Decay",.3f,2,1),
            P("snap","Snap",0,1,.5f),P("drive","Drive",0,1,.21f),
            P("width","Width",0,1,.65f),P("color","Color",0,1,.5f)
        };
        for(int i=0;i<Count;++i) {
            const auto id="gain"+std::to_string(i);
            params.push_back(P(id.c_str(),drumNames[i].data(),0,1.5f,1));
        }
        for(int i=0;i<Count;++i) {
            const auto id="note"+std::to_string(i);
            const auto title=std::string(drumNames[i])+" key";
            auto key=P(id.c_str(),title.c_str(),0,127,float(gmMap[i]));
            key.stepCount=127;
            params.push_back(std::move(key));
        }
    }
    void prepare(double rate,int) override {
        sr=float(std::clamp(rate,8000.,768000.));
        hitCount=0;
        voices.fill(Strike{});
        for(auto& light:lights) light.store(0);
        preview.store(0);
        panic.store(false);
    }
    void previewNote(int key) override {
        if(key<0 || key>127) return;
        for(int i=0;i<Count;++i) if(int(std::lround(params[Note0+i].effectiveTarget()))==key) {
            preview.fetch_or(1u<<i);
            break;
        }
    }
    void allNotesOff() override {
        preview.store(0);
        panic.store(true);
        for(auto& light:lights) light.store(0);
    }
    float padLevel(int pad) const {
        return pad>=0 && pad<Count?lights[pad].load(std::memory_order_relaxed):0.f;
    }
    void process(AudioBuffer& a,MidiBuffer& midi) override {
        if(a.frames<1 || a.channels<1 || effectivelyBypassed()) return;
        if(panic.exchange(false)) for(auto& v:voices) v.env=0;
        model=std::clamp(int(std::lround(at(Kit))),0,4);
        const float level=at(Level), drive=1+1.7f*at(Drive), width=at(Width);
        tune=std::exp2(at(Tune)/12.f);decay=at(Decay);snap=at(Snap);color=at(Color);
        const float dim=std::exp(-float(a.frames)/(sr*.12f));
        const unsigned pressed=preview.exchange(0);
        float gain[Count];
        for(int i=0;i<Count;++i) {
            gain[i]=at(Gain0+i);
            map[i]=int(std::lround(at(Note0+i)));
            tap[i]=lights[i].load(std::memory_order_relaxed)*dim;
            if(pressed&(1u<<i)) trigger(i,.88f);
        }
        auto& events=midi.events;
        auto order=[](const MidiEvent& a,const MidiEvent& b){return a.sample<b.sample;};
        if(!std::is_sorted(events.begin(),events.end(),order)) std::sort(events.begin(),events.end(),order);
        auto next=events.begin();
        float* left=a.ch(0);
        float* right=a.channels>1?a.ch(1):nullptr;
        const auto saturate=[&](float x) {
            x*=drive;
            return level*x/std::sqrt(1.f+x*x);
        };
        for(int i=0;i<a.frames;++i) {
            while(next!=events.end() && next->sample<=i) {
                const auto& event=*next++;
                if(!event.isNoteOn()) continue;
                for(int pad=0;pad<Count;++pad) if(event.data1==map[pad]) {
                    trigger(pad,std::min(1.f,float(event.data2)/127.f));
                    break;
                }
            }
            float mid=0,side=0;
            for(auto& v:voices) if(v.env>0) {
                const float sound=v.tick()*gain[v.pad];
                mid+=sound;
                side+=sound*v.pan;
            }
            // Preserve incoming audio when used in the rack of an audio track.
            left[i]+=saturate(right?mid-side*width:mid);
            if(right) right[i]+=saturate(mid+side*width);
        }
        midi.clear();
        for(int i=0;i<Count;++i) lights[i].store(tap[i],std::memory_order_relaxed);
    }
};
