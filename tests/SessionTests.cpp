#include "ui/Paint.h"
#include "core/RtGuard.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
using namespace ghovlz;
namespace {
using A=Action;
struct SessionDesk {
    Engine engine;
    std::shared_ptr<Project> project=std::make_shared<Project>(Project::makeEmpty());
    Engine& setup() {
        project->metronome=false;
        project->loop=false;
        engine.setProject(project);
        engine.prepare(48000,256);
        return engine;
    }
    Studio s{setup()};
    std::unique_ptr<Canvas> canvas=makeSoftwareCanvas(960,620);
    void add() {
        s.run(A::MidiTrack);
        auto* clip=s.selected();
        REQUIRE(clip);
        clip->notes={{0,12,64,.8f}};
        clip->automation={{"track:"+s.track(s.row)->id+":gain",{{0,-6},{4,-3}}}};
        s.navigate(View::Session);
    }
    void click(A a,int row=-99,int index=-99) {
        paintFrame(*canvas,Frame{&s});
        auto h=std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& t){
            return t.action==a && (row==-99 || row==t.row) && (index==-99 || index==t.index);
        });
        CAPTURE(int(a),row,index);
        REQUIRE(h!=s.targets.end());
        const auto r=h->box;
        const float x=r.x+(a==A::Slot?12:r.w*.5f),y=r.y+r.h*.5f;
        REQUIRE(s.hit(x,y).action==a);
        s.press(x,y);
        s.release();
    }
    float sound(int blocks) {
        float out[512]{};
        for(int j=0;j<blocks;++j) engine.process(out,nullptr,256);
        float peak=0;
        for(auto v:out) peak=std::max(peak,std::abs(v));
        return peak;
    }
};
}

TEST_CASE("Session cells copy independent clips to the playhead, clear and undo","[session]") {
    SessionDesk d;
    auto& s=d.s;
    d.add();
    auto& t=*s.track(0);
    d.click(A::CaptureSlot,0,3);
    REQUIRE(t.slots.at(3));
    const auto& slot=*t.slots[3];
    CHECK(slot.id!=t.clips[0].id);
    CHECK(slot.startQ==0);
    CHECK(slot.notes.at(0).pitch==64);
    CHECK(slot.automation.at(0).points.size()==2);
    t.clips[0].notes.clear();
    d.click(A::Slot,0,3);
    CHECK(d.engine.playing());
    CHECK(d.engine.activeSlot(t.id)==3);
    s.run(A::Stop);
    d.engine.seek(20.);
    d.click(A::SlotToArrange,0,3);
    CHECK(s.view==View::Arrangement);
    CHECK(s.selected()->id!=slot.id);
    CHECK(s.selected()->startQ==20);
    CHECK(s.selected()->notes.size()==1);
    CHECK(d.engine.activeSlot(t.id)==-1);
    s.run(A::Undo);
    CHECK(s.track(0)->clips.size()==1);
    s.navigate(View::Session);
    d.click(A::Slot,0,3);
    d.click(A::ClearSlot,0,3);
    CHECK_FALSE(s.track(0)->slots.at(3));
    CHECK(s.slots.empty());
    CHECK(d.engine.activeSlot(s.track(0)->id)==-1);
    s.run(A::Undo);
    CHECK(s.track(0)->slots.at(3).has_value());
}

TEST_CASE("Scene capture, sparse launches, paging and scene return work from a fresh project","[session]") {
    SessionDesk d;
    auto& s=d.s;
    d.add();d.add();
    s.run(A::Scene,0);
    CHECK_FALSE(d.engine.playing());
    s.select(0,0);s.clipSelection.emplace(1,0);
    d.click(A::CaptureScene);
    REQUIRE(s.track(0)->slots.at(0));
    REQUIRE(s.track(1)->slots.at(0));
    d.click(A::Scene,0);
    s.select(0,0);
    d.click(A::CaptureSlot,0,1);
    d.click(A::Scene,1);
    CHECK(s.slots.at(0)==1);
    CHECK(s.slots.at(1)==0);
    for(int i=2;i<=8;++i) s.run(A::CaptureScene);
    CHECK(s.p.scenes.size()==9);
    CHECK(s.scenePage==1);
    s.navigate(View::Perform);
    d.click(A::Scene,8);
    CHECK(s.scene==8);
    d.click(A::ScenePage,-1);
    s.navigate(View::Session);
    d.engine.seek(32);
    d.click(A::SceneToArrange,0);
    CHECK(s.clipSelection.size()==2);
    CHECK(s.track(0)->clips.back().startQ==32);
    CHECK(s.track(1)->clips.back().startQ==32);
    s.run(A::Undo);
    CHECK(s.track(0)->clips.size()==1);
    CHECK(s.track(1)->clips.size()==1);
}

