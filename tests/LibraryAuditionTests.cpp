#include "ui/Paint.h"
#include "dsp/Presets.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <thread>
using namespace ghovlz;

namespace {
using A=Action;
struct AuditionDesk {
    Engine engine;
    std::unique_ptr<Canvas> canvas;
    Studio s;
    Engine& setup() {
        auto p=std::make_shared<Project>(Project::makeEmpty());
        for(auto id:{"one","two"}) {
            Track t;
            t.name=t.id=id;t.type=TrackType::Midi;t.output="master";
            p->tracks.push_back(t);
        }
        engine.setProject(p);engine.prepare(48000,256);
        return engine;
    }
    explicit AuditionDesk(int width=960)
        :canvas(makeSoftwareCanvas(width,width==960?620:900)),s(setup()) {
        s.select(0);
        s.browserWidth=width==960?178:300;
        s.run(A::LibraryFilter,3);
        s.nativeQuery="South Slide";
    }
    void paint() {paintFrame(*canvas,Frame{&s});}
    Rect target(A action,int id=-99) {
        const auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& t) {
            return t.action==action && (id==-99 || t.row==id);
        });
        INFO("Action "<<int(action)<<" for "<<id);
        REQUIRE(it!=s.targets.end());
        const auto b=it->box;
        auto actual=s.hit(b.x+b.w*.5f,b.y+b.h*.5f);
        REQUIRE(actual.action==action);
        REQUIRE(actual.row==it->row);
        return b;
    }
    void click(A action,int id=-99,bool twice=false) {
        paint();
        const auto b=target(action,id);
        s.press(b.x+b.w*.5f,b.y+b.h*.5f,twice);
        s.release();
    }
    void wait() {
        for(int i=0;i<5000 && s.audition.pending;++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            s.pollLibraryAudition();
        }
        INFO(s.status);
        REQUIRE(s.audition.playing);
        REQUIRE(engine.previewProgress()>=0);
    }
};

TEST_CASE("Library click plays only the selected sound, double click commits once","[library28]") {
    AuditionDesk d;
    auto& s=d.s;
    REQUIRE(s.libraryResults().size()==1);
    const int id=s.libraryResults().front();
    const auto before=d.engine.playhead();
    const auto dirty=s.dirty;
    s.nativeSearchFocus=true;
    s.sound.previewPending=s.sound.previewBusy=true;
    const auto ticket=s.sound.listenTicket;
    d.click(A::LibraryItem,id);
    d.wait();
    CHECK_FALSE(s.sound.previewBusy);
    CHECK_FALSE(s.sound.previewPending);
    CHECK(s.sound.listenTicket>ticket);
    CHECK(s.nativeSearchFocus);
    CHECK(d.engine.previewGain()==.75f);
    float out[512]{};
    bool audible=false;
    for(int i=0;i<30;++i) {
        d.engine.process(out,nullptr,256);
        for(float v:out) if(v>.002f) audible=true;
    }
    CHECK(audible);
    CHECK_FALSE(d.engine.playing());
    CHECK(d.engine.playhead()==before);
    CHECK(s.past.empty());
    CHECK(s.dirty==dirty);
    CHECK(s.track(0)->devices.empty());
    d.paint();
    const auto slider=d.target(A::PreviewLevel);
    s.press(slider.x+slider.w*.5f,slider.y+8);
    CHECK(d.engine.previewGain()==.5f);
    s.move(slider.x-20,slider.y);
    CHECK(d.engine.previewGain()==0);
    s.move(slider.x+slider.w+20,slider.y);
    s.release();
    CHECK(d.engine.previewGain()==1);
    d.click(A::PreviewLevel,-1,true);
    CHECK(d.engine.previewGain()==.75f);
    auto first=s.audition.cache.front().audio;
    d.click(A::ListenPreset,id);
    CHECK_FALSE(s.audition.active());
    CHECK(d.engine.previewGain()==1);
    CHECK(d.engine.previewProgress()<0);
    d.engine.play();
    d.click(A::LibraryItem,id);
    CHECK(s.audition.playing);
    CHECK(s.audition.cache.front().audio==first);
    d.engine.process(out,nullptr,256);
    CHECK(d.engine.playing());
    CHECK(d.engine.playhead()>before);
    d.click(A::LibraryItem,id,true);
    CHECK_FALSE(s.audition.active());
    REQUIRE(s.track(0)->devices.size()==1);
    CHECK(s.track(0)->devices.front().name=="ARC / South Slide");
    CHECK(s.past.size()==1);
}

