#include "ui/Paint.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <array>
#include <algorithm>
#include <filesystem>
#include <chrono>

using namespace ghovlz;

namespace {
using A=Action;
struct LinkDesk {
    Engine e;
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    Engine& setup() {
        p->bpm=120;p->metronome=false;p->loop=false;
        p->loopStart=.5;p->loopEnd=1.5;
        for(int r=0;r<4;++r) {
            Track t;t.takeLanesEnabled=true;t.id=t.name="mic"+std::to_string(r);
            t.output="master";t.monitoring=Monitoring::Off;t.pan=r?1.f:-1.f;
            t.inputSource=r?InputSource::Right:InputSource::Left;
            auto audio=std::make_shared<Media>();
            audio->id="import"+std::to_string(r);
            audio->sampleRate=8000;audio->channels=2;
            audio->interleaved.assign(16000,.03125f*(r+1));
            p->media[audio->id]=audio;
            Clip c;c.id=c.name="part"+std::to_string(r);c.mediaId=audio->id;c.lengthQ=2;
            if(r==2) c.startQ=.25;
            t.clips.push_back(c);
            p->tracks.push_back(t);
        }
        e.prepare(8000,128);e.setProject(p);return e;
    }
    Studio s{setup()};
    std::unique_ptr<Canvas> canvas;
    LinkDesk(int width=1440):canvas(makeSoftwareCanvas(width,width==960?620:900)) {
        s.panel=0;s.grid=3;s.span=8;s.select(0);
    }
    Target find(A a,int r=-1,int j=-1) {
        paintFrame(*canvas,Frame{&s});
        CAPTURE(int(a),r,j);
        for(const auto& h:s.targets) if(h.action==a && (r<0 || h.row==r) && (j<0 || h.index==j)) return h;
        FAIL("Missing arrangement target");
        return {};
    }
    void header(int r,bool ctrl=false,bool shift=false) {
        auto b=find(A::Track,r).box;
        REQUIRE(s.hit(b.x+63,b.y+12).action==A::Track);
        s.press(b.x+63,b.y+12,false,false,ctrl,shift);s.release();
    }
    void click(A a,int r=-1,int j=-1,double delta=0,bool copy=false) {
        const auto b=find(a,r,j).box;
        float x=b.x+b.w*.5f,y=b.y+b.h*.5f;
        REQUIRE(s.hit(x,y).action==a);
        s.press(x,y,false,false,copy);
        if(delta) s.move(x+float(delta/s.span*s.timeline.w),y);
        s.release();
    }
    void link(int last=1) {
        header(0);header(last,false,true);click(A::LinkTracks);
        REQUIRE(s.linkNumber(0)>0);REQUIRE(s.linkNumber(last)==s.linkNumber(0));
    }
    void punch() {
        link();header(0);
        click(A::Arm,0);click(A::Arm,1);
        click(A::PunchIn);click(A::PunchOut);
        REQUIRE(p->punchIn);REQUIRE(p->punchOut);
        e.seek(0);click(A::Record);
        REQUIRE(e.recording());
        std::array<float,256> input{},out{};
        for(int i=0;i<128;++i) {input[2*i]=.125f;input[2*i+1]=.25f;}
        for(int i=0;i<49 && !e.recordingStopPending();++i) e.process(out.data(),input.data(),128);
        s.finishPendingTake();
        REQUIRE_FALSE(e.recording());
        REQUIRE(s.takesOpen);
        for(int r:{0,1}) {
            REQUIRE(s.track(r)->takes.size()==2);
            REQUIRE(s.track(r)->clips.size()==3);
        }
    }
};
}

