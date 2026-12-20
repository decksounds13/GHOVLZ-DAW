#pragma once

#include "host/PluginHost.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"

#include <deque>
#include <map>
#include <thread>

namespace ghovlz {

// VST3 specifies UI-thread component-handler calls. Queue them here so no
// project edit, undo or graph replacement can re-enter the plug-in's view.
class VstController final : public Steinberg::Vst::IComponentHandler {
    using ID=Steinberg::Vst::ParamID;
    using Phase=PluginEdit::Phase;
    using Result=Steinberg::tresult;
    struct Control {
        size_t index;
        float value;
        bool eligible=false,held=false;
    };
    struct Event { Phase phase; size_t index; float value; bool listened; };
    std::atomic<Steinberg::uint32> refs{1};
    const std::thread::id ui=std::this_thread::get_id();
    Device* device;
    std::map<ID,Control> controls;
    std::deque<Event> queue;
    bool refresh=false,refreshing=false,attached=false,listen=false;
    int muted=0;

    Control* lookup(ID id) {
        if (ui!=std::this_thread::get_id() || !device || muted) return nullptr;
        auto i=controls.find(id);
        return i==controls.end()?nullptr:&i->second;
    }
    void push(Phase phase,Control& c) {
        queue.push_back({phase,c.index,c.value,phase==Phase::Begin && c.eligible && listening()});
        c.held=phase!=Phase::End;
    }

public:
    struct Mute {
        VstController* self;
        explicit Mute(VstController* h):self(h) { if (self) ++self->muted; }
        ~Mute() { if (self) --self->muted; }
    };

    VstController(Device& d,const std::vector<ID>& ids,const std::vector<bool>& eligible):device(&d) {
        for (size_t i=0;i<ids.size();++i)
            controls.emplace(ids[i],Control{i,d.params[i].effectiveTarget(),eligible[i]});
    }
    void disconnect() { device=nullptr; }
    void setListen(bool on) {
        if(listen==on)return;
        listen=on;
        if(!on)for(auto& event:queue)event.listened=false;
    }
    void setAttached(bool on) {attached=on;}
    bool listening() const {return attached && listen && !refreshing && !muted && device;}
    void toggleListen() {if(attached && device)queue.push_back({Phase::ToggleListen,0,0,false});}
    // Finder hits have no value or gesture lifetime. Never manufacture an
    // edit pair, a MIDI Learn message or a manual parameter write for them.
    void touch(ID id) {
        if(auto* c=lookup(id); c && c->eligible && listening())
            queue.push_back({Phase::Touch,c->index,0,true});
    }

    Result PLUGIN_API queryInterface(const Steinberg::TUID iid,void** obj) override {
        if (!obj) return Steinberg::kInvalidArgument;
        const auto id=Steinberg::FUID::fromTUID(iid);
        if (id==Steinberg::FUnknown::iid || id==Steinberg::Vst::IComponentHandler::iid) {
            *obj=static_cast<Steinberg::Vst::IComponentHandler*>(this);
            addRef();
            return Steinberg::kResultOk;
        }
        *obj=nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return ++refs; }
    Steinberg::uint32 PLUGIN_API release() override {
        const auto n=--refs;
        if (!n) delete this;
        return n;
    }
    Result PLUGIN_API beginEdit(ID id) override {
        auto* c=lookup(id);
        if (!c) return Steinberg::kResultFalse;
        if (!c->held) {
            c->value=device->params[c->index].effectiveTarget();
            push(Phase::Begin,*c);
        }
        return Steinberg::kResultOk;
    }
    Result PLUGIN_API performEdit(ID id,Steinberg::Vst::ParamValue value) override {
        auto* c=lookup(id);
        if (!c || !std::isfinite(value)) return Steinberg::kResultFalse;
        // Some editors issue isolated performs for switches and presets.
        const bool oneShot=!c->held;
        if (oneShot) beginEdit(id);
        value=std::clamp(value,0.,1.);
        const int steps=device->params[c->index].steps();
        if (steps>0) value=std::round(value*steps)/steps;
        c->value=float(value);
        push(Phase::Perform,*c);
        if (oneShot) push(Phase::End,*c);
        return Steinberg::kResultOk;
    }
    Result PLUGIN_API endEdit(ID id) override {
        auto* c=lookup(id);
        if (!c) return Steinberg::kResultFalse;
        if (c->held) push(Phase::End,*c);
        return Steinberg::kResultOk;
    }
    Result PLUGIN_API restartComponent(Steinberg::int32 flags) override {
        if (ui!=std::this_thread::get_id() || !device || muted) return Steinberg::kResultFalse;
        if (flags & Steinberg::Vst::kParamValuesChanged) refresh=true;
        return (flags&~Steinberg::Vst::kParamValuesChanged) ? Steinberg::kNotImplemented : Steinberg::kResultOk;
    }
    void finish() {
        for (auto& [id,c]:controls)
            if (c.held) push(Phase::End,c);
    }
    void sync(Steinberg::Vst::IEditController& controller,bool force=false) {
        Mute mute(this);
        for (auto& [id,c]:controls) {
            if (c.held) continue;
            const auto target=std::clamp(device->params[c.index].effectiveTarget(),0.f,1.f);
            if (!force && target==c.value) continue;
            c.value=target;
            // Opening an editor is a refresh, not a gesture. Some single-
            // component instruments interpret redundant writes as CC events.
            if(force && float(controller.getParamNormalized(id))==target) continue;
            controller.setParamNormalized(id,target);
        }
    }
    bool poll(Steinberg::Vst::IEditController& controller,bool open,PluginEdit& edit) {
        if (ui!=std::this_thread::get_id() || !device) return false;
        if (queue.empty() && refresh) {
            refresh=false;
            refreshing=true;
            for (auto& [id,c]:controls) {
                const auto v=controller.getParamNormalized(id);
                if (!c.held && std::abs(float(v)-c.value)>1e-6f) performEdit(id,v);
            }
            refreshing=false;
        }
        if (queue.empty()) {
            if (open) sync(controller);
            return false;
        }
        const auto event=queue.front();
        queue.pop_front();
        if(event.phase==Phase::ToggleListen)edit={event.phase,device->id,{},0};
        else edit={event.phase,device->id,device->params[event.index].id,event.value,event.listened};
        return true;
    }
};

} // namespace ghovlz
