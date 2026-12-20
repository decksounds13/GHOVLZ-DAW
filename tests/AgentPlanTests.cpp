#include "ui/AgentPlan.h"
#include "dsp/Devices.h"
#include "dsp/Presets.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>

using namespace ghovlz;
namespace {
using Json=nlohmann::json;
Json proposal(std::string type="tape",std::string preset="") {
    const Json item={{"type",type},{"preset",preset},{"params",Json::array()}};
    return {{"name","Velvet room"},{"devices",Json::array({item})}};
}
Json envelope(const Json& args) {
    const Json reasoning={{"type","reasoning"},{"summary",Json::array()}};
    const Json call={{"type","function_call"},{"name","propose_sound"},{"status","completed"},
                     {"call_id","test-only"},{"arguments",args.dump()}};
    return {{"status","completed"},{"error",nullptr},{"output",Json::array({reasoning,call})}};
}
void expectRejected(const std::string& raw,bool synth=false) {
    AgentPlan plan{"Previous", {DeviceState{}}, {"old"}, {{"gain"}}};
    std::string error;
    REQUIRE_FALSE(parseAgentResponse(raw,synth,plan,error));
    CHECK_FALSE(error.empty());
    CHECK(plan.name.empty());
    CHECK(plan.details.empty());
    CHECK(plan.edits.empty());
    CHECK(plan.devices.empty());
}
void strict(const Json& schema) {
    REQUIRE(schema.at("type")=="object");
    CHECK(schema.at("additionalProperties")==false);
    const auto& keys=schema.at("required");
    CHECK(keys.size()==schema.at("properties").size());
    for(const auto& key:keys) CHECK(schema.at("properties").contains(key.get<std::string>()));
}
}

TEST_CASE("Sound planner forces a single strict Responses function with a mode-specific catalog", "[agent]") {
    const std::string prompt="Warm \"glass\" pad\nNo delay";
    for(bool synth:{false,true}) {
        const auto request=Json::parse(agentRequest(prompt,synth,"fixture-model"));
        CHECK(request.at("model")=="fixture-model");
        CHECK(request.at("store")==false);
        CHECK(request.at("parallel_tool_calls")==false);
        CHECK(request.at("input")==prompt);
        CHECK(request.at("tool_choice").at("type")=="function");
        CHECK(request.at("tool_choice").at("name")=="propose_sound");
        REQUIRE(request.at("tools").size()==1);
        const auto& tool=request.at("tools")[0];
        CHECK(tool.at("type")=="function");
        CHECK(tool.at("name")=="propose_sound");
        CHECK(tool.at("strict")==true);
        const auto& args=tool.at("parameters");
        strict(args);
        const auto& devices=args.at("properties").at("devices");
        CHECK(devices.at("minItems")==1);
        CHECK(devices.at("maxItems")==int(synth ? 1 : 6));
        const auto& item=devices.at("items");
        strict(item);
        const auto& properties=item.at("properties");
        strict(properties.at("params").at("items"));
        const auto& types=properties.at("type").at("enum");
        CHECK((std::find(types.begin(),types.end(),"arc")!=types.end())==synth);
        CHECK((std::find(types.begin(),types.end(),"tape")!=types.end())!=synth);
        CHECK(std::find(types.begin(),types.end(),"sampler")==types.end());
        const auto catalog=request.at("instructions").get<std::string>();
        CHECK((catalog.find("Deep Current")!=std::string::npos)==synth);
        CHECK((catalog.find("Studio 15")!=std::string::npos)!=synth);
        CHECK(catalog.find(synth?"osc1wave":"15 ips")!=std::string::npos);
        CHECK(catalog.find(prompt)==std::string::npos);
    }
}

