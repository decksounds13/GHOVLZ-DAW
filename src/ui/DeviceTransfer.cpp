#include "ui/Studio.h"
#include <algorithm>
#include <utility>

namespace ghovlz {
using A=Action;

Studio::DeviceDrop Studio::deviceDrop() {
    if(!movingDevice || drag.action!=A::RackDrag) return {};
    if(int slot=rackBoundary();slot>=0) return {row,slot,rackArea};

    // A strip is a drop target even over its fader, clips and buttons.
    // Dropping on a mixer insert chooses the nearer edge of that insert.
    for(const auto& area:targets) {
        if(area.action!=A::Track && !(view==View::Arrangement && area.action==A::Lane)
            && !(libraryDrag && area.action==A::LibraryDrop)) continue;
        if(!area.box.contains(mx,my)) continue;
        auto* t=track(area.row);
        if(!t) return {};
        if(view==View::Mixer) {
            for(const auto& cell:targets) {
                if(cell.row!=area.row || cell.action!=A::EditDevice || cell.sub!=1) continue;
                if(my>=cell.box.y-1.5f && my<cell.box.y+cell.box.h+1.5f) {
                    const bool after=my>=cell.box.y+cell.box.h/2;
                    return {area.row,cell.index+int(after),area.box,cell.box.y+(after?cell.box.h+1:-1)};
                }
            }
        }
        if(!libraryDrag && area.row==drag.row && !deviceCopy) return {};
        if(libraryDrag && drag.row>=17 && drag.row<=19) return {area.row,0,area.box};
        return {area.row,int(t->devices.size()),area.box};
    }
    return {};
}

void Studio::finishLibraryDrag() {
    const auto site=deviceDrop();
    const bool click=!movingDevice && drag.box.contains(mx,my);
    int id=drag.row;
    int slot=-1;
    const int layer=layerDrop(&slot);
    if(layer>=0) {
        cancelRackDrag();
        run(A::LayerSelect,slot,layer);
        run(A::StageAdd,slot,id);
        return;
    }
    auto path=std::move(dragPluginPath);
    cancelRackDrag();
    if(!click && site.row<0) return;
    if(click && audition.automatic && canAudition(id)) {
        listenPreset(id);
        return;
    }
    // A background scan can reorder the catalog while the button is held.
    if(id>=1000 && id<bankBase) {
        const auto& entries=plugins->entries;
        auto found=std::find_if(entries.begin(),entries.end(),[&](const auto& entry){
            return entry.path==path && !entry.blocked;
        });
        if(found==entries.end()) {status="Plug-in no longer available";return;}
        id=1000+int(found-entries.begin());
    }
    insertLibraryItem(id,click?row:site.row,click?insertBefore:site.slot);
}

namespace {
void duplicateLanes(std::vector<Lane>& lanes,const std::string& oldPrefix,const std::string& newPrefix) {
    for(size_t i=0,n=lanes.size();i<n;++i) {
        if(!lanes[i].id.starts_with(oldPrefix)) continue;
        auto lane=lanes[i];
        lane.id=newPrefix+lane.id.substr(oldPrefix.size());
        lanes.push_back(std::move(lane));
    }
}
}

void Studio::transferDevice(int from,int source,int to,int slot,bool copy) {
    auto* src=track(from);
    auto* dst=track(to);
    if(!src || !dst || source<0 || source>=int(src->devices.size()) ||
       slot<0 || slot>int(dst->devices.size())) return;
    if(e.recording()) {status="Stop recording before moving or copying devices";return;}
    if(!e.canPlace(dst->type,src->devices[source],status)) return;
    if(!copy && from==to) {
        const int dest=slot-int(slot>source);
        if(dest!=source) run(A::ShiftDevice,from,source,dest-source);
        return;
    }
    flushControls();
    auto& original=src->devices[source];
    const auto oldId=original.id;
    const bool external=original.type=="vst2" || original.type=="vst3";
    if(external && e.inactiveReason(oldId).empty()) {
        auto* live=e.device(oldId);
        if(!live || live->type=="missing") {status="Resolve the missing plug-in first";return;}
    }
    // Snapshot before assigning a new identity. Read manual targets, never
    // transient automation values. A different channel starts with fresh voices.
    e.snapshotDevice(original);
    auto backup=p;
    auto device=original;
    if(copy) device.id=p.newId("device");
    const auto id=device.id;
    const auto name=device.name;
    const auto oldPrefix="device:"+oldId+":";
    auto hasEnvelope=[&](const Clip& clip) {
        return std::any_of(clip.automation.begin(),clip.automation.end(),[&](const auto& lane){
            return lane.id.starts_with(oldPrefix) && !lane.points.empty();
        });
    };
    const bool leavesEnvelopes=from!=to &&
        (std::any_of(src->clips.begin(),src->clips.end(),hasEnvelope) ||
         std::any_of(src->slots.begin(),src->slots.end(),[&](const auto& clip){return clip && hasEnvelope(*clip);}));
    if(copy) {
        const auto prefix="device:"+id+":";
        duplicateLanes(p.automation,oldPrefix,prefix);
        // Clip envelopes are local to their original clips. Never attach
        // them to a different channel's clips by guessing from timing.
        if(from==to) {
            for(auto& c:src->clips) duplicateLanes(c.automation,oldPrefix,prefix);
            for(auto& c:src->takes) duplicateLanes(c.automation,oldPrefix,prefix);
            for(auto& c:src->slots) if(c) duplicateLanes(c->automation,oldPrefix,prefix);
        }
    } else src->devices.erase(src->devices.begin()+source);
    dst->devices.insert(dst->devices.begin()+slot,std::move(device));
    refresh(true);
    if(external) {
        auto* live=e.device(id);
        if(!live || live->type=="missing") {
            p=std::move(backup);
            refresh(true);
            status="The plug-in could not be loaded on this channel";
            return;
        }
    }
    if(past.size()>=48) past.pop_front();
    past.push_back(std::move(backup));
    future.clear();markEdited();
    if(copy) {
        if(pages.contains(oldId)) pages[id]=pages.at(oldId);
        if(driveStages.contains(oldId)) driveStages[id]=driveStages.at(oldId);
    }
    if(row!=to) select(to);
    if(rackSlots>0) rack=std::clamp(rack,std::max(0,slot-rackSlots+1),slot);
    else rack=slot;
    status=std::string(copy?"Copied ":"Moved ")+name+" to "+dst->name+"   /   Slot "+std::to_string(slot+1);
    if(leavesEnvelopes)
        status=std::string(copy?"Clip envelopes stayed on ":"Clip envelopes now inactive on ")+
            src->name+"   /   Ctrl+Z to undo";
}

void Studio::duplicateTrack(int index) {
    auto* src=track(index);
    if(e.recording() || !src || (src->type!=TrackType::Audio && src->type!=TrackType::Midi)) {
        status="Select an audio or MIDI track and stop recording first";return;
    }
    for(const auto& d:src->devices) {
        if(!e.canPlace(src->type,d,status)) return;
        if(d.type=="vst2" || d.type=="vst3") {
            auto* live=e.device(d.id);
            if(!live || live->type!=d.type) {status="Resolve the missing plug-in before duplicating";return;}
        }
    }
    flushControls();
    for(auto& d:src->devices) e.snapshotDevice(d);
    auto backup=p;
    Track copy=*src;
    const auto baseName=src->name+" Copy";
    copy.name=baseName;
    for(int serial=2;std::any_of(p.tracks.begin(),p.tracks.end(),
            [&](const auto& t){return t.name==copy.name;});++serial)
        copy.name=baseName+" "+std::to_string(serial);
    copy.id=p.newId("track");
    copy.arm=false;
    if(copy.monitoring==Monitoring::In) copy.monitoring=Monitoring::Auto;
    copy.editLink.clear();
    // The new track keeps its sends and output but does not acquire controller
    // bindings or become a second member of a linked editing group.
    std::map<std::string,std::string> prefixes,takeIds,passes;
    prefixes["track:"+src->id+":"]="track:"+copy.id+":";
    for(auto& d:copy.devices) {
        const auto old=d.id;
        d.id=p.newId("device");
        prefixes["device:"+old+":"]="device:"+d.id+":";
    }
    auto remap=[&](std::string& id) {
        for(const auto& [from,to]:prefixes) if(id.starts_with(from)) {
            id=to+id.substr(from.size());return true;
        }
        return false;
    };
    auto weight=[&](const std::string& from,const std::string& to){
        if(auto it=p.laneWeights.find(from);it!=p.laneWeights.end()) p.laneWeights[to]=it->second;
    };
    weight("track/"+src->id,"track/"+copy.id);
    for(auto& c:copy.takes) {
        const auto old=c.id;
        c.id=p.newId("take");takeIds[old]=c.id;
        weight("take/"+src->id+"/"+old,"take/"+copy.id+"/"+c.id);
    }
    std::map<std::string,std::string> clips;
    for(auto& c:copy.clips) {
        auto old=c.id;
        c.id=p.newId("clip");clips[old]=c.id;
    }
    auto update=[&](Clip& c) {
        for(auto* link:{&c.linkIn,&c.linkOut}) if(!link->peer.empty()) {
            if(auto it=clips.find(link->peer);it!=clips.end()) link->peer=it->second;
            else *link={};
        }
        if(!c.takeId.empty()) c.takeId=takeIds.contains(c.takeId)?takeIds.at(c.takeId):"";
        if(!c.passId.empty()) {
            auto& pass=passes[c.passId];
            if(pass.empty()) pass=p.newId("pass");
            c.passId=pass;
        }
        for(auto& lane:c.automation) remap(lane.id);
    };
    for(auto& c:copy.clips)update(c);
    for(auto& c:copy.takes)update(c);
    for(auto& c:copy.slots)if(c) {c->id=p.newId("slot");update(*c);}
    for(auto lane:backup.automation) if(remap(lane.id)) p.automation.push_back(std::move(lane));
    const int dest=index+1;
    p.tracks.insert(p.tracks.begin()+dest,std::move(copy));
    refresh(true);
    for(const auto& d:track(dest)->devices) if(d.type=="vst2" || d.type=="vst3") {
        auto* live=e.device(d.id);
        if(!live || live->type!=d.type) {
            p=std::move(backup);refresh(true);
            status="Could not duplicate the plug-in. Track unchanged.";return;
        }
    }
    if(past.size()>=48)past.pop_front();
    past.push_back(std::move(backup));future.clear();markEdited();
    select(dest,0);focus=Focus::Track;noteFocus=false;revealTrack=true;
    inspectedDevice.clear();wideDevice.clear();rack=0;
    if(view==View::Mixer) mixerTop=std::clamp(mixerTop,std::max(0,dest-channelsVisible+1),dest);
    status="Duplicated "+track(index)->name+"   /   Copy unarmed   /   Ctrl+Z to undo";
}

void Studio::deviceCommand(Action a,int r,int j) {
    auto* t=track(r);
    if(!t || e.recording() || j<0 || j>int(t->devices.size())) return;
    if(a!=A::PasteDevice && j==int(t->devices.size())) return;
    auto focusSlot=[&](int slot) {
        if(row!=r)select(r);
        focus=Focus::Rack;automationFocus=noteFocus=false;
        inspectedDevice=focusDeviceId=t->devices[slot].id;
        wideDevice.clear();rack=slot;
    };
    if(a==A::DuplicateDevice) {
        const auto count=t->devices.size();
        transferDevice(r,j,r,j+1,true);
        if(t->devices.size()>count) focusSlot(j+1);
        return;
    }
    if(a==A::CopyDevice) {
        const auto& src=t->devices[j];
        auto* live=e.device(src.id);
        if(!live || live->type=="missing") {status="Move or resolve this inactive device first";return;}
        flushControls();
        DeviceClipboard next;
        next.track=t->id;
        next.device=src;
        e.snapshotDevice(next.device);
        const auto prefix="device:"+src.id+":";
        for(const auto& lane:p.automation) if(lane.id.starts_with(prefix)) next.automation.push_back(lane);
        auto remember=[&](const Clip& c) {
            if(!c.id.empty())for(const auto& lane:c.automation)
                if(lane.id.starts_with(prefix)) next.clips[c.id].push_back(lane);
        };
        for(const auto& c:t->clips) remember(c);
        for(const auto& c:t->takes) remember(c);
        for(const auto& c:t->slots) if(c)remember(*c);
        deviceClipboard=std::move(next);
        status="Copied "+src.name+"   /   Right-click a device or an empty chain to paste";
        return;
    }
    const auto& src=deviceClipboard.device;
    if(src.id.empty()) {status="Copy a device first";return;}
    if(!e.canPlace(t->type,src,status)) return;
    flushControls();
    auto backup=p;
    auto item=src;
    item.id=p.newId("device");
    const auto prefix="device:"+item.id+":";
    const auto offset=std::string("device:"+src.id+":").size();
    auto paste=[&](const std::vector<Lane>& saved,std::vector<Lane>& dest) {
        for(auto lane:saved) {lane.id=prefix+lane.id.substr(offset);dest.push_back(std::move(lane));}
    };
    paste(deviceClipboard.automation,p.automation);
    if(deviceClipboard.track==t->id) {
        auto local=[&](Clip& c){
            if(auto it=deviceClipboard.clips.find(c.id);it!=deviceClipboard.clips.end())paste(it->second,c.automation);
        };
        for(auto& c:t->clips)local(c);
        for(auto& c:t->takes)local(c);
        for(auto& c:t->slots)if(c)local(*c);
    }
    t->devices.insert(t->devices.begin()+j,item);
    refresh(true);
    auto* live=e.device(item.id);
    if(!live || live->type=="missing") {
        p=std::move(backup);refresh(true);status="Could not paste this device. Chain unchanged.";return;
    }
    if(past.size()>=48)past.pop_front();
    past.push_back(std::move(backup));future.clear();markEdited();
    focusSlot(j);
    status="Pasted "+item.name+"   /   Ctrl+Z to undo";
}
} // namespace ghovlz
