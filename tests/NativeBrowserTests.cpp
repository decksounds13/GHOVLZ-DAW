#include "ui/Paint.h"
#include "dsp/Presets.h"
#include <catch2/catch_test_macros.hpp>
#include "dsp/Devices.h"
#include <algorithm>
#include <set>

using namespace ghovlz;
namespace {
using A=Action;
struct NativeDesk {
    Engine engine;
    std::unique_ptr<Canvas> canvas;
    Studio s;
    explicit NativeDesk(int width=960)
        : canvas(makeSoftwareCanvas(width,width==960?620:900)),s(prepare()) {
        s.select(0);
        s.browserWidth=width==960?178.f:300.f;
    }
    Engine& prepare() {
        auto project=std::make_shared<Project>(Project::makeEmpty());
        Track t;
        t.name="Lead";t.id="lead";t.output="master";t.type=TrackType::Midi;
        project->tracks.push_back(t);
        engine.setProject(project);
        engine.prepare(48000,128);
        return engine;
    }
    void paint() {paintFrame(*canvas,Frame{&s});}
    Target target(A action,int id=-99) {
        const auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& t){
            return t.action==action && (id==-99 || id==t.row);
        });
        INFO("Native browser action "<<int(action)<<" id "<<id);
        REQUIRE(it!=s.targets.end());
        const auto b=it->box;
        REQUIRE((b.x>=0 && b.y>=0 && b.w>0 && b.h>0 &&
                 b.x+b.w<=canvas->width()+.01f && b.y+b.h<=canvas->height()+.01f));
        const auto actual=s.hit(b.x+b.w*.5f,b.y+b.h*.5f);
        REQUIRE(actual.action==action);
        REQUIRE(actual.row==it->row);
        return actual;
    }
    void click(A a,int id=-99) {
        paint();
        const auto b=target(a,id).box;
        s.press(b.x+b.w*.5f,b.y+b.h*.5f);
        s.release();
    }
};
}

TEST_CASE("Factory patches insert as one edit and keep independent tags, stars and completion","[library]") {
    for(const int width:{960,1440}) {
        NativeDesk ui(width);
        auto& s=ui.s;
        ui.click(A::LibraryFilter,3);
        const auto& all=s.libraryResults();
        REQUIRE(all.size()>40);
        REQUIRE(all.size()<size_t(1000-presetBase));
        std::set<std::string> keys;
        for(int id:all) {
            REQUIRE(libraryPreset(id));
            REQUIRE(keys.insert(nativeSearchItem(id).key).second);
        }
        s.nativeQuery="OTT+ #dyn";
        REQUIRE(s.libraryResults().size()==1);
        const int id=s.libraryResults().front();
        auto item=nativeSearchItem(id);
        REQUIRE(item.name=="OTT+");
        ui.click(A::NativeFavorite,id);
        CHECK(s.deviceSearch.favorites.contains(item.key));
        CHECK_FALSE(s.deviceSearch.favorites.contains("dyn"));
        ui.click(A::NativeTags,id);
        REQUIRE(s.tagOpen);
        REQUIRE(s.tagItem.key==item.key);
        s.run(A::TagClose);
        REQUIRE(s.deviceSearch.toggleTag(item.key,"festival"));
        s.nativeQuery="#fest";
        REQUIRE(s.librarySuggestions()==std::vector<std::string>{"#festival"});
        ui.click(A::NativeFavorites);
        CHECK(s.past.empty());
        ui.click(A::AutoListen); // Preserve single-click insert when auto preview is off.
        ui.click(A::LibraryItem,id);
        REQUIRE(s.track(0)->devices.size()==1);
        CHECK(s.track(0)->devices.front().type=="dyn");
        CHECK(s.track(0)->devices.front().params==factoryPresets("dyn")[libraryPreset(id)->patch].params);
        REQUIRE(s.past.size()==1);
        s.run(A::Undo);
        CHECK(s.track(0)->devices.empty());
    }
}

TEST_CASE("Presets in the Add device picker use the requested slot and ARC patch","[library]") {
    NativeDesk ui;
    auto& s=ui.s;
    s.insertLibraryItem(1,0,-1);
    s.run(A::BrowseInsert,0,0);
    ui.click(A::LibraryFilter,3);
    s.nativeQuery="arc #synth";
    REQUIRE(!s.libraryResults().empty());
    auto preset=libraryPreset(s.libraryResults().front());
    REQUIRE(preset);
    REQUIRE(preset->item.category=="ARC");
    s.run(A::NativeAccept);
    REQUIRE_FALSE(s.picking);
    REQUIRE(s.track(0)->devices.size()==2);
    CHECK(s.track(0)->devices[0].type=="arc");
    CHECK(s.track(0)->devices[0].params==factoryPresets("arc")[preset->patch].params);
    CHECK(s.track(0)->devices[1].type=="eq");
}

