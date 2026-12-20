#include "dsp/Arc.h"
#include "dsp/ArcResonance.h"
#include "dsp/ArcTables.h"
#include "dsp/Devices.h"
#include "dsp/Distortion.h"
#include <cmath>

#include "model/Project.h"

namespace ghovlz {
namespace {
constexpr float pi = 3.14159265359f;
constexpr int polyphony = 16;
enum Id {
    Osc1 = 0, Osc2 = 6, Osc3 = 12,
    SubWave = 18, SubOct, SubLevel, Noise, FM21, FM31, FM32, FMEnv,
    Filter1, Filter2 = Filter1 + 6,
    AmpA = Filter2 + 6, AmpD, AmpS, AmpR, ModA, ModD, ModS, ModR,
    LfoWave, LfoRate, LfoPitch, LfoCut, LfoWidth, LfoAmp,
    Routing, Unison, Detune, Spread, Glide, Mode, Velocity, Output,
    Drive, Chorus = Drive + 4, Delay = Chorus + 4, Reverb = Delay + 4,
    Order = Reverb + 4, AmpBend, ModBend=AmpBend+3, DriveStages=ModBend+3,
    ChorusStyle=DriveStages+distortionParameterCount, PressureCut,
    PitchEnv, PitchTime, PitchCurve, Legato,
    Table1, Table2=Table1+6, Table3=Table2+6, Count=Table3+6
};
static_assert(DriveStages == 83 && ChorusStyle == 104 && PitchEnv == 106 && Table1 == 110 && Count == 128);
using Values = std::array<float, Count>;

std::vector<Param> controls() {
    std::vector<Param> out;
    out.reserve(Count);
    auto add = [&](std::string id, std::string name, float low, float high, float v) {
        Param& p = out.emplace_back();
        p.id = std::move(id);
        p.name = std::move(name);
        p.minV = low; p.maxV = high;
        p.target.store(v);
        p.smoothed = p.value = v;
    };
    auto choice = [&](std::string id, std::string name, std::vector<std::string> names, int v) {
        add(id, name, 0, float(names.size()-1), float(v));
        out.back().choices = std::move(names);
    };
    for (int i = 0; i < 3; ++i) {
        const std::string id = "osc" + std::to_string(i+1);
        choice(id+"wave","Wave",{"Saw","Pulse","Triangle","Sine","Wavetable"},i==2?3:i);
        add(id+"semi","Semi",-36,36,i==2?12.f:0.f);
        out.back().stepCount=72;
        add(id+"fine","Fine",-100,100,i==1?-6.f:0.f);
        add(id+"width","Width",.05f,.95f,.5f);
        add(id+"pan","Pan",-1,1,i==0?-.13f:i==1?.13f:0.f);
        add(id+"level","Level",0,1,i==0?.66f:i==1?.3f:.14f);
    }
    choice("subwave","Wave",{"Sine","Triangle","Pulse"},0);
    choice("suboct","Octave",{"-1","-2"},0);
    add("sublevel","Sub",0,1,.22f);
    add("noise","Noise",0,1,.008f);
    add("fm21","2 > 1",0,8,0);
    add("fm31","3 > 1",0,8,.12f);
    add("fm32","3 > 2",0,8,0);
    add("fmEnv","FM env",-1,1,.23f);
    for (int i=0;i<2;++i) {
        const std::string n = std::to_string(i+1);
        choice("type"+n,"Mode",{"Off","Low","High","Band","Notch","LP4","Vowel","Room"},i?2:1);
        add("cut"+n,"Cutoff",20,20000,i?65.f:2600.f);
        add("res"+n,"Res",0,1,i?.02f:.2f);
        add("env"+n,"Env",-6,6,i?0.f:1.25f);
        add("key"+n,"Key",0,1,i?0.f:.35f);
        add("drive"+n,"Drive",0,24,i?0.f:3.f);
    }
    for (const std::string id : {"amp","mod"}) {
        add(id+"A","Attack",.5f,6000,6);
        add(id+"D","Decay",1,6000,id=="amp"?270.f:410.f);
        add(id+"S","Sustain",0,1,id=="amp"?.68f:.18f);
        add(id+"R","Release",2,10000,id=="amp"?290.f:415.f);
    }
    choice("lfoWave","Shape",{"Sine","Triangle","Saw","Square","Random"},0);
    add("lfoRate","Rate",.05f,24,4.8f);
    add("lfoPitch","Pitch",0,12,.04f);
    add("lfoCut","Cutoff",-4,4,0);
    add("lfoWidth","PWM",0,.45f,.06f);
    add("lfoAmp","Tremolo",0,1,0);
    choice("rout","Routing",{"Serial","Parallel"},0);
    choice("unison","Unison",{"1","2","3"},1);
    add("detune","Detune",0,50,6);
    add("spread","Spread",0,1,.6f);
    add("glide","Glide",0,1500,0);
    choice("mode","Voices",{"Poly","Mono"},0);
    add("velocity","Velocity",0,1,.72f);
    add("output","Output",-48,6,-9);
    choice("fx0on","Drive",{"Off","On"},0);
    add("fx0drive","Drive",0,30,8);
    add("fx0tone","Tone",-1,1,0);
    add("fx0mix","Mix",0,1,.38f);
    choice("fx1on","Chorus",{"Off","On"},1);
    add("fx1rate","Rate",.05f,5,.37f);
    add("fx1depth","Depth",0,1,.32f);
    add("fx1mix","Mix",0,1,.17f);
    choice("fx2on","Delay",{"Off","On"},1);
    add("fx2time","Time",1,2000,234);
    add("fx2feedback","Feedback",0,.92f,.25f);
    add("fx2mix","Mix",0,1,.16f);
    choice("fx3on","Reverb",{"Off","On"},1);
    add("fx3size","Size",.2f,1,.68f);
    add("fx3damp","Damp",0,1,.34f);
    add("fx3mix","Mix",0,1,.14f);
    add("order","FX order",0,23,0);
    out.back().stepCount=23;
    for (const std::string id:{"amp","mod"}) {
        add(id+"ACurve","Attack bend",-1,1,0);
        add(id+"DCurve","Decay bend",-1,1,0);
        add(id+"RCurve","Release bend",-1,1,0);
    }
    addDistortionControls("fx0", add, choice);
    choice("fx1style","Chorus style",{"Standard","Ensemble"},0);
    add("pressureCut","Aftertouch to filter 1",-4,4,0);
    add("pitchEnv","Pitch envelope (semitones)",-48,48,0);
    add("pitchTime","Pitch envelope time",2,2500,80);
    add("pitchCurve","Pitch envelope bend",-1,1,0);
    choice("legato","Mono retrigger",{"Retrigger","Legato"},0);
    for(int i=0;i<3;++i) {
        const auto id="osc"+std::to_string(i+1);
        const auto title="Osc "+std::to_string(i+1)+" ";
        choice(id+"table",title+"table",arcTableNames(),0);
        add(id+"pos",title+"position",0,1,.5f);
        add(id+"wtEnv",title+"table envelope",-1,1,0);
        add(id+"wtLfo",title+"table LFO",-1,1,0);
        choice(id+"warp",title+"warp",{"Off","Bend +","Bend -","Asymmetry","Sync","Fold"},0);
        add(id+"amount",title+"warp amount",0,1,0);
    }
    return out;
}

inline float wrap(float p) { return p - std::floor(p); }
inline float blep(float t,float dt) {
    if (dt < 1.e-7f) return 0;
    if (t < dt) { const float v = t/dt-1; return -v*v; }
    if (t > 1-dt) { const float v = (t-1)/dt+1; return v*v; }
    return 0;
}
// Signed increments allow through-zero FM. Compensate each step edge at its
// instantaneous frequency, including both edges of a moving pulse.
inline float oscillator(float& phase,float increment,int wave,float width) {
    const float step=std::clamp(increment,-.46f,.46f);
    const float t=phase;
    phase=wrap(phase+step);
    const float dt=std::abs(step);
    if (wave==0) return 2*t-1-blep(t,dt);
    if (wave==1)
        return (t < width ? 1.f : -1.f) + blep(t,dt) - blep(wrap(t-width),dt) + (1-2*width);
    if (wave==2) return 1-4*std::abs(t-.5f);
    return std::sin(2*pi*t);
}

struct Envelope {
    float level=0, releaseStep=0, progress=0, releaseLevel=0;
    bool attack=true;
    void off(float samples) {
        releaseLevel=level;progress=0;releaseStep=1/std::max(1.f,samples);
    }
    float tick(float attackStep,float decayStep,float sustain,const float* bend) {
        if (releaseStep>0) {
            progress=std::min(1.f,progress+releaseStep);
            level=releaseLevel*(1-automationShape(progress,bend[2]));
        } else if (attack) {
            progress=std::min(1.f,progress+attackStep);
            level=automationShape(progress,bend[0]);
            if (progress>=1) {attack=false;progress=0;}
        } else {
            progress+=decayStep*(1-progress);
            level=1-(1-sustain)*automationShape(progress,bend[1]);
        }
        return level;
    }
};

// Trapezoidal state-variable filter with a second section for the 24 dB mode.
struct Filter {
    struct State { float a=0,b=0; } section[2];
    float tick(float input,int mode,float g,float k,float drive) {
        if (!mode) return input;
        float x = drive > 1.f ? std::tanh(input*drive) : input;
        const float norm=1/(1+g*(g+k));
        for (int j=0; j<(mode==5?2:1); ++j) {
            auto& z=section[j];
            const float band=(z.a+g*(x-z.b))*norm;
            const float low=z.b+g*band;
            z.a=2*band-z.a;
            z.b=2*low-z.b;
            if (mode==2) return x-k*band-low;
            if (mode==3) return band;
            if (mode==4) return x-k*band;
            x=low;
        }
        return x;
    }
};

struct Voice {
    int note=-1;
    uint64_t age=0;
    bool preview=false, pedal=false;
    float velocity=0, pitch=0, sweep=0;
    int channel=0;
    float pressure=0, keyPressure=0;
    float phase[3][3]{}, sub=0;
    Envelope amp, mod;
    Filter filters[2][2];
    ArcResonance resonators[2][2];
};
struct Arc final : Device {
    std::array<Voice,polyphony> voices{};
    float sr=48000, lfoPhase=0, heldLfo=0, bend=0, wheel=0;
    uint32_t rng=0x92a17b3;
    uint64_t age=0;
    bool sustain=false, mono=false;
    std::atomic<int> preview{-1};
    std::atomic<bool> panic{false};
    int lastPreview=-1;
    std::array<uint64_t,128> down{};
    std::array<float,128> velocities{};
    std::array<float,16> channelPressure{};
    float pressureStep=0, sweepStep=0;
    // A new mono hit can interrupt a long sub tail far from a zero crossing.
    // Taper the previous sample over 2 ms without softening the next attack.
    float previousL=0,previousR=0,tailL=0,tailR=0,fade=0,fadeStep=0;
    std::array<std::unique_ptr<Device>,4> effects;
    ArcTablePlayback tables;
    float lastScan[3]{};
    std::atomic<float> scan[3]{{-1.f},{-1.f},{-1.f}};
    bool wavetable=false;
    AudioBuffer generated;
    Values v{};
    float oscRatio[3]{}, detune[3]{}, ampStep=0, ampDecay=0, modStep=0, modDecay=0, glide=1;
    float drive[2]{}, damping[2]{};
    int layers=1;