TEST_CASE("Shift and Ctrl headers select a visible range and group controls edit the real routing","[linked25]") {
    for(int width:{960,1440}) {
        LinkDesk d(width);auto& s=d.s;
        d.header(0);d.header(2,false,true);
        CHECK((s.trackSelection==std::set<std::string>{"mic0","mic1","mic2"}));
        d.header(1,true);
        REQUIRE((s.trackSelection==std::set<std::string>{"mic0","mic2"}));
        d.click(A::GroupTracks);
        REQUIRE(s.row==4);
        CHECK(s.track(0)->output==s.track(4)->id);
        CHECK(s.track(2)->output==s.track(4)->id);
        CHECK(s.track(1)->output=="master");
        d.click(A::FoldGroup,4);
        CHECK((s.arrangeRows(false)==std::vector<int>{4,1,3}));
        d.click(A::FoldGroup,4);
        d.header(0);d.header(2,false,true);
        CHECK((s.trackSelection==std::set<std::string>{"mic0","mic2"}));
        d.header(4);d.click(A::UngroupTracks);
        CHECK(s.p.tracks.size()==4);
        CHECK(s.track(2)->output=="master");
        s.run(A::Undo);
        CHECK(s.groupSize(4)==2);
    }
}

TEST_CASE("Linked clip commands match both boundaries and leave unlinked and off-grid neighbors alone","[linked25]") {
    LinkDesk d;auto& s=d.s;
    d.link(2);d.click(A::MoveClip,0,0);
    REQUIRE(s.clipSelection.size()==2);
    CHECK(s.selectedClip(1,0));
    const auto history=s.past.size();
    d.e.seek(1);d.click(A::Split);
    CHECK(s.past.size()==history+1);
    for(int r:{0,1}) {
        REQUIRE(s.track(r)->clips.size()==2);
        CHECK(s.track(r)->clips[1].offsetQ==1.);
        CHECK(s.selectedClip(r,1));
    }
    d.click(A::Duplicate);
    for(int r:{0,1}) {
        REQUIRE(s.track(r)->clips.size()==3);
        CHECK(s.track(r)->clips[2].startQ==2.);
        CHECK(s.track(r)->clips[2].id!=s.track(r)->clips[1].id);
    }
    d.click(A::Delete);
    for(int r:{0,1}) CHECK(s.track(r)->clips.size()==2);
    for(int r:{2,3}) CHECK(s.track(r)->clips.size()==1);
    d.click(A::Undo);
    for(int r:{0,1}) CHECK(s.track(r)->clips.size()==3);
    d.click(A::Undo);d.click(A::Undo);
    CHECK(s.past.size()==history);
    for(int r:{0,1,2,3}) CHECK(s.track(r)->clips.size()==1);
    d.header(0);d.click(A::UnlinkTracks);
    CHECK(s.track(0)->editLink.empty());
    CHECK(s.linkNumber(1)>0);CHECK(s.linkNumber(2)==s.linkNumber(1));
    d.click(A::MoveClip,0,0);
    CHECK(s.clipSelection.size()==1);
}

TEST_CASE("Linked drags match trims fades moves and copies in a single undo step","[linked25]") {
    LinkDesk d;auto& s=d.s;
    d.link(2);d.click(A::MoveClip,0,0);
    const auto n=s.past.size();
    d.click(A::Trim,0,0,-.5);d.click(A::FadeIn,0,0,.25);d.click(A::FadeOut,1,0,-.25);
    d.click(A::MoveClip,0,0,1.);
    CHECK(s.past.size()==n+4);
    for(int r:{0,1}) {
        auto& c=s.track(r)->clips[0];
        CHECK(c.lengthQ==1.5);CHECK(c.startQ==1.);
        CHECK(c.fadeInQ==Catch::Approx(.25).margin(1e-5));
        CHECK(c.fadeOutQ==Catch::Approx(.25).margin(1e-5));
    }
    d.click(A::MoveClip,1,0,2.,true);
    for(int r:{0,1}) {
        REQUIRE(s.track(r)->clips.size()==2);
        CHECK(s.track(r)->clips[1].startQ==3.);
    }
    for(int r:{2,3}) {
        CHECK(s.track(r)->clips.size()==1);CHECK(s.track(r)->clips[0].lengthQ==2.);
        CHECK(s.track(r)->clips[0].fadeInQ==0.);
    }
    for(int i=0;i<5;++i) s.run(A::Undo);
    CHECK(s.past.size()==n);
    for(int r:{0,1}) CHECK(s.track(r)->clips[0].lengthQ==2.);
}

