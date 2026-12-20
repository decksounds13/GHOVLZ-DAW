#include "FixtureHost.h"
#include "ui/Paint.h"
#include "host/PluginHost.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>

using namespace ghovlz;
namespace {
using A=Action;
struct LibraryDesk {
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeShowcase());
    Engine engine;
    Studio s;
    std::unique_ptr<Canvas> canvas;
    Engine& setup() {engine.setProject(p);engine.prepare(48000,256);return engine;}
    LibraryDesk(int width=1440):s(setup()),canvas(makeSoftwareCanvas(width,width==960?620:900)){}
    void paint(){paintFrame(*canvas,Frame{&s});}
    Rect cell(A action,int row=-99) {
        const auto found=std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& t){
            return t.action==action && (row==-99 || t.row==row);
        });
        INFO("Requested action "<<int(action)<<" row "<<row);
        REQUIRE(found!=s.targets.end());
        return found->box;
    }
    void start(int id=20) {
        paint();
        auto b=cell(A::LibraryItem,id);
        s.press(b.x+b.w*.5f,b.y+b.h*.5f);
        REQUIRE(s.libraryDrag);
    }
    void hover(Rect b) {s.move(b.x+b.w*.5f,b.y+b.h*.5f);paint();}
};
}

TEST_CASE("A shared left library stays usable and resizable in every view","[library]") {
    for(int width:{960,1440}) {
        LibraryDesk d(width);
        auto& s=d.s;
        for(auto v:{View::Arrangement,View::Mixer,View::Session,View::Perform,View::Piano,
                    View::Device,View::Assistant,View::Browser}) {
            CAPTURE(width,int(v));
            s.navigate(v);
            d.paint();
            CHECK(s.library.x==0);
            CHECK(s.library.w==s.browserWidth);
            auto b=d.cell(A::BrowserResize);
            s.press(b.x+4,b.y+8);
            s.move(b.x+12,b.y+8);
            s.release();
            REQUIRE(s.browserWidth>210);
            s.browserWidth=210;
            d.paint();
            for(const auto& t:s.targets) {
                if(t.action==A::Track || t.action==A::Lane || t.action==A::Scene ||
                   t.action==A::Fader || t.action==A::EditDevice || t.action==A::PianoSeek)
                    CHECK(t.box.x>=s.library.w);
            }
            auto input=d.cell(A::NativeSearch);
            CHECK(s.hit(input.x+5,input.y+5).action==A::NativeSearch);
            s.run(A::ToggleLibrary);
            d.paint();
            CHECK(s.library.w==0);
            s.run(A::ToggleLibrary);
        }
    }
}

TEST_CASE("Drag a library device onto an arrangement, session or mixer channel and undo","[library]") {
    LibraryDesk d;
    auto& s=d.s;
    s.track(0)->type=TrackType::Midi;s.track(0)->clips.clear();s.refresh();
    for(auto view:{View::Arrangement,View::Session,View::Mixer,View::Device}) {
        CAPTURE(int(view));
        s.navigate(view);
        s.select(1);
        const auto before=s.track(0)->devices.size();
        d.start();
        d.hover(d.cell(view==View::Arrangement?A::Lane:A::Track,0));
        REQUIRE(s.deviceDrop().row==0);
        s.release();
        REQUIRE(s.row==0);
        CHECK(s.view==view);
        REQUIRE(s.track(0)->devices.size()==before+1);
        CHECK(s.track(0)->devices.back().type=="arc");
        s.run(A::Undo);
        REQUIRE(s.track(0)->devices.size()==before);
    }
}

TEST_CASE("Library drops can target a rack boundary, be cancelled, or miss safely","[library]") {
    LibraryDesk d(960);
    auto& s=d.s;
    s.navigate(View::Device);
    s.select(4);
    const auto n=s.track(4)->devices.size();
    d.start();
    s.move(s.rackArea.x+12,s.rackArea.y+54);
    REQUIRE(s.deviceDrop().slot==0);
    s.cancelRackDrag();s.release();
    CHECK_FALSE(s.libraryDrag);
    CHECK(s.past.empty());
    d.start();
    s.move(2,2);s.release();
    CHECK(s.past.empty());
    d.start();
    s.move(s.rackArea.x+12,s.rackArea.y+54);
    s.release();
    REQUIRE(s.track(4)->devices.size()==n+1);
    CHECK(s.track(4)->devices[0].type=="arc");
    REQUIRE(s.past.size()==1);
}

TEST_CASE("Views without visible strips offer temporary channel targets during library drags","[library]") {
    LibraryDesk d(960);
    auto& s=d.s;
    for(auto view:{View::Piano,View::Perform,View::Assistant}) {
        CAPTURE(int(view));
        s.navigate(view);
        d.start();
        s.move(400,140);
        d.paint();
        s.wheel(-1,false,false);
        d.paint();
        const auto before=s.p.master.devices.size();
        d.hover(d.cell(A::LibraryDrop,int(s.p.tracks.size())));
        s.release();
        REQUIRE(s.p.master.devices.size()==before+1);
        REQUIRE(s.view==view);
        d.paint();
        CHECK(std::none_of(s.targets.begin(),s.targets.end(),[](auto& t){return t.action==A::LibraryDrop;}));
        s.run(A::Undo);
    }
}

TEST_CASE("A VST library drag follows the module path across a catalog re-sort","[library][plugins]") {
    LibraryDesk d;
    auto& s=d.s;
    d.engine.setPluginHost(fixtureHost());
    auto snapshot=std::make_shared<PluginCatalogState>();
    snapshot->entries={{GHOVLZ_TEST_GAIN,"Test Gain","Decksounds","Fx"},{"missing.vst3","Other","Other","Fx"}};
    s.plugins=snapshot;
    s.navigate(View::Mixer);
    const auto before=s.track(0)->devices.size();
    d.start(1000);
    auto next=std::make_shared<PluginCatalogState>(*snapshot);
    std::swap(next->entries[0],next->entries[1]);
    s.plugins=next;
    d.hover(d.cell(A::Track,0));
    s.release();
    REQUIRE(s.track(0)->devices.size()==before+1);
    CHECK(s.track(0)->devices.back().pluginPath==GHOVLZ_TEST_GAIN);
    d.start(1001);
    s.plugins=std::make_shared<PluginCatalogState>();
    d.hover(d.cell(A::Track,0));
    s.release();
    CHECK(s.track(0)->devices.size()==before+1);
    CHECK(s.past.size()==1);
}

TEST_CASE("ARC dragged from the library onto GTR L leaves the audio channel untouched","[placement][library]") {
    for(auto view:{View::Arrangement,View::Session,View::Mixer,View::Device}) {
        CAPTURE(int(view));
        LibraryDesk d;auto& s=d.s;auto& g=*s.track(0);g.name="GTR L";
        REQUIRE(g.type==TrackType::Audio);
        s.navigate(view);s.select(1);
        const auto before=g.devices.size(),clips=g.clips.size();
        d.start(20);d.hover(d.cell(view==View::Arrangement?A::Lane:A::Track,0));
        REQUIRE(s.deviceDrop().row==0);s.release();
        CHECK(s.status==instrumentWarning);CHECK(s.row==1);CHECK(g.devices.size()==before);
        CHECK(g.clips.size()==clips);CHECK(s.past.empty());CHECK_FALSE(s.movingDevice);
    }
}
