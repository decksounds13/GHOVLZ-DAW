#include "dsp/LayerRack.h"
#include "dsp/ArcTables.h"
#include "dsp/Chains.h"
#include "dsp/Devices.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace ghovlz {
namespace {

enum LayerControl { Gain,Pan,Mute,Solo,KeyLow,KeyHigh,VelLow,VelHigh };
enum StageControl { Bypass,Input,Output,FirstParam };
struct Link {
    int macro=-1;
    float low=0,high=1;
};
struct Stage {
    int control=0;
    std::unique_ptr<Device> device;
    bool splitEvents=false;
};

// Keep writing history even at zero delay. A switch to linear-phase EQ
// or a longer lookahead can then align parallel returns without resizing.
struct Delay {
    using Frame=std::array<float,2>;
    std::vector<Frame> history;
    int cursor=0;
    void prepare(int frames) {
        history.assign(size_t(frames),Frame{});
        cursor=0;
    }
    void process(AudioBuffer& audio,int frames) {
        if(history.empty()) return;
        const int capacity=int(history.size());
        int read=cursor-std::min(frames,capacity);
        if(read<0) read+=capacity;
        auto* left=audio.ch(0);
        auto* right=audio.ch(1);
        for(int i=0;i<audio.frames;++i) {
            const Frame now{left[i],right[i]};
            if(frames>0) {left[i]=history[read][0];right[i]=history[read][1];}
            history[cursor]=now;
            if(++read==capacity) read=0;
            if(++cursor==capacity) cursor=0;
        }
    }
    size_t bytes() const {return history.capacity()*sizeof(Frame);}
};

struct Layer {
    int control=0,latency=0;
    bool generator=false,solo=false,mute=false;
    std::vector<Stage> stages;
    AudioBuffer signal;
    MidiBuffer midi;
    Delay delay;
    float previousL=-1,previousR=-1;
};

class LayerRack final:public Device {
    const bool instrument;
    std::vector<Layer> layers;
    std::vector<Link> links;
    Delay incoming;
    AudioBuffer dry,part;
    MidiBuffer simultaneous;
    bool needsParts=false;
    double rate=48000;
    int capacity=0;
    bool first=true;
    std::atomic<int> reported{0},preview{-1};
    std::atomic<float> peaks[8][2]{};
    std::atomic<bool> panic{false};
    int previewing=-1;

