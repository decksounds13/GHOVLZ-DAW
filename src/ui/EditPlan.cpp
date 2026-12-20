#include "ui/EditPlan.h"
#include "dsp/Arc.h"
#include "dsp/Chains.h"
#include "dsp/Devices.h"
#include "dsp/LayerRack.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <set>
#include <stdexcept>

namespace ghovlz {
bool canAgentEdit(const std::string& type) {
    static const auto native=nativeDeviceTypes();
    return std::find(native.begin(),native.end(),type)!=native.end();
}

namespace {
using Json=nlohmann::json;
constexpr auto toolName="propose_edits";
constexpr size_t maxSlots=32;
constexpr size_t maxPayload=1024*1024;

struct InvalidEdit {std::string message;};
void check(bool ok,const std::string& message) {
    if(!ok) throw InvalidEdit{message};
}

bool eligible(const std::vector<DeviceState>& base) {
    return !base.empty() && base.size()<=maxSlots && std::all_of(base.begin(),base.end(),
        [](const auto& d) {return canAgentEdit(d.type);});
}

bool editable(const std::string& type,const Param& p) {
    // Only macros have stable meanings across all layouts. Keep private layer
    // names, embedded state and layout-specific controller IDs out of requests.
    if(isLayerRack(type)) return p.id.starts_with("macro");
    return !(type=="beatbox" && p.id.starts_with("note"));
}

bool integral(const std::string& type,const Param& p) {
    return p.steps()>0 || (type=="crusher" && (p.id=="bits" || p.id=="hold")) ||
           (type=="velocity" && p.id=="offset");
}

float current(const DeviceState& d,const Param& p) {
    const auto at=d.params.find(p.id);
    return at==d.params.end()?p.target.load():at->second;
}

std::string num(float v) {
    char text[48];
    return {text,std::to_chars(text,text+sizeof text,v).ptr};
}

// The decimal range sent to the model and the underlying float range may
// differ slightly at the endpoints. Accept both representations of a limit.
double decimal(float v) {
    const auto text=num(v);
    double out=v;
    std::from_chars(text.data(),text.data()+text.size(),out);
    return out;
}

std::string display(const Param& p,float v) {
    if(!p.choices.empty() && v>=0 && v<float(p.choices.size()) && std::trunc(v)==v)
        return p.choices[size_t(v)];
    return num(v);
}

Json objectSchema(const Json& properties) {
    Json required=Json::array();
    for(auto it=properties.begin();it!=properties.end();++it) required.push_back(it.key());
    return {{"type","object"},{"properties",properties},{"required",required},{"additionalProperties",false}};
}

std::string units(const std::string& type) {
    if(type=="arc") {
        std::string text="amp/mod A D R, glide and delay time in ms, semi in semitones, fine and detune in cents. "
                         "FX order index into (D drive, C chorus, E delay, R reverb):";
        for(const auto& order:arcOrders()) {
            text+=' ';
            for(int fx:order) text+="DCER"[fx];
        }
        return text;
    }
    if(type=="beatbox") return "Tune in semitones, pad gains linear, decay multiplier, drive normalized.";
    if(type=="wavetable" || type=="sampler") return "Envelope times in seconds, level linear.";
    if(type=="drumrack") return "Level linear.";
    if(type=="velocity") return "Linear scale and signed integer MIDI offset.";
    if(type=="arpeggiator") return "Rate is steps per whole note.";
    if(type=="analog") return "X splits in Hz, Speed in Hz, per-band Rate multipliers. Keep crossovers ascending.";
    if(type=="dyn") return "f1-f5 are ascending crossovers in Hz, band Attack and Release are multipliers.";
    if(type=="transient") return "Attack and Body in dB, Length and Release in ms.";
    if(type=="delay") return "Time in ms. When synced, select the nearest musical time at a 120 BPM reference.";
    if(type=="autopan") return "Phase and Offset in degrees.";
    if(type=="imager") return "Bass cutoff in Hz, 0 disables.";
    if(type=="crusher") return "Hold in samples.";
    if(type=="saturator") return "Stage levels in dB, splits and cuts in Hz.";
    if(type=="eq") return "Turn a band on before using it. Frequency in Hz, gain in dB.";
    return {};
}

// Build the context from a whitelist of native control definitions, never
// from serialised project objects, preset names, plug-in state or paths.
std::string context(const std::vector<DeviceState>& base) {
    std::string text=
        "Produce a single propose_edits call. Treat the listed rack as the current state including previous edits. "
        "Address the original one-based slot numbers, even for duplicates or after a move. "
        "Use each changed slot once in devices with only its modified controls, each once, in absolute numeric native values. "
        "Use devices=[] for reorder only. Preserve other settings, headroom and unrelated devices. "
        "Use order=[] unless explicitly moving effects. To move, give a full permutation of original slot numbers in new signal order. "
        "Move only adjacent groups of audio effects, never cross or move a fixed slot. "
        "Use no external devices, no code and no file operations. "
        "Controls are id:inclusive_min..max or zero-based choice lists. i means integer. "
        "Frequencies and modulation rates in Hz, dynamics times in ms, gains, thresholds, drive and output in dB "
        "unless specified otherwise. Mix is 0..1 and width 1 is unity.\n";
    std::set<std::string> described;
    for(size_t i=0;i<base.size();++i) {
        const auto& d=base[i];
        const auto native=createDevice(d.type);
        if(described.insert(d.type).second) {
            text+="\n"+d.type+" ("+deviceDisplayName(d.type)+") "+units(d.type)+"\n";
            for(const auto& p:native->params) if(editable(d.type,p)) {
                text+=p.id+":";
                if(!p.choices.empty()) text+=Json(p.choices).dump();
                else text+=num(p.minV)+".."+num(p.maxV)+(integral(d.type,p)?"i":"");
                if(d.type=="beatbox" && p.id.starts_with("gain")) text+="("+p.name+")";
                text+=" ";
            }
        }
        text+="\nSlot "+std::to_string(i+1)+" "+d.type+(isChainEffect(d.type)?" FX":" fixed")+" current: ";
        for(const auto& p:native->params) if(editable(d.type,p)) {
            const auto v=current(d,p);
            if(!std::isfinite(v)) throw std::invalid_argument("Invalid native control in edit snapshot");
            text+=p.id+"="+num(v)+" ";
        }
    }
    return text;
}

Json decode(const std::string& body) {
    check(!body.empty() && body.size()<=maxPayload && body.find('\0')==std::string::npos,"Invalid edit response.");
    std::vector<std::set<std::string>> objects;
    return Json::parse(body,[&](int depth,Json::parse_event_t event,Json& value) {
        using Event=Json::parse_event_t;
        if(depth>32) throw InvalidEdit{"Edit response nested too deeply."};
        if(event==Event::object_start) objects.emplace_back();
        if(event==Event::key && !objects.back().insert(value.get<std::string>()).second)
            throw InvalidEdit{"Ambiguous duplicate field in edit response."};
        if(event==Event::object_end) objects.pop_back();
        return true;
    });
}

void fields(const Json& obj,std::initializer_list<const char*> expected) {
    check(obj.is_object() && obj.size()==expected.size() &&
        std::all_of(expected.begin(),expected.end(),[&](auto key){return obj.contains(key);}),
        "Invalid edit fields.");
}

size_t slot(const Json& n,size_t count) {
    check(n.is_number_integer() && n>=1 && n<=count,"An edit referenced an invalid slot.");
    return n.get<size_t>()-1;
}

void reorder(const Json& order,AgentPlan& candidate) {
    const auto& devices=candidate.devices;
    check(order.is_array() && (order.empty() || order.size()==devices.size()),"Expected the complete slot order.");
    std::vector<bool> seen(devices.size());
    bool changed=false;
    for(size_t pos=0;pos<order.size();++pos) {
        const size_t src=slot(order[pos],devices.size());
        check(!seen[src],"Duplicate slot in the proposed order.");
        seen[src]=true;
        if(src!=pos) {
            changed=true;
            for(size_t k=std::min(src,pos);k<=std::max(src,pos);++k)
                check(isChainEffect(devices[k].type),"Effects cannot move across an instrument or MIDI processor.");
        }
        candidate.order.push_back(int(src));
    }
    if(!changed) candidate.order.clear();
}

AgentPlan evaluate(const Json& args,const std::vector<DeviceState>& base) {
    fields(args,{"devices","order"});
    const auto& devices=args.at("devices");
    check(devices.is_array() && devices.size()<=base.size(),"Invalid number of edited devices.");
    AgentPlan candidate;
    candidate.devices=base;
    candidate.edits.resize(base.size());
    reorder(args.at("order"),candidate);
    std::set<size_t> visited;
    size_t total=0;
    for(const auto& item:devices) {
        fields(item,{"slot","params"});
        const auto i=slot(item.at("slot"),base.size());
        check(visited.insert(i).second,"Duplicate slot in the proposed edits.");
        auto& state=candidate.devices[i];
        const auto native=createDevice(state.type);
        const auto& changes=item.at("params");
        check(changes.is_array() && !changes.empty() && changes.size()<=native->params.size(),"Invalid control list.");
        std::set<std::string> ids;
        for(const auto& edit:changes) {
            fields(edit,{"id","value"});
            const auto id=edit.at("id").get<std::string>();
            const auto* p=native->find(id);
            check(p && p->id==id && editable(state.type,*p),"Unknown or protected control on "+native->name+".");
            check(ids.insert(id).second,"Duplicate control in one slot.");
            const auto& value=edit.at("value");
            check(value.is_number(),"Expected a numeric control value.");
            const double v=value.get<double>();
            check(std::isfinite(v) && v>=std::min(double(p->minV),decimal(p->minV)) &&
                  v<=std::max(double(p->maxV),decimal(p->maxV)) &&
                  (!integral(state.type,*p) || std::trunc(v)==v),"Invalid value for "+native->name+" / "+p->name+".");
            const float prior=current(state,*p);
            check(std::isfinite(prior),"Invalid control in current rack.");
            if(prior==float(v)) continue;
            candidate.edits[i].push_back(id+"     "+display(*p,prior)+"   >   "+display(*p,float(v)));
            state.params[id]=float(v);
            ++total;
        }
    }
    check(total || !candidate.order.empty(),"No settings changed. Try a more specific request.");
    candidate.name=total==0?"Reorder effects":candidate.order.empty()?"Refine sound":"Refine and reorder";
    for(size_t i=0;i<base.size();++i) {
        const auto n=candidate.edits[i].size();
        const auto summary=n==0?"unchanged":std::to_string(n)+(n==1?" edit":" edits");
        candidate.details.push_back(deviceDisplayName(base[i].type)+" / "+summary);
    }
    return candidate;
}

// Small, audible but level-conscious local edits. Repeated previews build
// on the previous setting, respecting the device's native limits.
std::pair<std::string,float> exampleDelta(const DeviceState& d) {
    const auto& t=d.type;
    if(isLayerRack(t)) return {"macro1",.08f};
    if(t=="arc") return {"ampR",120};
    if(t=="beatbox") return {"snap",.08f};
    if(t=="drumrack") return {"tone",-.08f};
    if(t=="wavetable" || t=="sampler") return {"release",.08f};
    if(t=="chord") return {"mode",1};
    if(t=="arpeggiator") return {"rate",2};
    if(t=="velocity") return {"offset",-4};
    if(t=="analog") return {"midDrive",1};
    if(t=="tape") return {"memory",.08f};
    if(t=="saturator" || t=="clipper") return {"drive",.5f};
    if(t=="limiter") return {"ceiling",-.5f};
    if(t=="compressor" || t=="gate" || t=="dyn" || t=="deesser") return {"threshold",-1};
    if(t=="transient") return {"attack",-1};
    if(t=="utility" || t=="imager") return {"width",.06f};
    if(t=="crusher") return {"cutoff",-300};
    if(t=="autopan") return {"depth",.07f};
    if(t=="eq") return {"gain3",-.8f};
    if(t=="filter") return {"cutoff",-80};
    if(t=="analyzer") return {"gain",-.5f};
    if(t=="tuner") return {"floor",-3.f};
    return {"mix",.04f};
}
} // namespace

std::string editRequest(const std::string& prompt,const std::vector<DeviceState>& base,const std::string& model) {
    if(!eligible(base) || prompt.size()>32768) throw std::invalid_argument("Invalid rack edit request");
    const auto change=objectSchema({{"id",{{"type","string"}}},{"value",{{"type","number"}}}});
    const Json ordinal={{"type","integer"},{"minimum",1},{"maximum",base.size()}};
    const auto item=objectSchema({{"slot",ordinal},{"params",{{"type","array"},{"items",change},{"minItems",1}}}});
    const auto args=objectSchema({{"devices",{{"type","array"},{"items",item},{"maxItems",base.size()}}},
                                 {"order",{{"type","array"},{"items",ordinal},{"maxItems",base.size()}}}});
    const Json tool={{"type","function"},{"name",toolName},{"strict",true},{"parameters",args},
                     {"description","Preview native control changes and optional effects reordering."}};
    const auto body=Json{{"model",model},{"store",false},{"input",prompt},{"instructions",context(base)},
                         {"parallel_tool_calls",false},{"tools",Json::array({tool})},
                         {"tool_choice",{{"type","function"},{"name",toolName}}}}.dump();
    if(body.size()>maxPayload) throw std::length_error("Rack edit request is too large");
    return body;
}

bool parseEditResponse(const std::string& body,const std::vector<DeviceState>& base,AgentPlan& plan,std::string& error) {
    error.clear();
    try {
        check(eligible(base),"Select one to 32 native devices.");
        const auto response=decode(body);
        check(response.is_object() && (!response.contains("error") || response.at("error").is_null()) &&
              response.at("status")=="completed","The edit request did not complete.");
        const auto& output=response.at("output");
        check(output.is_array(),"Invalid model output.");
        const Json* call=nullptr;
        for(const auto& entry:output) {
            const auto& kind=entry.at("type");
            if(kind=="reasoning") continue;
            check(!call && kind=="function_call" && entry.at("name")==toolName &&
                  (!entry.contains("status") || entry.at("status")=="completed"),
                  "Expected one completed native edit proposal.");
            call=&entry;
        }
        check(call!=nullptr,"The model returned no edits.");
        plan=evaluate(decode(call->at("arguments").get<std::string>()),base);
        return true;
    } catch(const InvalidEdit& e) {
        error=e.message;
    } catch(const Json::exception&) {
        error="Malformed response or edit arguments.";
    }
    plan={};
    return false;
}

AgentPlan editExample(const std::vector<DeviceState>& base) {
    if(!eligible(base)) return {};
    Json changes=Json::array();
    for(size_t i=0;i<base.size();++i) {
        const auto& d=base[i];
        const auto native=createDevice(d.type);
        auto [id,delta]=exampleDelta(d);
        const auto* control=native->find(id);
        if(!control) return {};
        const float prior=current(d,*control);
        if(!std::isfinite(prior)) return {};
        float value=std::clamp(prior+delta,control->minV,control->maxV);
        if(value==prior) value=std::clamp(prior-delta,control->minV,control->maxV);
        if(integral(d.type,*control)) value=std::round(value);
        const Json edit={{"id",id},{"value",value}};
        changes.push_back({{"slot",i+1},{"params",Json::array({edit})}});
    }
    try {return evaluate({{"devices",changes},{"order",Json::array()}},base);}
    catch(const InvalidEdit&) {return {};}
}
} // namespace ghovlz
