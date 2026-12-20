#include "ui/MidiPlan.h"
#include "engine/Transcribe.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <stdexcept>

namespace ghovlz {
namespace {
using Json=nlohmann::json;
// 96 PPQ represents straight, dotted and triplet rhythms without float
// rounding in the tool arguments. Project notes are always in quarters.
constexpr int ppq=96, maxNotes=512;
constexpr auto tool="propose_midi";

int barTicks(const MidiSpec& s) {
    if(!std::isfinite(s.bpm) || s.bpm<1 || s.bpm>999 ||
       s.numerator<1 || s.numerator>32 || s.denominator<1 || s.denominator>32 ||
       (s.denominator&(s.denominator-1)) ||
       (s.bars!=1 && s.bars!=2 && s.bars!=4 && s.bars!=8)) return 0;
    return s.numerator*4*ppq/s.denominator;
}

bool validName(const std::string& name) {
    return name.size()<=128 && name.find_first_not_of(' ')!=std::string::npos &&
           std::none_of(name.begin(),name.end(),[](unsigned char c){return c<32 || c==127;});
}
bool earlier(const Note& a,const Note& b) {
    return a.startQ==b.startQ?a.pitch<b.pitch:a.startQ<b.startQ;
}
bool allowedPitch(int pitch,bool drums) {
    return pitch>=0 && pitch<128 &&
           (!drums || std::find(gmMap.begin(),gmMap.end(),pitch)!=gmMap.end());
}

void require(bool ok,const char* message) {
    if(!ok) throw std::runtime_error(message);
}
Json decode(const std::string& raw) {
    require(!raw.empty() && raw.size()<=1024*1024 && raw.find('\0')==std::string::npos,
            "Invalid MIDI response size or encoding.");
    std::vector<std::set<std::string>> keys;
    return Json::parse(raw,[&](int depth,Json::parse_event_t event,Json& value) {
        using Event=Json::parse_event_t;
        require(depth<=32,"MIDI response is too deeply nested.");
        if(event==Event::object_start) keys.emplace_back();
        if(event==Event::key)
            require(keys.back().insert(value.get<std::string>()).second,"Duplicate field in MIDI response.");
        if(event==Event::object_end) keys.pop_back();
        return true;
    });
}

int integer(const Json& value,int lo,int hi) {
    require(value.is_number(),"Expected a numeric MIDI value.");
    const double v=value.get<double>();
    require(std::isfinite(v) && v>=lo && v<=hi && std::trunc(v)==v,
            "MIDI note outside the clip, grid, pitch or velocity range.");
    return int(v);
}

Json number(int lo,int hi) {
    return {{"type","integer"},{"minimum",lo},{"maximum",hi}};
}
Json strictObject(const Json& properties) {
    Json required=Json::array();
    for(auto it=properties.begin();it!=properties.end();++it) required.push_back(it.key());
    return {{"type","object"},{"properties",properties},{"required",required},{"additionalProperties",false}};
}

} // namespace

bool validMidiPlan(const MidiPlan& plan,const MidiSpec& spec) {
    const int bar=barTicks(spec);
    if(!bar || !std::isfinite(plan.lengthQ) || plan.lengthQ!=bar*spec.bars/double(ppq) ||
       !validName(plan.name) || plan.notes.empty() || plan.notes.size()>maxNotes) return false;
    std::array<int,128> ends{};
    double prior=0;
    for(const auto& n:plan.notes) {
        if(!std::isfinite(n.startQ) || !std::isfinite(n.lengthQ) || !std::isfinite(n.velocity) ||
           n.startQ<prior || n.startQ>=plan.lengthQ || n.lengthQ<=0 || n.lengthQ>plan.lengthQ ||
           n.velocity<1.f/127 || n.velocity>1 || !allowedPitch(n.pitch,spec.drums)) return false;
        const double start=n.startQ*ppq, length=n.lengthQ*ppq;
        if(std::abs(start-std::round(start))>1e-7 || std::abs(length-std::round(length))>1e-7) return false;
        const int tick=int(std::round(start)), duration=int(std::round(length));
        if(duration<1 || tick<ends[n.pitch] || tick+duration>bar*spec.bars) return false;
        ends[n.pitch]=tick+duration;
        prior=n.startQ;
    }
    return true;
}

std::string midiRequest(const std::string& prompt,const MidiSpec& spec,const MidiPlan& previous,const std::string& model) {
    const int bar=barTicks(spec);
    require(bar>0,"Choose a supported tempo, meter and bar count.");
    const int total=bar*spec.bars;
    std::string instructions="Compose an original "+std::to_string(spec.bars)+" bar "+
        (spec.drums?"drum part":"pitched MIDI part")+" in "+
        std::to_string(spec.numerator)+"/"+std::to_string(spec.denominator)+" at "+Json(spec.bpm).dump()+
        " BPM. Call propose_midi exactly once with the full clip and a short single-line title. "
        "Use integer ticks from clip start, 96 ticks per quarter, 48 per eighth, 24 per sixteenth, "
        "32 per eighth-note triplet. One bar is "+std::to_string(bar)+" ticks. The clip ends at tick "+
        std::to_string(total)+". Start at 0 or later. Each start plus duration must fit inside the clip. "
        "Use velocity 1 to 127. Write every bar explicitly, with phrasing, velocity accents and variation. "
        "Leave rests as gaps. Chords can share a start. Do not overlap notes of the same pitch. "
        "Use at most 512 notes. Return only MIDI notes, no file operations or project edits. ";
    Json pitch=number(0,127);
    if(spec.drums) {
        pitch={{"type","integer"},{"enum",gmMap}};
        instructions+="Use only these native drum keys. ";
        for(size_t i=0;i<gmMap.size();++i)
            instructions+=std::to_string(gmMap[i])+"="+std::string(drumNames[i])+". ";
        instructions+="Give each hit a short gate, usually 6 to 12 ticks.";
    } else instructions+="Middle C is pitch 60.";
    if(validMidiPlan(previous,spec)) {
        Json notes=Json::array();
        for(const auto& n:previous.notes)
            notes.push_back({{"start",std::lround(n.startQ*ppq)},{"duration",std::lround(n.lengthQ*ppq)},
                             {"pitch",n.pitch},{"velocity",std::lround(n.velocity*127)}});
        instructions+="\nRevise the prior preview below according to the user. Preserve everything unaffected. "
            "Return the entire revised clip. Prior preview notes:\n"+notes.dump();
    }
    const auto note=strictObject({{"start",number(0,total-1)},{"duration",number(1,total)},
                                  {"pitch",pitch},{"velocity",number(1,127)}});
    const auto params=strictObject({{"name",{{"type","string"}}},
        {"notes",{{"type","array"},{"minItems",1},{"maxItems",maxNotes},{"items",note}}}});
    const Json function={{"type","function"},{"name",tool},{"strict",true},
                         {"description","Propose one complete MIDI clip for review."},{"parameters",params}};
    return Json{{"model",model},{"store",false},{"input",prompt},{"instructions",instructions},
                {"tools",Json::array({function})},{"tool_choice",{{"type","function"},{"name",tool}}},
                {"parallel_tool_calls",false}}.dump();
}

bool parseMidiResponse(const std::string& body,const MidiSpec& spec,MidiPlan& plan,std::string& error) {
    plan={};error.clear();
    try {
        const int bar=barTicks(spec);
        require(bar>0,"Choose a supported tempo, meter and bar count.");
        const int total=bar*spec.bars;
        const auto response=decode(body);
        require(response.is_object() && (!response.contains("error") || response.at("error").is_null()) &&
                (!response.contains("status") || response.at("status")=="completed"),
                "The MIDI response was incomplete. Try fewer bars.");
        const auto& output=response.at("output");
        require(output.is_array(),"Invalid MIDI response.");
        const Json* call=nullptr;
        for(const auto& entry:output) {
            const auto& type=entry.at("type");
            if(type=="reasoning") continue;
            require(!call && type=="function_call" && entry.at("name")==tool &&
                    (!entry.contains("status") || entry.at("status")=="completed"),
                    "Expected one completed MIDI proposal.");
            call=&entry;
        }
        require(call!=nullptr,"No MIDI proposal returned.");
        const auto args=decode(call->at("arguments").get<std::string>());
        require(args.is_object() && args.size()==2,"Unexpected MIDI clip fields.");
        const auto& notes=args.at("notes");
        require(notes.is_array() && !notes.empty() && notes.size()<=maxNotes,"Use 1 to 512 notes per clip.");
        MidiPlan candidate{args.at("name").get<std::string>(),total/double(ppq),{}};
        require(validName(candidate.name),"Use a short single-line MIDI clip name.");
        for(const auto& n:notes) {
            require(n.is_object() && n.size()==4,"Unexpected MIDI note fields.");
            const int start=integer(n.at("start"),0,total-1);
            const int duration=integer(n.at("duration"),1,total-start);
            const int pitch=integer(n.at("pitch"),0,127);
            const int velocity=integer(n.at("velocity"),1,127);
            require(allowedPitch(pitch,spec.drums),"The proposed pitch has no Drum Machine pad.");
            candidate.notes.push_back({start/double(ppq),duration/double(ppq),pitch,velocity/127.f});
        }
        std::sort(candidate.notes.begin(),candidate.notes.end(),earlier);
        require(validMidiPlan(candidate,spec),"Overlapping notes on the same pitch. Request shorter gates.");
        plan=std::move(candidate);
        return true;
    } catch(const std::runtime_error& e) {
        error=e.what();
    } catch(const Json::exception&) {
        error="Malformed MIDI response or tool arguments.";
    }
    return false;
}

MidiPlan midiExample(const MidiSpec& spec) {
    const int bar=barTicks(spec);
    if(!bar) return {};
    MidiPlan plan{spec.drums?"Backbeat and tom fill":"D minor afterglow",bar*spec.bars/double(ppq),{}};
    // Adapt to compound meters and retain the same phrase contour in odd
    // meters. Split a short bar into at least eight cells, never zero ticks.
    const bool compound=spec.denominator==8 && spec.numerator%3==0;
    const int steps=std::clamp(spec.numerator*(compound?2:4),8,24);
    for(int b=0;b<spec.bars;++b) {
        const int base=b*bar;
        auto hit=[&](int step,int pad,int velocity) {
            const int tick=step*bar/steps;
            const int gate=std::max(1,std::min(12,bar/steps/2));
            plan.notes.push_back({(base+tick)/double(ppq),gate/double(ppq),gmMap[pad],velocity/127.f});
        };
        if(spec.drums) {
            const bool last=b==spec.bars-1;
            const int fill=steps-std::min(4,steps/3);
            const int beat=compound?6:4;
            for(int i=0;i<steps;++i) {
                if(last && i>=fill) {
                    const int j=i-fill;
                    hit(i,j==0?1:i==steps-1?5:4,85+j*11);
                    continue;
                }
                if(i==0 && b%4==0) hit(i,6,108);
                else if(i%2==0)
                    hit(i,i==steps-2?3:b%4==2?7:2,i%beat==0?85:64+(i*3+b)%10);
                if(i%(beat*2)==0 || i==beat+3 || (b%2 && i==steps-3)) hit(i,0,i?102:117);
                if(i%(beat*2)==beat) hit(i,1,111);
            }
        } else {
            constexpr int phrase[4][7]={{62,65,69,72,69,65,64},{58,62,65,69,65,62,60},
                                        {53,60,65,69,67,65,60},{60,64,67,70,67,64,62}};
            constexpr int start[]={0,3,5,7,10,12,14};
            constexpr int accent[]={103,78,92,106,84,89,74};
            for(int i=0;i<7;++i) {
                const int tick=start[i]*bar/16;
                const int next=(i<6?start[i+1]:16)*bar/16;
                const int gate=std::max(1,(next-tick)*4/5);
                const int pitch=i==6 && b==spec.bars-1?62:phrase[b%4][i];
                plan.notes.push_back({(base+tick)/double(ppq),gate/double(ppq),pitch,accent[i]/127.f});
            }
        }
    }
    std::sort(plan.notes.begin(),plan.notes.end(),earlier);
    return plan;
}
} // namespace ghovlz
