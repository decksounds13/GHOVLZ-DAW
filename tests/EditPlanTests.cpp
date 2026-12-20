#include "ui/EditPlan.h"
#include "dsp/Devices.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>

using namespace ghovlz;
namespace {
using Json=nlohmann::json;

DeviceState unit(const std::string& type) {
    DeviceState d;
    d.type=type;
    return d;
}
Json change(int slot,const std::string& id,double value) {
    Json edit={{"id",id},{"value",value}};
    return {{"slot",slot},{"params",Json::array({edit})}};
}
Json proposal(const Json& devices,const Json& order=Json::array()) {
    return {{"devices",devices},{"order",order}};
}
Json response(const Json& args) {
    Json call={{"name","propose_edits"},{"type","function_call"},{"status","completed"},{"arguments",args.dump()}};
    return {{"status","completed"},{"error",nullptr},{"output",Json::array({Json{{"type","reasoning"}},call})}};
}
void rejected(const std::string& body,const std::vector<DeviceState>& base) {
    AgentPlan plan;
    plan.name="old";plan.devices=base;plan.edits={{"old"}};plan.order={1,0};
    std::string error;
    CHECK_FALSE(parseEditResponse(body,base,plan,error));
    CHECK_FALSE(error.empty());
    CHECK(plan.name.empty());
    CHECK(plan.devices.empty());
    CHECK(plan.edits.empty());
    CHECK(plan.order.empty());
}
}

TEST_CASE("Native edit catalog covers each built-in type and excludes host and project metadata","[assistant21]") {
    auto tape=unit("tape");
    tape.id="private-id";tape.name="private-label";tape.state="private-state";tape.pluginPath="private-path";
    tape.params={{"drive",6},{"private-parameter",.45f}};
    auto drum=unit("beatbox");drum.params["note0"]=28;
    const std::string body=editRequest("warm up the second tape",{unit("tape"),tape,drum},"model");
    const auto request=Json::parse(body);
    CHECK(request.at("model")=="model");
    CHECK(request.at("store")==false);
    CHECK(request.at("parallel_tool_calls")==false);
    CHECK(request.at("input")=="warm up the second tape");
    CHECK(request.at("tool_choice").at("name")=="propose_edits");
    REQUIRE(request.at("tools").size()==1);
    const auto& tool=request.at("tools").at(0);
    CHECK(tool.at("strict")==true);
    CHECK(tool.at("parameters").at("additionalProperties")==false);
    const auto& props=tool.at("parameters").at("properties");
    CHECK(props.at("order").at("items").at("minimum")==1);
    CHECK(props.at("order").at("items").at("maximum")==3);
    CHECK(props.at("devices").at("items").at("additionalProperties")==false);
    CHECK(body.find("private-")==std::string::npos);
    CHECK(body.find("note0")==std::string::npos);
    CHECK(body.find("Slot 2 tape")!=std::string::npos);
    CHECK(body.find("drive=6")!=std::string::npos);
    CHECK(body.find("drive=3")!=std::string::npos);
    CHECK(body.find("15 ips")!=std::string::npos);
    std::vector<DeviceState> full;
    for(const auto& t:nativeDeviceTypes()) {
        CAPTURE(t);
        CHECK(canAgentEdit(t));
        auto example=editExample({unit(t)});
        REQUIRE(example.devices.size()==1);
        REQUIRE(example.edits.size()==1);
        CHECK_FALSE(example.edits.front().empty());
        CHECK(example.devices[0].params.size()==1);
        full.push_back(unit(t));
    }
    // Single assistant requests are capped at 32, the browser is not.
    REQUIRE(full.size()>=32);
    full.resize(32);
    CHECK(editExample(full).devices.size()==full.size());
    CHECK_FALSE(canAgentEdit("vst3"));
    CHECK_FALSE(canAgentEdit("missing"));
    CHECK_THROWS(editRequest("edit",{unit("vst2")},"model"));
    CHECK_THROWS(editRequest("edit",{},"model"));
    CHECK_THROWS(editRequest("edit",std::vector<DeviceState>(33,tape),"model"));
}