    size_t workingBytes() const override {
        size_t bytes=sizeof(*this)+controlBytes()+generated.data.capacity()*sizeof(float);
        for(const auto& d:effects) if(d) bytes+=d->workingBytes();
        return bytes+tables.bytes();
    }
    std::string pluginState() const override {return tables.encoded();}
    void setPluginState(const std::string& encoded) override {tables.replace(encoded);}
    Arc() {
        type="arc"; name="ARC"; params=controls();
        effects[0]=createDevice("saturator"); effects[1]=createArcChorus();
        effects[2]=createDevice("delay"); effects[3]=createDevice("reverb");
        (void)arcOrders();
    }

    void prepare(double sampleRate,int block) override {
        sr=std::max(8000.f,float(sampleRate));
        tables.prepare();
        generated.resize(2,std::max(1,block));
        voices={}; down={}; age=0; channelPressure={};
        pressureStep=1-std::exp(-1.f/(.008f*sr));
        previousL=previousR=fade=0;
        fadeStep=1.f/(.002f*sr);
        lfoPhase=heldLfo=bend=wheel=0; sustain=false; lastPreview=-1;
        rng=0x92a17b3;
        for(auto& d:effects) d->prepare(sr,block);
        for(size_t i=0;i<params.size();++i) params[i].smoothed=params[i].target.load();
    }
    void previewNote(int pitch) override { preview.store(std::clamp(pitch,-1,127)); }
    void allNotesOff() override { preview.store(-1); panic.store(true); }
    Device* internalFx(int index) override { return index>=0 && index<4?effects[index].get():nullptr; }
    float random() {
        rng^=rng<<13; rng^=rng>>17; rng^=rng<<5;
        return float(rng>>8)*(2.f/16777216.f)-1;
    }
    void release(Voice& voice) {
        voice.pedal=false;
        voice.amp.off(v[AmpR]*.001f*sr);
        voice.mod.off(v[ModR]*.001f*sr);
    }
    void noteOn(int key,float velocity,bool audition,int channel=0) {
        auto& chosen = mono ? voices[0] : *std::min_element(voices.begin(),voices.end(),[](const Voice& a,const Voice& b) {
            if ((a.note<0)!=(b.note<0)) return a.note<0;
            if ((a.amp.releaseStep>0)!=(b.amp.releaseStep>0)) return a.amp.releaseStep>0;
            return a.age<b.age;
        });
        // Legato changes the destination of an active mono voice. Keep its
        // phase, envelopes and glide position, including last-note fallback.
        const bool legato=mono && v[Legato]>.5f;
        if(legato && chosen.note>=0 && chosen.note!=key && !chosen.amp.releaseStep &&
           chosen.preview==audition && !chosen.pedal && chosen.channel==channel) {
            chosen.note=key;
            chosen.keyPressure=0;
            return;
        }
        if(mono && chosen.note>=0 && (legato || v[PitchEnv]!=0)) {
            tailL=previousL; tailR=previousR; fade=1;
        }
        const float start = mono && !legato && chosen.note>=0 && v[Glide]>0 ? chosen.pitch : float(key);
        chosen={}; chosen.note=key; chosen.age=++age; chosen.velocity=velocity; chosen.pitch=start;
        chosen.preview=audition; chosen.channel=channel;
        for(int layer=1;layer<3;++layer)
            for(float& phase:chosen.phase[layer]) phase=random()*.5f+.5f;
    }
    void event(const MidiEvent& m) {
        int key=m.data1 & 127, channel=m.status & 15;
        if (m.isNoteOn()) {
            down[key]=++age;
            velocities[key]=float(m.data2)/127;
            noteOn(key,velocities[key],false,channel);
        } else if (m.isNoteOff()) {
            down[key]=0;
            for(auto& voice:voices) if (!voice.preview && voice.note==key && voice.amp.releaseStep==0) {
                if (mono) {
                    auto it=std::max_element(down.begin(),down.end());
                    if (*it) {
                        int fallback=int(it-down.begin());
                        noteOn(fallback,velocities[fallback],false,channel);
                        return;
                    }
                }
                if(sustain) voice.pedal=true; else release(voice);
            }
        } else if ((m.status&0xf0)==0xd0) {
            channelPressure[channel]=key/127.f;
        } else if ((m.status&0xf0)==0xa0) {
            for(auto& a:voices) if(!a.preview && a.note==key && a.channel==channel && !a.amp.releaseStep)
                a.keyPressure=m.data2/127.f;
        } else if ((m.status&0xf0)==0xe0) {
            bend=((key+(int(m.data2)<<7))-8192)/4096.f;
        } else if ((m.status&0xf0)==0xb0) {
            if(key==1) wheel=m.data2/127.f;
            if(key==64) {
                sustain=m.data2>=64;
                if(!sustain) for(auto& voice:voices) if(voice.pedal) release(voice);
            }
            if(key==121) {
                channelPressure[channel]=0;
                for(auto& a:voices) if(a.channel==channel) a.keyPressure=0;
            }
            if(key==123 || key==120) { down={}; voices={}; sustain=false; channelPressure={}; fade=0; }
        }
    }

