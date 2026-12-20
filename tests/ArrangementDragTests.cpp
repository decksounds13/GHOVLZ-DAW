#include "ui/Paint.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
using namespace ghovlz;
namespace {
using A=Action;
struct ArrangeDesk {
    Engine e;
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    Engine& setup() {
        p->loopEnd=32;
        for(int i=0;i<5;++i) {
            Track t;
            t.name=t.id="channel"+std::to_string(i);
            t.type=i<3?TrackType::Audio:TrackType::Midi;
            t.output="master";
            DeviceState d;
            d.type="utility";d.name="Utility";d.id="fx"+std::to_string(i);
            t.devices.push_back(d);
            Clip c;
            c.id="part"+std::to_string(i);c.name=c.id;
            c.startQ=i==0?4.25:4;c.lengthQ=4;
            if(i<3) c.mediaId="wav";
            else c.notes.push_back({0,1,60,.8f});
            c.automation={{"track:"+t.id+":gain",{{0,-6}}},
                          {"device:"+d.id+":@input",{{0,-1}}}};
            t.clips.push_back(c);
            p->tracks.push_back(t);
        }
        e.setProject(p);e.prepare(48000,256);return e;
    }
    Studio s{setup()};
    std::unique_ptr<Canvas> c=makeSoftwareCanvas(1440,900);
    ArrangeDesk() {s.panel=0;s.select(0,0);paint();}
    void paint(){paintFrame(*c,Frame{&s});}
    Rect find(A a,int row) {
        for(auto& h:s.targets) if(h.action==a && h.row==row) return h.box;
        FAIL("missing cell");
        return {};
    }
    float mid(int row) {auto r=find(A::Lane,row);return r.y+r.h*.5f;}
    float x(double q) {return s.timeline.x+float(q/s.span)*s.timeline.w;}
    void grab(int r=0,bool copy=false,bool shift=false) {
        const auto a=find(A::MoveClip,r);
        REQUIRE(s.hit(a.x+16,a.y+9).action==A::MoveClip);
        s.press(a.x+16,a.y+9,false,false,copy,shift);
    }
};
}
TEST_CASE("Marquee selects intersecting clips across tracks without seeking or editing", "[arrange]") {
    ArrangeDesk d;auto& s=d.s;
    d.e.seek(15);
    s.press(d.x(11),d.mid(1));s.move(d.x(6),d.mid(0));
    REQUIRE(s.preview.marquee.size()==2);d.paint();s.release();
    CHECK(s.selectedClip(0,0));CHECK(s.selectedClip(1,0));
    CHECK(d.e.playhead()==15);CHECK(s.past.empty());
    s.press(d.x(14),d.mid(3),false,false,false,true);
    s.move(d.x(7),d.mid(4));s.release();
    CHECK(s.clipSelection.size()==4);
    s.press(d.x(10),d.mid(1));s.move(d.x(6),d.mid(1));s.cancelArrangementDrag();
    CHECK(s.clipSelection.size()==4);
    s.press(d.x(17),d.mid(0));s.release();
    CHECK(d.e.playhead()==17);CHECK(s.clipSelection.empty());
}
TEST_CASE("Vertical moves preserve timing and remap clip envelopes on a compatible track", "[arrange]") {
    ArrangeDesk d;auto& s=d.s;
    d.grab();s.move(s.mx,d.mid(1));
    REQUIRE(s.preview.valid);
    CHECK(s.track(0)->clips.size()==1);CHECK(s.past.empty());
    d.paint();s.release();
    CHECK(s.track(0)->clips.empty());
    REQUIRE(s.selected());CHECK(s.selected()->id=="part0");CHECK(s.row==1);
    CHECK(s.selected()->startQ==4.25);
    CHECK(s.selected()->automation[0].id=="track:channel1:gain");
    CHECK(s.selected()->automation[1].id=="device:fx1:@input");
    s.run(A::Undo);CHECK(s.track(0)->clips.size()==1);
    REQUIRE(s.track(1)->clips.size()==1);
    CHECK(s.track(0)->clips[0].automation[1].id=="device:fx0:@input");
    s.run(A::Redo);CHECK(s.track(0)->clips.empty());
}
TEST_CASE("Group drops are atomic even when destination rows overlap the source", "[arrange]") {
    ArrangeDesk d;auto& s=d.s;
    d.grab(1,false,true);s.release();
    REQUIRE(s.clipSelection.size()==2);
    d.grab();s.move(d.x(18),d.mid(2));CHECK_FALSE(s.preview.valid);s.release();
    CHECK(s.past.empty());CHECK(s.clipSelection.size()==2);
    d.grab();s.move(s.mx,d.mid(1));s.release();
    CHECK(s.track(0)->clips.empty());
    REQUIRE(s.track(1)->clips.size()==1);
    CHECK(s.track(1)->clips[0].id=="part0");
    REQUIRE(s.track(2)->clips.size()==1);
    CHECK(s.track(2)->clips[0].id=="part1");
    CHECK(s.selectedClip(1,0));CHECK(s.selectedClip(2,0));
    s.run(A::Undo);CHECK(s.track(2)->clips[0].id=="part2");
    s.run(A::Redo);CHECK(s.track(2)->clips[0].id=="part1");
    CHECK(s.past.size()==1);
}
TEST_CASE("Ctrl drag copies MIDI without moving the source and invalid or cancelled drops keep redo", "[arrange]") {
    ArrangeDesk d;auto& s=d.s;
    d.grab(3,true);s.move(s.mx,d.mid(4));s.release();
    REQUIRE(s.selected());CHECK(s.row==4);
    CHECK(s.selected()->id!=s.track(3)->clips[0].id);
    CHECK(s.selected()->notes.size()==1);
    s.run(A::Undo);d.paint();REQUIRE(s.future.size()==1);
    d.grab(3,true);s.move(d.x(14),d.mid(4));s.cancelArrangementDrag();s.release();
    d.grab(3);s.move(d.x(14),d.mid(1));s.release();
    d.grab(3);s.move(d.x(14),d.mid(4));s.move(d.x(14),0);s.release();
    CHECK(s.track(3)->clips.size()==1);
    CHECK(s.future.size()==1);CHECK(s.past.empty());
}

