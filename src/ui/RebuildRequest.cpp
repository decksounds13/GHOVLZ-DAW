#include "ui/AssistantWork.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace ghovlz {
namespace {
using Json=nlohmann::json;
constexpr int ticks=96, shown=256, maxEdits=96;
constexpr auto tool="rebuild_mix";
void check(bool condition) {if(!condition) throw std::invalid_argument("Invalid rebuild");}
Json decode(const std::string& text) {
    check(text.size()<=1024*1024 && text.find('\0')==std::string::npos);
    std::vector<std::set<std::string>> keys;
    return Json::parse(text,[&](int depth,Json::parse_event_t event,Json& value){
        using Event=Json::parse_event_t;
        check(depth<=32);
        if(event==Event::object_start) keys.emplace_back();
        if(event==Event::key) check(!keys.empty() && keys.back().insert(value.get<std::string>()).second);
        if(event==Event::object_end) keys.pop_back();
        return true;
    });
}
Json strict(const Json& props) {
    Json keys=Json::array();
    for(auto it=props.begin();it!=props.end();++it) keys.push_back(it.key());
    return {{"type","object"},{"required",keys},{"properties",props},{"additionalProperties",false}};
}
Json integer(int lo,int hi) {return {{"type","integer"},{"minimum",lo},{"maximum",hi}};}
int number(const Json& value,int lo,int hi) {
    check(value.is_number_integer());
    const double v=value.get<double>();check(v>=lo && v<=hi);return int(v);
}
int endTick(const RebuildInput& in) {
    check(in.lengthQ>0 && in.lengthQ<10000000 && std::isfinite(in.bpm));
    return std::max(1,int(std::ceil(in.lengthQ*ticks)));
}
Json settings(const RebuildRecipe& r) {
    return {{"kit",r.kit},{"bass",r.bass},{"lead",r.lead},{"sub",r.sub},{"fourFloor",r.fourFloor},
        {"backbeat",r.backbeat},{"quantize",std::lround(r.quantize*100)},{"movement",std::lround(r.movement*100)},
        {"drumsDb",std::lround(r.drumsDb)},{"bassDb",std::lround(r.bassDb)},{"leadDb",std::lround(r.leadDb)}};
}
RebuildRecipe recipe(const Json& args) {
    check(args.is_object() && args.size()==12);
    auto preset=[&](int part,const char* key){
        auto choices=rebuildPresets(part);
        auto name=args.at(key).get<std::string>();
        check(std::find(choices.begin(),choices.end(),name)!=choices.end());
        return name;
    };
    RebuildRecipe r;
    r.kit=preset(0,"kit");r.bass=preset(1,"bass");r.lead=preset(2,"lead");
    r.sub=args.at("sub").get<bool>();r.fourFloor=args.at("fourFloor").get<bool>();
    r.backbeat=args.at("backbeat").get<bool>();
    r.movement=number(args.at("movement"),0,100)*.01f;
    r.quantize=number(args.at("quantize"),0,100)*.01f;
    r.drumsDb=float(number(args.at("drumsDb"),-36,0));
    r.bassDb=float(number(args.at("bassDb"),-36,0));
    r.leadDb=float(number(args.at("leadDb"),-36,0));
    return r;
}
void revise(RebuildTake& take,const Json& ops) {
    check(ops.is_array() && ops.size()<=maxEdits);
    auto& in=take.input;
    const int end=endTick(in);
    std::array<std::set<int>,3> changed;
    std::array<std::vector<Note>,3> add;
    std::set<int> pads;
    for(auto& n:in.notes[0]) pads.insert(n.pitch);
    for(auto& op:ops) {
        check(op.is_object() && op.size()==6);
        const int part=number(op.at("part"),0,2);
        auto& notes=in.notes[part];check(!notes.empty());
        const int index=number(op.at("index"),-1,std::min(shown,int(notes.size()))-1);
        const int start=number(op.at("start"),0,end-1), duration=number(op.at("duration"),1,end);
        const int pitch=number(op.at("pitch"),0,127), velocity=number(op.at("velocity"),0,127);
        check(start+duration<=end && (part!=0 || pads.count(pitch)!=0));
        Note n{start/double(ticks),duration/double(ticks),pitch,velocity/127.f};
        n.lengthQ=std::min(n.lengthQ,in.lengthQ-n.startQ);
        if(index<0) {check(velocity>0);add[part].push_back(n);}
        else {check(changed[part].insert(index).second);notes[index]=n;}
    }
    for(int i=0;i<3;++i) {
        auto& notes=in.notes[i];
        if(notes.empty()) continue;
        std::erase_if(notes,[](const Note& n){return n.velocity==0;});
        notes.insert(notes.end(),add[i].begin(),add[i].end());check(!notes.empty());
        std::stable_sort(notes.begin(),notes.end(),[](auto& a,auto& b){return a.startQ<b.startQ;});
    }
    take.edits=int(ops.size());
}
} // namespace