    void update(int frames) {
        const float slew=1-std::exp(-float(frames)/(.009f*sr));
        for(int i=0;i<Count;++i) {
            Param& p=params[i];
            float goal=p.effectiveTarget();
            if (!std::isfinite(goal)) goal=p.minV;
            goal=std::clamp(goal,p.minV,p.maxV);
            if (p.steps()>0) p.smoothed=std::round(goal);
            else if (p.automated() || !age || !std::isfinite(p.smoothed)) p.smoothed=goal;
            else p.smoothed+=slew*(goal-p.smoothed);
            v[i]=p.smoothed;
        }
        if (mono!=(v[Mode]>.5f)) {
            voices={}; down={}; lastPreview=-1; fade=0;
            mono=v[Mode]>.5f;
        }
        layers=int(v[Unison])+1;
        wavetable=v[Osc1]==4 || v[Osc2]==4 || v[Osc3]==4;
        for(int i=0;i<3;++i) {
            const int n=Osc1+i*6;
            oscRatio[i]=std::exp2((std::round(v[n+1])+.01f*v[n+2])/12);
            const float dir=layers>1?2.f*i/(layers-1)-1:0;
            detune[i]=std::exp2(v[Detune]*dir/1200);
        }
        for(int j=0;j<2;++j) {
            int k=Filter1+j*6;
            drive[j]=dbToGain(v[k+5]);
            damping[j]=1.96f-1.84f*v[k+2];
        }
        const float ms=1000/sr;
        sweepStep=ms/v[PitchTime];
        ampStep=ms/v[AmpA]; modStep=ms/v[ModA];
        ampDecay=1-std::exp(-5*ms/v[AmpD]); modDecay=1-std::exp(-5*ms/v[ModD]);
        glide=v[Glide]<.01f?1.f:1-std::exp(-5*ms/v[Glide]);
    }