TEST_CASE("Focus frames a multitrack selection and Back retraces framing without editing", "[arrange][zoom24]") {
    ArrangeDesk d;auto& s=d.s;
    d.e.seek(12);
    s.left=17.25;s.span=8;
    s.track(4)->clips[0].startQ=10;
    s.clipSelection.emplace(4,0);
    s.run(A::FocusClips);
    CHECK(s.left<4.25);CHECK(s.left>3.);
    CHECK(s.left+s.span>14.);CHECK(s.left+s.span<15.);
    const auto x=s.left,range=s.span;
    s.run(A::FocusClips);
    s.run(A::Fit);
    CHECK(s.left==0);CHECK(s.span==32);
    s.run(A::ZoomBack);
    CHECK(s.left==x);CHECK(s.span==range);
    s.run(A::Scroll,1);
    s.run(A::ZoomBack);
    CHECK(s.left==17.25);CHECK(s.span==8);
    CHECK(s.zoomHistory.empty());
    CHECK(s.clipSelection.size()==2);
    CHECK(d.e.playhead()==12);
    CHECK(s.past.empty());CHECK_FALSE(s.dirty);
}

TEST_CASE("Focus handles short clips, the active loop and an empty timeline", "[arrange][zoom24]") {
    ArrangeDesk d;auto& s=d.s;
    s.selected()->startQ=0;s.selected()->lengthQ=.125;
    s.run(A::FocusClips);
    CHECK(s.left==0);CHECK(s.span==.25);
    s.select(0);s.p.loop=false;
    s.run(A::FocusClips);
    CHECK(s.left==0);CHECK(s.span==.25);
    s.p.loop=true;s.p.loopStart=8;s.p.loopEnd=12;
    s.run(A::FocusClips);
    CHECK(s.left<8);CHECK(s.left+s.span>12);
    CHECK(s.zoomHistory.size()==2);
    s.reset(Project::makeEmpty());
    CHECK(s.zoomHistory.empty());
}

TEST_CASE("Arrange zoom controls stay clickable beside edits and automation paging", "[arrange][zoom24]") {
    ArrangeDesk d;auto& s=d.s;
    s.browserWidth=540;s.headerWidth=420;
    for(int width:{960,1530,1624,1693}) {
        CAPTURE(width);
        d.c=makeSoftwareCanvas(width,620);
        for(bool automation:{false,true}) {
            CAPTURE(automation);
            s.automationOpen=automation;
            s.automationPins={"track:channel0:gain","track:channel0:pan","device:fx0:@input",
                              "device:fx0:@output","device:fx0:@bypass","device:fx0:width","device:fx0:mono"};
            d.paint();
            const auto edge=automation?d.find(A::ScrollLanes,1):d.find(A::LoopAll,-1);
            CHECK(edge.x+edge.w<=d.find(A::Grid,5).x);
            CHECK(d.find(A::Grid,5).x<d.find(A::Grid,-1).x);
            auto click=[&](A a) {
                d.paint();
                const auto b=d.find(a,-1);
                const float x=b.x+b.w/2,y=b.y+b.h/2;
                REQUIRE(s.hit(x,y).action==a);
                s.press(x,y);s.release();
            };
            click(A::FocusClips);CHECK(s.span<5.);
            click(A::ZoomBack);CHECK(s.span==32.);
            click(A::OptimizeWidth);CHECK(s.fitWidth);CHECK(s.zoomHistory.empty());
            click(A::OptimizeWidth);CHECK_FALSE(s.fitWidth);CHECK(s.span==32.);
            click(A::OptimizeHeight);CHECK(s.evenHeights);click(A::OptimizeHeight);CHECK_FALSE(s.evenHeights);
        }
    }
}
