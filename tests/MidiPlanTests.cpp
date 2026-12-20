#include "ui/MidiPlan.h"
#include "engine/Transcribe.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace ghovlz;
namespace {
using Json=nlohmann::json;
Json noteAt(int tick,int gate,int pitch=60,int velocity=100) {
    return {{"start",tick},{"duration",gate},{"pitch",pitch},{"velocity",velocity}};
}
Json proposal(const Json& notes) {
    const Json args={{"name","Lesson"},{"notes",notes}};
    Json call={{"type","function_call"},{"name","propose_midi"},{"arguments",args.dump()},{"status","completed"}};
    return {{"status","completed"},{"error",nullptr},{"output",Json::array({{{"type","reasoning"}},call})}};
}
void reject(const std::string& raw,const MidiSpec& spec={}) {
    MidiPlan old=midiExample(spec);
    std::string error;
    REQUIRE_FALSE(parseMidiResponse(raw,spec,old,error));
    CHECK_FALSE(error.empty());
    CHECK(old.notes.empty());
    CHECK(old.name.empty());
}
}

TEST_CASE("MIDI request encodes meter, native drum map and only the previous notes", "[assistant21]") {
    MidiSpec spec{87.5,6,8,2,true};
    auto clip=midiExample(spec);
    clip.name="Local clip name";
    const auto request=Json::parse(midiRequest("More ghost notes",spec,clip,"local-fixture"));
    CHECK(request.at("input")=="More ghost notes");
    CHECK(request.at("store")==false);
    CHECK(request.at("parallel_tool_calls")==false);
    CHECK(request.at("tool_choice").at("name")=="propose_midi");
    const auto& tool=request.at("tools").at(0);
    CHECK(tool.at("strict")==true);
    const auto& schema=tool.at("parameters");
    CHECK(schema.at("additionalProperties")==false);
    const auto& note=schema.at("properties").at("notes").at("items");
    CHECK(note.at("additionalProperties")==false);
    CHECK(note.at("required").size()==4);
    CHECK(note.at("properties").at("pitch").at("enum")==Json(gmMap));
    CHECK(note.at("properties").at("start").at("maximum")==575);
    const auto instructions=request.at("instructions").get<std::string>();
    CHECK(instructions.find("6/8")!=std::string::npos);
    CHECK(instructions.find("87.5")!=std::string::npos);
    CHECK(instructions.find("Local clip name")==std::string::npos);
    CHECK(instructions.find("\"velocity\":117")!=std::string::npos);
    CHECK(midiRequest("new clip",spec,{},"fixture").find("Prior preview notes")==std::string::npos);
}

TEST_CASE("Generated chords and drum hits retain timing, velocity, rests and adjacent gates","[assistant21]") {
    MidiSpec spec{104,3,4,1,false};
    auto response=proposal(Json::array({noteAt(240,48,60,127),noteAt(32,32,64),noteAt(32,208,60,1)}));
    MidiPlan plan;
    std::string error="stale";
    REQUIRE(parseMidiResponse(response.dump(),spec,plan,error));
    REQUIRE(validMidiPlan(plan,spec));
    CHECK(error.empty());
    CHECK(plan.lengthQ==3);
    REQUIRE(plan.notes.size()==3);
    CHECK(plan.notes[0].pitch==60);
    CHECK(plan.notes[0].velocity==1.f/127);
    CHECK(plan.notes[0].startQ==1./3);
    CHECK(plan.notes[1].pitch==64);
    CHECK(plan.notes[2].velocity==1);
    CHECK(plan.notes[2].lengthQ==.5);
    CHECK(plan.notes[2].startQ==2.5);
    spec.drums=true;
    reject(response.dump(),spec);
    response=proposal(Json::array({noteAt(0,12,36),noteAt(0,12,42)}));
    REQUIRE(parseMidiResponse(response.dump(),spec,plan,error));
    CHECK(validMidiPlan(plan,spec));
}

TEST_CASE("Reject malformed, ambiguous or unplayable MIDI proposals before insertion","[assistant21]") {
    auto one=noteAt(0,24);
    for(auto n:{noteAt(-1,24),noteAt(0,0),noteAt(1536,1),noteAt(1535,2),noteAt(0,24,-1),
                noteAt(0,24,128),noteAt(0,24,60,0),noteAt(0,24,60,128)}) reject(proposal(Json::array({n})).dump());
    auto rejectNote=[](const Json& n){reject(proposal(Json::array({n})).dump());};
    auto n=one;n["start"]=1.3;rejectNote(n);
    n=one;n["pitch"]=1e30;rejectNote(n);
    n=one;n["duration"]="24";rejectNote(n);
    n=one;n["file"]="never";rejectNote(n);
    reject(proposal(Json::array({one,noteAt(23,24)})).dump());
    reject(proposal(Json::array()).dump());
    reject(proposal(Json(std::vector<Json>(513,one))).dump());
    const auto valid=proposal(Json::array({one}));
    auto bad=valid;bad["output"][1]["name"]="other";reject(bad.dump());
    bad=valid;bad["output"][1]["status"]="incomplete";reject(bad.dump());
    bad=valid;bad["output"].push_back(valid["output"][1]);reject(bad.dump());
    bad=valid;bad["output"][1]["arguments"]=R"({"name":"a","name":"b","notes":[{"start":0,"duration":1,"pitch":64,"velocity":60}]})";
    reject(bad.dump());
    bad=valid;bad["status"]="incomplete";reject(bad.dump());
    reject("not JSON");
    reject(std::string(35,'[')+std::string(35,']'));
    reject(std::string(1024*1024+1,' '));
}

TEST_CASE("Offline MIDI examples work in simple, compound and odd meters and fail closed after edits","[assistant21]") {
    for(int bars:{1,2,4,8}) for(int top:{1,3,4,6,7,32}) for(int bottom:{1,4,8,32}) for(bool drums:{false,true}) {
        MidiSpec spec{120,top,bottom,bars,drums};
        auto plan=midiExample(spec);
        CAPTURE(bars,top,bottom,drums);
        REQUIRE(validMidiPlan(plan,spec));
        CHECK(plan.lengthQ==4.*top*bars/bottom);
        CHECK(plan.notes.back().startQ>plan.lengthQ*.5);
        if(drums) {
            CHECK(std::any_of(plan.notes.begin(),plan.notes.end(),[](auto& n){return n.pitch==gmMap[5];}));
            CHECK(std::any_of(plan.notes.begin(),plan.notes.end(),[](auto& n){return n.pitch==gmMap[0];}));
        }
    }
    auto invalid=midiExample({});
    invalid.notes[0].velocity=std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(validMidiPlan(invalid,{}));
    invalid=midiExample({});invalid.notes.back().startQ=1.e99;
    CHECK_FALSE(validMidiPlan(invalid,{}));
    invalid=midiExample({});invalid.notes[0].lengthQ=0;
    CHECK_FALSE(validMidiPlan(invalid,{}));
    CHECK_FALSE(validMidiPlan(midiExample({}),MidiSpec{100,4,4,3,false}));
    CHECK(midiExample(MidiSpec{120,4,0,4,true}).notes.empty());
}
