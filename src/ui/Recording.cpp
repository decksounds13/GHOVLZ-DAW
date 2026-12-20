#include "ui/Automation.h"
#include <algorithm>
#include <cmath>

namespace ghovlz {
namespace {
using A=Action;
std::string channelId(const Track& t,bool pan) {
    return "track:"+t.id+(pan?":pan":":gain");
}
bool touchable(A a) {
    return a==A::Parameter || a==A::EnvelopeNode || a==A::EnvelopeBend ||
           a==A::Bypass || a==A::GainTrim || a==A::Pan || a==A::Volume || a==A::Fader;
}
}

void Studio::revealLane(const std::string& id,bool append) {
    if (append) {
        automationPins=automationLaneOrder(*this,row);
        if (std::find(automationPins.begin(),automationPins.end(),id)==automationPins.end())
            automationPins.push_back(id);
    }
    focusAutomationLane(*this,id);
    const auto list=automationLaneOrder(*this,row);
    auto it=std::find(list.begin(),list.end(),id);
    if (it!=list.end()) {
        int pos=int(it-list.begin());
        automationFirst=std::clamp(automationFirst,std::max(0,pos-automationVisible+1),pos);
    }
    revealTrack=true;
}
void Studio::laneCommand(Action action,int i,int j) {
    auto* t=track(row);
    if(!t) return;
    auto list=automationLaneOrder(*this,row);
    if (action==A::AutoRecord) {
        if(automationListen)setAutomationListen(false);
        automationArm=!automationArm;
        if (automationArm) {
            automationOpen=revealTrack=true;
            status="Auto Rec armed   /   Play and move a control";
        } else status="Automation recording off";
    } else if (action==A::AddStripLane) {
        revealLane(channelId(*t,i==1),true);
        picking=automationAdding=automationPicking=false;
    } else if (action==A::HideLane && j>=0 && j<int(list.size())) {
        if (list.size()==1) automationOpen=false;
        else {
            const auto active=automationLaneId(*this,row);
            const bool focus=list[j]==active;
            list.erase(list.begin()+j);
            if (focus) focusAutomationLane(*this,list[std::min(j,int(list.size())-1)]);
            automationPins=list;
            automationFirst=std::clamp(automationFirst,0,std::max(0,int(list.size())-automationVisible));
        }
    } else if (action==A::ShowUsedLanes) {
        const auto& lanes=clipAutomation && selected()?selected()->automation:p.automation;
        automationPins.clear();
        for(const auto& lane:lanes) {
            if(lane.points.empty()) continue;
            if(lane.id.starts_with("track:"+t->id+":") ||
                std::any_of(t->devices.begin(),t->devices.end(),[&](const auto& d){
                    return lane.id.starts_with("device:"+d.id+":");
                })) automationPins.push_back(lane.id);
        }
        if(automationPins.empty()) status="No envelopes here yet";
        else {
            auto used=automationPins;
            focusAutomationLane(*this,used.front());
            automationPins=std::move(used);
            revealTrack=true;
        }
        automationFirst=0;
    } else if(action==A::ScrollLanes) {
        automationFirst=std::clamp(automationFirst+i,0,std::max(0,int(list.size())-automationVisible));
        if(!list.empty()) focusAutomationLane(*this,list[automationFirst]);
        revealTrack=true;
    }
    automationPoint=-1;
    targets.clear();
}

// The device receives an audition override during a gesture. Only the resulting
// envelope is persisted. The manual value and preset stay unchanged.
bool Studio::beginWrite(const Target& h) {
    if(!automationArm || !e.playing() || e.countInBeats() || e.waitingForPunch() || e.finishingPunch() || !touchable(h.action)) return true;
    auto* t=track(h.row);
    if(!t) return false;
    if (clipAutomation) {
        const auto* c=selected();
        const auto q=e.playhead();
        if(!c || h.row!=row || q<c->startQ || q>=c->startQ+c->lengthQ) {
            status="Clip Auto Rec   /   Play inside the selected clip or switch to Track";
            return false;
        }
        if(scene>=0 || slots.contains(h.row)) {
            status="Return to Arrange before recording a clip envelope";
            return false;
        }
    }
    writeRow=h.row;
    writeClip=clipAutomation?clip:-1;
    lastTouchQ=e.playhead();
    automationTake.begin(lastTouchQ,p.loopStart,p.loopEnd,p.loop);
    return true;
}
void Studio::touchControl(const std::string& id,float value,float previous,bool discrete) {
    if(!writing()) return;
    const double q=e.playhead();
    if(!touchValues.contains(id)) {
        automationTake.setBase(id,previous);
        if(writeClip>=0) for(const auto& lane:p.automation)
            if(lane.id==id) {automationTake.setParent(id,lane);break;}
        if(discrete) touchDiscrete.insert(id);
        if(writeRow==row) revealLane(id,true);
    }
    touchValues[id]=value;
    automationTake.write(id,q,value,discrete);
    e.touchAutomation(id,value);
    lastTouchQ=q;
}
void Studio::writeParameter(int r,Device& device,Param& param,float value) {
    if(device.type=="instrumentrack" && param.id.starts_with("l")) {
        if(param.id.ends_with("Low")) {
            if(auto* other=device.find(param.id.substr(0,param.id.size()-3)+"High"))
                value=std::min(value,other->target.load());
        } else if(param.id.ends_with("High")) {
            if(auto* other=device.find(param.id.substr(0,param.id.size()-4)+"Low"))
                value=std::max(value,other->target.load());
        }
    }
    if(!writing()) {e.setDeviceParam(device.id,param.id,value);return;}
    if(r!=writeRow) return;
    if (param.steps()>0 && param.maxV>param.minV) {
        const float step=(param.maxV-param.minV)/param.steps();
        value=std::clamp(param.minV+step*std::round((value-param.minV)/step),param.minV,param.maxV);
    }
    touchControl("device:"+device.id+":"+param.id,value,param.target.load(),param.steps()>0);
}
void Studio::stepParameter(int r,Device& device,Param& param,float value) {
    if(!beginWrite({{},A::Parameter,r})) return;
    if(!writing()) checkpoint();
    writeParameter(r,device,param,value);
    finishWrite();
}
void Studio::changeMixer(int r,bool pan,float value) {
    auto* t=track(r);
    if(!auditionId.empty()) e.touchAutomation(auditionId,value);
    else if(writing()) touchControl(channelId(*t,pan),value,pan?t->pan:t->volumeDb,false);
    else if (pan) e.setPan(t->id,value);
    else e.setVolumeDb(t->id,value);
}
void Studio::tickAutomation() {
    if(!writing()) return;
    const double q=e.playhead();
    if(!e.playing()) {release();return;}
    if(writeClip>=0) {
        const auto& c=track(writeRow)->clips[writeClip];
        if(q<c.startQ || q>=c.startQ+c.lengthQ) {release();return;}
    }
    if(touchValues.empty() || q==lastTouchQ) return;
    for(const auto& [id,value]:touchValues) automationTake.write(id,q,value,touchDiscrete.contains(id));
    lastTouchQ=q;
}
void Studio::finishWrite() {
    if(!writing()) return;
    if(!touchValues.empty()) {
        auto* c=writeClip>=0?&track(writeRow)->clips[writeClip]:nullptr;
        auto& lanes=c?c->automation:p.automation;
        auto result=lanes;
        if(automationTake.commit(result,e.playhead(),c?c->startQ:0,c?c->lengthQ:0)) {
            // An active audio take has its own checkpoint covering both edits.
            if(!e.recording()) checkpoint();
            else takeEdited=true;
            lanes=std::move(result);
            e.publishAutomation(false);
            if(writeRow!=row) {
                select(writeRow);
                for(const auto& [id,_]:touchValues) revealLane(id,true);
            }
            status=c?"Clip automation recorded":"Track automation recorded";
            targets.clear();
        }
        for(const auto& [id,_]:touchValues) e.endAutomationTouch(id);
    }
    touchValues.clear();
    touchDiscrete.clear();
    automationTake.clear();
    writeRow=writeClip=-1;
}
} // namespace ghovlz