TEST_CASE("Punch over an imported pair stores both originals and restores linked comp membership on reopen","[linked25]") {
    namespace fs=std::filesystem;
    LinkDesk d;auto& s=d.s;
    d.punch();
    for(int r:{0,1}) {
        const auto& t=*s.track(r);
        CHECK(t.takes[0].mediaId=="import"+std::to_string(r));
        CHECK(t.takes[0].startQ==0.);
        CHECK(t.takes[0].lengthQ==2.);
        CHECK(t.clips.back().takeId==t.takes[1].id);
        CHECK(t.clips.back().startQ==Catch::Approx(.5));
        CHECK(t.clips.back().lengthQ==Catch::Approx(1.));
        CHECK(t.clips.back().recordedSource==(r?InputSource::Right:InputSource::Left));
        CHECK(t.clips.front().takeId==t.takes[0].id);
        CHECK(t.clips[1].offsetQ==Catch::Approx(1.5));
    }
    for(int lane:{0,1}) {
        REQUIRE_FALSE(s.track(0)->takes[lane].passId.empty());
        CHECK(s.track(0)->takes[lane].passId==s.track(1)->takes[lane].passId);
    }
    CHECK(s.track(0)->takes[1].mediaId==s.track(1)->takes[1].mediaId);
    const auto folder=fs::temp_directory_path()/("ghovlz-links-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(d.p->saveToFolder(folder.string()));
    Project loaded;
    REQUIRE(loaded.loadFromFolder(folder.string()));
    for(auto& [id,_]:loaded.media) fs::remove(folder/"audio"/(id+".wav"));
    fs::remove(folder/"audio");fs::remove(folder/"project.json");fs::remove(folder);
    s.reset(std::move(loaded));s.panel=0;s.span=4;s.grid=3;
    CHECK(s.p.punchIn);CHECK(s.p.punchOut);
    REQUIRE(s.linkNumber(0)>0);CHECK(s.linkNumber(0)==s.linkNumber(1));
    REQUIRE(s.track(0)->takes.size()==2);REQUIRE(s.track(1)->takes.size()==2);
    // A pass must follow its stable ID even when the other mic has a
    // different local take order. The imports have different media IDs.
    std::swap(s.track(1)->takes[0],s.track(1)->takes[1]);
    d.click(A::ToggleTakes,0);
    d.click(A::TakeUse,0,0);
    for(int r:{0,1}) {
        REQUIRE(s.track(r)->clips.size()==1);
        CHECK(s.track(r)->clips.front().mediaId=="import"+std::to_string(r));
    }
    auto b=d.find(A::TakeSwipe,0,1).box;
    auto time=[&](double at){return s.timeline.x+float(at/s.span*s.timeline.w);};
    s.press(time(.75),b.y+b.h/2);
    REQUIRE(s.drag.action==A::TakeSwipe);
    s.move(time(1.25),b.y+b.h/2);s.release();
    for(int r:{0,1}) {
        REQUIRE(s.track(r)->clips.size()==3);
        const auto& phrase=s.track(r)->clips.back();
        CHECK(phrase.takeId==s.track(r)->takes[1-r].id);
        CHECK(phrase.startQ==Catch::Approx(.75));
        CHECK(phrase.lengthQ==Catch::Approx(.5));
        CHECK(phrase.offsetQ==Catch::Approx(.25));
    }
    s.run(A::Undo);
    for(int r:{0,1}) CHECK(s.track(r)->clips.size()==1);
    s.track(1)->takes[0].passId="unrelated";
    const auto n=s.past.size();
    d.click(A::TakeUse,0,1);
    CHECK(s.past.size()==n);
    for(int r:{0,1}) CHECK(s.track(r)->clips.size()==1);
}

TEST_CASE("Undoing one punch restores all the original imported clips and IDs","[linked25]") {
    LinkDesk d;auto& s=d.s;
    d.punch();
    s.run(A::Undo);
    for(int r:{0,1}) {
        REQUIRE(s.track(r)->clips.size()==1);
        CHECK(s.track(r)->clips.front().id=="part"+std::to_string(r));
        CHECK(s.track(r)->clips.front().takeId.empty());
        CHECK(s.track(r)->takes.empty());
    }
    s.run(A::Redo);
    for(int r:{0,1}) CHECK(s.track(r)->takes.size()==2);
}

