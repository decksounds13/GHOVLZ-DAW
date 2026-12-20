#include "FixtureHost.h"
#include "ui/Studio.h"
#include "dsp/Arc.h"
#include "dsp/Devices.h"
#include "host/PluginHost.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>

using namespace ghovlz;
namespace {
using A=Action;
namespace fs=std::filesystem;
struct InsertDesk {
    Engine engine;
    Studio s;
    InsertDesk():s(setup()) {}
    Engine& setup() {
        auto p=std::make_shared<Project>(Project::makeEmpty());
        for(auto type:{TrackType::Midi,TrackType::Audio,TrackType::Return}) {
            Track t;
            t.name=t.id="channel"+std::to_string(p->tracks.size());
            t.type=type;
            t.output="master";
            p->tracks.push_back(t);
        }
        DeviceState original;
        original.id="trim";
        original.type="utility";
        original.name="Existing trim";
        original.params["gain"]=-4.f;
        original.inputTrim=-3.f;
        original.bypass=true;
        p->tracks[1].devices.push_back(original);
        p->automation.push_back({"device:trim:gain",{{0,-5.f},{1,-2.f}}});
        engine.prepare(48000,128);
        engine.setProject(p);
        return engine;
    }
};
struct FavoriteFiles {
    fs::path path=fs::temp_directory_path()/("ghovlz-library-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    FavoriteFiles() {
        using Json=nlohmann::json;
        fs::create_directories(path);
        const Json item={{"name","Gain"},{"path",GHOVLZ_TEST_GAIN},{"vendor","Test"},
                         {"category","Effect"},{"error",""},{"stamp","fixture"}};
        std::ofstream(path/"plugin-catalog.json")<<Json{{"version",1},{"entries",Json::array({item})}}.dump();
        std::ofstream(path/"plugin-folders.json")<<Json{{"version",1},{"configured",true},{"autoScan",false}}.dump();
    }
    ~FavoriteFiles() {std::error_code ec;fs::remove_all(path,ec);}
};
std::string utf8(const fs::path& p) {
    const auto chars=p.u8string();
    return {chars.begin(),chars.end()};
}
}

TEST_CASE("Library drops preserve the current workspace and insert into every channel kind","[library]") {
    InsertDesk desk;
    auto& s=desk.s;
    int index=0;
    for(auto view:{View::Arrangement,View::Session,View::Perform,View::Mixer,
                   View::Device,View::Piano,View::Browser,View::Assistant}) {
        INFO("View "<<int(view));
        s.navigate(view);
        s.panel=3;
        const int channel=(++index)%4; // audio, return, master, MIDI
        const auto before=s.track(channel)->devices.size();
        const auto history=s.past.size();
        s.insertLibraryItem(1,channel,0);
        REQUIRE(s.row==channel);
        CHECK(s.view==view);
        CHECK(s.panel==3);
        CHECK(s.past.size()==history+1);
        REQUIRE(s.track(channel)->devices.size()==before+1);
        const auto device=s.track(channel)->devices.front();
        REQUIRE(device.type=="eq");
        REQUIRE(desk.engine.device(device.id));
        s.run(A::Undo);
        CHECK(s.track(channel)->devices.size()==before);
        CHECK_FALSE(desk.engine.device(device.id));
        s.run(A::Redo);
        CHECK(s.track(channel)->devices.front().id==device.id);
        CHECK(s.view==view);
    }
    const auto& original=s.track(1)->devices.back();
    CHECK(original.id=="trim");
    CHECK(original.params.at("gain")==-4.f);
    CHECK(original.bypass);
    CHECK(original.inputTrim==-3.f);
    REQUIRE(s.p.automation.size()==1);
    CHECK(s.p.automation.front().id=="device:trim:gain");
}

TEST_CASE("Automatic MIDI placement and explicit boundaries both preserve independent patch state","[library]") {
    InsertDesk desk;
    auto& s=desk.s;
    s.insertLibraryItem(20,0,-1);
    REQUIRE(s.track(0)->devices.size()==1);
    const auto arc=s.track(0)->devices.front();
    CHECK(arc.params==arcPresets().front().params);
    desk.engine.setDeviceParam(arc.id,"osc1level",.19f);
    s.insertLibraryItem(17,0,-1);
    s.insertLibraryItem(18,0,2);
    s.insertLibraryItem(20,0,1);
    const auto& list=s.track(0)->devices;
    REQUIRE(list.size()==4);
    CHECK(list[0].type=="arpeggiator");
    CHECK(list[1].id!=arc.id);
    CHECK(list[1].params.at("osc1level")==arc.params.at("osc1level"));
    CHECK(list[2].id==arc.id);
    CHECK(list[2].params.at("osc1level")==.19f);
    CHECK(list[3].type=="chord");
}

