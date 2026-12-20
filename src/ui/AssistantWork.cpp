#include "ui/AssistantWork.h"
#include "dsp/Chains.h"
#include "dsp/Devices.h"
#include "dsp/Presets.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numeric>

namespace ghovlz {
std::string SoundJob::request(const std::string& model) const {
    if(mode==RebuildMix) return rebuildRequest(*this,model);
    if(mode==WriteMidi) return midiRequest(text,spec,seed,model);
    if(!base.empty() || mode==EditRack) return editRequest(text,base,model);
    return agentRequest(text,mode==NewPatch,model);
}
SoundReply decodeSoundJob(const SoundJob& job,const std::string& body) {
    SoundReply out;
    out.revision=job.revision;
    if(job.mode==RebuildMix) return rebuildReply(job,body,false);
    if(job.mode==WriteMidi) parseMidiResponse(body,job.spec,out.midi,out.error);
    else if(!job.base.empty() || job.mode==EditRack) parseEditResponse(body,job.base,out.plan,out.error);
    else parseAgentResponse(body,job.mode==NewPatch,out.plan,out.error);
    return out;
}
SoundReply exampleSoundJob(const SoundJob& job) {
    SoundReply out;out.revision=job.revision;
    if(job.mode==RebuildMix) return rebuildReply(job,{},true);
    auto& plan=out.plan;
    if(job.mode==WriteMidi) {
        out.midi=midiExample(job.spec);
        if(!job.seed.notes.empty() && validMidiPlan(job.seed,job.spec)) {
            out.midi=job.seed;
            // A deterministic offline variation for comparing accents.
            for(auto& n:out.midi.notes)
                n.velocity=std::clamp(n.velocity*(std::fmod(n.startQ,1.)<.1?1.10f:.82f),.025f,1.f);
            out.midi.name="Accent variation";
        }
        if(!validMidiPlan(out.midi,job.spec)) out.error="Try a shorter phrase in this meter.";
    } else if(!job.base.empty()) {
        plan=editExample(job.base);
        if(plan.devices.empty()) out.error="No example change for this selection.";
    } else if(job.mode==NewPatch) {
        for(const auto& preset:factoryPresets("arc")) if(preset.name=="Polar Veil") {
            DeviceState arc;arc.type="arc";arc.name="ARC";arc.params=preset.params;
            plan.name=preset.name;
            plan.devices.push_back(std::move(arc));
            plan.details={"ARC   /   Polar Veil   /   Factory pad"};
            break;
        }
    } else if(job.mode==NewChain) {
        for(const auto& chain:factoryChains()) if(chain.name=="Guitar Colour") {
            plan.name=chain.name;
            plan.devices=chain.devices;
            plan.details={"Filter   /   Cut Rumble","Analog   /   Amp Bloom","Tape   /   Fast Reel"};
            break;
        }
    }
    return out;
}
void SoundDraft::invalidate() {
    ++revision;stopListen();
    take.reset();plan={};midi={};original.clear();layout.clear();previous.clear();
    inspect=-1;offset=first=0;message.clear();target.clear();pending=busy=demo=typing=replace=false;
}
void SoundDraft::resetConversation() {
    if(mode==RebuildMix) mode=NewChain;
    reference.reset();source.reset();sourceName.clear();
    invalidate();history.clear();seed={};linkedTrack.clear();linked.clear();scope=0;prompt.clear();
}
void SoundDraft::remember(const std::string& text) {
    if(text.empty()) return;
    history.push_back(text);
    if(history.size()>3) history.erase(history.begin());
}
SoundJob SoundDraft::job() const {
    SoundJob next;
    next.revision=revision;
    next.mode=mode;
    if(mode==RebuildMix) next.take=take?take:source;
    next.spec=spec;
    next.seed=midi.notes.empty()?seed:midi;
    next.base=plan.devices.empty()?original:plan.devices;
    if(!history.empty()) {
        next.text="Prior requests for context only. Respect the supplied current state.\n";
        for(auto& sentence:history) next.text+="- "+sentence+"\n";
        next.text+="New instruction only: ";
    }
    next.text+=prompt;
    return next;
}
namespace {
std::string changeLabel(const DeviceState& d,const Param& p) {
    const auto& id=p.id;
    if(d.type=="arc") {
        if(id.starts_with("amp") && id.size()==4) return "Amp "+p.name+(id=="ampS"?"":" (ms)");
        if(id.starts_with("mod") && id.size()==4) return "Mod "+p.name+(id=="modS"?"":" (ms)");
        if(id.starts_with("osc") && id.size()>4) return "Osc "+id.substr(3,1)+" "+p.name;
        if(id.starts_with("lfo")) return "LFO "+p.name+(id=="lfoRate"?" (Hz)":"");
        if(id.starts_with("fx") && id.size()>3 && id[2]>='0' && id[2]<='3') {
            const char* fx[]={"Drive","Chorus","Delay","Reverb"};
            return std::string(fx[id[2]-'0'])+" "+(id.ends_with("on")?"On":p.name);
        }
        if(id.ends_with("1") || id.ends_with("2"))
            if(id.starts_with("cut") || id.starts_with("res") || id.starts_with("env") ||
               id.starts_with("type") || id.starts_with("key") || id.starts_with("drive"))
                return "Filter "+id.substr(id.size()-1)+" "+p.name+(id.starts_with("cut")?" (Hz)":"");
    }
    if(d.type=="eq" && id.back()>='1' && id.back()<='8')
        return "Band "+id.substr(id.size()-1)+" "+(id.starts_with("on")?"On":p.name);
    if(id=="gain" || id=="drive" || id=="threshold" || id=="ceiling") return p.name+" (dB)";
    if(id=="freq" || id=="cutoff") return p.name+" (Hz)";
    if(id=="timeMs") return p.name+" (ms)";
    return p.name.empty()?id:p.name;
}
std::string displayValue(const Param* param,float value) {
    if(param && !param->choices.empty() && value>=0 && value<float(param->choices.size()))
        return param->choices[int(value)];
    char text[48];
    return {text,std::to_chars(text,text+sizeof text,value,std::chars_format::general,6).ptr};
}
}
void SoundDraft::accept(SoundReply result) {
    if(revision!=result.revision || !busy) return;
    pending=busy=typing=false;
    if(!result.error.empty()) {demo=priorDemo;message=std::move(result.error);return;}
    const bool fromDemo=demo;demo=priorDemo;
    const bool revising=hasPreview();
    Previous prev{plan,midi,history,priorDemo,take};
    if(mode==RebuildMix) {
        if(!result.take || result.take->plan.tracks.empty()) {message="No playable parts. Try another selection.";return;}
        take=std::move(result.take);
    } else if(mode==WriteMidi) {
        if(!validMidiPlan(result.midi,spec)) {message="Invalid phrase. Previous notes kept.";return;}
        midi=std::move(result.midi);
    } else {
        auto& changes=result.plan;
        if(changes.devices.empty()) {message="No edits were proposed.";return;}
        if(!original.empty()) {
            // Resolve successive permutations and compare against the actual rack,
            // not just the last turn. Each preview retains its device identity.
            const int n=int(original.size());
            if(int(changes.devices.size())!=n || (!changes.order.empty() && int(changes.order.size())!=n)) {
                message="The proposed slots do not match the preview.";return;
            }
            AgentPlan merged;
            merged.name=mode==EditRack?"Rack changes":plan.name;
            std::vector<bool> seen(n);
            bool different=false;
            for(int i=0;i<n;++i) {
                const int j=changes.order.empty()?i:changes.order[i];
                if(j<0 || j>=n || seen[j]) {message="Invalid device order.";return;}
                seen[j]=true;
                const int source=plan.order.empty()?j:plan.order[j];
                auto& before=original[source];
                const auto& after=changes.devices[j];
                if(before.id!=after.id || before.type!=after.type) {message="Device identity changed.";return;}
                if(mode==EditRack && source!=i) {
                    const auto a=std::find(layout.begin(),layout.end(),original[i].id);
                    const auto b=std::find(layout.begin(),layout.end(),before.id);
                    if(a==layout.end() || b==layout.end() || (b-a)!=source-i) {
                        message="A move cannot cross an external or unselected insert.";return;
                    }
                }
                merged.order.push_back(source);
                merged.devices.push_back(after);
                auto& labels=merged.edits.emplace_back();
                auto native=createDevice(before.type);
                if(!native) {message="Device unavailable.";return;}
                for(const auto& [id,value]:after.params) {
                    const auto* param=native->find(id);
                    if(!param) continue;
                    const float old=before.params.contains(id)?before.params.at(id):param->target.load();
                    if(old!=value) labels.push_back(changeLabel(before,*param)+"     "+displayValue(param,old)+"   >   "+displayValue(param,value));
                }
                const std::string title=deviceDisplayName(before.type);
                merged.details.push_back(title+(source==i?"":"   /   from "+std::to_string(source+1))+
                    (labels.empty()?std::string{}:"   /   "+std::to_string(labels.size())+(labels.size()==1?" edit":" edits")));
                different|=source!=i || !labels.empty();
            }
            if(!different && mode==EditRack) {
                plan={};message="Back to the original settings. No changes pending.";
                prompt.clear();history.clear();original.clear();layout.clear();return;
            }
            plan=std::move(merged);
        } else {
            plan=std::move(changes);
            original=plan.devices;
        }
    }
    if(revising) {
        if(previous.size()>=5) previous.erase(previous.begin());
        previous.push_back(std::move(prev));
    }
    demo=fromDemo;
    if(!demo) remember(prompt);
    prompt.clear();message.clear();first=offset=0;inspect=-1;
}
} // namespace ghovlz