    float lfo() {
        lfoPhase+=v[LfoRate]/sr;
        if(lfoPhase>=1) { lfoPhase-=1; heldLfo=random(); }
        switch(int(v[LfoWave])) {
            case 1: return 1-4*std::abs(lfoPhase-.5f);
            case 2: return 2*lfoPhase-1;
            case 3: return lfoPhase<.5f?1.f:-1.f;
            case 4: return heldLfo;
            default: return std::sin(2*pi*lfoPhase);
        }
    }

    void renderVoice(Voice& a,float modulator,float pitchMod,float& left,float& right) {
        const float amp=a.amp.tick(ampStep,ampDecay,v[AmpS],&v[AmpBend]);
        if(amp<=0 && a.amp.releaseStep>0) { a.note=-1; return; }
        const float env=a.mod.tick(modStep,modDecay,v[ModS],&v[ModBend]);
        a.pitch+=glide*(a.note-a.pitch);
        if(a.sweep<1.f) {
            if(v[PitchEnv]!=0) pitchMod+=v[PitchEnv]*(1.f-automationShape(a.sweep,v[PitchCurve]));
            a.sweep=std::min(1.f,a.sweep+sweepStep);
        }
        const float hz=440*std::exp2((a.pitch-69+pitchMod)/12);
        const int subShapes[]={3,2,1};
        const float sub=oscillator(a.sub,hz/sr*(v[SubOct]>.5f?.25f:.5f),subShapes[int(v[SubWave])],.5f);
        const float fm=std::max(0.f,1+v[FMEnv]*env);
        const float common=sub*v[SubLevel]+random()*v[Noise];
        float signal[2]={common,common};
        float position[3]{};
        if(wavetable) for(int j=0;j<3;++j) {
            const int base=Table1+j*6;
            lastScan[j]=position[j]=std::clamp(v[base+1]+v[base+2]*env+v[base+3]*modulator,0.f,1.f);
        }
        for (int u=0;u<layers;++u) {
            const float dir=layers>1?2.f*u/(layers-1)-1:0;
            const float inc=.5f*hz*detune[u]/sr;
            // Generate each stack at twice the output rate. Modulators are
            // tapped before their faders, so they can be silent carriers.
            float stack[3]{};
            for(int step=0;step<2;++step) {
                float raw[3]{};
                for(int j=2;j>=0;--j) {
                    int k=Osc1+j*6;
                    float deviation=j==2?0.f:j==1?v[FM32]*raw[2]:v[FM21]*raw[1]+v[FM31]*raw[2];
                    const float increment=inc*oscRatio[j]*(1+deviation*fm);
                    auto& phase=a.phase[u][j];
                    if(v[k]==4) {
                        const float advance=std::clamp(increment,-.46f,.46f);
                        const int base=Table1+j*6;
                        raw[j]=tables.read(j,phase,advance,position[j],int(v[base+4]),v[base+5]);
                        phase=wrap(phase+advance);
                    } else {
                        const float width=std::clamp(v[k+3]+v[LfoWidth]*modulator,.03f,.97f);
                        raw[j]=oscillator(phase,increment,int(v[k]),width);
                    }
                    stack[j]+=raw[j];
                }
            }
            for(int j=0;j<3;++j) {
                int k=Osc1+j*6;
                float pan=std::clamp(v[k+4]+dir*v[Spread],-1.f,1.f);
                float y=stack[j]*v[k+5]*(.5f/layers);
                signal[0]+=y*std::sqrt(1-pan); signal[1]+=y*std::sqrt(1+pan);
            }
        }
        if(!a.preview && !a.amp.releaseStep)
            a.pressure+=pressureStep*(std::max(channelPressure[a.channel],a.keyPressure)-a.pressure);
        float input[2]={signal[0],signal[1]};
        bool parallel=v[Routing]>.5f && v[Filter1]>0 && v[Filter2]>0;
        for(int j=0;j<2;++j) {
            int k=Filter1+j*6;
            int mode=int(v[k]);
            if(!mode) continue;
            float octave=v[k+3]*env+v[k+4]*(a.pitch-60)/12+v[LfoCut]*modulator;
            if(j==0) octave+=a.pressure*v[PressureCut];
            const float cutoff=std::clamp(v[k+1]*std::exp2(octave),15.f,sr*.44f);
            if(mode>=6) {
                const ArcResonance::Params settings(mode,cutoff,v[k+2],sr);
                for(int c=0;c<2;++c) {
                    const bool blend=parallel && j==1;
                    float x=blend?input[c]:signal[c];
                    if(drive[j]>1) x=std::tanh(x*drive[j]);
                    const float y=a.resonators[j][c].tick(mode,x,settings);
                    signal[c]=blend?.5f*(signal[c]+y):y;
                }
                continue;
            }
            float g=std::tan(pi*cutoff/sr);
            for(int c=0;c<2;++c) {
                bool blend=parallel && j==1;
                float y=a.filters[j][c].tick(blend?input[c]:signal[c],mode,g,damping[j],drive[j]);
                signal[c]=blend?.5f*(signal[c]+y):y;
            }
        }
        float gain=amp*(1-v[Velocity]*(1-a.velocity))*(1-v[LfoAmp]*(1-modulator)*.5f);
        left+=signal[0]*gain;
        right+=signal[1]*gain;
    }