TEST_CASE("Switching slots, scenes and returning to Arrange release held ARC notes","[session]") {
    SessionDesk d;
    auto& s=d.s;
    d.add();
    auto& t=*s.track(0);
    // Isolate voice release from the independently decaying reverb tail.
    t.devices.front().params={{"ampA",1},{"ampR",5},{"fx0on",0},{"fx1on",0},{"fx2on",0},{"fx3on",0}};
    t.slots.push_back(t.clips.front());
    t.slots.push_back(Clip{});
    t.clips.clear();
    s.p.loop=true;
    s.p.loopStart=0;
    s.p.loopEnd=.125;
    s.refresh();
    for(auto a:{A::Slot,A::Scene,A::Back}) {
        s.run(A::Slot,0,0);
        // An arrangement loop wrap must not release a sustained slot note.
        REQUIRE(d.sound(24)>.001f);
        if(a==A::Slot) s.run(a,0,1);
        else s.run(a,1);
        CHECK(d.sound(32)<.0001f);
    }
}

TEST_CASE("Perform can mix launched clips without leaving the scene pads","[session]") {
    SessionDesk d;d.add();d.s.run(A::CaptureScene);
    d.s.navigate(View::Perform);d.click(A::Scene,0);
    REQUIRE(d.engine.playing());
    d.click(A::Mute,0);
    CHECK(d.s.track(0)->mute);
    CHECK(d.s.view==View::Perform);
    CHECK(d.engine.activeSlot(d.s.track(0)->id)==0);
    d.click(A::MixRack);
    CHECK_FALSE(d.s.performanceMixer);
    paintFrame(*d.canvas,Frame{&d.s});
    CHECK(std::none_of(d.s.targets.begin(),d.s.targets.end(),[](auto& h){return h.action==A::Fader;}));
    d.click(A::Back);
    CHECK(d.s.view==View::Arrangement);
    CHECK(d.s.slots.empty());
    CHECK(d.s.queuedSlots.empty());
    CHECK(d.engine.activeSlot(d.s.track(0)->id)==-1);
}

TEST_CASE("Beat and bar launches start both strips on the boundary inside a callback","[session][quantized]") {
    using Grid=Engine::LaunchGrid;
    constexpr double spq=24000;
    for(auto grid:{Grid::Beat,Grid::Bar}) for(bool loop:{false,true}) {
        CAPTURE(int(grid),loop);
        auto project=std::make_shared<Project>(Project::makeEmpty());
        project->bpm=120;
        project->numerator=3;project->denominator=8;
        project->loop=loop;project->loopStart=0;project->loopEnd=.125;
        project->metronome=false;
        auto tone=std::make_shared<Media>();
        tone->id="tone";tone->sampleRate=48000;tone->channels=1;
        tone->interleaved.assign(1024,.25f);
        project->media[tone->id]=tone;
        for(int i:{0,1}) {
            Track track;
            track.type=TrackType::Audio;track.id=std::to_string(i);
            track.output="master";track.pan=i?1:-1;
            Clip c;c.id="audio"+track.id;c.mediaId=tone->id;c.lengthQ=512/spq;
            track.slots.push_back(c);
            project->tracks.push_back(track);
        }
        Engine e;e.prepare(48000,127);e.setProject(project);
        const int from=loop?2950:11866;
        const int delay=(grid==Grid::Beat?12000:36000)-from;
        e.seek(from/spq);e.play();e.launchScene(0,grid);
        CHECK(e.queuedSlot("0")==0);
        CHECK(e.activeSlot("1")==-1);
        std::vector<float> data((delay+32)*2);
        const auto hits=rtGuardHits().load();
        e.process(data.data(),nullptr,90);
        CHECK(rtGuardHits().load()==hits);
        e.publishRack();
        e.process(data.data()+180,nullptr,delay+32-90);
        CHECK(rtGuardHits().load()==hits);
        CHECK(std::all_of(data.begin(),data.begin()+delay*2,[](float v){return v==0;}));
        CHECK(std::all_of(data.begin()+delay*2,data.end(),[](float v){return std::abs(v-.25f)<1.e-5f;}));
        CHECK(e.queuedSlot("0")==-1);
        CHECK(e.activeSlot("0")==0);
        CHECK(e.activeSlot("1")==0);
    }
}

