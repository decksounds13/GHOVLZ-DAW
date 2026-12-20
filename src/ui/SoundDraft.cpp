#include "ui/Studio.h"
#include "model/MidiFile.h"
#include "ui/MidiAudition.h"
#include "dsp/Chains.h"
#include "dsp/Devices.h"
#include "dsp/Presets.h"
#include "engine/Transcribe.h"
#include <algorithm>
#include <cmath>

namespace ghovlz {
namespace {
std::vector<int> nativeSlots(const Track* track) {
    std::vector<int> result;
    if(track) for(int i=0;i<int(track->devices.size());++i)
        if(canAgentEdit(track->devices[i].type)) result.push_back(i);
    return result;
}
std::vector<std::string> positions(const Track& t) {
    std::vector<std::string> ids;
    for(const auto& d:t.devices) ids.push_back(d.id);
    return ids;
}
}
std::vector<int> Studio::soundSlots() const {
    if(row<0 || row>int(p.tracks.size())) return {};
    const auto& dest=row==int(p.tracks.size())?p.master:p.tracks.at(row);
    auto slots=nativeSlots(&dest);
    if(sound.scope<0) {
        std::erase_if(slots,[&](int i) {
            return dest.id!=sound.linkedTrack || std::find(sound.linked.begin(),sound.linked.end(),
                   dest.devices[i].id)==sound.linked.end();
        });
    } else if(sound.scope>0) {
        if(sound.scope>int(slots.size())) return {};
        return {slots[sound.scope-1]};
    }
    return slots;
}
std::vector<DeviceState> Studio::soundSnapshot() const {
    std::vector<DeviceState> out;
    if(row<0 || row>int(p.tracks.size())) return {};
    const auto& t=row==int(p.tracks.size())?p.master:p.tracks.at(row);
    for(int slot:soundSlots()) {
        const auto& state=t.devices[slot];
        auto* live=e.device(state.id);
        if(!live || live->type!=state.type) return {};
        DeviceState d;d.id=state.id;d.type=state.type;d.name=deviceDisplayName(d.type);
        // Read manual controls, never the instantaneous value of a playing lane.
        for(const auto& param:live->params) d.params[param.id]=param.target.load();
        out.push_back(std::move(d));
    }
    return out;
}
bool Studio::soundCurrent() const {
    auto& a=sound;
    if(row<0 || row>int(p.tracks.size())) return false;
    const auto& t=row==int(p.tracks.size())?p.master:p.tracks[row];
    if(a.mode==RebuildMix) return a.source && a.reference && a.source->input.bpm==p.bpm &&
        a.source->input.numerator==p.numerator && a.source->input.denominator==p.denominator;
    if(a.mode==NewPatch) return true;
    if(a.mode==WriteMidi) return (!a.onTrack || (a.target==t.id && noteLane(t))) &&
        a.spec.bpm==p.bpm && a.spec.numerator==p.numerator && a.spec.denominator==p.denominator;
    if(a.target!=t.id || a.layout!=positions(t)) return false;
    if(a.mode!=EditRack) return true;
    auto now=soundSnapshot();
    if(now.empty() || now.size()!=a.original.size()) return false;
    for(size_t j=0;j<now.size();++j)
        if(now[j].id!=a.original[j].id || now[j].type!=a.original[j].type || now[j].params!=a.original[j].params) return false;
    return true;
}

void Studio::receiveSound(SoundReply result) {
    if(result.revision!=sound.revision || !sound.busy) return;
    if(!soundCurrent()) result.error="Target or timing changed. Discard and try again.";
    sound.accept(std::move(result));
    targets.clear();
}

void Studio::insertGeneratedMidi() {
    auto& a=sound;
    if(!validMidiPlan(a.midi,a.spec) || !soundCurrent()) {a.message="Review the timing and destination first.";return;}
    auto* t=track(row);
    const bool existing=a.onTrack;
    const double at=a.startQ;
    if(existing) {
        if(!t || !noteLane(*t) || t->id!=a.target) {a.message="Choose a MIDI track.";return;}
        for(auto& c:t->clips) if(at<c.startQ+c.lengthQ && c.startQ<at+a.midi.lengthQ) {
            a.message="That space is occupied. Choose New track or move the playhead.";return;
        }
    }
    Clip clip;
    clip.name=a.midi.name;clip.startQ=at;clip.lengthQ=a.midi.lengthQ;clip.notes=a.midi.notes;
    auto instrument=midiPreviewInstrument(a.spec.drums);
    if(!mapGeneratedMidi(clip.notes,instrument)) return;
    checkpoint();
    clip.id=p.newId("clip");
    if(!p.fixedLoop) p.loopEnd=std::max(p.loopEnd,at+clip.lengthQ);
    if(existing) {
        t->clips.push_back(std::move(clip));select(row,int(t->clips.size())-1);
    } else {
        Track created;created.id=p.newId("track");created.type=TrackType::Midi;
        created.name=clip.name;created.output="master";created.volumeDb=-6;
        instrument.id=p.newId("device");created.devices.push_back(std::move(instrument));
        created.clips.push_back(std::move(clip));
        auto before=std::find_if(p.tracks.begin(),p.tracks.end(),[](const Track& t){return t.type==TrackType::Return;});
        const int position=int(before-p.tracks.begin());
        p.tracks.insert(before,std::move(created));select(position,0);
    }
    refresh();
    a.seed=a.midi;
    a.invalidate();
    a.prompt.clear();a.onTrack=false;
    navigate(View::Piano);
    status="Added MIDI clip   /   Ctrl+Z to undo   /   9 to request a variation";
}

bool Studio::mapGeneratedMidi(std::vector<Note>& notes, DeviceState& instrument) {
    auto& a=sound;
    auto* t=track(row);
    if(a.spec.drums) {
        auto map=drumMaps[std::clamp(a.drumMap,0,4)];
        if(a.onTrack && t) for(auto& d:t->devices) if(d.type=="beatbox") {
            if(auto* machine=e.device(d.id)) for(int i=0;i<8;++i)
                map[i]=int(std::round(machine->get("note"+std::to_string(i))));
            break;
        }
        for(int i=0;i<8;++i) instrument.params["note"+std::to_string(i)]=float(map[i]);
        for(auto& n:notes) {
            auto key=std::find(gmMap.begin(),gmMap.end(),n.pitch);
            if(key==gmMap.end()) {a.message="Invalid drum mapping.";return false;}
            n.pitch=map[key-gmMap.begin()];
        }
    }
    return true;
}

bool Studio::saveGeneratedMidi(const std::string& path) {
    auto& a=sound;
    if(a.mode!=WriteMidi || a.busy || !soundCurrent() || !validMidiPlan(a.midi,a.spec)) {
        status="No current MIDI preview to save";return false;
    }
    auto notes=a.midi.notes;
    DeviceState instrument;
    if(!mapGeneratedMidi(notes,instrument)) return false;
    std::string error;
    const bool ok=writeMidiFile(path,a.spec.bpm,{{a.midi.name,a.spec.drums?9:0,std::move(notes)}},
        error,a.midi.lengthQ,a.spec.numerator,a.spec.denominator);
    if(ok) rememberMidi(path);
    status=ok?"Saved MIDI   /   Library > MIDI":error;
    if(!ok) a.message=error;
    return ok;
}

void Studio::soundApply() {
    auto& a=sound;
    if(!a.hasPreview() || a.busy || e.recording()) return;
    if(!soundCurrent()) {a.message="Target or timing changed. Discard and try again.";return;}
    if(a.mode==RebuildMix) {
        if(dirty) request=Action::RebuildNew;
        else applyRebuild();
        return;
    }
    if(a.mode==WriteMidi) {insertGeneratedMidi();return;}
    auto& plan=a.plan;
    auto* dest=track(row);
    std::vector<std::string> justAdded;
    if(a.mode==EditRack) {
        auto slots=soundSlots();
        if(!dest || slots.empty() || slots.size()!=plan.devices.size() || slots.size()!=plan.order.size()) return;
        // Validate the whole permutation before writing the first value.
        std::vector<bool> used(slots.size());
        bool moved=false;
        int first=-1;
        for(int i=0;i<int(slots.size());++i) {
            int source=plan.order[i];
            if(source<0 || source>=int(slots.size()) || used[source] || slots[source]-slots[i]!=source-i ||
               dest->devices[slots[source]].id!=plan.devices[i].id) {a.message="Device order changed.";return;}
            used[source]=true;
            moved|=source!=i;
            if(first<0 && (source!=i || !plan.edits[i].empty())) first=slots[i];
        }
        if(first<0) {a.message="No changes pending.";return;}
        checkpoint();
        for(int i=0;i<int(slots.size());++i) {
            const auto& d=plan.devices[i];
            const auto& old=a.original[plan.order[i]];
            for(const auto& [key,value]:d.params) if(old.params.contains(key) && old.params.at(key)!=value)
                e.setDeviceParam(d.id,key,value);
            if(d.id==arcId) if(auto* live=e.device(d.id)) arcPreset=matchingPreset(*live);
        }
        if(moved) {
            auto saved=dest->devices;
            for(int i=0;i<int(slots.size());++i) dest->devices[slots[i]]=std::move(saved[slots[plan.order[i]]]);
            refresh(true);
        }
        a.linkedTrack=dest->id;
        rack=first;
        inspectedDevice=dest->devices[first].id;
        status="Updated native rack   /   Ctrl+Z to undo   /   9 to refine";
    } else if(a.mode==NewPatch) {
        if(plan.devices.size()!=1 || plan.devices.front().type!="arc") return;
        addTrack(true,{},plan.name,false,&plan.devices.front());
        rack=0;
        justAdded={track(row)->devices.front().id};
        status="Added ARC on a new MIDI track   /   Ctrl+Z to undo   /   9 to refine";
    } else {
        if(!dest || plan.devices.empty() || plan.devices.size()>6 || !std::all_of(plan.devices.begin(),plan.devices.end(),
            [](auto& d){return isChainEffect(d.type);})) return;
        const bool previous=chainAppend;
        const size_t start=dest->devices.size();
        chainAppend=true;applyChain(row,{plan.name,plan.devices});chainAppend=previous;
        for(size_t i=start;i<dest->devices.size();++i) justAdded.push_back(dest->devices[i].id);
    }
    if(!justAdded.empty()) {
        a.mode=EditRack;a.linked=std::move(justAdded);a.linkedTrack=track(row)->id;a.scope=-1;
    }
    a.invalidate();a.prompt.clear();
    wideDevice.clear();navigate(View::Device);
}


void Studio::soundCommand(Action action,int index) {
    using A=Action;
    if(view!=View::Assistant || e.recording()) return;
    auto& a=sound;
    auto* dest=track(row);
    a.typing=false;targets.clear();
    auto clear=[&] {e.stopPreview();a.resetConversation();};
    if(action==A::AgentDismiss) {
        e.stopPreview();
        if(a.busy) {a.pending=a.busy=false;a.demo=a.priorDemo;++a.revision;a.message="Request discarded.";}
        else {a.invalidate();a.history.clear();a.seed={};a.prompt.clear();}
        return;
    }
    if(a.busy) return;
    if(action==A::AgentKey || action==A::AgentForget) {
        if(!a.studio) request=action;
        return;
    }
    if(action==A::AgentSave) {
        if(a.mode==WriteMidi && !a.midi.notes.empty()) request=A::AgentSave;
        return;
    }
    if(action==A::AgentRevert) {
        if(!a.previous.empty()) {
            e.stopPreview();a.stopListen();
            auto prev=std::move(a.previous.back());a.previous.pop_back();
            a.midi=std::move(prev.midi);a.plan=std::move(prev.plan);a.history=std::move(prev.history);
            a.take=std::move(prev.take);a.demo=prev.demo;a.message.clear();a.inspect=-1;a.offset=a.first=0;
        }
        return;
    }
    if(action==A::AgentPrompt || action==A::AgentClear) {
        if(action==A::AgentClear) a.prompt.clear();
        a.typing=true;a.replace=false;return;
    }
    if(action==A::AgentMode) {
        if(index==RebuildMix && !a.source) {run(A::MixMidi);return;}
        if(index>=0 && index<=3 && a.mode!=index) {clear();a.mode=SoundMode(index);a.onTrack=false;}
        return;
    }
    if(action==A::AgentTrack) {
        if(a.mode==WriteMidi && a.onTrack) {
            const int n=int(p.tracks.size());
            for(int i=1;i<=n;++i) {
                int next=(row+n+i*index)%n;
                if(p.tracks[next].type==TrackType::Midi) {
                    select(next,0);a.target=p.tracks[next].id;a.message.clear();break;
                }
            }
            return;
        }
        const int count=int(p.tracks.size())+1;
        const int next=(row+count+index)%count;
        if(next!=row && !a.hasPreview()) {
            std::string text=std::move(a.prompt);clear();a.prompt=std::move(text);
            select(next,0);a.onTrack=track(next)->type==TrackType::Midi && a.mode==WriteMidi;
        }
        return;
    }
    if(action==A::AgentScope && !a.hasPreview()) {
        const int n=int(nativeSlots(dest).size())+1;
        a.scope=index>=100?index-100:(a.scope<0?0:(a.scope+n+index)%n);
        a.history.clear();a.linked.clear();a.message.clear();
        return;
    }
    if(action==A::AgentPart || action==A::AgentBars) {
        if(a.hasPreview()) return;
        if(action==A::AgentPart) a.spec.drums=!a.spec.drums;
        else a.spec.bars=a.spec.bars==8?1:a.spec.bars*2;
        a.history.clear();a.seed={};a.message.clear();return;
    }
    if(action==A::AgentDestination) {
        if(a.onTrack) a.onTrack=false;
        else if(dest && dest->type==TrackType::Midi) {a.onTrack=true;a.target=dest->id;}
        else {
            auto midi=std::find_if(p.tracks.begin(),p.tracks.end(),[](const auto& t){return t.type==TrackType::Midi;});
            if(midi==p.tracks.end()) {a.message="No existing MIDI tracks. Use New track.";return;}
            select(int(midi-p.tracks.begin()),0);a.onTrack=true;a.target=midi->id;
        }
        a.message.clear();return;
    }
    if(action==A::AgentMap) {
        if(index<0 && a.hasPreview()) a.startQ=snap(e.playhead());
        else a.drumMap=(a.drumMap+1)%5;
        a.message.clear();return;
    }
    if(action==A::AgentListen) {
        if(a.previewBusy || e.previewProgress()>=0) {e.stopPreview();a.stopListen();return;}
        if(!a.take && !validMidiPlan(a.midi,a.spec)) return;
        ++a.listenTicket;a.previewBusy=a.previewPending=true;a.message.clear();return;
    }
    if(action==A::AgentPage) {
        a.first=std::clamp(a.first+index*6,0,std::max(0,int(a.plan.devices.size())-1));
        a.first-=a.first%6;return;
    }
    if(action==A::AgentInspect) {
        if(index<0) a.inspect=-1;
        else if(index==100) a.offset=std::max(0,a.offset-5);
        else if(index==101) {
            if(a.inspect>=0 && a.inspect<int(a.plan.edits.size()) &&
               a.offset+5<int(a.plan.edits[a.inspect].size())) a.offset+=5;
        } else if(index<int(a.plan.edits.size()) && !a.plan.edits[index].empty()) {
            a.inspect=index;a.offset=0;
        }
        return;
    }
    if(action==A::AgentApply) {e.stopPreview();a.stopListen();soundApply();return;}
    if(action!=A::AgentDemo && action!=A::AgentRequest) return;
    const bool demo=action==A::AgentDemo;
    if(!demo) {
        if(!a.configured) {a.message="Add your API key in Assistant.";return;}
        if(a.prompt.find_first_not_of(" \t\r\n")==std::string::npos) {
            a.message="Describe the change first.";a.typing=true;return;
        }
        if(a.prompt.find("sk-")!=std::string::npos) {a.message="Remove the API key from the description.";return;}
    }
    if(a.hasPreview() || a.mode==RebuildMix) {
        if(!soundCurrent()) {a.message="Target changed. Discard this preview first.";return;}
    } else {
        if(a.mode!=NewPatch && !dest) {a.message="Select a channel first.";return;}
        a.layout=dest?positions(*dest):std::vector<std::string>{};
        a.target=dest?dest->id:std::string{};
        if(a.mode==EditRack) {
            a.original=soundSnapshot();
            if(a.original.empty()) {a.message="Choose a channel with a native device.";return;}
            if(a.original.size()>32) {a.message="Select one device for racks over 32 slots.";return;}
        }
        if(a.mode==WriteMidi) {
            if(a.onTrack && dest->type!=TrackType::Midi) {a.message="Choose a MIDI track first.";return;}
            a.spec.bpm=p.bpm;a.spec.numerator=p.numerator;a.spec.denominator=p.denominator;
            a.startQ=snap(e.playhead());
        }
    }
    e.stopPreview();a.stopListen();
    ++a.revision;a.message.clear();a.priorDemo=a.demo;a.demo=demo;a.busy=true;a.pending=!demo;
    if(demo) receiveSound(exampleSoundJob(a.job()));
}
} // namespace ghovlz
