#include "ui/Paint.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>

using namespace ghovlz;
namespace {
using A=Action;
struct PianoDesk {
    Engine engine;
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    Engine& prepare() {
        Track t;
        t.id="lead"; t.name="Lead"; t.type=TrackType::Midi;
        Clip c;
        c.id="fill";c.name="Fill";c.lengthQ=16;c.startQ=4;
        c.notes={{1,.5,63,.25f},{5,2,60,.2f},{8,1,64,.4f},{10,.5,62,.7f},{12,3,65,.9f},{15,.25,61,.8f}};
        t.clips.push_back(c);
        c.id="second";c.startQ=24;c.lengthQ=32;
        t.clips.push_back(c);
        p->tracks.push_back(t);
        engine.setProject(p);
        engine.prepare(48000,128);
        return engine;
    }
    Studio s{prepare()};
    std::unique_ptr<Canvas> canvas;
    explicit PianoDesk(bool docked):canvas(makeSoftwareCanvas(docked?960:1440,docked?620:900)) {
        s.select(0,0);
        if(docked) s.run(A::DockPiano); else s.navigate(View::Piano);
        paint();
    }
    void paint() {paintFrame(*canvas,Frame{&s});}
    Rect box(A a,int i=-1,bool visible=true) {
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& t){return t.action==a && (i<0 || t.index==i);});
        CAPTURE(int(a),i);
        CHECK((it!=s.targets.end())==visible);
        return it==s.targets.end()?Rect{}:it->box;
    }
    void zoom() {
        s.move(s.keys.x+s.keys.w/2,s.keys.y+6);
        s.wheel(1,true,false);
        CHECK(s.pianoSpan==Catch::Approx(8));
        CHECK(s.pianoLeft==Catch::Approx(4));
        s.wheel(-1,false,true);
        CHECK(s.pianoLeft==Catch::Approx(6));
        paint();
    }
    float x(double beat) const {return s.keys.x+float((beat-s.pianoLeft)*s.keys.w/s.pianoSpan);}
};
}

TEST_CASE("Piano zoom and pan keep ruler, notes, edges, stems and draw on the same beat","[piano]") {
    for(bool docked:{true,false}) {
        PianoDesk d(docked);auto& s=d.s;
        d.zoom();
        CHECK(s.past.empty());
        CHECK(d.box(A::MoveNote,1).x==Catch::Approx(s.keys.x));
        d.box(A::Velocity,1,false);
        d.box(A::MoveNote,0,false);
        d.box(A::MoveNote,5,false);
        d.box(A::ResizeNote,4,false);
        auto r=d.box(A::MoveNote,2);
        CHECK(r.x==Catch::Approx(d.x(8)));
        auto ruler=d.box(A::PianoSeek);
        s.press(d.x(9),ruler.y+6);s.release();
        CHECK(d.engine.playhead()==Catch::Approx(13));
        s.press(d.x(9.35),s.keys.y+5,true);s.release();
        REQUIRE(s.selected()->notes.size()==7);
        CHECK(s.selected()->notes.back().startQ==Catch::Approx(9.25));
        d.paint();
        auto grip=d.box(A::ResizeNote,2);
        s.press(grip.x+1,grip.y+2);
        s.move(grip.x+1+s.keys.w/8,grip.y+2);s.release();
        CHECK(s.selected()->notes[2].lengthQ==Catch::Approx(2));
        d.paint();
        s.press(r.x+2,r.y+2,false,false,true);
        s.move(r.x+2+s.keys.w/8,r.y+2);s.release();
        REQUIRE(s.selected()->notes.size()==8);
        CHECK(s.selected()->notes.back().startQ==Catch::Approx(9));
        d.paint();
        s.press(d.x(9),ruler.y+4,true);s.release();
        CHECK(s.pianoSpan==16);
        CHECK(s.pianoLeft==0);
        d.zoom();
        s.select(0,1);d.paint();
        CHECK(s.pianoSpan==32);
        CHECK(s.pianoLeft==0);
    }
}

TEST_CASE("A piano marquee previews without edits, adds with Shift and cancels without drawing","[piano]") {
    PianoDesk d(false);auto& s=d.s;
    d.zoom();
    s.noteSelection={4};s.note=4;
    const auto select=[&](bool add) {
        s.press(d.x(7.5),s.keys.y+3,false,false,false,add);
        s.move(d.x(11),s.keys.y+s.keys.h-4);
        REQUIRE(s.noteMarquee.active);
        CHECK(s.past.empty());
    };
    select(false);
    CHECK(s.noteMarquee.notes==std::set<int>{2,3});
    CHECK(s.noteSelection==std::set<int>{4});
    s.cancelNoteMarquee();s.release();
    CHECK(s.noteSelection==std::set<int>{4});
    select(true);s.release();
    CHECK(s.noteSelection==std::set<int>{2,3,4});
    select(false);s.release();
    CHECK(s.noteSelection==std::set<int>{2,3});
    CHECK(s.selected()->notes.size()==6);
    CHECK(s.past.empty());

    auto v=d.box(A::Velocity,2);
    s.press(v.x+3,v.y+v.h*.6f);
    s.move(v.x+3,v.y+v.h*.4f);s.release();
    REQUIRE(s.past.size()==1);
    CHECK(s.selected()->notes[2].velocity==Catch::Approx(.6f));
    CHECK(s.selected()->notes[3].velocity==Catch::Approx(.9f));
    CHECK(s.selected()->notes[4].velocity==Catch::Approx(.9f));
    d.paint();
    auto r=d.box(A::ResizeNote,3);
    s.press(r.x+1,r.y+2);
    s.move(r.x+1+s.keys.w/16,r.y+2);s.release();
    CHECK(s.selected()->notes[2].lengthQ==Catch::Approx(1.5));
    CHECK(s.selected()->notes[3].lengthQ==Catch::Approx(1));
    REQUIRE(s.past.size()==2);
    s.run(A::Undo);s.run(A::Undo);
    CHECK(s.selected()->notes[2].velocity==Catch::Approx(.4f));
    CHECK(s.selected()->notes[3].velocity==Catch::Approx(.7f));
    CHECK(s.selected()->notes[2].lengthQ==Catch::Approx(1));
}