TEST_CASE("Sound proposals instantiate complete local starting points then apply ordered edits", "[agent]") {
    AgentPlan plan;
    std::string error="old";
    auto args=proposal("tape","Studio 15");
    args["devices"][0]["params"]=Json::array({{{"id","drive"},{"value",9}},{{"id","speed"},{"value",2}}});
    args["devices"].push_back(proposal("utility")["devices"][0]);
    REQUIRE(parseAgentResponse(envelope(args).dump(),false,plan,error));
    REQUIRE(error.empty());
    REQUIRE(plan.devices.size()==2);
    REQUIRE(plan.details.size()==2);
    CHECK(plan.name=="Velvet room");
    const auto& first=plan.devices[0];
    CHECK(first.id.empty());
    CHECK(first.pluginPath.empty());
    CHECK(first.state.empty());
    CHECK_FALSE(first.bypass);
    CHECK(first.params.at("drive")==9);
    CHECK(first.params.at("speed")==2);
    CHECK(first.params.at("memory")==.38f);
    CHECK(first.params.size()==createDevice("tape")->params.size());
    CHECK(plan.details[0]=="Tape / Studio 15 / 2 edits");
    CHECK(plan.devices[1].params.at("width")==1);
    args=proposal("arc","Deep Current");
    args["devices"][0]["params"]=Json::array({{{"id","osc1wave"},{"value",3}}});
    REQUIRE(parseAgentResponse(envelope(args).dump(),true,plan,error));
    REQUIRE(plan.devices.size()==1);
    CHECK(plan.devices[0].params.at("osc1wave")==3);
    CHECK(plan.devices[0].params.at("cut1")==230);
    CHECK(plan.devices[0].params.size()==createDevice("arc")->params.size());
    args=proposal("deesser");
    args["devices"][0]["params"]=Json::array({{{"id","attack"},{"value",.1}}});
    REQUIRE(parseAgentResponse(envelope(args).dump(),false,plan,error));
    CHECK(plan.devices[0].params.at("attack")==.1f);
}

TEST_CASE("Sound planner rejects invalid modes, untrusted state and unsafe control edits atomically", "[agent]") {
    for(auto type:{"arc","plugin","vst3","sampler","chord","missing","beatbox"})
        expectRejected(envelope(proposal(type)).dump());
    expectRejected(envelope(proposal("utility")).dump(),true);
    expectRejected(envelope(proposal("tape","Missing")).dump());
    auto args=proposal();
    args["devices"]=Json::array();
    expectRejected(envelope(args).dump());
    for(int i=0;i<7;++i) args["devices"].push_back(proposal()["devices"][0]);
    expectRejected(envelope(args).dump());
    args=proposal("arc");
    args["devices"].push_back(proposal("arc")["devices"][0]);
    expectRejected(envelope(args).dump(),true);
    args=proposal();
    args["name"]="Invalid\nname";
    expectRejected(envelope(args).dump());
    args=proposal();
    args["devices"][0]["pluginPath"]="untrusted.dll";
    expectRejected(envelope(args).dump());
    args=proposal();
    args["devices"].push_back(proposal()["devices"][0]);
    auto& edits=args["devices"][1]["params"];
    for(const Json& bad:Json::array({-1,3,.5,true,"1",nullptr})) {
        edits=Json::array({{{"id","speed"},{"value",bad}}});
        expectRejected(envelope(args).dump());
    }
    for(const std::string id:std::vector<std::string>{"unknown",std::string("speed\0suffix",12)}) {
        edits=Json::array({{{"id",id},{"value",1}}});
        expectRejected(envelope(args).dump());
    }
    edits=Json::array({{{"id","speed"},{"value",1}},{{"id","speed"},{"value",2}}});
    expectRejected(envelope(args).dump());
    auto synth=proposal("arc");
    synth["devices"][0]["params"]=Json::array({{{"id","osc2semi"},{"value",1.5}}});
    expectRejected(envelope(synth).dump(),true);
}

TEST_CASE("Only a completed unambiguous function call can produce a sound preview", "[agent]") {
    expectRejected("not JSON");
    expectRejected("{}");
    const auto original=envelope(proposal());
    auto bad=original;
    bad["status"]="incomplete";
    expectRejected(bad.dump());
    bad=original;
    bad["output"].push_back(original["output"][1]);
    expectRejected(bad.dump());
    bad=original;
    bad["output"][1]["name"]="other_tool";
    expectRejected(bad.dump());
    bad=original;
    bad["output"][1]["arguments"]=proposal();
    expectRejected(bad.dump());
    bad["output"][1]["arguments"]=R"({"name":"a","name":"b","devices":[{"type":"tape","preset":"","params":[]}]})";
    expectRejected(bad.dump());
    bad["output"][1]["arguments"]="[";
    expectRejected(bad.dump());
}