TEST_CASE("Session and Perform distinguish queued scenes, actual launches and cancellations","[session][quantized]") {
    SessionDesk d;auto& s=d.s;
    d.add();d.add();
    s.select(0,0);s.clipSelection.emplace(1,0);
    s.run(A::CaptureScene);s.run(A::CaptureScene);
    d.click(A::LaunchGrid);
    CHECK(s.launchGrid==Engine::LaunchGrid::Beat);
    d.click(A::Scene,0);
    REQUIRE(s.scene==0); // Stopped transport starts immediately.
    d.engine.seek(.8);
    d.click(A::Scene,1);
    CHECK(s.queuedScene==1);
    CHECK(s.queuedSlots.size()==2);
    CHECK(s.slots.at(0)==0);
    d.click(A::Scene,1);
    CHECK(s.queuedSlots.empty());
    d.click(A::Slot,0,1);
    d.click(A::Slot,1,1);
    d.click(A::Slot,1,1);
    CHECK(s.queuedSlots.size()==1);
    CHECK(s.queuedSlots.at(0)==1);
    d.click(A::CancelLaunch);
    CHECK(s.queuedSlots.empty());
    s.navigate(View::Perform);
    d.click(A::LaunchGrid);
    CHECK(s.launchGrid==Engine::LaunchGrid::Bar);
    d.engine.seek(3.99);
    d.click(A::Scene,1);
    CHECK(s.scene==0);
    CHECK(s.queuedScene==1);
    d.sound(2);
    paintFrame(*d.canvas,Frame{&s});
    CHECK(s.queuedSlots.empty());
    CHECK(s.scene==1);
    CHECK(s.slots.at(1)==1);
    d.click(A::Scene,0);
    d.click(A::CancelLaunch);
    CHECK(s.queuedSlots.empty());
    CHECK(s.scene==1);
    d.click(A::LaunchGrid);
    CHECK(s.launchGrid==Engine::LaunchGrid::Eighth);
    d.click(A::LaunchGrid);
    CHECK(s.launchGrid==Engine::LaunchGrid::Sixteenth);
    d.click(A::LaunchGrid);
    CHECK(s.launchGrid==Engine::LaunchGrid::Now);
    d.click(A::Scene,0);
    CHECK(s.scene==0);
}

TEST_CASE("Queued changes preserve held notes until launch and cancel on transport discontinuities","[session][quantized]") {
    SessionDesk d;auto& s=d.s;
    d.add();auto& t=*s.track(0);
    t.devices.front().params={{"ampA",1},{"ampR",5},{"fx0on",0},{"fx1on",0},{"fx2on",0},{"fx3on",0}};
    t.slots.push_back(t.clips.front());
    Clip blank;blank.id="silent";t.slots.push_back(blank);
    t.clips.clear();
    s.p.bpm=120;s.refresh();
    s.run(A::LaunchGrid,1);
    for(auto a:{A::Stop,A::Back,A::Home}) {
        d.engine.seek(.5);
        d.engine.launchSlot(t.id,0);
        s.run(A::Slot,0,1);
        CHECK(d.engine.queuedSlot(t.id)==1);
        s.run(a);
        CHECK(d.engine.queuedSlot(t.id)==-1);
    }
    d.engine.seek(.5);
    d.engine.launchSlot(t.id,0);
    s.run(A::Slot,0,1);
    CHECK(d.sound(32)>.001f);
    CHECK(d.engine.activeSlot(t.id)==0);
    CHECK(d.sound(32)<.0001f);
    CHECK(d.engine.activeSlot(t.id)==1);
}