TEST_CASE("Invalid and unavailable library inserts leave the project, picker and history intact","[library]") {
    InsertDesk desk;
    auto& s=desk.s;
    auto snapshot=std::make_shared<PluginCatalogState>();
    snapshot->entries.push_back({GHOVLZ_TEST_GAIN,"Blocked","Test","Effect","Probe failed",false,true});
    snapshot->entries.push_back({"missing.vst3","Unavailable","Test","Effect"});
    s.plugins=snapshot;
    s.run(A::BrowseInsert,1,0);
    s.future.push_back(s.p);
    for(int id:{-1,int(nativeDeviceTypes().size()),999,1000,1001,1002}) {
        s.status.clear();
        s.insertLibraryItem(id,2,-1);
        CHECK_FALSE(s.status.empty());
        CHECK(s.row==1);
        CHECK(s.track(2)->devices.empty());
    }
    s.insertLibraryItem(0,2,1);
    s.insertLibraryItem(0,-1,0);
    s.insertLibraryItem(0,4,0);
    s.insertLibraryItem(0,1,-2);
    desk.engine.setRecording(true);
    s.insertLibraryItem(0,2,0);
    desk.engine.setRecording(false);
    CHECK(s.picking);
    CHECK(s.insertBefore==0);
    CHECK(s.row==1);
    CHECK(s.track(1)->devices.size()==1);
    CHECK(s.track(2)->devices.empty());
    CHECK_FALSE(s.dirty);
    CHECK(s.past.empty());
    CHECK(s.future.size()==1);
}

TEST_CASE("Library plug-in insert uses the drop channel and supports undo and redo outside the manager","[library][plugins]") {
    struct Fixture { const char* path; const char* type; const char* control; };
    const Fixture gains[]={
        {GHOVLZ_TEST_GAIN,"vst3","Gain"},
#if defined(GHOVLZ_TEST_VST2) && defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__))
        {GHOVLZ_TEST_VST2,"vst2","p0"},
#endif
    };
    for(const auto& gain:gains) {
        InsertDesk desk;
        auto& s=desk.s;
        desk.engine.setPluginHost(fixtureHost());
        auto list=std::make_shared<PluginCatalogState>();
        list->entries.push_back({gain.path,"Fixture","Test","Effect"});
        s.plugins=list;
        s.navigate(View::Mixer);
        s.pluginRow=2; // Last plug-in manager target must not override the drop.
        s.insertLibraryItem(1000,1,0);
        INFO(s.status);
        REQUIRE(s.row==1);
        REQUIRE(s.track(1)->devices.size()==2);
        CHECK(s.track(1)->devices.back().id=="trim");
        CHECK(s.track(2)->devices.empty());
        CHECK(s.view==View::Mixer);
        CHECK(s.past.size()==1);
        auto d=s.track(1)->devices.front();
        CHECK(d.type==gain.type);
        CHECK(d.pluginPath==gain.path);
        desk.engine.setDeviceParam(d.id,gain.control,.375f);
        s.run(A::Undo);
        REQUIRE(s.track(1)->devices.size()==1);
        CHECK_FALSE(desk.engine.device(d.id));
        s.run(A::Redo);
        auto* restored=desk.engine.device(d.id);
        REQUIRE(restored);
        REQUIRE(restored->find(gain.control));
        CHECK(restored->find(gain.control)->target.load()==.375f);
        s.insertLibraryItem(1000,3,-1);
        REQUIRE(s.track(3)->devices.size()==1);
        CHECK(s.track(3)->devices.front().id!=d.id);
        CHECK(s.row==3);
        CHECK(s.view==View::Mixer);
    }
}

TEST_CASE("Refreshing library favorites leaves the picker, slot and active drop targets intact","[library][plugins]") {
    FavoriteFiles files;
    InsertDesk desk;
    auto& s=desk.s;
    s.pluginCatalog=std::make_shared<PluginCatalog>(utf8(files.path),GHOVLZ_TEST_SCANNER,
                                                    utf8(files.path/"blocked.txt"),false);
    s.updatePlugins();
    REQUIRE(s.plugins->entries.size()==1);
    s.run(A::BrowseInsert,1,0);
    s.nativeCursor=0;
    s.nativeQuery="Gain";
    for(auto action:{A::LibraryItem,A::PluginFavorite,A::PluginTags,A::Track})
        s.targets.push_back({{10,10,32,30},action,0,-1,-1,""});
    s.run(A::PluginFavorite,0);
    CHECK(s.plugins->entries.front().favorite);
    CHECK(s.picking);
    CHECK(s.insertBefore==0);
    CHECK(s.nativeQuery=="Gain");
    CHECK(s.nativeCursor==-1);
    REQUIRE(s.targets.size()==1);
    CHECK(s.targets.front().action==A::Track);
    CHECK_FALSE(s.pluginBrowserOpen);
    CHECK_FALSE(s.plugins->scanning);
    CHECK(s.past.empty());
    CHECK_FALSE(s.dirty);
}
