#include "ui/Paint.h"
#include "core/RtGuard.h"
#include "io/WavFile.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <filesystem>
#include <chrono>
#include <array>
#include <algorithm>
using namespace ghovlz;

namespace {
using A=Action;
struct CompDesk {
    Engine e;
    std::shared_ptr<Project> song=std::make_shared<Project>(Project::makeEmpty());
    Engine& setup() {
        song->metronome=false;song->loop=true;song->fixedLoop=true;
        song->loopStart=0;song->loopEnd=1;song->bpm=120;
        Track guitar;guitar.takeLanesEnabled=true;
        guitar.id="di";guitar.name="Guitar";guitar.arm=true;guitar.output="master";
        guitar.inputSource=InputSource::Right;guitar.monitoring=Monitoring::Off;guitar.pan=-1.f;
        song->tracks.push_back(guitar);
        e.prepare(8000,128);e.setProject(song);
        return e;
    }
    Studio s{setup()};
    std::unique_ptr<Canvas> canvas;
    std::array<float,256> input{},out{};
    CompDesk(int width=1440):canvas(makeSoftwareCanvas(width,width==960?620:900)) {
        s.select(0);s.span=2;s.grid=3;s.panel=0;
    }
    Track& track(){return song->tracks.front();}
    void start(double q=0) {
        e.seek(q);s.run(A::Record);
        REQUIRE(e.recording());
    }
    void pump(float level,int frames=4000) {
        for(int i=0;i<128;++i) {input[i*2]=.03f;input[i*2+1]=level;}
        const auto guard=rtGuardHits().load();
        for(int i=0;i<frames;i+=128)
            e.process(out.data(),input.data(),std::min(128,frames-i));
        CHECK(rtGuardHits().load()==guard);
    }
    void loop() {
        start();pump(.125f);pump(.25f);pump(.5f,900);s.run(A::Stop);
        REQUIRE(track().takes.size()==3);
    }
    Target find(A a,int index=-1) {
        paintFrame(*canvas,Frame{&s});
        CAPTURE(int(a),index);
        for(auto& h:s.targets) if(h.action==a && h.index==index) {
            REQUIRE(s.hit(h.box.x+h.box.w/2,h.box.y+h.box.h/2).action==a);
            return h;
        }
        FAIL("Missing comp target");
        return {};
    }
    void tap(A a,int index=-1,bool release=true) {
        auto b=find(a,index).box;
        s.press(b.x+b.w*.5f,b.y+b.h*.5f);
        if(release) s.release();
    }
    float at(double q) const {return s.timeline.x+float((q-s.left)/s.span)*s.timeline.w;}
    void swipe(int index,double from,double to,bool cancel=false,bool free=false) {
        auto b=find(A::TakeSwipe,index).box;
        s.press(at(from),b.y+b.h*.5f,false,false,false,free);
        REQUIRE(s.drag.action==A::TakeSwipe);
        s.move(at(to),b.y+b.h*.5f);
        if(cancel) s.cancelTakeGesture();
        s.release();
    }
    float listen(double q) {
        e.seek(q);e.play();pump(0,64);return out[64];
    }
};
}