TEST_CASE("Unified picker pages through the original native IDs at both screen sizes") {
    for(const int width:{960,1440}) {
        NativeDesk ui(width);
        auto& s=ui.s;
        s.run(A::BrowseInsert,0);
        ui.paint();
        ui.target(A::PluginBrowser,0);
        ui.target(A::BrowseInsert,0);
        ui.click(A::NativeFavorite,20);
        REQUIRE(s.deviceSearch.favorites.contains("arc"));
        std::set<int> visited;
        for(;;) {
            ui.paint();
            REQUIRE(s.pickerRows>0);
            REQUIRE(s.pickerRows+s.pickerCount==int(nativeDeviceTypes().size()));
            for(int j=0;j<s.pickerRows;++j) {
                const int id=s.libraryResults()[s.pickerTop+j];
                visited.insert(id);
                ui.target(A::LibraryItem,id);
                ui.target(A::NativeFavorite,id);
                ui.target(A::NativeTags,id);
            }
            if(s.pickerTop==s.pickerCount) break;
            const int last=s.pickerTop;
            ui.click(A::PickerScroll,s.pickerRows);
            REQUIRE(s.pickerTop>last);
        }
        REQUIRE(visited.size()==nativeDeviceTypes().size());
        ui.click(A::PickerScroll,-s.pickerRows);
        ui.click(A::NativeFavorites);
        REQUIRE(s.pickerTop==0);
        REQUIRE(s.libraryResults()==std::vector<int>{20});
        REQUIRE_FALSE(s.dirty);
        s.run(A::BrowseInsert,-1);
        ui.paint();
        ui.target(A::LibraryItem,20);
        ui.target(A::NativeTags,20);
        ui.target(A::PluginBrowser,0);
        ui.target(A::AudioTrack);
        ui.target(A::MidiTrack);
        ui.target(A::Import);
        ui.click(A::NativeFavorite,20);
        REQUIRE(s.libraryResults().empty());
        ui.click(A::NativeFavorites);
        ui.click(A::LibraryFilter,1);
        REQUIRE(s.libraryResults().size()==nativeDeviceTypes().size());
        ui.click(A::LibraryFilter,2);
        REQUIRE(s.libraryResults().empty());
        REQUIRE_FALSE(s.dirty);
    }
}

TEST_CASE("Unified filters retain catalog indices and combine starred native and VST devices") {
    NativeDesk ui;
    auto& s=ui.s;
    auto snapshot=std::make_shared<PluginCatalogState>();
    snapshot->configured=true;
    snapshot->entries={
        {"test.vst3","Test Gain","Example","Fx|Gain","",true,false},
        {"hidden.dll","Failed","Example","Fx","blocked",false,true},
        {"legacy.dll","Legacy Compressor","Example","Fx|Dynamics","",false,false}
    };
    s.plugins=snapshot;
    REQUIRE(s.libraryResults().size()==nativeDeviceTypes().size()+2);
    ui.click(A::NativeFavorite,20);
    ui.click(A::NativeFavorites);
    const std::vector<int> favorites{20,1000};
    REQUIRE(s.libraryResults()==favorites);
    ui.paint();
    ui.target(A::LibraryItem,1000);
    ui.target(A::PluginFavorite,0);
    ui.target(A::PluginTags,0);
    ui.click(A::LibraryFilter,2);
    REQUIRE(s.libraryResults()==std::vector<int>{1000});
    ui.click(A::NativeFavorites);
    s.run(A::BrowseInsert,0);
    ui.paint();
    ui.target(A::LibraryItem,1002);
    ui.target(A::PluginFavorite,2);
    ui.target(A::PluginTags,2);
    ui.click(A::PluginTags,2);
    REQUIRE(s.tagOpen);
    REQUIRE(s.tagItem.name=="Legacy Compressor");
    s.run(A::TagClose);
    ui.click(A::NativeSearch);
    s.nativeQuery="vst2";
    REQUIRE(s.libraryResults()==std::vector<int>{1002});
    ui.click(A::NativeClear);
    ui.click(A::LibraryFilter,0);
    REQUIRE(s.libraryResults().size()==nativeDeviceTypes().size()+2);
    ui.paint();
    for(int n=0;n<=s.pickerRows;++n) s.run(A::NativeMove,1);
    REQUIRE(s.pickerTop==1);
    REQUIRE(s.nativeCursor==s.pickerRows);
    ui.paint();
    ui.target(A::LibraryItem,s.libraryResults()[s.nativeCursor]);
    REQUIRE_FALSE(s.dirty);
}

TEST_CASE("Native tag completion searches across categories and keyboard insert respects position") {
    NativeDesk ui;
    auto& s=ui.s;
    REQUIRE(s.deviceSearch.toggleTag("arc","probe-lead"));
    ui.click(A::NativeSearch);
    REQUIRE(s.nativeSearchFocus);
    s.nativeQuery="#probe";
    const auto suggestions=s.librarySuggestions();
    REQUIRE_FALSE(suggestions.empty());
    REQUIRE(suggestions.front()=="#probe-lead");
    ui.click(A::NativeComplete,0);
    REQUIRE(s.nativeQuery=="#probe-lead");
    REQUIRE(s.libraryResults()==std::vector<int>{20});
    s.run(A::NativeMove,1);
    s.run(A::NativeAccept);
    REQUIRE(s.track(0)->devices.size()==1);
    REQUIRE(s.track(0)->devices[0].type=="arc");
    s.run(A::BrowseInsert,0,0);
    ui.click(A::NativeClear);
    s.nativeQuery="utility";
    s.run(A::NativeAccept);
    REQUIRE_FALSE(s.picking);
    REQUIRE(s.track(0)->devices.size()==2);
    REQUIRE(s.track(0)->devices[0].type=="utility");
    REQUIRE(s.track(0)->devices[1].type=="arc");
    s.run(A::Undo);
    REQUIRE(s.track(0)->devices.size()==1);
    REQUIRE(s.track(0)->devices[0].type=="arc");
    REQUIRE(s.deviceSearch.tags("arc")==std::vector<std::string>{"probe-lead"});
}
