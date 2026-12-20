#include "ui/Studio.h"
#include "ui/Automation.h"
#include "host/PluginHost.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace ghovlz {
namespace {
using A=Action;
using S=std::string;
double now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
struct Control {
    int row=-1;
    Track* strip=nullptr;
    DeviceState* state=nullptr;
    Device* live=nullptr;
    Param* param=nullptr;
    S key;
    float manual=0,lo=0,hi=1;
    int steps=0;
    float convert(float n) const {
        n=std::clamp(n,0.f,1.f);
        if(steps>0) n=std::round(n*steps)/steps;
        if(lo>0 && hi/lo>100) return std::clamp(lo*std::pow(hi/lo,n),lo,hi);
        if(key=="pan" && std::abs(n-.5f)<=.004f) return 0;
        return lo+n*(hi-lo);
    }
    void set(Engine& e,float value) const {
        if(param) e.setDeviceParam(state->id,key,value);
        else if(key=="pan") e.setPan(strip->id,value);
        else if(key=="gain") e.setVolumeDb(strip->id,value);
        else if(key=="@bypass") e.setBypass(state->id,value>=.5f);
        else if(key=="@input") {state->inputTrim=value;live->inputTrim.store(value);}
        else if(key=="@output") {state->outputTrim=value;live->outputTrim.store(value);}
    }
};
Control lookup(Studio& s,const S& id) {
    for(int i=0;i<=int(s.p.tracks.size());++i) {
        Track* t=s.track(i);
        if(id=="track:"+t->id+":gain") return {i,t,nullptr,nullptr,nullptr,"gain",t->volumeDb,-60,6};
        if(id=="track:"+t->id+":pan") return {i,t,nullptr,nullptr,nullptr,"pan",t->pan,-1,1};
        for(auto& d:t->devices) {
            const auto prefix="device:"+d.id+":";
            if(!id.starts_with(prefix)) continue;
            auto* live=s.e.device(d.id);
            if(!live || live->type=="missing") return {};
            const auto key=id.substr(prefix.size());
            if(key=="@input" || key=="@output")
                return {i,t,&d,live,nullptr,key,key=="@input"?d.inputTrim:d.outputTrim,-36,18};
            if(key=="@bypass") return {i,t,&d,live,nullptr,key,d.bypass?1.f:0.f,0,1,1};
            if(auto* p=live->find(key))
                return {i,t,&d,live,p,key,p->target.load(),p->minV,p->maxV,p->steps()};
        }
    }
    return {};
}
}
std::string Studio::controlId(const Target& h) {
    const auto* t=track(h.row);
    if(!t) return {};
    if(h.action==A::Fader || h.action==A::Volume) return "track:"+t->id+":gain";
    if(h.action==A::Pan) return "track:"+t->id+":pan";
    if(h.index<0 || h.index>=int(t->devices.size())) return {};
    const auto& d=t->devices[h.index];
    const S prefix="device:"+d.id+":";
    if(h.action==A::GainTrim) return prefix+(h.sub==0?"@input":"@output");
    if(h.action==A::Bypass) return prefix+"@bypass";
    if(h.action==A::Parameter || h.action==A::EnvelopeNode || h.action==A::EnvelopeBend) {
        auto* live=e.device(d.id);
        if(live && h.sub>=0 && h.sub<int(live->params.size())) return prefix+live->params[h.sub].id;
    }
    return {};
}
void Studio::midiCommand(A a,int i) {
    if(a==A::MidiLearn) {
        midiBindingsOpen=false;
        if(automationListen)setAutomationListen(false);
        midiLearn=!midiLearn;
        learnTarget.clear(); midiStatus.clear();
        status=midiLearn?"MIDI Learn   /   Click a control, then turn a hardware knob":"MIDI Learn off";
    } else if(a==A::MidiBindings) {
        midiBindingsOpen=!midiBindingsOpen;
        midiBindingPage=0;
        learnTarget.clear();
    } else if(a==A::RemoveBinding && i>=0 && i<int(p.midiBindings.size())) {
        learnControl(p.midiBindings[i].id,true);
        midiBindingPage=std::min(midiBindingPage,std::max(0,(int(p.midiBindings.size())-1)/8));
    } else if(a==A::MidiBindingPage)
        midiBindingPage=std::clamp(midiBindingPage+i,0,std::max(0,(int(p.midiBindings.size())-1)/8));
    else if(a==A::MidiInput) cycleInput=true;
    targets.clear();
}
void Studio::learnControl(const S& id,bool remove) {
    if(e.recording()) {status="Stop audio recording before mapping";return;}
    if(remove) {
        const S key=id;
        if(std::any_of(p.midiBindings.begin(),p.midiBindings.end(),[&](const auto& b){return b.id==key;})) {
            checkpoint();
            p.unbindMidi(key);
            midiStatus="Mapping removed   /   Ctrl+Z to restore";
        } else midiStatus="This control has no MIDI mapping";
        learnTarget.clear();
    } else {
        learnTarget=id;
        midiStatus.clear();
    }
}
void Studio::midiCC(int channel,int cc,int value) {
    if(channel<0 || channel>15 || cc<0 || cc>=120 || value<0 || value>127) return;
    if(midiLearn) {
        if(learnTarget.empty() || midiBindingsOpen || e.recording()) return;
        const auto selected=lookup(*this,learnTarget);
        if(!selected.strip) {learnTarget.clear();return;}
        const auto old=p.midiBindings;
        bool reassigned=false;
        if(p.bindMidi(channel,cc,learnTarget)) {
            reassigned=std::any_of(old.begin(),old.end(),[&](const auto& binding){
                return binding.id==learnTarget || (binding.channel==channel && binding.cc==cc);
            });
            auto updated=std::move(p.midiBindings);
            p.midiBindings=old;
            checkpoint();
            p.midiBindings=std::move(updated);
        }
        midiStatus=S(reassigned?"Reassigned Ch ":"Mapped Ch ")+std::to_string(channel+1)+" CC "+std::to_string(cc)+
            (reassigned?"   /   Ctrl+Z to restore   /   ":"   /   ")+selected.strip->name+"   /   "+
            (selected.param?selected.param->name:selected.key)+(reassigned?"":"   /   Ctrl+M to finish");
        learnTarget.clear();
        return;
    }
    for(const auto& b:p.midiBindings)
        if(b.channel==channel && b.cc==cc) {
            externalControl(b.id,value/127.f,false);
            break;
        }
}
void Studio::externalControl(const S& id,float normal,bool plugin) {
    if(!std::isfinite(normal) || touchValues.contains(id)) return;
    const auto c=lookup(*this,id);
    if(!c.strip) return;
    if(plugin && midiLearn) {learnControl(id,false);return;}
    const bool rec=automationArm && e.playing() && !e.countInBeats() && !e.waitingForPunch() && !e.finishingPunch();
    if(e.recording() && !rec) return;
    const double q=e.playhead();
    if(rec && clipAutomation) {
        auto* cl=selected();
        if(!cl || row!=c.row || scene>=0 || slots.contains(row) || q<cl->startQ || q>=cl->startQ+cl->lengthQ) {
            if(gestures.contains(id)) endControl(id);
            status="Clip Auto Rec   /   Play inside the selected clip";
            return;
        }
    }
    const float v=c.convert(normal);
    if(auto it=gestures.find(id);it!=gestures.end() && (it->second.recording!=rec || it->second.plugin!=plugin))
        endControl(id);
    if(!rec && v==c.manual && !gestures.contains(id)) return;
    auto [it,first]=gestures.try_emplace(id);
    auto& g=it->second;
    if(first) {
        g.recording=rec;g.plugin=plugin;g.row=c.row;g.clip=clipAutomation?clip:-1;g.discrete=c.steps>0;
        if(rec) {
            g.take.begin(q,p.loopStart,p.loopEnd,p.loop);
            g.take.setBase(id,c.manual);
            if(g.clip>=0) for(const auto& l:p.automation)
                if(l.id==id) {g.take.setParent(id,l);break;}
            if(c.row==row) revealLane(id,true);
        } else checkpoint();
    }
    g.last=now();
    if(rec) {
        externalValues[id]=v;
        g.take.write(id,q,v,g.discrete);
        e.touchAutomation(id,v);
    } else c.set(e,v);
}
void Studio::endControl(const S& id) {
    auto node=gestures.extract(id);
    if(node.empty()) return;
    auto& g=node.mapped();
    if(!g.recording) return;
    const auto& key=node.key();
    auto* t=track(g.row);
    if(t && g.clip<int(t->clips.size())) {
        auto* cl=g.clip>=0?&t->clips[g.clip]:nullptr;
        auto& dest=cl?cl->automation:p.automation;
        auto result=dest;
        if(g.take.commit(result,e.playhead(),cl?cl->startQ:0,cl?cl->lengthQ:0)) {
            if(!e.recording()) checkpoint();
            else takeEdited=true;
            dest=std::move(result);
            e.publishAutomation(false);
            status=S(g.plugin?"Plug-in":"MIDI")+" automation recorded   /   "+t->name;
        }
    }
    externalValues.erase(key);
    e.endAutomationTouch(key);
}
void Studio::flushControls() {
    while(!gestures.empty()) endControl(gestures.begin()->first);
    pluginHeld.clear();
}
void Studio::tickControls() {
    const double stamp=now(),q=e.playhead();
    for(auto it=gestures.begin();it!=gestures.end();) {
        const auto& id=it->first;
        auto& g=it->second;
        const auto* t=track(g.row);
        const auto* cl=t && g.clip>=0 && g.clip<int(t->clips.size())?&t->clips[g.clip]:nullptr;
        const bool outside=g.clip>=0 && (!cl || q<cl->startQ || q>=cl->startQ+cl->lengthQ);
        const bool ended=stamp-g.last>(pluginHeld.contains(id)?30.:.25);
        ++it;
        if(ended || (g.recording && (!e.playing() || outside))) endControl(id);
        else if(g.recording) g.take.write(id,q,externalValues.at(id),g.discrete);
    }
}
const std::vector<AutoPoint>* Studio::writePreview(const S& id) const {
    if(auto it=gestures.find(id);it!=gestures.end()) return it->second.take.preview(id);
    return automationTake.preview(id);
}
void Studio::rememberLanes() {
    if(!automationListen && listenDisplays.empty())return;
    if(auto* t=track(row);t && automationOpen)
        listenDisplays[t->id]={automationLaneOrder(*this,row),automationLaneId(*this,row)};
}
void Studio::restoreLanes() {
    if(listenDisplays.empty() || !track(row))return;
    auto entry=listenDisplays.find(track(row)->id);
    if(entry==listenDisplays.end())return;
    // Focus first, then restore only the actual pins. The temporary default
    // gain selection from select() must not become an extra lane on return.
    focusAutomationLane(*this,entry->second.focused);
    automationPins=entry->second.pins;
    automationPins=automationLaneOrder(*this,row);
    automationFocus=false;
}
void Studio::syncListenEditors() {
    for(int i=0;i<=int(p.tracks.size());++i)for(auto& ds:track(i)->devices)
        if(ds.type=="vst3")if(auto* live=e.device(ds.id))PluginHost::setListen(*live,automationListen);
}
void Studio::setAutomationListen(bool active) {
    if(active && (e.recording() || writing() || recordingControls())){
        status="Finish recording before using Automation Listen";return;
    }
    automationListen=active;
    if(active){
        automationArm=midiLearn=midiBindingsOpen=false;
        learnTarget.clear();midiStatus.clear();
        automationPicking=automationAdding=false;
        if(automationOpen)automationPins=automationLaneOrder(*this,row);
        automationOpen=revealTrack=true;
        status="Automation Listen   /   Touch a control to show its lane   /   B to draw";
    } else status="Automation Listen off";
    syncListenEditors();
    targets.clear();
}
void Studio::listenControl(const S& id) {
    if(!automationListen || automationArm || midiLearn || e.recording() || id.empty())return;
    const auto c=lookup(*this,id);
    if(!c.strip || (c.param && (!PluginHost::canListen(*c.live,size_t(c.param-c.live->params.data())) ||
                               c.param->maxV<=c.param->minV)))return;
    if(clipAutomation && (row!=c.row || !selected())){
        status="Clip Listen   /   Select a clip on "+c.strip->name+" or switch to Track";return;
    }
    if(row!=c.row)select(c.row);
    auto* parent=p.findTrack(c.strip->output);
    for(int depth=0;parent && parent->type==TrackType::Group && depth<16;++depth){
        parent->folded=false;
        parent=p.findTrack(parent->output);
    }
    if(view!=View::Arrangement){
        const bool fromRack=view==View::Device;
        navigate(View::Arrangement);
        if(fromRack)panel=1;
    }
    if(automationOpen && automationFocus && automationLaneId(*this,row)==id)return;
    picking=automationPicking=automationAdding=false;
    revealLane(id,!automationPins.empty() || automationParam!=0);
    if(automationPins.empty())automationPins.push_back(id);
    automationOpen=automationFocus=revealTrack=true;
    automationPoint=-1;noteFocus=false;
    focus=Focus::Timeline;
    status=S(clipAutomation?"Clip":"Track")+" Listen   /   "+c.strip->name+"   /   "+
        (c.param?c.param->name:c.key)+"   /   B to draw";
    rememberLanes();
    targets.clear();
}
void Studio::pollPlugins() {
    for(int i=0;i<=int(p.tracks.size());++i) for(auto& state:track(i)->devices) {
        if(state.type!="vst3" && state.type!="vst2") continue;
        auto* live=e.device(state.id);
        if(!live) continue;
        using Phase=PluginEdit::Phase;
        if(state.type=="vst3")PluginHost::setListen(*live,automationListen);
        PluginEdit event;
        for(int n=0;n<4096 && PluginHost::pollEdit(*live,event);++n) {
            if(event.phase==Phase::ToggleListen){
                if(drag.action==A::None)setAutomationListen(!automationListen);
                continue;
            }
            const S id="device:"+state.id+":"+event.paramId;
            if(event.listened && drag.action==A::None)listenControl(id);
            if(event.phase==Phase::Begin) pluginHeld.insert(id);
            else if(event.phase==Phase::Perform) externalControl(id,event.value,true);
            else if(event.phase==Phase::End){pluginHeld.erase(id);endControl(id);}
        }
    }
}
void Studio::closePlugins() {
    pluginEditorRequest.clear();
    for(int i=0;i<=int(p.tracks.size());++i) for(auto& state:track(i)->devices)
        if(state.type=="vst3" || state.type=="vst2") if(auto* d=e.device(state.id)) PluginHost::closeEditor(*d);
}
} // namespace ghovlz