TEST_CASE("Looping selects the last complete pass and swipe comping is a single reversible edit","[comp24]") {
    for(int width:{960,1440}) {
        CompDesk d(width);auto& s=d.s;
        d.loop();
        REQUIRE(s.takesOpen);
        REQUIRE(s.selected());
        REQUIRE(d.track().clips.size()==1);
        const auto& takes=d.track().takes;
        CHECK(takes[2].lengthQ==Catch::Approx(.225));
        CHECK(s.selected()->takeId==takes[1].id);
        CHECK(s.selected()->offsetQ==Catch::Approx(1.));
        CHECK(s.p.media.size()==1);
        CHECK(takes[0].mediaId==takes[2].mediaId);
        CHECK(d.listen(.05)==Catch::Approx(.25f));
        s.stop();
        const auto n=s.past.size();
        d.swipe(0,.75,.25,true);CHECK(s.past.size()==n);
        d.swipe(0,.75,.25);
        REQUIRE(s.past.size()==n+1);
        REQUIRE(d.track().clips.size()==3);
        REQUIRE(s.selected());
        CHECK(s.selected()->startQ==Catch::Approx(.25));
        CHECK(s.selected()->offsetQ==Catch::Approx(.25));
        CHECK(s.selected()->lengthQ==Catch::Approx(.5));
        CHECK(s.selected()->recordedSource==InputSource::Right);
        CHECK(s.selected()->fadeInQ>0);
        CHECK(s.selected()->fadeOutQ>0);
        CHECK(d.listen(.125)==Catch::Approx(.25f));
        CHECK(d.listen(.5)==Catch::Approx(.125f));
        CHECK(d.listen(.875)==Catch::Approx(.25f));
        s.stop();s.run(A::Undo);
        CHECK(d.track().clips.size()==1);
        s.run(A::Redo);CHECK(d.track().clips.size()==3);
        d.tap(A::TakeUse,1);
        REQUIRE(d.track().clips.size()==1);
        CHECK(s.selected()->offsetQ==Catch::Approx(1.));
        d.tap(A::ToggleTakes);CHECK_FALSE(s.takesOpen);
        d.tap(A::ToggleTakes);REQUIRE(s.takesOpen);
        d.swipe(0,.11,.69,false,true);
        REQUIRE(s.selected());
        CHECK(s.selected()->startQ==Catch::Approx(.11).margin(.001));
        CHECK(s.selected()->lengthQ==Catch::Approx(.58).margin(.001));
        s.run(A::Undo);s.run(A::Undo);s.run(A::Undo);s.run(A::Undo);
        CHECK(d.track().takes.empty());CHECK(d.track().clips.empty());
    }
}

TEST_CASE("Held take auditions change the playback graph without changing the arrangement","[comp24]") {
    CompDesk d;d.loop();
    auto& s=d.s;
    const auto n=s.past.size();
    d.e.seek(.63);
    d.tap(A::TakeListen,0,false);REQUIRE(d.e.playing());
    d.pump(0,64);CHECK(d.out[64]==Catch::Approx(.125f));
    CHECK(s.selected()->takeId==d.track().takes[1].id);
    s.release();CHECK_FALSE(d.e.playing());CHECK(d.e.playhead()==Catch::Approx(.63));
    CHECK(d.listen(.15)==Catch::Approx(.25f));
    d.tap(A::TakeListen,0,false);d.pump(0,64);CHECK(d.out[64]==Catch::Approx(.125f));
    s.cancelTakeGesture();REQUIRE(d.e.playing());
    d.pump(0,64);CHECK(d.out[64]==Catch::Approx(.25f));
    CHECK(s.past.size()==n);
    s.stop();
}

