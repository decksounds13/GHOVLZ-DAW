#include "ui/Studio.h"
#include "dsp/LayerRack.h"
#include "dsp/Devices.h"
#include "dsp/Presets.h"
#include <algorithm>

namespace ghovlz {
namespace {
using A=Action;
using S=std::string;
using Keys=std::map<S,S>;
// A device retains all its automation and MIDI associations when wrapped.
// A removed stage retires only its own addresses, including inactive takes.
void redirect(Project& p,const Keys& keys) {
    auto rewrite=[&](auto& lane) {
        for(const auto& [from,to]:keys) if(lane.id.starts_with(from)) {
            if(to.empty()) return true;
            lane.id=to+lane.id.substr(from.size());
            break;
        }
        return false;
    };
    std::erase_if(p.automation,rewrite);
    std::erase_if(p.midiBindings,rewrite);
    auto track=[&](Track& t) {
        for(auto& c:t.clips) std::erase_if(c.automation,rewrite);
        for(auto& c:t.takes) std::erase_if(c.automation,rewrite);
        for(auto& c:t.slots) if(c) std::erase_if(c->automation,rewrite);
    };
    for(auto& t:p.tracks) track(t);
    track(p.master);
}
void wrapStage(DeviceState& rack,int uid,const DeviceState& stage) {
    auto prefix=stageKey(uid,"");
    for(auto& [key,value]:stage.params) rack.params[prefix+key]=value;
    rack.params[prefix+"@bypass"]=float(stage.bypass);
    rack.params[prefix+"@input"]=stage.inputTrim;
    rack.params[prefix+"@output"]=stage.outputTrim;
}
bool instrument(const S& type) {return allowedRackStage(type,true) && !allowedRackStage(type,false);}
S address(const S& id) {return "device:"+id+":";}
}
void Studio::groupRack() {
    auto* t=track(row);
    if(!t || e.recording()) {status="Stop recording to group devices";return;}
    auto& list=t->devices;
    auto first=std::find_if(list.begin(),list.end(),[](auto& d){return allowedRackStage(d.type,true);});
    if(keyboardGroup)first=std::find_if(list.begin(),list.end(),[&](const auto& d){
        return d.id==focusDeviceId && allowedRackStage(d.type,true);
    });
    if(first==list.end()) {status="Select a native instrument or audio effect to group";return;}
    if(!e.canPlace(t->type,*first,status)) return;
    const bool synth=instrument(first->type);
    auto last=first+1;
    while(!keyboardGroup && last!=list.end() && allowedRackStage(last->type,false)) ++last;
    if(last-first>8) {status="Use up to eight devices in a layer";return;}
    RackLayout layout;
    RackLayer chain{layout.nextUid++,synth?deviceDisplayName(first->type):"Main",{}};
    DeviceState rackState;
    rackState.type=synth?"instrumentrack":"effectrack";
    rackState.id=p.newId("rack");
    rackState.name=deviceDisplayName(rackState.type);
    Keys remap;
    checkpoint();
    for(auto it=first;it!=last;++it) {
        e.snapshotDevice(*it);
        const int uid=layout.nextUid++;
        chain.stages.push_back({uid,it->type,it->type=="arc"?it->state:S{}});
        wrapStage(rackState,uid,*it);
        remap.emplace(address(it->id),address(rackState.id)+stageKey(uid,""));
    }
    redirect(p,remap);
    layout.layers.push_back(std::move(chain));
    rackState.state=encodeRack(layout);
    rack=int(first-list.begin());
    list.erase(first,last);
    list.insert(list.begin()+rack,std::move(rackState));
    automationDevice.clear();learnTarget.clear();automationParam=0;
    closeEditor();refresh(true);
    run(A::EditDevice,row,rack);
    status="Grouped "+std::to_string(remap.size())+" devices   /   Add a parallel layer or map macros";
}
void Studio::extractLayer(int slot) {
    auto& list=track(row)->devices;
    auto& state=list[slot];
    if(!e.canPlace(track(row)->type,state,status)) return;
    RackLayout layout;
    std::string error;
    if(!decodeRack(state.state,state.type=="instrumentrack",layout,error) ||
       layout.layers.size()!=1 || !layout.mappings.empty() || layout.layers.front().stages.empty()) {
        status="Ungroup needs a single layer with no mappings";return;
    }
    e.snapshotDevice(state);
    auto& layer=layout.layers.front();
    auto plain=[&](const S& key,float def) {
        auto it=state.params.find(layerKey(layer.uid,key));
        return it==state.params.end() || it->second==def;
    };
    if(!plain("gain",0) || !plain("pan",0) || !plain("mute",0) || !plain("keyLow",0) ||
       !plain("keyHigh",127) || !plain("velLow",1) || !plain("velHigh",127) ||
       state.bypass || state.inputTrim!=0 || state.outputTrim!=0) {
        status="Reset rack and layer levels, bypass and zones before ungrouping";return;
    }
    std::vector<DeviceState> unpack;
    Keys remap;
    for(const auto& stage:layer.stages) {
        DeviceState child;
        child.id=p.newId("device");child.type=stage.type;child.state=stage.tables;child.name=deviceDisplayName(stage.type);
        auto prefix=stageKey(stage.uid,"");
        for(const auto& [key,v]:state.params) if(key.starts_with(prefix)) {
            const auto name=key.substr(prefix.size());
            if(name=="@input") child.inputTrim=v;
            else if(name=="@output") child.outputTrim=v;
            else if(name=="@bypass") child.bypass=v>=.5f;
            else child.params.emplace(name,v);
        }
        remap.emplace(address(state.id)+prefix,address(child.id));
        unpack.push_back(std::move(child));
    }
    // Rack-only bindings cannot be carried over to a serial chain.
    auto unmatched=[&](const auto& lane) {
        return lane.id.starts_with(address(state.id)) &&
            std::none_of(remap.begin(),remap.end(),[&](const auto& key){return lane.id.starts_with(key.first);});
    };
    auto used=[&](const auto& items){return std::any_of(items.begin(),items.end(),unmatched);};
    auto clipUse=[&](Track& t){
        for(const auto& c:t.clips) if(used(c.automation)) return true;
        for(const auto& c:t.takes) if(used(c.automation)) return true;
        for(const auto& c:t.slots) if(c && used(c->automation)) return true;
        return false;
    };
    if(used(p.automation) || used(p.midiBindings) || clipUse(p.master) ||
       std::any_of(p.tracks.begin(),p.tracks.end(),clipUse)) {
        status="Remove rack-level automation and MIDI mappings before ungrouping";return;
    }
    checkpoint();redirect(p,remap);
    removeAutomation(*track(row),state.id);
    list.erase(list.begin()+slot);
    list.insert(list.begin()+slot,unpack.begin(),unpack.end());
    wideDevice.clear();refresh(true);status="Ungrouped into the channel chain";
}

int Studio::layerDrop(int* slot) const {
    if(!libraryDrag || !movingDevice) return -1;
    for(const auto& h:targets) if(h.action==A::LayerSelect && h.box.contains(mx,my)) {
        if(slot) *slot=h.row;
        return h.index;
    }
    return -1;
}

void Studio::layerCommand(Action a,int slot,int at,int value) {
    if(a==A::LayerGroup) {groupRack();return;}
    auto* t=track(row);
    if(!t || slot<0 || slot>=int(t->devices.size())) return;
    auto& ds=t->devices[slot];
    if(!isLayerRack(ds.type) || !e.canPlace(t->type,ds,status)) return;
    if(a==A::LayerSave) {presetDevice=ds.id;request=a;return;}
    if(a==A::LayerExtract && !e.recording()) {extractLayer(slot);return;}
    const bool synth=ds.type=="instrumentrack";
    RackLayout layout;
    if(ds.state.empty()) layout=defaultRack(synth);
    else if(!decodeRack(ds.state,synth,layout,status)) return;
    auto& ui=layerEdit;
    if(ui.id!=ds.id) {ui={};ui.id=ds.id;}
    auto& layers=layout.layers;
    ui.layer=std::clamp(ui.layer,0,int(layers.size())-1);
    auto& layer=layers[ui.layer];
    auto& stages=layer.stages;
    auto& maps=layout.mappings;
    ui.stage=std::clamp(ui.stage,0,std::max(0,int(stages.size())-1));
    if(a==A::LayerSelect || a==A::StageSelect) {
        if(a==A::LayerSelect) {ui.layer=std::clamp(at,0,int(layers.size())-1);ui.stage=0;}
        else ui.stage=std::max(0,at);
        ui.page=0;ui.browse=false;return;
    }
    if(a==A::StageBrowse) {ui.browse=!ui.browse;ui.page=0;return;}
    if(a==A::StagePage) {ui.page=std::max(0,ui.page+at);return;}
    if(a==A::LayerMap) {
        ui.macro=ui.macro==at?-1:std::clamp(at,-1,7);
        ui.browse=false;ui.lastTarget.clear();
        if(auto* live=e.device(ds.id);live && value>=0 && value<int(live->params.size())) ui.lastTarget=live->params[value].id;
        status=ui.macro<0?"Mapping finished":"Click stage controls to map or unmap them";
        return;
    }
    if(e.recording()) {status="Stop recording before changing the rack layout";return;}
    DeviceState next=ds;
    e.snapshotDevice(next);
    Keys removed;
    auto removeKeys=[&](S prefix) {
        removed[address(ds.id)+prefix]="";
        std::erase_if(next.params,[&](const auto& v){return v.first.starts_with(prefix);});
        std::erase_if(maps,[&](auto& m){return m.target.starts_with(prefix);});
    };
    auto copyKeys=[&](S old,S fresh) {
        for(auto& [key,v]:ds.params) if(key.starts_with(old)) next.params[fresh+key.substr(old.size())]=v;
        for(size_t i=0,n=maps.size();i<n;++i) if(maps[i].target.starts_with(old)) {
            auto m=maps[i];m.target=fresh+m.target.substr(old.size());maps.push_back(std::move(m));
        }
    };
    if(a==A::LayerAdd || a==A::LayerCopy) {
        if(layers.size()>=8) {status="Up to eight parallel layers";return;}
        RackLayer added{layout.nextUid++,synth?"Empty":"Dry",{}};
        if(a==A::LayerCopy) {
            added.name="Layer "+std::to_string(layers.size()+1)+" copy";
            copyKeys(layerKey(layer.uid,""),layerKey(added.uid,""));
            for(auto& child:stages) {
                const int id=layout.nextUid++;
                added.stages.push_back({id,child.type,child.tables});
                copyKeys(stageKey(child.uid,""),stageKey(id,""));
            }
        } else if(!synth) next.params[layerKey(added.uid,"gain")]=-9.f;
        layers.push_back(std::move(added));
        ui.layer=int(layers.size())-1;ui.stage=0;ui.browse=a==A::LayerAdd;
    } else if(a==A::LayerDelete) {
        if(layers.size()==1) {status="Keep at least one layer";return;}
        removeKeys(layerKey(layer.uid,""));
        for(auto& child:stages) removeKeys(stageKey(child.uid,""));
        layers.erase(layers.begin()+ui.layer);
        ui.layer=std::max(0,ui.layer-1);ui.stage=0;ui.browse=false;
    } else if(a==A::StageAdd) {
        static const auto types=nativeDeviceTypes();
        std::vector<DeviceState> incoming;
        if(auto* entry=bank.find(at)) incoming=entry->devices;
        else {
            const auto* preset=libraryPreset(at);
            const int id=preset?preset->device:at;
            if(id<0 || id>=int(types.size())) {status="Drop a native device or preset on the layer";return;}
            DeviceState item;item.type=types[id];
            if(preset) item.params=factoryPresets(item.type).at(preset->patch).params;
            incoming.push_back(std::move(item));
        }
        if(incoming.empty() || incoming.size()+stages.size()>8) {status="Each layer holds up to eight devices";return;}
        for(auto& item:incoming) {
            if(!allowedRackStage(item.type,synth)) {status=synth?"Use a native synth, kit or effect":"Use a native audio effect";return;}
            const bool inst=instrument(item.type);
            if(inst && !stages.empty() && instrument(stages[0].type)) {
                status="One instrument per layer   /   Create another layer for stacking";return;
            }
            int id=layout.nextUid++;
            if(stages.empty() || inst) layer.name=deviceDisplayName(item.type);
            ui.stage=inst?0:int(stages.size());
            stages.insert(stages.begin()+ui.stage,{id,item.type});
            wrapStage(next,id,item);
        }
        ui.browse=false;
    } else if(a==A::LayerAssign || a==A::LayerRange) {
        if(ui.macro<0) return;
        if(a==A::LayerAssign) {
            auto* live=e.device(ds.id);
            if(!live || at<0 || at>=int(live->params.size()) || !live->params[at].id.starts_with("d")) return;
            ui.lastTarget=live->params[at].id;
        }
        auto it=std::find_if(maps.begin(),maps.end(),[&](auto& m){return m.target==ui.lastTarget;});
        if(a==A::LayerAssign) {
            if(it==maps.end()) maps.push_back({ui.macro,ui.lastTarget,0,1});
            else if(it->macro!=ui.macro) it->macro=ui.macro;
            else maps.erase(it);
        } else if(it!=maps.end() && it->macro==ui.macro) {
            if(at==2) std::swap(it->low,it->high);
            else if(at==3) {it->low=0;it->high=1;}
            else {
                float& end=at?it->high:it->low;
                end=std::clamp(end+value*.05f,0.f,1.f);
            }
        } else return;
    } else if(!stages.empty()) {
        auto& stage=stages[ui.stage];
        if(a==A::StageRemove) {
            removeKeys(stageKey(stage.uid,""));
            stages.erase(stages.begin()+ui.stage);
            ui.stage=std::max(0,ui.stage-1);
            layer.name=stages.empty()?(synth?"Empty":"Dry"):deviceDisplayName(stages.front().type);
        } else if(a==A::StageMove) {
            int to=ui.stage+at;
            if(to<0 || to>=int(stages.size()) || instrument(stage.type) || instrument(stages[to].type)) return;
            std::swap(stages[to],stage);
            ui.stage=to;
        } else if(a==A::StagePreset) {
            auto& presets=factoryPresets(stage.type);
            if(presets.empty()) return;
            auto* live=e.device(ds.id);if(!live) return;
            const auto prefix=stageKey(stage.uid,"");
            int matched=-1;
            for(int i=0;i<int(presets.size());++i) {
                auto& controls=presets[i].params;
                if(std::all_of(controls.begin(),controls.end(),[&](auto& kv){
                    auto* param=live->find(prefix+kv.first);
                    return param && std::abs(param->target.load()-kv.second)<1e-5f;
                })) {matched=i;break;}
            }
            const int count=int(presets.size());
            auto& preset=presets[(matched<0?(at<0?count-1:0):(matched+at+count)%count)];
            checkpoint();
            for(auto& [key,v]:preset.params) e.setDeviceParam(ds.id,prefix+key,v);
            status=preset.name;
            return;
        } else return;
    } else return;
    next.state=encodeRack(layout);
    RackLayout checked;
    if(!decodeRack(next.state,synth,checked,status)) return;
    checkpoint();
    if(!removed.empty()) {redirect(p,removed);learnTarget.clear();automationDevice.clear();automationParam=0;}
    ds=std::move(next);
    if(a!=A::LayerAssign && a!=A::LayerRange) ui.page=0;
    targets.clear();refresh(true);
}
} // namespace ghovlz