TEST_CASE("The new selection wins and picker Enter inserts the auditioned effect","[library28]") {
    AuditionDesk d(1440);
    auto& s=d.s;
    s.run(A::BrowseInsert,0);
    s.nativeQuery="dyn";
    d.paint();
    const auto list=s.libraryResults();
    REQUIRE(list.size()>=2);
    s.run(A::NativeMove,1);
    CHECK(s.audition.id==list[0]);
    s.run(A::NativeMove,1);
    d.wait();
    CHECK(s.audition.id==list[1]);
    CHECK(s.audition.cache.front().id==list[1]);
    CHECK(s.audition.cache.front().wetStart>0);
    REQUIRE(s.picking);
    d.paint();
    d.target(A::PreviewLevel);
    d.target(A::AutoListen);
    d.target(A::ListenPreset,list[1]);
    CHECK(s.past.empty());
    // A wheel scroll can move the playing row off screen.
    s.pickerTop=3;
    s.pickerRows=4;
    s.run(A::NativeAccept);
    CHECK_FALSE(s.picking);
    CHECK_FALSE(s.audition.active());
    REQUIRE(s.track(0)->devices.size()==1);
    const auto& chosen=*libraryPreset(list[1]);
    CHECK(s.track(0)->devices.front().params==factoryPresets(chosen.item.path).at(chosen.patch).params);
}

TEST_CASE("Dragging a preset skips audition and drops on the destination channel","[library28]") {
    AuditionDesk d(1440);
    auto& s=d.s;
    d.click(A::LibraryItem);
    d.wait();
    d.paint();
    const auto item=d.target(A::LibraryItem);
    const auto dest=d.target(A::Lane,1);
    s.press(item.x+35,item.y+10);
    s.move(dest.x+dest.w*.5f,dest.y+10);
    CHECK_FALSE(s.audition.active());
    s.release();
    CHECK(s.track(0)->devices.empty());
    REQUIRE(s.track(1)->devices.size()==1);
    CHECK(s.track(1)->devices.front().name=="ARC / South Slide");
    REQUIRE(s.past.size()==1);
    s.run(A::Undo);
    CHECK(s.track(1)->devices.empty());
}

TEST_CASE("Pending renders are retired when the browser or session changes","[library28]") {
    AuditionDesk d;
    auto& s=d.s;
    const int id=s.libraryResults().front();
    s.run(A::ListenPreset,id);
    CHECK(s.audition.pending);
    s.nativeQuery="rave";
    s.pollLibraryAudition();
    CHECK_FALSE(s.audition.active());
    s.nativeQuery="South Slide";
    s.run(A::ListenPreset,id);
    s.run(A::ToggleLibrary);
    CHECK_FALSE(s.audition.active());
    s.run(A::ToggleLibrary);
    s.outputAvailable=false;
    s.run(A::ListenPreset,id);
    CHECK_FALSE(s.audition.active());
    s.outputAvailable=true;
    s.run(A::ListenPreset,id);
    d.wait();
    s.stop();
    CHECK_FALSE(s.audition.active());
    CHECK(d.engine.previewProgress()<0);
    s.track(0)->arm=true;
    d.engine.setArm(s.track(0)->id,true);
    d.engine.setRecording(true);
    REQUIRE(d.engine.recording());
    s.run(A::ListenPreset,id);
    CHECK_FALSE(s.audition.active());
    CHECK(s.past.empty());
    d.engine.stop();
}

TEST_CASE("Manual preview works with automatic preview off and restores click to add","[library28]") {
    AuditionDesk d;
    auto& s=d.s;
    d.click(A::AutoListen);
    CHECK_FALSE(s.audition.automatic);
    const int id=s.libraryResults().front();
    d.click(A::ListenPreset,id);
    d.wait();
    CHECK(s.track(0)->devices.empty());
    d.click(A::LibraryItem,id);
    CHECK_FALSE(s.audition.active());
    CHECK(s.track(0)->devices.size()==1);
}
}

TEST_CASE("In compact layouts repeated arrow previews respect the cache and leave a playable row","[library28]") {
    AuditionDesk d;
    auto& s=d.s;
    s.scope.visible=true;
    s.nativeQuery="#m";
    s.nativeSearchFocus=true;
    d.paint();
    const auto player=d.target(Action::AutoListen);
    const auto first=d.target(Action::LibraryItem);
    CHECK(first.y+first.h<player.y);
    s.nativeQuery="#modern";
    s.run(Action::LibraryFilter,3);
    d.paint();
    REQUIRE(s.audition.focused);
    REQUIRE(s.libraryResults().size()>10);
    for(int n=0;n<10;++n) {
        s.run(Action::NativeMove,1);
        d.wait();
        CHECK(s.audition.id==s.libraryResults()[n]);
        CHECK(s.audition.cache.size()<=8);
    }
    s.run(Action::AutoListen);
    s.run(Action::NativeMove,1);
    CHECK_FALSE(s.audition.active());
    CHECK(s.audition.id<0);
    s.run(Action::ListenPreset,-1);
    d.wait();
    CHECK(s.audition.id==s.libraryResults()[10]);
    CHECK(s.past.empty());
}
