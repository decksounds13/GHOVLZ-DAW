#include "ui/AgentPlan.h"
#include "dsp/Arc.h"
#include "dsp/Chains.h"
#include "dsp/Devices.h"
#include "dsp/Presets.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <set>
#include <stdexcept>

namespace ghovlz {
namespace {
using Json=nlohmann::json;
constexpr auto toolName="propose_sound";
constexpr size_t maxEffects=6;

bool allowed(const std::string& type,bool synth) {
    return synth ? type=="arc" : isChainEffect(type);
}

// Present float limits in the shortest decimal spelling that round-trips.
// For instance, a 0.1 minimum must accept a JSON value of 0.1.
std::string compact(float v) {
    char buf[48];
    auto r=std::to_chars(buf,buf+sizeof buf,v);
    return {buf,r.ptr};
}
double decimal(float v) {
    const auto text=compact(v);
    double number=v;
    std::from_chars(text.data(),text.data()+text.size(),number);
    return number;
}

Json strictObject(const Json& properties) {
    Json keys=Json::array();
    for(auto it=properties.begin();it!=properties.end();++it) keys.push_back(it.key());
    return {{"type","object"},{"properties",properties},{"required",keys},{"additionalProperties",false}};
}

std::string describe(const std::string& type) {
    const auto device=createDevice(type);
    Json names=Json::array();
    for(const auto& preset:factoryPresets(type)) names.push_back(preset.name);
    std::string text="\n"+type+" ("+deviceDisplayName(type)+") presets="+names.dump()+"\n";
    for(const auto& p:device->params) {
        text+=p.id+":";
        if(!p.choices.empty()) text+=Json(p.choices).dump();
        else {
            text+=compact(p.minV)+".."+compact(p.maxV);
            if(p.steps()>0) text+="i";
        }
        text+=" ";
    }
    return text;
}

// Reject ambiguous JSON instead of allowing a later duplicate key to
// silently replace the first. Bound depth before descending into children.
struct InvalidPayload {};
Json decode(const std::string& raw) {
    if(raw.empty() || raw.size()>1024*1024 || raw.find('\0')!=std::string::npos) throw InvalidPayload{};
    std::vector<std::set<std::string>> objects;
    return Json::parse(raw,[&](int depth,Json::parse_event_t event,Json& value) {
        if(depth>32) throw InvalidPayload{};
        using Event=Json::parse_event_t;
        if(event==Event::object_start) objects.emplace_back();
        if(event==Event::key && !objects.back().insert(value.get<std::string>()).second)
            throw InvalidPayload{};
        if(event==Event::object_end) objects.pop_back();
        return true;
    });
}

void require(bool ok,const std::string& message) {
    if(!ok) throw std::runtime_error(message);
}
void fields(const Json& obj,std::initializer_list<const char*> keys) {
    require(obj.is_object() && obj.size()==keys.size() &&
            std::all_of(keys.begin(),keys.end(),[&](auto key){return obj.contains(key);}),
            "Unexpected or missing sound proposal fields.");
}

void addDevice(const Json& item,bool synth,AgentPlan& candidate) {
    fields(item,{"type","preset","params"});
    DeviceState state;
    state.type=item.at("type").get<std::string>();
    require(allowed(state.type,synth),synth ? "Expected one ARC instrument." : "Only native audio effects are allowed.");
    const auto native=createDevice(state.type);
    require(bool(native),"The proposed device is unavailable.");
    state.name=deviceDisplayName(state.type);
    const auto preset=item.at("preset").get<std::string>();
    if(preset.empty()) {
        for(const auto& p:native->params) state.params.emplace(p.id,p.target.load());
    } else {
        const auto& bank=factoryPresets(state.type);
        const auto found=std::find_if(bank.begin(),bank.end(),[&](const auto& entry){return entry.name==preset;});
        require(found!=bank.end(),"Unknown factory preset for "+state.name+".");
        state.params=found->params;
    }
    const auto& changes=item.at("params");
    require(changes.is_array() && changes.size()<=native->params.size(),"Invalid edit list for "+state.name+".");
    std::set<std::string> edited;
    auto& labels=candidate.edits.emplace_back();
    for(const auto& change:changes) {
        fields(change,{"id","value"});
        const auto id=change.at("id").get<std::string>();
        const auto* p=native->find(id);
        // Device::find also accepts C strings. Verify the entire JSON string.
        require(p && p->id==id,"Unknown control for "+state.name+".");
        require(edited.insert(id).second,"Duplicate edit for "+state.name+" / "+p->name+".");
        const auto& value=change.at("value");
        require(value.is_number(),"A numeric control value is required.");
        const double v=value.get<double>();
        require(std::isfinite(v) && v>=std::min(double(p->minV),decimal(p->minV)) &&
                v<=std::max(double(p->maxV),decimal(p->maxV)) &&
                (p->steps()==0 || std::trunc(v)==v),
                "Invalid value for "+state.name+" / "+p->name+".");
        auto describeValue=[&](float n) {
            if(!p->choices.empty() && n>=0 && n<float(p->choices.size())) return p->choices[int(n)];
            return compact(n);
        };
        labels.push_back(id+"     "+describeValue(state.params.at(id))+"   >   "+describeValue(float(v)));
        state.params.at(id)=float(v);
    }
    candidate.details.push_back(state.name+" / "+(preset.empty()?"Default":preset)+" / "+
                                std::to_string(edited.size())+(edited.size()==1?" edit":" edits"));
    candidate.devices.push_back(std::move(state));
}
} // namespace

std::string agentRequest(const std::string& prompt,bool synth,const std::string& model) {
    std::string instructions=synth ?
        "Design exactly one ARC synth patch. Keep the output musical and leave headroom. "
        "ARC envelope A,D,R and delay times are ms. FX order is an index into these permutations "
        "(D drive, C chorus, E delay, R reverb): " :
        "Design a chain of 1 to 6 native audio effects, in signal order. Leave headroom and keep detector listen off. ";
    if(synth) {
        for(const auto& order:arcOrders()) {
            for(int fx:order) instructions+="DCER"[fx];
            instructions+=" ";
        }
    }
    instructions+="Call propose_sound once. Give it a short, single-line display name. "
        "Use exact type IDs and factory preset names, or an empty preset string for native defaults. "
        "Provide only changed controls in params, each ID once. Use [] for no changes. "
        "Values are numbers in native units, a..b is inclusive, i means integer, and lists are zero-based choice indices. "
        "Use only this catalog. Never provide paths, code or external plug-ins.\n";
    Json types=Json::array();
    for(const auto& type:nativeDeviceTypes()) if(allowed(type,synth)) {
        types.push_back(type);
        instructions+=describe(type);
    }
    const Json text={{"type","string"}};
    const auto edit=strictObject({{"id",text},{"value",{{"type","number"}}}});
    const auto device=strictObject({{"type",{{"type","string"},{"enum",types}}},{"preset",text},
                                    {"params",{{"type","array"},{"items",edit}}}});
    const auto schema=strictObject({{"name",text},{"devices",{{"type","array"},{"items",device},
                                      {"minItems",1},{"maxItems",synth ? 1u : maxEffects}}}});
    const Json tool={{"type","function"},{"name",toolName},{"description","Preview a native sound design."},
                     {"strict",true},{"parameters",schema}};
    return Json{{"model",model},{"store",false},{"input",prompt},{"instructions",instructions},
                {"parallel_tool_calls",false},{"tools",Json::array({tool})},
                {"tool_choice",{{"type","function"},{"name",toolName}}}}.dump();
}

bool parseAgentResponse(const std::string& body,bool synth,AgentPlan& plan,std::string& error) {
    plan={};
    error.clear();
    try {
        const auto response=decode(body);
        require(response.is_object() && (!response.contains("error") || response.at("error").is_null()) &&
                (!response.contains("status") || response.at("status")=="completed"),
                "The model did not complete a sound proposal.");
        const auto& output=response.at("output");
        require(output.is_array(),"Invalid model output.");
        const Json* call=nullptr;
        for(const auto& entry:output) {
            const auto& type=entry.at("type");
            if(type=="reasoning") continue;
            require(!call && type=="function_call" && entry.at("name")==toolName &&
                    (!entry.contains("status") || entry.at("status")=="completed"),
                    "Expected exactly one completed propose_sound call.");
            call=&entry;
        }
        require(call!=nullptr,"No sound proposal was returned.");
        const auto args=decode(call->at("arguments").get<std::string>());
        fields(args,{"name","devices"});
        AgentPlan candidate;
        candidate.name=args.at("name").get<std::string>();
        require(candidate.name.size()<=240 && candidate.name.find_first_not_of(' ')!=std::string::npos &&
                std::none_of(candidate.name.begin(),candidate.name.end(),[](unsigned char c){return c<32 || c==127;}),
                "The sound needs a short single-line name.");
        const auto& devices=args.at("devices");
        require(devices.is_array() && !devices.empty() && devices.size()<=(synth ? 1u : maxEffects),
                synth ? "Expected one ARC instrument." : "Expected one to six native effects.");
        for(const auto& item:devices) addDevice(item,synth,candidate);
        plan=std::move(candidate);
        return true;
    } catch(const std::runtime_error& e) {
        error=e.what();
    } catch(const InvalidPayload&) {
        error="Invalid or ambiguous sound proposal.";
    } catch(const Json::exception&) {
        error="Malformed model response or tool arguments.";
    }
    return false;
}
} // namespace ghovlz