TEST_CASE("Sparse edits identify duplicate instances and keep every unrelated property","[assistant21]") {
    auto first=unit("tape"), second=unit("tape"),arc=unit("arc");
    first.id="a";second.id="b";arc.id="c";
    second.params={{"drive",4},{"wear",.3f},{"unknown-old",19}};
    second.name="My label";second.inputTrim=1;second.outputTrim=-2;second.bypass=true;second.state="opaque";
    const std::vector<DeviceState> base{first,second,arc};
    auto args=proposal(Json::array({change(2,"drive",6),change(3,"ampR",420)}),{2,1,3});
    AgentPlan out;std::string error;
    REQUIRE(parseEditResponse(response(args).dump(),base,out,error));
    CHECK(error.empty());
    CHECK(out.order==std::vector<int>{1,0,2});
    REQUIRE(out.devices.size()==3);
    REQUIRE(out.edits.size()==3);
    CHECK(out.edits[0].empty());
    CHECK(out.devices[0].id=="a");
    CHECK(out.devices[0].params.empty());
    auto& d=out.devices[1];
    CHECK(d.id=="b");CHECK(d.bypass);CHECK(d.inputTrim==1);CHECK(d.outputTrim==-2);
    CHECK(d.name==second.name);CHECK(d.state==second.state);
    CHECK(d.params.at("drive")==6);
    CHECK(d.params.at("wear")==.3f);
    CHECK(d.params.at("unknown-old")==19);
    CHECK(base[1].params.at("drive")==4);
    CHECK(out.devices[2].params.at("ampR")==420);
    CHECK(out.devices[2].params.size()==1);
    // Use the previous preview as the base of another pass, including empty ids.
    out.devices[2].id.clear();
    auto next=proposal(Json::array({change(3,"type1",2)}));
    REQUIRE(parseEditResponse(response(next).dump(),out.devices,out,error));
    CHECK(out.order.empty());
    CHECK(out.devices[1].params.at("drive")==6);
    CHECK(out.devices[2].params.at("ampR")==420);
    CHECK(out.devices[2].params.at("type1")==2);
    CHECK(out.devices[2].id.empty());
    REQUIRE(out.edits[2].size()==1);
    CHECK(out.edits[2][0].find("High")!=std::string::npos);
}

TEST_CASE("Only a full native effects permutation can reorder without a parameter edit","[assistant21]") {
    std::vector<DeviceState> base{unit("arc"),unit("delay"),unit("reverb"),unit("chord")};
    AgentPlan plan;std::string error;
    auto reorder=[&](const Json& order){return response(proposal(Json::array(),order)).dump();};
    REQUIRE(parseEditResponse(reorder({1,3,2,4}),base,plan,error));
    CHECK(plan.order==std::vector<int>{0,2,1,3});
    CHECK(plan.devices[1].type=="delay");
    CHECK(plan.edits[1].empty());
    rejected(reorder(Json::array()),base);
    rejected(reorder({1,2,3,4}),base);
    rejected(reorder({2,1,3,4}),base);
    rejected(reorder({1,2,4,3}),base);
    rejected(reorder({1,3,2}),base);
    rejected(reorder({1,3,3,4}),base);
    rejected(reorder({1,3,0,4}),base);
    rejected(reorder({1,3,5,4}),base);
    rejected(reorder({1,3,2.5,4}),base);
    std::swap(base[0],base[1]);
    rejected(reorder({3,2,1,4}),base);
}

TEST_CASE("Malformed edits and protected controls are rejected before any change","[assistant21]") {
    std::vector<DeviceState> base{unit("tape"),unit("arc"),unit("beatbox")};
    auto reject=[&](const Json& item) {
        rejected(response(proposal(Json::array({item}))).dump(),base);
    };
    reject(change(1,"drive",3)); // identical to default
    reject(change(1,"drive",24.1));
    reject(change(1,"speed",.5));
    reject(change(1,"speed",3));
    reject(change(1,"drive?",1));
    reject(change(1,std::string("drive\0suffix",12),1));
    reject(change(3,"note0",32));
    reject(change(2,"osc1semi",2.5));
    reject(change(0,"drive",7));
    reject(change(4,"drive",7));
    auto valid=change(1,"drive",7);
    auto edit=valid;
    edit["bypass"]=true;
    reject(edit);
    edit=valid;
    edit["params"][0]["value"]=false;
    reject(edit);
    edit=valid;
    edit["params"].push_back(valid.at("params").at(0));
    reject(edit);
    rejected(response(proposal(Json::array({valid,valid}))).dump(),base);
    auto args=proposal(Json::array({valid}));
    auto reply=response(args);
    reply["output"].push_back(response(args).at("output").at(1));
    rejected(reply.dump(),base);
    reply=response(args);
    reply["output"][1]["arguments"]=R"({"devices":[],"devices":[],"order":[2,1,3]})";
    rejected(reply.dump(),base);
    reply=response(args);reply["status"]="incomplete";
    rejected(reply.dump(),base);
    reply=response(args);reply["output"][1]["name"]="propose_sound";
    rejected(reply.dump(),base);
    rejected(response(args).dump(),{unit("vst3")});
    rejected(std::string(1024*1024+1,'x'),base);
    rejected("not JSON",base);
}