    void control(std::string key,std::string label,float lo,float hi,float initial,int steps=0) {
        auto& p=params.emplace_back();
        p.id=std::move(key);p.name=std::move(label);
        p.minV=lo;p.maxV=hi;p.stepCount=steps;
        if(steps==1) p.choices={"Off","On"};
        p.smoothed=p.value=initial;
        p.target.store(initial,std::memory_order_relaxed);
    }
    float value(int index) const {
        const auto& p=params[index];
        const auto& link=links[index];
        float v=p.effectiveTarget();
        // Explicit target automation wins until playback leaves its lane.
        if(link.macro>=0 && !p.automated()) {
            const float m=std::clamp(params[link.macro].effectiveTarget(),0.f,1.f);
            float t=link.low+(link.high-link.low)*m;
            if(p.skew>0 && p.skew!=1) t=std::pow(t,1.f/p.skew);
            v=p.minV+(p.maxV-p.minV)*t;
        }
        if(!std::isfinite(v)) return p.minV;
        v=std::clamp(v,p.minV,p.maxV);
        if(p.steps()>0 && p.maxV>p.minV) {
            const float step=(p.maxV-p.minV)/p.steps();
            v=p.minV+step*std::round((v-p.minV)/step);
        }
        return v;
    }
    void sync(Stage& stage) {
        auto& d=*stage.device;
        const int base=stage.control;
        d.bypass.store(value(base+Bypass)>=.5f,std::memory_order_relaxed);
        d.inputTrim.store(value(base+Input),std::memory_order_relaxed);
        d.outputTrim.store(value(base+Output),std::memory_order_relaxed);
        int i=base+FirstParam;
        for(auto& child:d.params) {
            const float v=value(i);
            child.target.store(v,std::memory_order_relaxed);
            const int macro=links[i].macro;
            const bool automated=params[i].automated() || (macro>=0 && params[macro].automated());
            child.playback.write(automated?v:PlaybackValue::inactive);
            if(first) child.smoothed=child.value=v;
            ++i;
        }
    }
    void route(Layer& layer,const MidiBuffer& src,int start,int count,int audition) {
        auto& out=layer.midi;
        out.clear();
        if(!layer.generator) return;
        const int base=layer.control;
        const int low=int(value(base+KeyLow)),high=int(value(base+KeyHigh));
        const int quiet=int(value(base+VelLow)),loud=int(value(base+VelHigh));
        auto accepts=[&](int pitch,int velocity) {
            return pitch>=low && pitch<=high && velocity>=quiet && velocity<=loud;
        };
        if(!start && previewing!=audition) {
            if(previewing>=0) out.add(0,0x80,uint8_t(previewing),0);
            if(audition>=0 && accepts(audition,100)) out.add(0,0x90,uint8_t(audition),100);
        }
        for(auto event:src.events) {
            if(event.sample<start || event.sample>=start+count) continue;
            // Never filter releases, sustain changes or panic by the current
            // zone. It can move while a previous strike is still sounding.
            if(event.isNoteOn() && !accepts(event.data1,event.data2)) continue;
            if(out.events.size()==out.events.capacity()) {
                // A pathological burst must not allocate or strand a voice.
                out.clear();
                layer.stages.front().device->allNotesOff();
                return;
            }
            event.sample-=start;
            out.events.push_back(event);
        }
    }
    // Drum Rack and Wavetable read every event at the start of process().
    // Split only that generator at each strike, then run the rest of the
    // chain in full blocks as usual. Stage zero has no incoming audio.
    void playParts(Device& d,Layer& layer) {
        auto& events=layer.midi.events;
        const auto earlier=[](const auto& a,const auto& b) {
            return a.sample!=b.sample?a.sample<b.sample:a.isNoteOff() && !b.isNoteOff();
        };
        if(!std::is_sorted(events.begin(),events.end(),earlier))
            std::sort(events.begin(),events.end(),earlier);
        auto next=events.begin();
        for(int start=0;start<layer.signal.frames;) {
            simultaneous.clear();
            while(next!=events.end() && next->sample==start) {
                simultaneous.add(0,next->status,next->data1,next->data2);
                ++next;
            }
            const int frames=(next==events.end()?layer.signal.frames:next->sample)-start;
            part.resize(2,frames);
            d.processMetered(part,simultaneous,rate);
            for(int ch=0;ch<2;++ch) std::copy_n(part.ch(ch),frames,layer.signal.ch(ch)+start);
            start+=frames;
        }
        layer.midi.clear();
    }
    void mixLayer(Layer& layer,AudioBuffer& output,int offset,bool soloing,int longest) {
        auto& signal=layer.signal;
        auto& meter=peaks[&layer-layers.data()];
        layer.delay.process(signal,longest-layer.latency);
        if(layer.mute || (soloing && !layer.solo)) {
            layer.previousL=layer.previousR=-1;
            for(auto& p:meter) p.store(0,std::memory_order_relaxed);
            return;
        }
        const float gain=dbToGain(value(layer.control+Gain));
        const float pan=value(layer.control+Pan);
        const float toL=gain*(1-std::max(pan,0.f)),toR=gain*(1+std::min(pan,0.f));
        if(layer.previousL<0) {layer.previousL=toL;layer.previousR=toR;}
        const float dl=(toL-layer.previousL)/signal.frames,dr=(toR-layer.previousR)/signal.frames;
        auto* left=output.ch(0)+offset;
        auto* right=output.channels>1?output.ch(1)+offset:nullptr;
        float peak[2]{};
        for(int i=0;i<signal.frames;++i) {
            const float l=signal.ch(0)[i]*(layer.previousL+dl*(i+1));
            const float r=signal.ch(1)[i]*(layer.previousR+dr*(i+1));
            peak[0]=std::max(peak[0],std::abs(l));peak[1]=std::max(peak[1],std::abs(r));
            if(right) {left[i]+=l;right[i]+=r;}
            else left[i]+=(l+r)*.5f;
        }
        const float decay=std::exp(-4.f*signal.frames/float(rate));
        for(int c=0;c<2;++c) meter[c].store(std::max(peak[c],decay*meter[c].load(std::memory_order_relaxed)),std::memory_order_relaxed);
        layer.previousL=toL;layer.previousR=toR;
    }
public:
    explicit LayerRack(const std::string& kind):instrument(kind=="instrumentrack") {
        type=kind;
        name=instrument?"Instrument Rack":"Effect Rack";
    }
    float peak(int layer,int channel) const {
        if(layer<0 || layer>=int(layers.size()) || channel<0 || channel>1 || effectivelyBypassed()) return 0;
        return peaks[layer][channel].load(std::memory_order_relaxed);
    }
    bool build(const RackLayout& layout,const std::string& samplerDirectory) {
        if(layout.layers.empty() || layout.layers.size()>8) return false;
        for(int i=0;i<8;++i) control(macroKey(i),"Macro "+std::to_string(i+1),0,1,0);
        for(const auto& spec:layout.layers) {
            auto& layer=layers.emplace_back();
            layer.control=int(params.size());
            const auto prefix=spec.name+" / ";
            auto add=[&](const char* id,const char* title,float lo,float hi,float v,int steps=0) {
                control(layerKey(spec.uid,id),prefix+title,lo,hi,v,steps);
            };
            add("gain","Gain",-60,12,0);
            add("pan","Pan",-1,1,0);
            add("mute","Mute",0,1,0,1);
            add("solo","Solo",0,1,0,1);
            add("keyLow","Low key",0,127,0,127);
            add("keyHigh","High key",0,127,127,127);
            add("velLow","Low velocity",1,127,1,126);
            add("velHigh","High velocity",1,127,127,126);
            for(const auto& part:spec.stages) {
                if(!allowedRackStage(part.type,instrument) || isLayerRack(part.type)) return false;
                if(!isChainEffect(part.type)) {
                    if(!instrument || !layer.stages.empty()) return false;
                    layer.generator=true;
                }
                auto d=part.type=="sampler"?projectSampler(samplerDirectory):createDevice(part.type);
                if(!d || d->type!=part.type) return false;
                if(!part.tables.empty() && (part.type!="arc" || !loadArcTables(*d,part.tables))) return false;
                const int base=int(params.size());
                const auto label=prefix+d->name+" / ";
                control(stageKey(part.uid,"@bypass"),label+"Bypass",0,1,0,1);
                control(stageKey(part.uid,"@input"),label+"In",-36,18,0);
                control(stageKey(part.uid,"@output"),label+"Out",-36,18,0);
                for(const auto& child:d->params) {
                    auto& p=params.emplace_back(child);
                    p.id=stageKey(part.uid,child.id);
                    p.name=label+child.name;
                }
                const bool split=part.type=="wavetable" || part.type=="drumrack";
                needsParts|=split;
                layer.stages.push_back({base,std::move(d),split});
            }
        }
        links.resize(params.size());
        for(const auto& map:layout.mappings) {
            const auto* p=find(map.target);
            if(!p || p<params.data()+8 || map.macro<0 || map.macro>=8 ||
               !(map.low>=0 && map.low<=1 && map.high>=0 && map.high<=1)) return false;
            links[p-params.data()]={map.macro,map.low,map.high};
        }
        return true;
    }
    void tempo(double bpm) {
        for(auto& layer:layers) for(auto& stage:layer.stages) setEffectBpm(*stage.device,bpm);
    }
    int latency() const override {return reported.load(std::memory_order_relaxed);}
    void allNotesOff() override {preview.store(-1);panic.store(true);}
    void previewNote(int pitch) override {preview.store(std::clamp(pitch,-1,127));}
    size_t workingBytes() const override {
        size_t bytes=sizeof(*this)+controlBytes()+layers.capacity()*sizeof(Layer)+links.capacity()*sizeof(Link)
                     +incoming.bytes()+(dry.data.capacity()+part.data.capacity())*sizeof(float)
                     +simultaneous.events.capacity()*sizeof(MidiEvent);
        for(const auto& layer:layers) {
            bytes+=layer.stages.capacity()*sizeof(Stage)+layer.delay.bytes()+
                layer.signal.data.capacity()*sizeof(float)+layer.midi.events.capacity()*sizeof(MidiEvent);
            for(const auto& stage:layer.stages) bytes+=stage.device->workingBytes();
        }
        return bytes;
    }
    void prepare(double sampleRate,int block) override {
        rate=sampleRate;
        capacity=std::max(1,block);
        first=true;
        previewing=-1;
        int longest=0,maximum=0;
        for(auto& layer:layers) {
            layer.signal.resize(2,capacity);
            layer.midi.events.reserve(2048);
            layer.previousL=layer.previousR=-1;
            layer.latency=0;
            int maxPath=0;
            for(auto& stage:layer.stages) {
                sync(stage);
                auto& d=*stage.device;
                d.priorInput=d.priorOutput=-1;
                d.prepare(rate,capacity);
                if(!d.effectivelyBypassed()) layer.latency+=d.latency();
                maxPath+=d.type=="eq"?512:d.type=="limiter"?int(std::ceil(.02*rate)):d.latency();
            }
            maximum=std::max(maximum,maxPath);
            longest=std::max(longest,layer.latency);
        }
        for(auto& layer:layers) layer.delay.prepare(maximum);
        if(instrument) {
            dry.resize(2,capacity);
            incoming.prepare(maximum);
        }
        if(needsParts) {
            part.resize(2,capacity);
            simultaneous.events.reserve(2048);
        }
        reported.store(longest,std::memory_order_relaxed);
    }
    void process(AudioBuffer& audio,MidiBuffer& midi) override {
        if(capacity<=0 || audio.frames<=0 || audio.channels<=0 || effectivelyBypassed()) return;
        if(panic.exchange(false)) {
            for(auto& layer:layers) for(auto& stage:layer.stages) stage.device->allNotesOff();
            previewing=-1;
        }
        const int audition=preview.load();
        for(int offset=0;offset<audio.frames;offset+=capacity) {
            const int n=std::min(capacity,audio.frames-offset);
            bool soloing=false;
            int longest=0;
            for(auto& layer:layers) {
                layer.mute=value(layer.control+Mute)>=.5f;
                layer.solo=value(layer.control+Solo)>=.5f;
                soloing|=layer.solo;
                layer.signal.resize(2,n);
                if(!instrument) for(int ch=0;ch<2;++ch)
                    std::copy_n(audio.ch(std::min(ch,audio.channels-1))+offset,n,layer.signal.ch(ch));
                route(layer,midi,offset,n,audition);
                layer.latency=0;
                for(auto& stage:layer.stages) {
                    sync(stage);
                    auto& d=*stage.device;
                    if(stage.splitEvents && !layer.midi.events.empty()) playParts(d,layer);
                    else d.processMetered(layer.signal,layer.midi,rate);
                    if(!d.effectivelyBypassed()) layer.latency+=d.latency();
                }
                if(instrument && (!layer.generator || layer.stages.front().device->effectivelyBypassed()))
                    layer.signal.clear();
                longest=std::max(longest,layer.latency);
            }
            reported.store(longest,std::memory_order_relaxed);
            if(instrument) {
                dry.resize(2,n);
                for(int ch=0;ch<2;++ch)
                    std::copy_n(audio.ch(std::min(ch,audio.channels-1))+offset,n,dry.ch(ch));
                incoming.process(dry,longest);
            }
            for(int ch=0;ch<std::min(audio.channels,2);++ch) {
                auto* out=audio.ch(ch)+offset;
                if(instrument) std::copy_n(dry.ch(ch),n,out);
                else std::fill_n(out,n,0.f);
            }
            for(auto& layer:layers) mixLayer(layer,audio,offset,soloing,longest);
            previewing=audition;
            first=false;
        }
    }
};
} // namespace

std::unique_ptr<Device> makeLayerRack(const std::string& type,const RackLayout& layout,const std::string& samplerDirectory) {
    if(!isLayerRack(type)) return {};
    auto rack=std::make_unique<LayerRack>(type);
    if(!rack->build(layout,samplerDirectory)) return {};
    return rack;
}
float rackLayerPeak(const Device& device,int layer,int channel) {
    if(auto* rack=dynamic_cast<const LayerRack*>(&device)) return rack->peak(layer,channel);
    return 0;
}
void setRackTempo(Device& device,double bpm) {
    if(auto* rack=dynamic_cast<LayerRack*>(&device)) rack->tempo(bpm);
}
} // namespace ghovlz