std::string rebuildRequest(const SoundJob& job,const std::string& model) {
    check(bool(job.take));
    const auto& in=job.take->input;
    const int end=endTick(in);
    const Json boolean={{"type","boolean"}};
    auto choices=[](int part){return Json{{"type","string"},{"enum",rebuildPresets(part)}};};
    auto edit=strict({{"part",integer(0,2)},{"index",integer(-1,shown-1)},{"start",integer(0,end-1)},
        {"duration",integer(1,end)},{"pitch",integer(0,127)},{"velocity",integer(0,127)}});
    auto params=strict({{"kit",choices(0)},{"bass",choices(1)},{"lead",choices(2)},{"sub",boolean},
        {"fourFloor",boolean},{"backbeat",boolean},{"quantize",integer(0,100)},{"movement",integer(0,100)},
        {"drumsDb",integer(-36,0)},{"bassDb",integer(-36,0)},{"leadDb",integer(-36,0)},
        {"edits",{{"type","array"},{"items",edit},{"maxItems",maxEdits}}}});
    Json context={{"bpm",in.bpm},{"meter",{in.numerator,in.denominator}},{"ticks",end},
                  {"pads",in.map},{"current",settings(job.take->recipe)},{"parts",Json::array()}};
    for(auto& notes:in.notes) {
        auto rows=Json::array();
        for(int i=0;i<std::min(shown,int(notes.size()));++i) {
            auto& n=notes[i];
            int t=std::clamp(int(std::round(n.startQ*ticks)),0,end-1);
            rows.push_back({t,std::clamp(int(std::round(n.lengthQ*ticks)),1,end-t),n.pitch,
                std::clamp(int(std::round(n.velocity*127)),1,127)});
        }
        context["parts"].push_back({{"count",notes.size()},{"notes",rows}});
    }
    std::string instructions=
        "Arrange a transcription for a DAW. You receive numeric MIDI only. Keep the source recognizable. "
        "Choose native sounds, track gains, and correction settings. Preserve unaffected settings on follow-ups. "
        "fourFloor restores quarter kicks, backbeat repairs snares, quantize and synth movement are percentages. "
        "Prefer false for both rhythmic repairs outside straight dance grooves. sub doubles bass. "
        "In parts 0 drums, 1 bass, 2 lead, each list shows at most the first 256 notes as "
        "[start,duration,pitch,velocity] at 96 ticks per quarter. Pads are kick, snare, closed hat, open hat, "
        "rack tom, floor tom, crash, ride. Use only detected pad pitches. Return edits [] unless requested or clear "
        "errors. For a targeted correction, replace one listed note by zero-based index, use velocity 0 to remove "
        "or index -1 to add. Never edit the same index twice, empty a part or edit missing parts. End within ticks. "
        "These edits precede the rhythmic repairs. Current transcription and settings:\n"+context.dump();
    Json function={{"type","function"},{"name",tool},{"strict",true},
                   {"description","Propose a multitrack arrangement for review."},{"parameters",params}};
    return Json{{"model",model},{"store",false},{"input",job.text},{"instructions",instructions},
                {"tools",Json::array({function})},{"tool_choice",{{"type","function"},{"name",tool}}},
                {"parallel_tool_calls",false}}.dump();
}

SoundReply rebuildReply(const SoundJob& job,const std::string& response,bool offline) {
    SoundReply reply;reply.revision=job.revision;
    try {
        check(bool(job.take));
        auto next=std::make_shared<RebuildTake>();
        next->input=job.take->input;
        next->recipe=job.take->recipe;
        if(offline) {
            if(!job.take->plan.tracks.empty()) {
                auto& r=next->recipe;
                const bool natural=r.quantize>.2f;
                r.quantize=natural?0.f:.75f;r.movement=natural?.18f:.8f;
                r.fourFloor=r.backbeat=!natural && next->input.numerator==4 && next->input.denominator==4;
                r.sub=!natural;
            }
        } else {
            auto api=decode(response);
            check(api.is_object() && (!api.contains("error") || api.at("error").is_null()) &&
                  (!api.contains("status") || api.at("status")=="completed"));
            const auto& items=api.at("output");check(items.is_array());
            const Json* call=nullptr;
            for(auto& obj:items) {
                if(obj.at("type")=="reasoning") continue;
                check(!call && obj.at("type")=="function_call" && obj.at("name")==tool &&
                      (!obj.contains("status") || obj.at("status")=="completed"));
                call=&obj;
            }
            check(call!=nullptr);
            auto args=decode(call->at("arguments").get<std::string>());
            next->recipe=recipe(args);
            revise(*next,args.at("edits"));
        }
        next->plan=makeRebuild(next->input,next->recipe);
        check(!next->plan.tracks.empty());
        reply.take=std::move(next);
    } catch(...) {reply.error="Could not validate this rebuild. Try fewer edits or a shorter section.";}
    return reply;
}
} // namespace ghovlz