TEST_CASE("Audio comp sources survive disk save, reload and export with no extra lanes in the mix","[comp24]") {
    namespace fs=std::filesystem;
    CompDesk d;d.loop();d.swipe(0,.25,.75);
    auto folder=fs::temp_directory_path()/("ghovlz-comp-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(d.song->saveToFolder(folder.string()));
    auto copy=std::make_shared<Project>();
    REQUIRE(copy->loadFromFolder(folder.string()));
    REQUIRE(copy->tracks.size()==1);
    auto& t=copy->tracks[0];
    REQUIRE(t.takes.size()==3);
    REQUIRE(t.clips.size()==3);
    CHECK(t.takes[2].offsetQ==Catch::Approx(2));
    CHECK(t.takes[2].recordedSource==InputSource::Right);
    CHECK(t.clips.back().takeId==t.takes[0].id);
    Engine e;e.prepare(8000,128);e.setProject(copy);
    const auto file=folder/"comp.wav";
    REQUIRE(e.renderToWav(file.string()));
    WavData wave;
    REQUIRE(readWav(file.string(),wave));
    REQUIRE(wave.interleaved.size()>=8000);
    int errors=0;
    for(int i=0;i<4000;++i) {
        const float expected=i>=1000 && i<3000?.125f:.25f;
        const bool edge=std::abs(i-1000)<=16 || std::abs(i-3000)<=16;
        const auto sample=wave.interleaved[2*i];
        if(std::abs(wave.interleaved[2*i+1])>.0001f ||
           (edge?(sample<-.0001f || sample>expected+.0001f):std::abs(sample-expected)>.0001f)) ++errors;
    }
    CHECK(errors==0);
    copy->setTempo(60.);
    CHECK(t.takes[1].lengthQ==Catch::Approx(.5));
    CHECK(t.clips.back().startQ==Catch::Approx(.125));
    CHECK(t.clips.back().lengthQ==Catch::Approx(.25));
    fs::remove(file);
    for(auto& [id,_]:copy->media) fs::remove(folder/"audio"/(id+".wav"));
    fs::remove(folder/"audio");fs::remove(folder/"project.json");fs::remove(folder);
}

TEST_CASE("MIDI comping splits held notes at the wrap and clips both ends of a promoted phrase","[comp24]") {
    CompDesk d;
    d.track().type=TrackType::Midi;
    d.e.setProject(d.song);
    d.start();
    d.pump(0,3500);d.e.pushMidi(0,0x90,65,100);d.pump(0,1000);
    d.e.pushMidi(0,0x80,65,0);d.e.pushMidi(1,0x90,70,110);d.pump(0,3500);
    d.s.run(A::Stop);
    REQUIRE(d.track().takes.size()==2);
    REQUIRE(d.track().takes[0].notes.size()==1);
    CHECK(d.track().takes[0].notes[0].lengthQ==Catch::Approx(.125));
    REQUIRE(d.track().takes[1].notes.size()==2);
    CHECK(d.track().takes[1].notes[0].startQ==0.);
    CHECK(d.track().takes[1].notes[0].lengthQ==Catch::Approx(.125));
    d.tap(A::TakeUse,0);
    d.swipe(1,.25,.75);
    REQUIRE(d.s.selected()->notes.size()==1);
    const auto& key=d.s.selected()->notes.front();
    CHECK(key.pitch==70);CHECK(key.startQ==0.);CHECK(key.lengthQ==Catch::Approx(.5));
    CHECK(d.track().takes[1].notes.size()==2);
    CHECK(d.track().takes[1].notes[1].lengthQ>key.lengthQ);
}

TEST_CASE("Existing clips can be stored as takes without replacing unrelated layers or moving automation","[comp24]") {
    CompDesk d;
    auto& s=d.s;
    d.song->loop=false;
    d.start();d.pump(.25f);s.stop();
    REQUIRE(d.track().takes.size()==1);
    auto layer=*s.selected();layer.id="import";layer.takeId.clear();
    layer.automation={{"track:di:gain",{{0,0},{1,-12}}}};
    d.track().clips.push_back(layer);
    layer.id="layer";layer.automation.clear();d.track().clips.push_back(layer);
    s.select(0,1);d.tap(A::ToggleTakes);d.tap(A::TakeStore);
    REQUIRE(d.track().takes.size()==2);
    d.tap(A::TakeUse,0);REQUIRE(d.track().clips.size()==2);
    d.swipe(1,.25,.75);
    REQUIRE(s.selected()->automation.size()==1);
    const auto& curve=s.selected()->automation[0].points;
    REQUIRE(curve.size()==2);
    CHECK(curve[0].quarter==0);CHECK(curve[0].value==Catch::Approx(-3));
    CHECK(curve[1].quarter==Catch::Approx(.5));CHECK(curve[1].value==Catch::Approx(-9));
    CHECK(std::any_of(d.track().clips.begin(),d.track().clips.end(),[](const auto& c){return c.id=="layer";}));
}


TEST_CASE("Drag the ruler to set a recording loop with no clips and cancel without seeking","[comp24]") {
    CompDesk d(960);auto& s=d.s;
    auto ruler=d.find(A::Seek).box;
    const float y=ruler.y+12;
    d.e.seek(.4);
    s.press(d.at(1.5),y);s.move(d.at(.5),y);s.cancelTakeGesture();s.release();
    CHECK(d.e.playhead()==Catch::Approx(.4));
    CHECK(s.past.empty());CHECK(s.p.loopEnd==1);
    s.press(d.at(1.5),y);s.move(d.at(.5),y);s.release();
    REQUIRE(s.past.size()==1);
    CHECK(s.p.loopStart==Catch::Approx(.5));
    CHECK(s.p.loopEnd==Catch::Approx(1.5));
    CHECK(d.e.playhead()==Catch::Approx(.5));
    d.start(.5);d.pump(.25f);d.pump(.125f);s.stop();
    REQUIRE(d.track().takes.size()==2);
    CHECK(s.selected()->startQ==Catch::Approx(.5));
    CHECK(s.selected()->offsetQ==Catch::Approx(1.));
    s.run(A::Undo);s.run(A::Undo);
    CHECK(s.p.loopStart==0);CHECK(s.p.loopEnd==1);
}

TEST_CASE("New recording punches stay separate from existing takes and the compact lane stack pages","[comp24]") {
    CompDesk d(960);auto& s=d.s;
    d.song->loop=false;
    d.start();d.pump(.25f);s.stop();
    d.start(.25);d.pump(.5f,2000);s.stop();
    REQUIRE(d.track().takes.size()==2);
    REQUIRE(d.track().clips.size()==3);
    CHECK(d.listen(.14)==Catch::Approx(.25f));
    CHECK(d.listen(.36)==Catch::Approx(.5f));
    CHECK(d.listen(.92)==Catch::Approx(.25f));
    s.stop();
    for(int i=0;i<6;++i) {d.start();d.pump(.12f);s.stop();}
    s.panel=1;s.scope.visible=true;s.panelHeights[1]=220;
    const auto b=d.find(A::TakeSwipe,7).box;
    REQUIRE(s.takeVisible<8);CHECK(b.h>20);
    CHECK(b.y+b.h<=s.dock.y);
    s.move(b.x+10,b.y+10);s.wheel(-1,false,false);
    CHECK(s.takeFirst==1);d.find(A::TakeUse,6);
    s.run(A::TakePage,100);d.find(A::TakeUse,0);
}

TEST_CASE("A compensated loop at a fractional tempo keeps source offsets on the sample grid","[comp24]") {
    CompDesk d;auto& s=d.s;
    s.p.bpm=133.;s.p.loopStart=2;s.p.loopEnd=3;
    const double spq=8000.*60./133.;
    const int length=int(std::round(spq));
    d.e.setRecordingLatencyFrames(64);d.e.setProject(d.song);
    d.start(2);d.pump(.0625f,64);d.pump(.125f,length);d.pump(.25f,length);d.pump(.5f,50);
    s.stop();
    REQUIRE(d.track().takes.size()==3);
    CHECK(d.track().takes[1].startQ==2.);
    CHECK(d.track().takes[1].offsetQ*spq==Catch::Approx(64+length));
    CHECK(d.track().takes[1].lengthQ*spq==Catch::Approx(length));
    CHECK(d.track().takes[2].offsetQ*spq==Catch::Approx(64+2*length));
    CHECK(d.listen(2.1)==Catch::Approx(.25f));
    s.stop();
}


TEST_CASE("Tracking a replacement pass monitors only new input, and listening excludes live input","[comp24]") {
    CompDesk d;
    d.track().monitoring=Monitoring::Auto;
    d.e.setProject(d.song);
    d.start();d.pump(.125f);d.s.stop();
    d.start();d.pump(.25f,128);
    CHECK(d.out[64]==Catch::Approx(.25f));
    d.s.stop();
    d.tap(A::TakeListen,0,false);d.pump(.5f,64);
    CHECK(d.out[64]==Catch::Approx(.125f));
    d.s.release();
    d.pump(.5f,64);CHECK(d.out[64]==Catch::Approx(.5f));
    CHECK(d.track().arm);
    CHECK(d.track().monitoring==Monitoring::Auto);
}

