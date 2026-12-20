#include "model/DevicePlacement.h"
#include "ui/PresetAudition.h"
#include "dsp/ArcTables.h"
#include "ui/DeviceSearch.h"
#include "dsp/Arc.h"
#include "dsp/Chains.h"
#include "dsp/Devices.h"
#include "dsp/LayerRack.h"
#include "dsp/Presets.h"
#include "engine/Transcribe.h"
#include "model/Project.h"
#include <algorithm>
#include <cmath>
#include <span>
#include <string_view>

namespace ghovlz {
namespace {
constexpr int block=256;
bool isMidiFx(std::string_view type) {
    return type=="arpeggiator" || type=="chord" || type=="velocity";
}
double auditionTempo(double bpm) { return std::clamp(bpm,72.,200.); }
int effectTail(int rate) { return rate*3/4; }
bool validRender(int rate,double bpm,std::stop_token cancel) {
    return !cancel.stop_requested() && rate>=8000 && rate<=192000 && std::isfinite(bpm) && bpm>0;
}

struct Phrase {
    double beat;
    std::vector<MidiEvent> events;
    int frame(double quarter) const { return int(std::lround(quarter*beat)); }

    void note(double at,double duration,int pitch,int velocity) {
        events.push_back({frame(at),0x90,uint8_t(pitch),uint8_t(velocity)});
        events.push_back({frame(at+duration),0x80,uint8_t(pitch),0});
    }
    void drums(bool rack,const Device* kit=nullptr,const DrumMap& map=gmMap) {
        // Saved kits can use a custom map, including Modern & Massive.
        auto key=[&](int pad,int rackNote) {
            if(kit) return int(std::lround(kit->get("note"+std::to_string(pad))));
            return rack?rackNote:map[pad];
        };
        // Drum Rack uses contiguous pitched pads. Avoid its random noise
        // pads so rendering a reference never advances the host's RNG.
        for(int bar=0;bar<2;++bar) {
            const int t=2*bar;
            note(t,.1,key(0,36),117);
            note(t+.5,.1,key(2,38),75);
            note(t+1,.1,key(1,40),108);
            note(t+1.5,.1,key(3,39),84);
        }
        note(2.75,.1,key(0,36),91);
        note(3.75,.1,key(4,41),83);
    }
    void keys(const Device& device,int index,int rate,std::string_view title={}) {
        const auto& type=device.type;
        const auto* arc=type=="arc" && index>=0?&arcPresets().at(index):nullptr;
        const auto& name=index>=0?factoryPresets(type).at(index).name:device.name;
        const auto tag=[&](std::string_view word) {
            if(!arc) return false;
            std::string_view tags=arc->tags;
            for(auto start=tags.find_first_not_of(' ');start!=tags.npos;) {
                auto end=tags.find(' ',start);
                if(tags.substr(start,end-start)==word) return true;
                if(end==tags.npos) break;
                start=tags.find_first_not_of(' ',end);
            }
            return false;
        };
        const bool customSub=type=="arc" && !arc && device.get("mode")>.5f &&
                             device.get("pitchEnv")>0 && device.get("pitchTime")<250;
        auto named=[&](std::string_view part){return title.find(part)!=title.npos;};
        if(type=="beatbox" || type=="drumrack") {
            drums(type=="drumrack",type=="beatbox"?&device:nullptr);
        } else if(named("modern & massive") || named("modern and massive")) {
            drums(false,nullptr,named("massive 2")?massive2Map:halpernMap);
        } else if(named("drum") || named(" kit") || named("ggd")) {
            drums(false,nullptr,named("ggd")?ggdMap:gmMap);
        } else if((arc && arc->bank==ArcBank::EightOhEight) || customSub || named("808")) {
            // The overlap on beat 3 exercises legato slides. Leave a gap
            // before the last hit to demonstrate the attack retriggering.
            note(0,1.25,29,117); note(1.5,1.02,32,108);
            note(2.28,.58,44,96); note(3,.66,29,117);
        } else if((type=="arc" && (tag("pad") || tag("strings") || device.get("ampA")>=250)) ||
                  named("pad") || named("strings")) {
            const double attack=type=="arc"?device.get("ampA")*.001:0;
            const double duration=std::max(3.7,(attack+.72)*rate/beat);
            note(0,duration,50,96); note(.04,duration-.04,57,89); note(.08,duration-.08,65,82);
        } else if((tag("bass") && !tag("future-bass")) || named("bass") || name=="Deep Current" ||
                   name=="Round Bass" || name=="Acid Orbit") {
            note(0,1.36,34,113); note(1.5,.34,34,90);
            note(2,.94,41,105); note(3,.71,37,98);
        } else if(type=="arpeggiator") {
            for(int key:{53,60,68}) note(0,3.91,key,100);
        } else if(type=="velocity") {
            for(int i=0;i<4;++i) note(i,.6,65,34+28*i);
        } else if(type=="chord" || type=="sampler" || tag("stab") || tag("chord") || tag("lead") ||
                  tag("arp") || tag("pluck") || tag("bell") || (arc && arc->bank==ArcBank::Rave) ||
                  (type=="arc" && device.get("mode")>.5f) || named("lead") || named("pluck") ||
                  name=="Solar Lead" || name=="Pulse Lead") {
            const int root=tag("stab") || tag("hoover")?53:60;
            note(0,.95,root,104); note(1.25,.44,root+7,84);
            note(2,.56,root+3,99); note(2.75,.95,root+10,96);
        } else {
            note(0,2.42,53,89); note(.13,2.25,60,97); note(.27,2.01,68,83);
            note(2.75,.85,63,98);
        }
    }

