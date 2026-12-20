#include "app/LocalControl.h"
#include "ui/Studio.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#ifdef _WIN32
#include <windows.h>
#endif

using namespace ghovlz;
namespace {
using Json=nlohmann::json;
struct Session {
    LocalControl control;
    Engine e;
    std::shared_ptr<Project> project=std::make_shared<Project>(Project::makeEmpty());
    Engine& setup() {
        auto& t=project->tracks.emplace_back();
        t.id="di";t.type=TrackType::Audio;t.name="Guitar";t.output="master";
        e.prepare(48000,128);e.setProject(project);return e;
    }
    Studio s{setup()};
    int count=0;
    Json send(std::string op,Json fields=Json::object(),bool ok=true) {
        fields["op"]=op;
        fields["id"]=std::to_string(++count);
        auto out=Json::parse(control.dispatch(s,fields.dump()));
        INFO(out.dump());
        REQUIRE(out["ok"]==ok);
        REQUIRE(out["id"]==fields["id"]);
        return out["data"];
    }
};
}

TEST_CASE("Local control lists tracks and controls transport, loop and mixing without selection","[control]") {
    Session x;
    CHECK(x.send("tracks")["count"]==2);
    CHECK(x.send("meter",{{"track","di"}}).contains("right"));
    x.send("seek",{{"q",13.5}});
    CHECK(x.e.playhead()==13.5);
    x.send("play");x.send("play");CHECK(x.e.playing());
    x.send("stop");CHECK_FALSE(x.e.playing());
    x.send("loop",{{"start",4},{"end",16},{"enabled",true}});
    CHECK(x.s.p.loopStart==4);
    x.send("track",{{"track","di"},{"db",-6},{"pan",.25},{"solo",true},{"mute",true}});
    auto* t=x.s.track(0);
    CHECK(t->mute);CHECK(t->solo);CHECK(t->volumeDb==-6);CHECK(t->pan==.25f);
    x.send("undo");CHECK_FALSE(t->mute);CHECK_FALSE(t->solo);CHECK(t->pan==0);
    x.send("undo");CHECK(x.s.p.loopStart==0);
    CHECK(x.s.past.empty());
}

TEST_CASE("Local device commands are validated, bounded and independently undoable","[control]") {
    Session x;
    x.send("add",{{"track","di"},{"type","arc"}},false);
    x.send("add",{{"track","di"},{"type","vst3"}},false);
    x.send("add",{{"track","wrong"},{"type","eq"}},false);
    CHECK(x.s.past.empty());
    auto id=x.send("add",{{"track","di"},{"type","eq"}})["id"].get<std::string>();
    CHECK(x.send("devices",{{"track","di"}})["items"][0]["id"]==id);
    auto params=x.send("params",{{"device",id}});
    REQUIRE(!params["items"].empty());
    auto p=params["items"][0];
    const auto key=p["id"].get<std::string>();
    auto initial=x.e.device(id)->find(key)->target.load();
    auto value=p["max"]==initial?p["min"]:p["max"];
    x.send("set",{{"device",id},{"param",key},{"value",value}});
    CHECK(x.e.device(id)->find(key)->target.load()==value.get<float>());
    x.send("set",{{"device",id},{"param",key},{"value",1.e20}},false);
    x.send("undo");
    CHECK(x.e.device(id)->find(key)->target.load()==initial);
    x.send("bypass",{{"device",id},{"value",true}});
    CHECK(x.s.p.findDevice(id)->bypass);
    auto names=x.send("presets",{{"device",id}})["items"];
    REQUIRE(!names.empty());
    x.send("preset",{{"device",id},{"name",names.back()}});
    while(!x.s.past.empty()) x.send("undo");
    CHECK_FALSE(x.e.device(id));
    CHECK(x.s.track(0)->devices.empty());
}

TEST_CASE("Local commands cannot save files, replay IDs, edit while recording or undo GUI changes","[control]") {
    Session x;
    for(auto& op:{"save","open","record","shell","delete","loadPlugin","undo"}) x.send(op,{},false);
    x.send("loop",{{"enabled",true},{"start",5},{"end",4}},false);
    x.send("track",{{"track","di"},{"mute",true},{"pan",2}},false);
    x.send("track",{{"track","di"},{"mute",true},{"file","bad"}},false);
    x.send("track",{{"track","di"},{"mute",true},{"revision",50}},false);
    CHECK_FALSE(x.s.track(0)->mute);
    auto valid=R"({"id":"unique","op":"status"})";
    CHECK(Json::parse(x.control.dispatch(x.s,valid))["ok"]==true);
    CHECK(Json::parse(x.control.dispatch(x.s,valid))["ok"]==false);
    for(std::string bad:{"{",R"({"id":"a","op":"track","op":"play"})",R"({"id":"b","op":"seek","q":[]})"})
        CHECK(Json::parse(x.control.dispatch(x.s,bad))["ok"]==false);
    CHECK(Json::parse(x.control.dispatch(x.s,std::string(4097,' ')))["ok"]==false);
    CHECK(x.s.past.empty());
    x.send("track",{{"track","di"},{"mute",true}});
    x.s.run(Action::Mute,0);
    x.send("undo",{},false);
    CHECK_FALSE(x.s.track(0)->mute);
    x.s.run(Action::Arm,0);x.s.run(Action::Record);
    REQUIRE(x.e.recording());
    x.send("stop",{},false);
    x.send("track",{{"track","di"},{"db",-40}},false);
    CHECK(x.send("status")["recording"]==true);
    x.s.stop();
}

#ifdef _WIN32
TEST_CASE("Opt-in local pipe receives a message and serves one bounded reply","[control]") {
    Session x;
    const auto path=L"\\\\.\\pipe\\GHOVLZ.DAW."+std::to_wstring(GetCurrentProcessId())+L".v1";
    REQUIRE(x.control.start());
    LocalControl other;CHECK_FALSE(other.start());
    for(int i=0;i<2;++i) {
        x.control.poll(x.s);
        const auto pipe=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,SECURITY_SQOS_PRESENT|SECURITY_ANONYMOUS,nullptr);
        const auto error=GetLastError();
        CAPTURE(i,error);
        REQUIRE(pipe!=INVALID_HANDLE_VALUE);
        struct Close { HANDLE pipe;~Close(){CloseHandle(pipe);} } close{pipe};
        auto message=Json{{"id",std::to_string(i)},{"op","status"}}.dump();
        DWORD count=0;
        REQUIRE(WriteFile(pipe,message.data(),DWORD(message.size()),&count,nullptr));
        x.control.poll(x.s);
        REQUIRE(PeekNamedPipe(pipe,nullptr,0,nullptr,&count,nullptr));
        REQUIRE(count>0);
        std::string response(count,' ');
        REQUIRE(ReadFile(pipe,response.data(),count,&count,nullptr));
        CHECK(Json::parse(response)["ok"]==true);
    }
}
#endif
