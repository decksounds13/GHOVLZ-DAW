#include "ui/Studio.h"
#include "ui/Automation.h"
#include "dsp/Chains.h"
#include <algorithm>
#include <cmath>

namespace ghovlz {
EffectChain Studio::currentChain(int r) {
    EffectChain chain;
    if (auto* t=track(r)) {
        chain.name=t->name;
        for (auto& state:t->devices) {
            if (!isChainEffect(state.type)) continue;
            auto& copy=chain.devices.emplace_back(state);
            copy.id.clear();
            if (auto* live=e.device(state.id))
                for (const auto& param:live->params) copy.params[param.id]=param.target.load();
        }
    }
    return chain;
}

void Studio::removeAutomation(Track& t,const std::string& id) {
    const auto prefix="device:"+id+":";
    std::erase_if(p.midiBindings,[&](const auto& b){return b.id.starts_with(prefix);});
    if (learnTarget.starts_with(prefix)) learnTarget.clear();
    driveStages.erase(id);
    auto usesDevice=[&](const Lane& lane){return lane.id.starts_with(prefix);};
    std::erase_if(p.automation,usesDevice);
    // A moved device may still have clip-local lanes on its previous track.
    auto clearClips=[&](Track& owner) {
        for(auto& clip:owner.clips) std::erase_if(clip.automation,usesDevice);
        for(auto& clip:owner.takes) std::erase_if(clip.automation,usesDevice);
        for(auto& slot:owner.slots) if(slot) std::erase_if(slot->automation,usesDevice);
    };
    for(auto& owner:p.tracks) clearClips(owner);
    clearClips(p.master);
    if (automationDevice==id) {
        automationParam=0;
        automationDevice.clear();
        automationKey.clear();
        automationFocus=false;
        automationPoint=-1;
    }
}

void Studio::applyChain(int r,const EffectChain& chain) {
    auto* t=track(r);
    if (!t || e.recording() || chain.devices.empty() ||
        !std::all_of(chain.devices.begin(),chain.devices.end(),[](const auto& d){return isChainEffect(d.type);})) {
        status="Cannot apply this chain"; return;
    }
    checkpoint();
    auto& list=t->devices;
    if (!chainAppend) {
        for (const auto& state:list) if (isChainEffect(state.type)) removeAutomation(*t,state.id);
        std::erase_if(list,[](const auto& d){return isChainEffect(d.type);});
    }
    wideDevice.clear();
    rack=int(list.size());
    for (auto stage:chain.devices) {
        stage.id=p.newId("device");
        list.push_back(std::move(stage));
    }
    if (view==View::Arrangement) panel=1;
    refresh(true);
    status=(chainAppend?"Added ":"Replaced native effects with ")+chain.name+"   /   Ctrl+Z to undo";
}

void Studio::chooseAutomation(int r,int slot,int control) {
    auto* t=track(r);
    if (!t || slot<0 || slot>=int(t->devices.size())) return;
    auto& state=t->devices[slot];
    auto* d=e.device(state.id);
    if (!d || control>=int(d->params.size()) || control < -3) return;
    const std::string key=control<0?(control==-1?"@input":control==-2?"@output":"@bypass"):d->params[control].id;
    if (row!=r) select(r);
    if (view!=View::Arrangement) navigate(View::Arrangement);
    picking=automationPicking=false;
    revealLane("device:"+state.id+":"+key,automationAdding);
    automationAdding=false;
    automationDevice=state.id;
    automationKey=key;
    automationParam=2;
    automationPoint=-1;
    noteFocus=false;
    automationOpen=revealTrack=automationFocus=true;
    if (!selected()) clipAutomation=false;
    status=state.name+"   /   "+key+"   /   B to draw";
    targets.clear();
}

// Split at the exact curve value and reparameterize each side. The rational
// interpolation family is closed under restriction to a shorter interval.
void Studio::splitAutomation(Clip& original,Clip& tail,double cut) {
    for (size_t i=0;i<original.automation.size();++i) {
        auto& lane=original.automation[i];
        auto& left=lane.points;
        auto& right=tail.automation[i].points;
        if (left.empty()) continue;
        auto it=std::lower_bound(left.begin(),left.end(),cut,[](auto& a,double q){return a.quarter<q;});
        const size_t n=size_t(it-left.begin());
        AutoPoint boundary{cut,left.front().value,0};
        if (it==left.end()) boundary.value=left.back().value;
        else if (it->quarter==cut) boundary=*it;
        else if (n>0) {
            auto& a=left[n-1];
            const float x=float((cut-a.quarter)/(it->quarter-a.quarter));
            bool discrete=false;
            if (lane.id.starts_with("device:")) {
                const auto pos=lane.id.find(':',7);
                if (pos!=std::string::npos) if (auto* d=e.device(lane.id.substr(7,pos-7))) {
                    const auto key=lane.id.substr(pos+1);
                    auto* control=d->find(key);
                    discrete=key=="@bypass" || (control && control->steps()>0);
                }
            }
            boundary.value=discrete?a.value:a.value+(it->value-a.value)*automationShape(x,a.curve);
            const float k=a.curve>0?1+7*a.curve:1/(1-7*a.curve);
            const float mid=k+(1-k)*x;
            auto bend=[](float z){return std::clamp((z>=1?z-1:1-1/z)/7,-1.f,1.f);};
            a.curve=bend(k/mid);
            boundary.curve=bend(mid);
        }
        left.resize(n);
        left.push_back({cut,boundary.value,0});
        right.erase(right.begin(),right.begin()+n);
        if (right.empty() || right.front().quarter!=cut) right.insert(right.begin(),boundary);
        for (auto& pt:right) pt.quarter-=cut;
    }
}
} // namespace ghovlz