    void rack(const Device& device,const RackLayout& layout,int rate,std::string_view title) {
        const auto& layers=layout.layers;
        const bool solo=std::any_of(layers.begin(),layers.end(),[&](const auto& l){
            return device.get(layerKey(l.uid,"solo"))>=.5f;
        });
        std::vector<const RackLayer*> active;
        bool kits=true;
        for(const auto& l:layers) {
            if(l.stages.empty() || device.get(layerKey(l.uid,"mute"))>=.5f ||
               (solo && device.get(layerKey(l.uid,"solo"))<.5f)) continue;
            const auto& source=l.stages.front();
            if(!nativeInstrument(source.type) || device.get(stageKey(source.uid,"@bypass"))>=.5f) continue;
            if(source.type!="beatbox" && source.type!="drumrack") kits=false;
            active.push_back(&l);
        }
        if(active.empty()) return;
        if(kits) drums(false);
        else keys(device,-1,rate,title);
        // A phrase can miss a narrow keyboard or velocity split entirely.
        // Fill those gaps with notes inside the saved zones, never changing
        // the zones, mutes, solo state, or custom drum map to force a sound.
        const double step=4./active.size();
        for(size_t i=0;i<active.size();++i) {
            const auto& l=*active[i];
            auto control=[&](const char* key){return int(device.get(layerKey(l.uid,key)));};
            const int lo=control("keyLow"),hi=control("keyHigh");
            const int quiet=control("velLow"),loud=control("velHigh");
            if(lo>hi || quiet>loud) continue;
            const auto& stage=l.stages.front();
            DrumMap map{};
            if(stage.type=="beatbox") for(size_t j=0;j<map.size();++j)
                map[j]=int(device.get(stageKey(stage.uid,"note"+std::to_string(j))));
            auto accepted=[&](int key) {
                if(key<lo || key>hi) return false;
                if(stage.type=="beatbox") return std::find(map.begin(),map.end(),key)!=map.end();
                return stage.type!="drumrack" || (key>=36 && key<52);
            };
            if(std::any_of(events.begin(),events.end(),[&](const MidiEvent& ev){
                return ev.isNoteOn() && accepted(ev.data1) && ev.data2>=quiet && ev.data2<=loud;
            })) continue;
            int pitch=-1;
            for(int root:{53,41,65,29,77,36}) if(accepted(root)) {pitch=root;break;}
            for(int key=lo;pitch<0 && key<=hi;++key) if(accepted(key)) pitch=key;
            if(pitch>=0) note(i*step,std::min(step*.8,1.5),pitch,std::clamp(100,quiet,loud));
        }
    }
};

// Split at the exact note positions too. Some stock devices inspect all
// note-ons at the beginning of a block rather than at their sample offset.
bool play(Phrase& phrase,Device& instrument,Device* midiFx,Media& output,int latency,std::stop_token cancel) {
    auto& events=phrase.events;
    std::stable_sort(events.begin(),events.end(),[](const auto& a,const auto& b){
        return a.sample<b.sample || (a.sample==b.sample && a.isNoteOff() && b.isNoteOn());
    });
    auto next=events.begin();
    MidiBuffer midi;
    midi.events.reserve(events.size()*3);
    AudioBuffer buf(2,block);
    const int frames=int(output.interleaved.size()/2)+latency;
    for(int pos=0;pos<frames;) {
        if(cancel.stop_requested()) return false;
        midi.clear();
        while(next!=events.end() && next->sample==pos) {
            midi.add(0,next->status,next->data1,next->data2);
            ++next;
        }
        const int end=next==events.end()?frames:std::min(frames,next->sample);
        const int count=std::min(block,end-pos);
        buf.resize(2,count);
        if(midiFx) midiFx->processMetered(buf,midi,output.sampleRate);
        instrument.processMetered(buf,midi,output.sampleRate);
        for(int i=std::max(0,latency-pos);i<count;++i) for(int ch=0;ch<2;++ch)
            output.interleaved[2*(pos+i-latency)+ch]=buf.ch(ch)[i];
        pos+=count;
    }
    return true;
}

// Identical two-beat stock groove, first dry then through the selected
// processor. Keep one gain for both passes so trim and dynamics stay audible.
bool effectDemo(std::span<Device*> effects,Phrase& phrase,Media& output,int latency,std::stop_token cancel) {
    const int rate=output.sampleRate, span=phrase.frame(2);
    const int wetFrames=span+effectTail(rate);
    output.interleaved.resize(2*(span+wetFrames));
    auto kit=createDevice("beatbox");
    kit->set("width",1); kit->set("decay",.71f);
    kit->prepare(rate,block);
    phrase.drums(false);
    // A pitched stereo bed makes width, tone and modulation audible
    // between transients. The release leaves a gap for echo and reverb.
    AudioBuffer buf(2,block);
    MidiBuffer midi;
    midi.events.reserve(8);
    float peak=0;
    for(int start=0;start<span;start+=block) {
        if(cancel.stop_requested()) return false;
        const int count=std::min(block,span-start);
        midi.clear();
        for(auto ev:phrase.events) if(ev.sample>=start && ev.sample<start+count)
            midi.add(ev.sample-start,ev.status,ev.data1,ev.data2);
        buf.resize(2,count);
        kit->process(buf,midi);
        for(int i=0;i<count;++i) {
            const int n=start+i;
            const float t=float(n)/rate, angle=6.2831853f*t;
            const float env=.16f*std::min(1.f,t*150)*std::exp(-3.f*n/span);
            const float base=std::sin(146.83f*angle)+.45f*std::sin(440.f*angle);
            const float fade=std::min({1.f,n/(rate*.0015f),float(span-n-1)/(rate*.02f)});
            for(int ch=0;ch<2;++ch) {
                const float side=std::sin((ch?349.23f:261.63f)*angle);
                const float sample=(buf.ch(ch)[i]+env*(base+side))*fade;
                output.interleaved[2*n+ch]=sample;
                peak=std::max(peak,std::abs(sample));
            }
        }
    }
    if(peak<.0001f) return false;
    for(int start=0;start<wetFrames+latency;start+=block) {
        if(cancel.stop_requested()) return false;
        const int count=std::min(block,wetFrames+latency-start);
        buf.resize(2,count);
        for(int i=0;i<count && start+i<span;++i) for(int ch=0;ch<2;++ch) {
            auto& dry=output.interleaved[2*(start+i)+ch];
            dry/=peak; // Drive the stock peak catchers to their thresholds.
            buf.ch(ch)[i]=dry;
        }
        midi.clear();
        // This is also the track engine's trim, bypass and insert order.
        for(auto* effect:effects) {
            if(cancel.stop_requested()) return false;
            effect->processMetered(buf,midi,rate);
        }
        for(int i=std::max(0,latency-start);i<count;++i) for(int ch=0;ch<2;++ch)
            output.interleaved[2*(span+start+i-latency)+ch]=buf.ch(ch)[i];
    }
    return true;
}

bool finish(Media& output,bool fadeIn,std::stop_token cancel) {
    float peak=0;
    double energy=0;
    const int frames=int(output.interleaved.size()/2);
    for(int n=0;n<frames;++n) {
        if(n%block==0 && cancel.stop_requested()) return false;
        const float fade=std::min({1.f,fadeIn?n/(output.sampleRate*.0015f):1.f,
                                   (frames-1-n)/(output.sampleRate*.045f)});
        for(int ch=0;ch<2;++ch) {
            auto& x=output.interleaved[2*n+ch];
            if(!std::isfinite(x)) return false;
            x*=fade;
            energy+=x*x;
            peak=std::max(peak,std::abs(x));
        }
    }
    if(peak<.00001f) return false;
    const float rms=float(std::sqrt(energy/(2*frames)));
    const float gain=std::min({.43f/peak,.092f/rms,4.f});
    for(size_t i=0;i<output.interleaved.size();++i) {
        if(i%(block*2)==0 && cancel.stop_requested()) return false;
        output.interleaved[i]*=gain;
    }
    return true;
}

std::shared_ptr<const Media> render(std::span<Device*> devices,bool instrument,int patch,
                                    int rate,double bpm,std::stop_token cancel,const RackLayout* layout=nullptr) {
    if(devices.empty() || !validRender(rate,bpm,cancel)) return {};
    const double tempo=auditionTempo(bpm);
    int latency=0;
    for(auto* device:devices) {
        if(cancel.stop_requested()) return {};
        if(layout) setRackTempo(*device,tempo);
        else setEffectBpm(*device,tempo);
        device->prepare(rate,block);
        if(!device->effectivelyBypassed()) {
            const int delay=device->latency();
            // Reject invalid latency reports before sizing a worker job.
            if(delay<0 || delay>2*rate-latency) return {};
            latency+=delay;
        }
    }
    if(cancel.stop_requested()) return {};
    auto output=std::make_shared<Media>();
    output->sampleRate=rate;
    output->channels=2;
    Phrase phrase{rate*60./tempo,{}};
    auto& device=*devices.front();
    const bool midiFx=isMidiFx(device.type);
    const bool pitchedOrKit=instrument || midiFx;
    if(pitchedOrKit) {
        const bool external=device.type=="vst2" || device.type=="vst3";
        std::string title;
        if(external || layout) {
            title=device.name;
            for(char& c:title) if(c>='A' && c<='Z') c=char(c+'a'-'A');
        }
        if(layout) phrase.rack(device,*layout,rate,title);
        else phrase.keys(device,patch,rate,title);
        int end=phrase.frame(4);
        for(const auto& event:phrase.events) end=std::max(end,event.sample);
        output->interleaved.resize(2*(end+rate/2));
        auto keys=midiFx?createDevice("wavetable"):nullptr;
        if(keys) {
            keys->set("release",.12f);
            keys->prepare(rate,block);
        }
        if(!play(phrase,keys?*keys:device,keys?&device:nullptr,*output,latency,cancel)) return {};
        // Samplers may expose a kit through a generic synth plug-in name.
        if(external && std::all_of(output->interleaved.begin(),output->interleaved.end(),
                                               [](float x){return std::abs(x)<.00001f;})) {
            const bool triedKit=phrase.events.front().data1==36;
            phrase.events.clear();
            if(triedKit) phrase.keys(device,-1,rate);
            else phrase.drums(false);
            if(!play(phrase,device,nullptr,*output,latency,cancel)) return {};
        }
    } else if(!effectDemo(devices,phrase,*output,latency,cancel)) return {};
    if(!finish(*output,pitchedOrKit,cancel)) return {};
    return output;
}
} // namespace

bool presetAuditionCompare(int libraryId) {
    const auto* entry=libraryPreset(libraryId);
    return entry && !nativeInstrument(entry->item.path) && !isMidiFx(entry->item.path);
}

float presetAuditionWetStart(int rate,double bpm) {
    if(rate<8000 || rate>192000 || !std::isfinite(bpm) || bpm<=0) return 0;
    const Phrase phrase{rate*60./auditionTempo(bpm),{}};
    const int span=phrase.frame(2);
    return float(span)/(span*2+effectTail(rate));
}

std::shared_ptr<const Media> renderPresetAudition(int libraryId,int rate,double bpm,std::stop_token cancel) {
    if(!validRender(rate,bpm,cancel)) return {};
    const auto* entry=libraryPreset(libraryId);
    if(!entry) return {};
    const auto& type=entry->item.path;
    const auto& bank=factoryPresets(type);
    if(entry->patch<0 || entry->patch>=int(bank.size())) return {};
    const auto& preset=bank[entry->patch];
    auto device=createDevice(type);
    if(!device) return {};
    for(const auto& [id,value]:preset.params) device->set(id,value);
    Device* single[]{device.get()};
    return render(single,nativeInstrument(type),entry->patch,rate,bpm,cancel);
}

bool bankAuditionCompare(const std::vector<DeviceState>& devices) {
    if(devices.size()==1 && devices.front().type=="effectrack") return true;
    return !devices.empty() && std::all_of(devices.begin(),devices.end(),[](const auto& state){
        return isChainEffect(state.type);
    });
}

std::shared_ptr<const Media> renderBankAudition(const std::vector<DeviceState>& devices,int rate,
                                               double bpm,std::stop_token cancel) {
    if(!validRender(rate,bpm,cancel) || devices.empty() || devices.size()>32) return {};
    const auto& type=devices.front().type;
    if(!bankAuditionCompare(devices) &&
       (devices.size()!=1 || (!nativeInstrument(type) && !isMidiFx(type)))) return {};
    std::vector<std::unique_ptr<Device>> owned;
    std::vector<Device*> chain;
    RackLayout layout;
    for(const auto& state:devices) {
        if(cancel.stop_requested() || !state.pluginPath.empty() ||
           !(state.inputTrim>=-36 && state.inputTrim<=18 && state.outputTrim>=-36 && state.outputTrim<=18))
            return {};
        std::unique_ptr<Device> device;
        if(isLayerRack(state.type)) {
            std::string error;
            if(devices.size()!=1 || !decodeRack(state.state,state.type=="instrumentrack",layout,error)) return {};
            device=makeLayerRack(state.type,layout);
            if(device) device->name=state.name;
        } else device=createDevice(state.type);
        if(!device || device->type!=state.type) return {};
        if(state.type=="arc" && !state.state.empty() && !loadArcTables(*device,state.state)) return {};
        device->bypass.store(state.bypass);
        device->inputTrim.store(state.inputTrim);
        device->outputTrim.store(state.outputTrim);
        for(const auto& [key,value]:state.params) {
            const auto* p=device->find(key);
            if(!p || !std::isfinite(value) || value<p->minV || value>p->maxV) return {};
            device->set(key,value);
        }
        chain.push_back(device.get());
        owned.push_back(std::move(device));
    }
    // Reuse the exact demo phrase for a saved copy of a factory patch.
    const int patch=nativeInstrument(type) && !isLayerRack(type)?matchingPreset(*chain.front()):-1;
    return render(chain,nativeInstrument(type),patch,rate,bpm,cancel,isLayerRack(type)?&layout:nullptr);
}

std::shared_ptr<const Media> renderDeviceAudition(Device& device,bool instrument,int rate,
                                                 double bpm,std::stop_token cancel) {
    Device* single[]{&device};
    return render(single,instrument,-1,rate,bpm,cancel);
}
} // namespace ghovlz