    void process(AudioBuffer& audio,MidiBuffer& midi) override {
        if (effectivelyBypassed() || audio.channels<1 || audio.frames<1 || generated.data.empty()) return;
        // ARC is an additive instrument insert. Its own FX and soft clipper
        // must never process the output of earlier devices in the strip.
        const int capacity=int(generated.data.size()/2);
        for (int start=0; start<audio.frames; start+=capacity) {
            const int count=std::min(capacity,audio.frames-start);
            generated.resize(std::min(2,audio.channels),count);
            synthesize(generated,midi,start);
            for (int c=0;c<generated.channels;++c)
                for (int i=0;i<count;++i)
                    audio.ch(c)[start+i]+=generated.ch(c)[i];
        }
    }

    void synthesize(AudioBuffer& audio,MidiBuffer& midi,int start) {
        update(audio.frames);
        if(wavetable) std::fill_n(lastScan,3,-1.f);
        if(wavetable) tables.begin(int(v[Table1]),int(v[Table2]),int(v[Table3]));
        if(panic.exchange(false)) {
            down={}; sustain=false; bend=wheel=0; lastPreview=-1; channelPressure={};
            for(auto& voice:voices) if(voice.note>=0) {
                voice.amp.off(sr*.007f); voice.pedal=false;
            }
        }
        int key=preview.load();
        if(key!=lastPreview) {
            for(auto& voice:voices)
                if(voice.preview && voice.note>=0 && voice.amp.releaseStep==0) release(voice);
            if(key>=0) noteOn(key,.85f,true);
            lastPreview=key;
        }
        // The host may merge live and sequenced events out of timestamp order.
        const float gain=dbToGain(v[Output]);
        for(int i=0;i<audio.frames;++i) {
            for(const auto& m:midi.events) if(m.sample==start+i) event(m);
            const float wave=lfo();
            const float pitchMod=bend+wave*(v[LfoPitch]+wheel*.6f);
            float l=0,r=0;
            for(auto& a:voices) if(a.note>=0) renderVoice(a,wave,pitchMod,l,r);
            if(mono) {
                if(fade>0) {
                    const float weight=fade*fade*(3-2*fade);
                    l+=tailL*weight; r+=tailR*weight;
                    fade=std::max(0.f,fade-fadeStep);
                }
                previousL=l; previousR=r;
            }
            audio.ch(0)[i]+=(audio.channels==1?.5f*(l+r):l)*gain;
            if(audio.channels>1) audio.ch(1)[i]+=r*gain;
        }
        if(wavetable) tables.end();
        for(int i=0;i<3;++i) scan[i].store(wavetable?lastScan[i]:-1.f,std::memory_order_relaxed);
        for(int index:arcOrders()[int(v[Order])]) {
            int offset=Drive+index*4;
            auto& fx=*effects[index];
            fx.bypass.store(v[offset]<.5f, std::memory_order_relaxed);
            for(int k=0;k<3;++k) {
                auto& par=fx.params[k];
                par.smoothed=v[offset+1+k];
                par.target.store(par.smoothed,std::memory_order_relaxed);
            }
            if(index==1) {
                fx.params[3].smoothed=v[ChorusStyle];
                fx.params[3].target.store(v[ChorusStyle],std::memory_order_relaxed);
            }
            if (index==0) for (int k=0;k<distortionParameterCount;++k) {
                auto& par=fx.params[4+k];
                par.smoothed=v[DriveStages+k];
                par.target.store(par.smoothed,std::memory_order_relaxed);
            }
            fx.processMetered(audio,midi,sr);
        }
        for(int c=0;c<std::min(2,audio.channels);++c)
            for(int i=0;i<audio.frames;++i) {
                float& x=audio.ch(c)[i];
                x=std::isfinite(x)?std::tanh(x):0.f;
            }
    }
};
} // namespace

std::unique_ptr<Device> createArc() { return std::make_unique<Arc>(); }

float arcResonantGain(int mode,float center,float resonance,float hz) {
    return ArcResonance::magnitude(mode,center,resonance,hz);
}
float arcScanPosition(const Device& device,int oscillator) {
    const auto* arc=dynamic_cast<const Arc*>(&device);
    return arc && oscillator>=0 && oscillator<3?arc->scan[oscillator].load(std::memory_order_relaxed):-1.f;
}
bool loadArcTables(Device& device,const std::string& encoded) {
    auto* arc=dynamic_cast<Arc*>(&device);
    return arc && arc->tables.replace(encoded);
}

const std::array<std::array<int,4>,24>& arcOrders() {
    static constexpr auto orders=[] {
        std::array<std::array<int,4>,24> out{};
        std::array<int,4> a{0,1,2,3};
        for(auto& order:out) {
            order=a;
            std::next_permutation(a.begin(),a.end());
        }
        return out;
    }();
    return orders;
}

const std::vector<ArcPreset>& arcPresets() {
    static const auto bank=[] {
        std::vector<ArcPreset> all;
        std::map<std::string,float> init;
        for(auto& p:controls()) init.emplace(p.id,p.value);
        auto add=[&](std::string name,const std::map<std::string,float>& edits) {
            auto values=init;
            for(const auto& [key,val]:edits) values.at(key)=val;
            all.push_back({std::move(name),std::move(values),ArcBank::Core,{}, {}});
        };
        add("Solar Lead",{});
        add("Deep Current",{{"osc1wave",1},{"osc1width",.39f},{"osc2wave",0},{"osc2semi",-12},
            {"osc3level",0},{"sublevel",.68f},{"cut1",230},{"type1",5},{"type2",0},{"env1",3.5f},
            {"ampR",95},{"modD",160},{"modS",.05f},{"unison",0},{"mode",1},{"glide",55},{"lfoPitch",0},
            {"fx0on",1},{"fx1on",0},{"fx2on",0},{"fx3on",0}});
        add("Glass Keys",{{"osc1wave",3},{"osc2wave",3},{"osc2semi",19},{"osc3semi",28},{"osc2level",0},
            {"osc3level",0},{"noise",0},{"sublevel",.05f},{"fm21",1.6f},{"fm31",.28f},{"fm32",.84f},
            {"fmEnv",.94f},{"cut1",5500},{"ampA",2},{"ampD",1800},{"ampS",.10f},{"ampR",520},
            {"modD",390},{"modS",0},{"fx3mix",.31f},{"unison",0},{"output",-7}});
        add("Polar Veil",{{"osc1wave",2},{"osc2wave",0},{"osc2semi",7},{"osc3semi",12},
            {"osc3level",.3f},{"unison",2},{"detune",12},{"spread",.97f},{"ampA",820},{"ampR",2150},
            {"modA",1480},{"modD",2500},{"cut1",1350},{"lfoRate",.16f},{"lfoCut",.9f},
            {"fx1mix",.4f},{"fx3mix",.46f},{"fx3size",.92f},{"order",5}});
        add("Pluck Wire",{{"osc1wave",1},{"osc1width",.2f},{"osc2wave",2},{"osc3wave",0},{"osc3semi",19},
            {"ampA",1},{"ampD",330},{"ampS",.04f},{"ampR",140},{"cut1",360},{"env1",5},{"modD",190},
            {"modS",.04f},{"res1",.5f},{"fx2time",352},{"fx2feedback",.51f},{"fx2mix",.29f}});
        add("Orbital Brass",{{"osc2wave",0},{"osc3wave",0},{"osc3semi",-12},{"osc1fine",9},
            {"type1",5},{"drive1",6},{"cut1",800},{"res1",.22f},{"modA",85},{"env1",2.8f},
            {"ampA",42},{"ampR",170},{"unison",2},{"detune",8},{"fx0on",1},{"fx2on",0}});
        add("Soft Circuit",{{"osc1wave",3},{"osc2wave",2},{"osc3semi",24},{"osc2level",.27f},
            {"fm21",.28f},{"fm31",.35f},{"ampD",940},{"ampS",.17f},{"ampR",450},{"noise",0},
            {"lfoAmp",.23f},{"lfoRate",3.6f},{"fx0on",1},{"fx0drive",3},{"fx2on",0},{"fx3mix",.25f}});
        add("Acid Orbit",{{"type1",5},{"res1",.76f},{"cut1",480},{"env1",3.4f},{"drive1",8},
            {"modD",210},{"modS",0},{"ampS",.46f},{"ampR",100},{"mode",1},{"glide",32},
            {"unison",0},{"fx0on",1},{"fx0drive",14},{"fx1on",0},{"fx2time",140},{"fx3on",0}});
        add("Night Transit",{{"type1",3},{"type2",4},{"cut1",750},{"cut2",2100},{"res1",.67f},
            {"res2",.42f},{"rout",1},{"env2",-1.8f},{"lfoWave",4},{"lfoRate",5},{"lfoCut",1.7f},
            {"lfoAmp",.42f},{"fm32",1.2f},{"fx2time",300},{"fx3mix",.33f},{"order",9}});
        // Original ARC patches. Keep each voice family independent of the lead's
        // FM, unison and echo settings. 'add' fills the remaining factory controls.
        using Patch=std::map<std::string,float>;
        const auto derive=[](Patch base,const Patch& changes) {
            for(const auto& [key,val]:changes) base[key]=val;
            return base;
        };
        const Patch dry{
            {"osc1pan",0},{"osc1level",.78f},{"osc2pan",0},{"osc2fine",0},{"osc2level",0},
            {"osc3level",0},{"sublevel",0},{"noise",0},{"fm31",0},{"fmEnv",0},
            {"type1",5},{"drive1",0},{"cut1",640},{"env1",2},{"res1",.22f},{"key1",.55f},{"type2",0},
            {"unison",0},{"lfoPitch",0},{"lfoWidth",0},{"velocity",.55f},
            {"ampRCurve",-.35f},{"modRCurve",-.22f},{"pressureCut",1},
            {"fx1on",0},{"fx2on",0},{"fx3on",0}
        };
        auto patch=[&](ArcBank bank,const char* name,const char* character,const char* tags,
                       const Patch& family,float gain,const Patch& edits) {
            auto p=derive(family,edits);
            p["output"]=gain;
            add(name,p);
            auto& entry=all.back();
            entry.bank=bank;
            entry.character=character;
            entry.tags=tags;
        };
        #include "dsp/ArcVintage.inc"
        #include "dsp/ArcModern.inc"
        add("Init Saw",{{"osc2level",0},{"osc3level",0},{"fm31",0},{"fmEnv",0},{"noise",0},{"sublevel",0},
            {"type1",0},{"type2",0},{"ampA",2},{"ampS",1},{"ampR",80},{"lfoPitch",0},{"lfoWidth",0},
            {"unison",0},{"osc1pan",0},{"fx1on",0},{"fx2on",0},{"fx3on",0}});
        #include "dsp/ArcWaves.inc"
        return all;
    }();
    return bank;
}

int arcBankFor(int patch) {
    const auto& bank=arcPresets();
    return patch>=0 && patch<int(bank.size()) ? int(bank[patch].bank) : 0;
}

const std::vector<int>& arcBankSlots(int bank) {
    static const auto groups=[] {
        std::array<std::vector<int>,arcBankNames.size()> slots;
        for(int i=0;i<int(arcPresets().size());++i) slots[arcBankFor(i)].push_back(i);
        return slots;
    }();
    return groups.at(bank);
}

} // namespace ghovlz
