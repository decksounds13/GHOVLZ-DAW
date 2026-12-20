#include "app/StudioCodex.h"
#include "ui/AgentPlan.h"
#include "ui/EditPlan.h"
#include "ui/MidiPlan.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

using namespace ghovlz;
namespace {
using Json=nlohmann::json;
using namespace studioCodex;

std::string adapt(const std::string& request,const std::string& name,const Json& answer) {
    Proposal proposal;
    REQUIRE(prepare(request,proposal));
    CHECK(proposal.name==name);
    CHECK(Json::parse(proposal.schema)==Json::parse(request).at("tools").at(0).at("parameters"));
    CHECK(proposal.prompt.find(name)==std::string::npos);
    CHECK(proposal.prompt.find("test-api-model")==std::string::npos);
    std::string result;
    REQUIRE(wrap(proposal,answer.dump(),result));
    auto reply=Json::parse(result);
    REQUIRE(reply.at("output").size()==1);
    const auto& call=reply.at("output").front();
    CHECK(call.at("name")==name);
    CHECK(call.at("type")=="function_call");
    CHECK(Json::parse(call.at("arguments").get<std::string>())==answer);
    return result;
}

TEST_CASE("Offline Codex adapter translates the stock and ARC proposal schemas","[studiocodex31]") {
    for(bool synth:{false,true}) {
        const auto request=agentRequest("Make it warm",synth,"test-api-model");
        const Json device={{"type",synth?"arc":"tape"},{"preset",""},{"params",Json::array()}};
        const Json args={{"name","Amber"},{"devices",Json::array({device})}};
        const auto response=adapt(request,"propose_sound",args);
        AgentPlan plan;
        std::string error;
        REQUIRE(parseAgentResponse(response,synth,plan,error));
        REQUIRE(plan.devices.size()==1);
        CHECK(plan.devices.front().type==(synth?"arc":"tape"));
    }
}

TEST_CASE("Offline Codex edits and MIDI still use DAW validators","[studiocodex31]") {
    DeviceState unit;
    unit.type="tape";unit.id="private-device-id";
    const auto edits=editRequest("More tape drive",{unit},"test-api-model");
    const auto params=Json::array({Json{{"id","drive"},{"value",6}}});
    const auto devices=Json::array({Json{{"slot",1},{"params",params}}});
    const auto response=adapt(edits,"propose_edits",{{"devices",devices},{"order",Json::array()}});
    AgentPlan plan;
    std::string error;
    REQUIRE(parseEditResponse(response,{unit},plan,error));
    REQUIRE(plan.devices.size()==1);
    CHECK(plan.devices.front().params.at("drive")==6);
    CHECK(plan.devices.front().id==unit.id);

    MidiSpec spec;
    const auto midi=midiRequest("One note",spec,{},"test-api-model");
    Json note={{"start",0},{"duration",96},{"pitch",60},{"velocity",105}};
    Json args={{"name","Soft keys"},{"notes",Json::array({note})}};
    MidiPlan clip;
    REQUIRE(parseMidiResponse(adapt(midi,"propose_midi",args),spec,clip,error));
    REQUIRE(clip.notes.size()==1);
    CHECK(clip.notes.front().pitch==60);
    args["notes"][0]["pitch"]=200;
    CHECK_FALSE(parseMidiResponse(adapt(midi,"propose_midi",args),spec,clip,error));
    CHECK(clip.notes.empty());
}

TEST_CASE("Offline adapter rejects unexpected functions and malformed replies","[studiocodex31]") {
    const std::string text="Add a \"glass\" pad\n--model unexpected & extra";
    const auto request=agentRequest(text,true,"test-api-model");
    Proposal plan;
    REQUIRE(prepare(request,plan));
    CHECK(plan.prompt.ends_with(Json(text).dump()));
    const auto body=Json::parse(request);
    for(int mode=0;mode<7;++mode) {
        auto changed=body;
        switch(mode) {
        case 0: changed["tool_choice"]["name"]="other";break;
        case 1: changed["tools"][0]["name"]="other";changed["tool_choice"]["name"]="other";break;
        case 2: changed["tools"].push_back(body["tools"][0]);break;
        case 3: changed["tools"][0]["parameters"]["additionalProperties"]=true;break;
        case 4: changed["tools"][0]["strict"]=false;break;
        case 5: changed["parallel_tool_calls"]=true;break;
        case 6: changed["store"]=true;break;
        }
        Proposal rejected;
        CHECK_FALSE(prepare(changed.dump(),rejected));
        CHECK(rejected.prompt.empty());
    }
    std::string response="old";
    for(const auto* reply:{"bad","[]","{}","{\"name\":\"a\",\"name\":\"b\",\"devices\":[]}",
                           "{\"name\":\"a\",\"devices\":[],\"more\":1}"}) {
        CHECK_FALSE(wrap(plan,reply,response));
        CHECK(response.empty());
    }
    CHECK_FALSE(wrap(plan,std::string(1024*1024+1,'x'),response));
    CHECK_FALSE(wrap(plan,std::string(70,'[')+std::string(70,']'),response));
}

TEST_CASE("Only a ChatGPT status is accepted, with no CLI invocation","[studiocodex31]") {
    CHECK(chatGptStatus("Logged in using ChatGPT"));
    CHECK(chatGptStatus("Logged in using ChatGPT\r\n"));
    CHECK_FALSE(chatGptStatus("Logged in using an API key"));
    CHECK_FALSE(chatGptStatus("Logged in using ChatGPT\nUnexpected output"));
    CHECK_FALSE(chatGptStatus("Not logged in"));
    CHECK_FALSE(chatGptStatus(""));
}
} // namespace
