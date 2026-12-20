#include <nlohmann/json.hpp>
#include <fstream>
#include "dsp/LayerRack.h"
#include "FixtureHost.h"
#include "ui/Paint.h"
#include "ui/StudioPrompt.h"
#include "core/RtGuard.h"
#include "host/PluginHost.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <filesystem>
#include <chrono>
#include <cmath>
#include <algorithm>

using namespace ghovlz;
namespace {
using A=Action;
using Catch::Approx;
struct Arrange44 {
    Engine e;
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    Engine& setup() {
        p->metronome=p->loop=false;p->bpm=120;
        for(int i=0;i<3;++i) {
            Track t;t.id=t.name="track"+std::to_string(i);t.output="master";
            if(i==1)t.type=TrackType::Midi;
            p->tracks.push_back(t);
        }
        e.prepare(48000,128);e.setProject(p);return e;
    }
    Studio s{setup()};
    std::unique_ptr<Canvas> canvas=makeSoftwareCanvas(960,620);
    Arrange44(){s.panel=0;s.span=10;s.grid=2;s.left=0;}
    void paint(){paintFrame(*canvas,Frame{&s});}
    Target find(A a,int r=-999,int j=-999,int k=-999){
        paint();CAPTURE(int(a),r,j,k);
        for(auto& t:s.targets)if(t.action==a && (r==-999 || t.row==r) && (j==-999 || t.index==j) &&
            (k==-999 || t.sub==k))return t;
        FAIL("Missing target");return {};
    }
    void hit(Target t,bool right=false){
        const float x=t.box.x+t.box.w*.5f,y=t.box.y+t.box.h*.5f;
        if(!right)REQUIRE(s.hit(x,y).action==t.action);
        else REQUIRE((s.canArrangeClick(x,y) || s.contextClick(s.hit(x,y),x,y)));
        s.press(x,y,false,right);s.release();
    }
    float x(double q){return s.timeline.x+float(q*s.timeline.w/s.span);}
    float y(Target t){return t.box.y+t.box.h*.5f;}
    void edge(int r,int j,int side,double delta,bool shift=false){
        auto t=find(A::Trim,r,j,side);
        const float a=t.box.x+t.box.w*.5f,b=y(t);
        REQUIRE(s.hit(a,b).action==A::Trim);
        s.press(a,b,false,false,false,shift);s.move(a+x(delta)-x(0),b);s.release();
    }
    void audio(int row,std::string id,float sample=0.25f) {
        auto m=std::make_shared<Media>();m->channels=1;m->sampleRate=48000;m->id=id;m->interleaved.assign(240000,sample);
        p->media[id]=m;
        Clip c;c.mediaId=id;c.id=c.name=id;c.lengthQ=4;p->tracks[row].clips.push_back(c);
    }
};
}
TEST_CASE("Arrange header context clicks insert siblings even under a folded parent and in empty space","[arr44]"){
    Arrange44 d;auto& s=d.s;auto& p=*d.p;
    Track g;g.type=TrackType::Group;g.id=g.name="bus";g.output="master";
    p.tracks.push_back(g);p.tracks[0].output=p.tracks[2].output=g.id;s.refresh();
    d.hit(d.find(A::Mute,0),true);
    REQUIRE(s.headerPopup.open());CHECK_FALSE(p.tracks[0].mute);
    d.hit(d.find(A::HeaderInsert,0,0));
    CHECK(s.row==1);REQUIRE(p.tracks[1].output=="bus");
    CHECK((s.arrangeRows(false)==std::vector<int>{4,0,1,3,2}));
    s.run(A::Undo);s.run(A::FoldGroup,3);
    d.hit(d.find(A::Track,3),true);d.hit(d.find(A::HeaderInsert,3,1));
    CHECK(p.tracks[s.row].output=="master");CHECK(p.tracks[s.row].type==TrackType::Midi);
    CHECK((s.arrangeRows(false)==std::vector<int>{4,1,2}));
    d.paint();s.press(s.headers.x+16,s.headers.y+s.headers.h-9,false,true);s.release();
    REQUIRE(s.headerPopup.open());REQUIRE(s.headerPopup.row==-1);
    auto target=d.find(A::HeaderInsert,-1,2);
    CHECK(target.box.y+target.box.h<620);
    d.hit(target);CHECK(p.tracks.back().type==TrackType::Return);
    d.hit(d.find(A::Track,5),true);s.press(901,550);s.release();CHECK_FALSE(s.headerPopup.open());
}
TEST_CASE("Numeric pan and both dropdowns change the actual mixer state","[arr44]"){
    Arrange44 d;auto& s=d.s;auto& p=*d.p;
    d.hit(d.find(A::HeaderInput,0));d.hit(d.find(A::AudioSource,0,2));
    CHECK(p.tracks[0].inputSource==InputSource::Right);
    d.hit(d.find(A::HeaderInput,0));d.hit(d.find(A::MonitorMode,0,2));
    CHECK(p.tracks[0].monitoring==Monitoring::Off);
    REQUIRE(s.setPanText(0,"L75"));CHECK(p.tracks[0].pan==Approx(-.75f));CHECK(d.e.stripValue(p.tracks[0],true)==Approx(-.75f));
    CHECK_FALSE(s.setPanText(0,"R123"));s.run(A::Undo);CHECK(p.tracks[0].pan==0);
    s.run(A::NewGroup,-1);
    d.hit(d.find(A::HeaderOutput,0));d.hit(d.find(A::RouteOutput,0,3));CHECK(p.tracks[0].output==p.tracks[3].id);
    d.hit(d.find(A::HeaderInput,1));d.hit(d.find(A::HeaderPage,1,1));d.hit(d.find(A::MidiChannel,1,15));
    CHECK(p.tracks[1].midiChannel==15);
}
TEST_CASE("Disabled take lanes preserve the comp and record directly on MIDI and audio","[arr44]"){
    Arrange44 d;auto& s=d.s;auto& p=*d.p;
    d.audio(0,"old");auto& src=p.tracks[0];
    src.takes=src.clips;src.takes[0].id="original";src.clips[0].takeId="original";
    src.takeLanesEnabled=p.tracks[1].takeLanesEnabled=true;
    src.arm=p.tracks[1].arm=true;p.tracks[1].midiChannel=3;
    s.refresh();
    for(int r:{0,1}){
        d.hit(d.find(A::Track,r),true);
        d.hit(d.find(A::HeaderTakes,r));CHECK_FALSE(p.tracks[r].takeLanesEnabled);
    }
    s.run(A::ToggleTakes,0);CHECK(s.takesOpen);CHECK_FALSE(src.takeLanesEnabled);
    s.run(A::ToggleTakes,0);CHECK_FALSE(s.takesOpen);
    d.e.seek(5);s.run(A::Record);REQUIRE(d.e.recording());
    float in[256]{},out[256]{};
    d.e.pushMidi(4,0x91,63,90);d.e.pushMidi(6,0x92,65,110);
    for(int i=0;i<40;++i)d.e.process(out,in,128);
    s.run(A::Stop);
    REQUIRE(src.clips.size()==2);CHECK(src.takes.size()==1);CHECK(src.clips[0].takeId=="original");CHECK(src.clips[1].takeId.empty());
    auto& m=p.tracks[1];CHECK(m.takes.empty());REQUIRE(m.clips.size()==1);
    REQUIRE(m.clips[0].notes.size()==1);CHECK(m.clips[0].notes[0].pitch==65);
    namespace fs=std::filesystem;
    struct Temp { fs::path dir=fs::temp_directory_path()/("ghovlz-44-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        ~Temp(){std::error_code err;fs::remove_all(dir,err);} } temp;
    REQUIRE(p.saveToFolder(temp.dir.string()));Project q;REQUIRE(q.loadFromFolder(temp.dir.string()));
    CHECK_FALSE(q.tracks[0].takeLanesEnabled);CHECK_FALSE(q.tracks[1].takeLanesEnabled);CHECK(q.tracks[1].midiChannel==3);
    s.run(A::HeaderTakes,0);CHECK_FALSE(s.takesOpen);CHECK(src.takeLanesEnabled);
    s.run(A::ToggleTakes,0);REQUIRE(s.takesOpen);
    auto edge=d.find(A::TakeTrim,0,0,-1);
    const float x=edge.box.x+edge.box.w/2,y=d.y(edge);
    CHECK(s.hit(x,y).action==A::TakeTrim);CHECK(s.hit(d.x(2),y).action==A::TakeSwipe);
    s.press(x,y);s.move(x-d.s.timeline.w*.10f,y);s.release();
    CHECK(src.takes[0].lengthQ==Approx(3));CHECK(src.clips[0].lengthQ==4);
    s.run(A::Undo);CHECK(p.tracks[0].takes[0].lengthQ==4);
}

TEST_CASE("Roll both edges from either side, constrain to source and undo as one operation","[arr44]"){
    Arrange44 d;auto& s=d.s;d.audio(0,"A");d.audio(0,"B");auto& clips=d.p->tracks[0].clips;
    clips[1].startQ=4;clips[1].offsetQ=1;
    clips[1].automation.push_back({"gain",{{1,.2f,0}}});
    s.refresh();d.edge(0,0,-1,.72);
    REQUIRE(clips[0].lengthQ==Approx(4.5));CHECK(clips[1].startQ==Approx(4.5));
    CHECK(clips[1].lengthQ==Approx(3.5));CHECK(clips[1].offsetQ==Approx(1.5));
    CHECK(clips[1].automation[0].points.front().quarter==Approx(.5));
    d.edge(0,1,1,-.17,true);
    CHECK(clips[1].startQ==Approx(4.33).margin(.001));CHECK(clips[0].lengthQ==clips[1].startQ);
    d.edge(0,1,1,-3.3);
    CHECK(clips[0].lengthQ==3);CHECK(clips[1].startQ==3);CHECK(clips[1].offsetQ==0);
    s.run(A::Undo);auto& restored=d.p->tracks[0].clips;
    CHECK(restored[0].lengthQ==Approx(4.33).margin(.001));CHECK(restored[1].startQ==restored[0].lengthQ);
    restored[0].lengthQ=2;s.refresh();d.edge(0,0,-1,5);
    CHECK(restored[0].lengthQ==restored[1].startQ);
}
TEST_CASE("Ruler axes, wheel modifiers, framing, hand drag and back avoid clip edits","[arr44]"){
    Arrange44 d;auto& s=d.s;d.audio(0,"source");s.refresh();
    s.left=1;s.span=30;s.showOverview=true;
    d.p->markers={{"Opening",2},{"Pickup",1.99},{"Second",2}};
    auto r=d.find(A::Seek);const float x=r.box.x+r.box.w*.3f,y=r.box.y+32;
    d.e.seek(1.25);
    s.press(x,y);s.move(x+2,y+105);s.release();
    CHECK(s.span==Approx(15));CHECK(s.left+.3*s.span==Approx(10).margin(.0001));
    CHECK(d.e.playhead()==Approx(1.25));s.run(A::ZoomBack);CHECK(s.span==30);
    d.paint();s.press(x,y);s.move(x-25,y+1);s.release();CHECK(s.left>1);CHECK_FALSE(d.p->loop);
    s.left=0;s.span=10;
    d.paint();s.move(d.x(2),d.y(d.find(A::Lane,0)));s.wheel(1,true,false);
    CHECK(s.span==8);CHECK(s.left==Approx(.4).margin(.0001));
    s.wheel(-1,false,true);CHECK(s.left==Approx(1.4).margin(.0001));
    s.altDown=true;s.wheel(1,false,false);CHECK(s.trackHeight>67);d.paint();
    const float px=d.x(2.5),py=d.y(d.find(A::Lane,0));
    s.press(px,py,false,false,true);s.move(px-40,py);s.release();s.altDown=false;
    CHECK(s.left>1.4);CHECK(s.past.empty());
    s.timeSelection.first=3;s.timeSelection.end=6;
    const double before=s.left;d.paint();s.press(x,y,true);s.release();
    CHECK(s.left<3);CHECK(s.left+s.span>6);CHECK(s.span==Approx(3.375));
    s.run(A::ZoomBack);CHECK(s.left==Approx(before));CHECK(s.span==Approx(8));
    CHECK(s.past.empty());CHECK(d.p->tracks[0].clips[0].lengthQ==4);
}
TEST_CASE("Continuous trim and shared split keep processing and unrelated VST audio alive","[arr44][continuity44]"){
    Arrange44 d;auto& s=d.s;auto& e=d.e;auto& p=*d.p;
    d.audio(0,"guitar",.25f);d.audio(2,"other",.375f);
    p.tracks[0].pan=-1;p.tracks[2].pan=1;
    auto& clips=p.tracks[0].clips;
    auto second=clips[0];second.id="tail";second.startQ=4;second.offsetQ=4;clips.push_back(second);
    DeviceState fx;fx.id="native";fx.type="utility";p.tracks[0].devices.push_back(fx);
    fx.id="test";fx.type="vst3";fx.pluginPath=GHOVLZ_TEST_GAIN;fx.params={{"Gain",.5f}};
    p.tracks[2].devices.push_back(fx);
    e.setPluginHost(fixtureHost());s.refresh();
    auto* other=e.device("test");auto* main=e.device("native");
    REQUIRE(other);REQUIRE(other->type=="vst3");REQUIRE(main);
    float out[256]{};
    e.seek(1);e.play();for(int i=0;i<8;++i)e.process(out,nullptr,128);
    const float left=out[254],right=out[255];REQUIRE(left>.01f);REQUIRE(right>.01f);
    const auto hits=rtGuardHits().load();
    double worstL=0,worstR=0;
    auto pump=[&](){
        e.process(out,nullptr,128);
        for(int i=0;i<128;++i){
            worstL=std::max(worstL,std::abs(double(out[2*i])-left));
            worstR=std::max(worstR,std::abs(double(out[2*i+1])-right));
        }
    };
    // Reuse a real gesture target, pumping samples during the drag and on release.
    const auto h=d.find(A::Trim,0,0,-1);
    const double origin=e.playhead();
    for(int j=0;j<48;++j) {
        s.targets={h};
        const float x=h.box.x+h.box.w/2,y=d.y(h);
        s.press(x,y);const float step=(j%2?-1.f:1.f)*s.timeline.w*.05f;
        for(int k=1;k<=4;++k){s.move(x+step*k*.25f,y);pump();}
        s.release();pump();
        REQUIRE(e.device("test")==other);REQUIRE(e.device("native")==main);
        CHECK(clips[0].lengthQ==clips[1].startQ);
        CHECK(clips[0].lengthQ==Approx(j%2?4.:4.5));
    }
    CHECK(worstL<.00001);CHECK(worstR<.00001);
    CHECK(e.playhead()==Approx(origin+48.*5*128/24000.));CHECK(rtGuardHits().load()==hits);
    // A single edge cutting off a sounding clip transitions without a step.
    auto end=d.find(A::Trim,0,1,-1);s.targets={end};
    const float x=end.box.x+end.box.w/2,y=d.y(end);
    s.press(x,y);s.move(x-s.timeline.w*.1f,y);s.release();pump();
    CHECK(worstR<.00001);CHECK(e.device("test")==other);
    auto begin=d.find(A::Trim,0,0,1);s.targets={begin};
    s.press(begin.box.x+2,d.y(begin));s.move(begin.box.x+2+s.timeline.w*.3f,d.y(begin));s.release();
    e.process(out,nullptr,128);CHECK(out[0]==Approx(left));CHECK(std::abs(out[254])<.00001);
    for(int i=1;i<128;++i) {
        CHECK(std::abs(out[2*i]-out[2*i-2])<.01f);
        CHECK(out[2*i+1]==Approx(right));
    }
    CHECK(rtGuardHits().load()==hits);CHECK(e.playing());
}

TEST_CASE("MIDI edge edits keep a held synth note when only its future clip end moves","[arr44][continuity44]") {
    Arrange44 d;auto& s=d.s;auto& e=d.e;
    auto& t=d.p->tracks[1];
    Clip c;c.id=c.name="chord";c.lengthQ=7;c.notes.push_back({0,6,64,.8f});
    t.clips.push_back(c);
    DeviceState fx;fx.type="arc";fx.name="ARC";fx.id="voice44";t.devices.push_back(fx);
    s.refresh();auto* inst=e.device("voice44");REQUIRE(inst);
    float out[256]{};
    auto peak=[&](int blocks){
        float v=0;
        while(blocks--){e.process(out,nullptr,128);for(auto x:out)v=std::max(v,std::abs(x));}
        return v;
    };
    e.seek(0);e.play();REQUIRE(peak(20)>.001f);
    d.edge(1,0,-1,-.5);
    REQUIRE(e.device("voice44")==inst);
    peak(160);CHECK(peak(10)>.0001f);
    CHECK(e.playing());
}


TEST_CASE("Beat-number strip supports continuous pan then zoom, back, escape and no clip mutation","[studio51]"){
    Arrange44 d;auto& s=d.s;
    d.audio(0,"guitar",.25f);
    s.p.markers={{"One",12},{"Two",12.02}};
    s.left=7;s.span=18;d.e.seek(2.25);s.select(0,0);
    d.paint();
    auto rect=s.timeline;
    const float x=rect.x+rect.w*.43f,y=rect.y-12;
    for(float offset:{1.f,7.f,12.f,20.f}){
        auto hit=s.hit(x,rect.y-offset);
        REQUIRE(hit.action==A::Seek);CHECK(hit.sub==1);
    }
    const double anchor=s.left+s.span*(x-rect.x)/rect.w;
    s.press(x,y);s.move(x-8,y+1);
    CHECK(s.left>7);CHECK(s.span==18);
    s.move(x-8,y+105);
    CHECK(s.span==Approx(9));CHECK(s.left+s.span*(x-8-rect.x)/rect.w==Approx(anchor).margin(.0001));
    s.move(x+2,y+210);
    CHECK(s.span==Approx(4.5));CHECK(s.left+s.span*(x-rect.x)/rect.w==Approx(anchor).margin(.0001));
    s.release();CHECK(d.e.playhead()==2.25);CHECK(s.zoomHistory.size()==1);
    s.run(A::ZoomBack);CHECK(s.left==7);CHECK(s.span==18);
    d.paint();s.press(x,y);s.move(x,y-105);CHECK(s.span==Approx(36));
    s.cancelTakeGesture();CHECK(s.left==7);CHECK(s.span==18);
    CHECK(s.past.empty());CHECK_FALSE(s.dirty);CHECK(d.e.playhead()==2.25);
    CHECK(s.track(0)->clips[0].startQ==0);
    d.paint();s.press(x,y);s.release();CHECK(d.e.playhead()==Approx(s.snap(anchor)));
    // Even if a four-pixel wobble would cross a snap line, the beat strip
    // cannot start a loop. A free seek stays at the initial mouse-down.
    d.paint();const bool loop=s.p.loop;
    s.press(x,y,false,false,false,true);s.move(x-4,y+2);
    CHECK(s.swipeStart==s.swipeEnd);
    s.release();CHECK(s.p.loop==loop);CHECK(s.past.empty());
    CHECK(d.e.playhead()==Approx(anchor).margin(.0001));
    s.left=0;d.paint();s.press(x,y);s.move(x-7,y-105);
    CHECK(s.left==0);s.cancelTakeGesture();CHECK(s.span==18);
}
TEST_CASE("Studio prompt sizes and click targets stay separate for long paths, errors and theme variants","[studio51]"){
    for(auto theme:{UiTheme::CoolDark,UiTheme::NeutralDark,UiTheme::WarmDark}){
        auto canvas=makeSoftwareCanvas(960,620);canvas->theme=theme;
        StudioPrompt p{PromptKind::Trust,"Open project with plug-ins?",
            std::string(800,'X')+" test\n\n"+std::string(640,'a'),"Open project","A very long title "+std::string(900,'m')};
        canvas->begin();p.paint(*canvas,true);canvas->end();
        CHECK(p.scrollMax>0);CHECK(p.focus==0);
        CHECK(p.panel.y>=0);CHECK(p.panel.y+p.panel.h<=620);
        CHECK(p.acceptBox.x>p.cancelBox.x+p.cancelBox.w);
        CHECK(p.hit(p.acceptBox.x+4,p.acceptBox.y+4)==1);
        CHECK(p.hit(p.cancelBox.x+2,p.cancelBox.y+2)==0);
        CHECK(p.hit(p.closeBox.x+5,p.closeBox.y+5)==2);
        CHECK(p.hit(5,5)==-1);
        p.kind=PromptKind::Error;p.offset=1000;
        canvas->begin();p.paint(*canvas,false);canvas->end();
        CHECK(p.offset==p.scrollMax);CHECK(p.hit(p.cancelBox.x+5,p.cancelBox.y+5)==-1);
    }
}

TEST_CASE("Guitar rejects instrument insertion, presets, mixed chains and a disguised rack atomically","[placement]") {
    Arrange44 d;auto& s=d.s;auto& g=*s.track(0);auto& e=d.e;
    g.name="GTR L";d.audio(0,"di");s.refresh();
    REQUIRE(e.addDevice(g.id,"tuner"));
    const auto original=g.devices.front().id;
    auto* fx=e.device(original);
    REQUIRE(fx);
    for(const auto* type:{"arc","sampler","instrumentrack","drumrack","beatbox","wavetable"})
        CHECK_FALSE(e.addDevice(g.id,type));
    s.select(0);s.run(A::Insert,20);CHECK(s.status==instrumentWarning);
    s.select(1);s.insertBefore=0;
    auto& presets=presetLibrary();
    auto it=std::find_if(presets.begin(),presets.end(),[](auto& x){return x.device==20;});
    REQUIRE(it!=presets.end());
    s.insertLibraryItem(presetBase+int(it-presets.begin()),0,0);
    CHECK(s.status==instrumentWarning);CHECK(s.row==1);CHECK(s.insertBefore==0);
    DeviceState arc{"bad","arc","Not an effect"},effect{"fx","utility","FX"};
    s.bank.rows.push_back({{}, {effect,arc},false});
    s.insertLibraryItem(bankBase,0,0);CHECK(s.status==instrumentWarning);
    s.bank.rows[0].devices={{"rack","effectrack","Bad rack"}};
    s.bank.rows[0].devices[0].state=encodeRack(defaultRack(true));
    s.insertLibraryItem(bankBase,0,0);
    CHECK_FALSE(s.status.empty());CHECK(s.row==1);
    CHECK(s.past.empty());REQUIRE(g.devices.size()==1);
    CHECK(e.device(original)==fx);CHECK(g.clips[0].mediaId=="di");
    REQUIRE(e.addDevice(g.id,"effectrack"));
    s.run(A::Insert,20);REQUIRE(s.track(1)->devices.size()==1);
    const auto id=s.track(1)->devices[0].id;
    for(bool copy:{false,true}) {
        s.transferDevice(1,0,0,1,copy);
        CHECK(s.status==instrumentWarning);
        REQUIRE(s.track(1)->devices.size()==1);CHECK(s.track(1)->devices[0].id==id);
        CHECK(g.devices.size()==2);CHECK(s.past.size()==1);
    }
    s.select(0);s.run(A::LayerSelect,1,0);
    s.run(A::StageAdd,1,20);
    CHECK(g.devices[1].state.empty());CHECK(s.past.size()==1);
}

TEST_CASE("Legacy audio instruments remain inert and recoverable through save, undo and graph reuse","[placement]") {
    Arrange44 d;auto& s=d.s;auto& t=*s.track(0);auto& e=d.e;
    d.audio(0,"dry");t.name="GTR L";
    DeviceState arc{"synth","arc","Old ARC"};arc.params["cut1"]=831;
    DeviceState rack{"rack","instrumentrack","Multi"};rack.state=encodeRack(defaultRack(true));
    t.devices={arc,rack,{"safe","utility","Gain"}};
    d.p->automation={{"device:synth:cut1",{{0,75}}}};s.refresh();
    CHECK_FALSE(Studio::noteLane(t));CHECK_FALSE(e.device("synth"));CHECK_FALSE(e.device("rack"));
    CHECK(e.device("safe"));CHECK(e.inactiveCount()==2);
    e.setDeviceParam("synth","cut1",5);e.setBypass("synth",true);
    s.run(A::EditDevice,0,0);CHECK(s.arcId.empty());CHECK(s.status==instrumentWarning);
    s.run(A::DuplicateTrack,0);CHECK(s.past.empty());CHECK(d.p->tracks.size()==3);
    s.navigate(View::Device);d.paint();
    float out[256]{};e.play();e.process(out,nullptr,128);e.stop();
    CHECK(e.meter(t.id)>0);
    namespace fs=std::filesystem;
    struct Temp {fs::path dir=fs::temp_directory_path()/("ghovlz-inactive-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        ~Temp(){std::error_code ec;fs::remove_all(dir,ec);}} temp;
    REQUIRE(e.saveProject(temp.dir.string()));
    REQUIRE(s.file(A::Open,temp.dir.string()));CHECK(s.status.find("inactive")!=std::string::npos);
    auto* saved=s.p.findDevice("synth");REQUIRE(saved);CHECK_FALSE(saved->bypass);
    CHECK(saved->params.at("cut1")==831);CHECK(s.p.findDevice("rack")->state==rack.state);
    CHECK(s.p.automation[0].id=="device:synth:cut1");CHECK(s.p.media.contains("dry"));
    s.transferDevice(0,0,1,0,false);REQUIRE(e.device("synth"));CHECK(e.device("synth")->type=="arc");
    s.run(A::Undo);CHECK_FALSE(e.device("synth"));CHECK(s.p.findDevice("synth"));
    s.track(0)->type=TrackType::Midi;e.publishRack();REQUIRE(e.device("synth"));
    s.track(0)->type=TrackType::Audio;e.publishRack();CHECK_FALSE(e.device("synth"));
}

TEST_CASE("Audio verifies actual VST category including a mislabeled catalog and saved instances","[placement]") {
    for(bool legacy:{false,true}) {
        CAPTURE(legacy);
        std::string synth=GHOVLZ_TEST_INSTRUMENT,fx=GHOVLZ_TEST_GAIN;
#ifdef _WIN32
        if(legacy){synth=GHOVLZ_TEST_VST2_INSTRUMENT;fx=GHOVLZ_TEST_VST2;}
#else
        if(legacy)continue;
#endif
        Arrange44 d;auto& e=d.e;auto& s=d.s;auto& g=*s.track(0);
        auto host=fixtureHost();e.setPluginHost(host);
        std::string error;
        DeviceState preset;preset.name="Guitar FX";preset.pluginPath=synth;
        CHECK_FALSE(e.addPlugin(g.id,synth,error,"Gain",0,&preset));
        INFO(error);CHECK(error==instrumentWarning);
        s.select(0);CHECK_FALSE(s.file(A::PluginDrop,synth));CHECK(g.devices.empty());
        REQUIRE(e.addPlugin(g.id,fx,error,"Neural Amp Modeler"));
        auto id=g.devices.front().id;auto* device=e.device(id);REQUIRE(device);
        REQUIRE(e.addPlugin(s.track(1)->id,synth,error,"Keyboard"));
        const auto instrument=s.track(1)->devices.front().id;
        s.run(A::CopyDevice,1,0);s.run(A::PasteDevice,0,1);
        CHECK(s.status==instrumentWarning);CHECK(s.past.empty());CHECK(g.devices.size()==1);
        s.transferDevice(1,0,0,0,false);CHECK(s.status==instrumentWarning);CHECK(e.device(instrument));
        s.run(A::CopyDevice,0,0);s.run(A::PasteDevice,2,0);
        REQUIRE(s.track(2)->devices.size()==1);
        auto& copy=s.track(2)->devices[0];CHECK(copy.id!=id);CHECK(copy.pluginPath==fx);
        REQUIRE(e.device(copy.id));CHECK(e.device(copy.id)!=device);
        CHECK_FALSE(copy.state.empty());CHECK(copy.state==s.deviceClipboard.device.state);
        s.run(A::Undo);CHECK(s.track(2)->devices.empty());s.run(A::Redo);
        REQUIRE(s.track(2)->devices.size()==1);
        s.run(A::DuplicateTrack,0);
        REQUIRE(s.p.tracks.size()==4);REQUIRE(s.track(1)->devices.size()==1);
        const auto& pluginCopy=s.track(1)->devices[0];
        CHECK(pluginCopy.id!=id);CHECK(pluginCopy.pluginPath==fx);
        REQUIRE(e.device(pluginCopy.id));CHECK(e.device(pluginCopy.id)!=e.device(id));
        CHECK_FALSE(pluginCopy.state.empty());CHECK(pluginCopy.state==s.track(0)->devices[0].state);
        s.run(A::Undo);REQUIRE(s.p.tracks.size()==3);
        s.track(0)->devices.front().pluginPath=synth;e.publishRack();
        CHECK_FALSE(e.device(id));CHECK(e.inactiveReason(id)==instrumentWarning);
        CHECK(e.device(instrument));
        s.track(0)->devices.front().pluginPath=fx;e.publishRack();CHECK(e.device(id));
    }
    Arrange44 noScanner;noScanner.e.setPluginHost(std::make_shared<PluginHost>());
    std::string error;
    CHECK_FALSE(noScanner.e.addPlugin(noScanner.s.track(0)->id,GHOVLZ_TEST_INSTRUMENT,error,"Fake FX"));
    CHECK(noScanner.s.track(0)->devices.empty());CHECK(error.find("scanner")!=std::string::npos);
    CHECK_FALSE(instrumentCategory("Fx|Guitar"));CHECK(instrumentCategory("INSTRUMENT|Sampler"));
}

TEST_CASE("Right-click duplicate from Arrange and Mixer remaps audio, MIDI and automation once","[placement][trackcopy]") {
    for(auto view:{View::Arrangement,View::Mixer})for(int r:{0,1}) {
        CAPTURE(int(view),r);
        Arrange44 d;auto& s=d.s;auto& p=*d.p;
        d.canvas=makeSoftwareCanvas(1440,960);
        if(r==0)d.audio(0,"di");else {
            auto& c=p.tracks[1].clips.emplace_back();c.id="melody";c.notes.push_back({0,1,60,.73f});
        }
        auto& group=p.tracks.emplace_back();group.id="bus";group.type=TrackType::Group;group.output="master";
        auto& ret=p.tracks.emplace_back();ret.id="verb";ret.type=TrackType::Return;ret.output="master";
        auto& t=p.tracks[r];t.name=r?"Lead":"GTR L";t.output="bus";t.sends.push_back({"verb",-13,true});
        t.arm=true;t.monitoring=Monitoring::In;t.inputSource=InputSource::Left;t.pan=.2f;t.editLink="linked";
        t.devices.push_back({"d",r?"arc":"utility","Source"});t.devices[0].bypass=true;
        t.takes=t.clips;t.takes[0].id="take";t.takes[0].passId="pass";t.clips[0].takeId="take";
        const auto id=t.id;const auto original=t.clips[0].id;
        p.automation={{"track:"+id+":pan",{{0,.2f}}},{"device:d:@bypass",{{0,1}}}};
        t.clips[0].automation=t.takes[0].automation=p.automation;
        t.slots={t.clips[0]};t.slots[0]->id="slot";
        auto peer=t.clips[0];peer.id="peer";peer.startQ=3;peer.linkIn.peer=original;
        t.clips[0].linkOut.peer="peer";t.clips.push_back(peer);
        s.refresh();s.navigate(view);s.select(2);
        auto area=d.find(A::Track,r).box;
        REQUIRE((s.canArrangeClick(area.x+12,area.y+10) ||
                 s.contextClick(s.hit(area.x+12,area.y+10),area.x+12,area.y+10)));
        s.press(area.x+12,area.y+10,false,true);s.release();
        REQUIRE(s.headerPopup.open());d.hit(d.find(A::DuplicateTrack,r));
        REQUIRE(p.tracks.size()==6);CHECK(s.row==r+1);CHECK(s.past.size()==1);
        auto& c=p.tracks[r+1];CHECK(c.type==p.tracks[r].type);
        CHECK(c.id!=id);CHECK(c.output=="bus");REQUIRE(c.sends.size()==1);CHECK(c.sends[0].target=="verb");
        CHECK(c.sends[0].levelDb==-13);CHECK(c.sends[0].pre);CHECK_FALSE(c.arm);
        CHECK(c.monitoring==Monitoring::Auto);CHECK(c.editLink.empty());CHECK(c.inputSource==InputSource::Left);
        CHECK(p.tracks[r].arm);CHECK(p.tracks[r].monitoring==Monitoring::In);CHECK(p.tracks[r].editLink=="linked");
        REQUIRE(c.devices.size()==1);CHECK(c.devices[0].bypass);CHECK(c.devices[0].id!="d");
        REQUIRE(c.takes.size()==1);CHECK(c.takes[0].id!="take");CHECK(c.takes[0].passId!="pass");
        REQUIRE(c.clips.size()==2);CHECK(c.clips[0].takeId==c.takes[0].id);CHECK(c.clips[0].id!=original);
        CHECK(c.clips[0].linkOut.peer==c.clips[1].id);CHECK(c.clips[1].linkIn.peer==c.clips[0].id);
        REQUIRE(c.slots.at(0));CHECK(c.slots[0]->id!="slot");CHECK(c.slots[0]->takeId==c.takes[0].id);
        const auto lane="device:"+c.devices[0].id+":@bypass";
        REQUIRE(p.automation.size()==4);CHECK(p.automation[2].id=="track:"+c.id+":pan");CHECK(p.automation[3].id==lane);
        CHECK(c.clips[0].automation[1].id==lane);CHECK(c.takes[0].automation[1].id==lane);CHECK(c.slots[0]->automation[1].id==lane);
        if(!r){CHECK(c.clips[0].mediaId=="di");CHECK(p.media.size()==1);}
        else {c.clips[0].notes.at(0).pitch=99;CHECK(p.tracks[r].clips[0].notes[0].pitch==60);}
        const auto newId=c.id;
        s.run(A::Undo);CHECK(p.tracks.size()==5);CHECK(p.automation.size()==2);CHECK_FALSE(p.findTrack(newId));
        for(int special:{3,4,5})s.run(A::DuplicateTrack,special);
        CHECK(p.tracks.size()==5);s.run(A::Redo);CHECK(p.tracks.size()==6);CHECK(p.tracks[r+1].id==newId);
    }
}

TEST_CASE("Device title menu and empty rack paste keep independent state and preserve the edit clipboard","[placement][clipboard]") {
    Arrange44 d;auto& s=d.s;auto& p=*d.p;d.canvas=makeSoftwareCanvas(1440,940);
    auto& t=p.tracks[0];d.audio(0,"di");t.devices.push_back({"gain","utility","Trim"});
    t.devices[0].params["gain"]=-7;
    p.automation={{"device:gain:gain",{{0,-3}}}};t.clips[0].automation=p.automation;
    s.refresh();s.select(0,0);s.run(A::Copy);REQUIRE_FALSE(s.clipboard.clips.empty());
    s.navigate(View::Mixer);d.hit(d.find(A::EditDevice,0,0),true);
    d.hit(d.find(A::CopyDevice,0,0));CHECK(s.past.empty());CHECK_FALSE(s.clipboard.clips.empty());
    s.run(A::Track,2);s.navigate(View::Device);d.paint();const auto area=s.rackArea;
    REQUIRE(area.h>20);
    const auto x=area.x+area.w*.5f,y=area.y+area.h*.5f;
    CHECK(s.contextClick(s.hit(x,y),x,y));
    s.press(x,y,false,true);s.release();
    REQUIRE(s.headerPopup.open());d.hit(d.find(A::PasteDevice,2));
    REQUIRE(p.tracks[2].devices.size()==1);
    const auto pasted=p.tracks[2].devices.front().id;
    CHECK(pasted!="gain");CHECK(p.automation.back().id=="device:"+pasted+":gain");
    d.e.setDeviceParam(pasted,"gain",2);CHECK(t.devices[0].params["gain"]==-7);
    s.run(A::Undo);CHECK(s.track(2)->devices.empty());s.run(A::Redo);REQUIRE(s.p.findDevice(pasted));
    s.select(0);d.hit(d.find(A::EditDevice,0,0,0),true);d.hit(d.find(A::DuplicateDevice,0,0));
    REQUIRE(s.track(0)->devices.size()==2);CHECK(s.track(0)->clips[0].automation.size()==2);
    const auto duplicate=s.track(0)->devices[1].id;
    CHECK(s.track(0)->clips[0].automation.back().id=="device:"+duplicate+":gain");
    s.run(A::Undo);CHECK(s.track(0)->devices.size()==1);CHECK(s.track(0)->clips[0].automation.size()==1);
    s.run(A::Redo);CHECK(s.p.findDevice(duplicate));CHECK_FALSE(s.clipboard.clips.empty());
    s.focus=Studio::Focus::Rack;s.focusDeviceId=duplicate;
    REQUIRE(s.rackCommand(A::Copy));CHECK(s.deviceClipboard.device.id==duplicate);
    s.select(1);s.navigate(View::Device);REQUIRE(s.track(1)->devices.empty());
    REQUIRE(s.rackCommand(A::Paste));REQUIRE(s.track(1)->devices.size()==1);
    CHECK(s.track(1)->devices[0].id!=duplicate);
    REQUIRE(s.rackCommand(A::Duplicate));CHECK(s.track(1)->devices.size()==2);
    s.run(A::Undo);s.run(A::Undo);CHECK(s.track(1)->devices.empty());
    CHECK_FALSE(s.clipboard.clips.empty());
}

TEST_CASE("Take menu detaches a used take while cleanup keeps linked and Session uses","[placement][takecleanup]") {
    Arrange44 d;auto& s=d.s;auto& p=*d.p;d.canvas=makeSoftwareCanvas(1440,980);
    d.audio(0,"di");d.audio(2,"mic");auto& t=*s.track(0);
    t.editLink=s.track(2)->editLink="linked";
    for(const char* id:{"used","unused","session","linked"}) {
        auto c=t.clips[0];c.id=c.name=id;c.passId="pass-"+c.id;t.takes.push_back(c);
    }
    t.clips[0].takeId="used";t.slots={t.clips[0]};t.slots[0]->id="slot";t.slots[0]->takeId="session";
    auto& pair=*s.track(2);pair.takes=pair.clips;pair.takes[0].id="mic-pass";
    pair.takes[0].passId="pass-linked";pair.clips[0].takeId="mic-pass";
    const auto media=p.media.at("di");
    s.refresh();s.select(0,0);s.run(A::ToggleTakes,0);CHECK_FALSE(t.takeLanesEnabled);REQUIRE(s.takesOpen);
    for(auto a:{A::TakeListen,A::TakeSwipe}) {
        auto box=d.find(a,0,0).box;
        s.press(box.x+box.w*.5f,box.y+box.h*.5f);
        CHECK(s.drag.action==a);s.cancelTakeGesture();s.release();
        CHECK_FALSE(t.takeLanesEnabled);CHECK(s.past.empty());
    }
    d.hit(d.find(A::Track,0),true);d.hit(d.find(A::DeleteUnusedTakes,0));
    REQUIRE(t.takes.size()==3);CHECK(t.takes[0].id=="used");CHECK(t.takes[1].id=="session");CHECK(t.takes[2].id=="linked");
    CHECK(s.past.size()==1);s.run(A::Undo);CHECK(s.track(0)->takes.size()==4);
    s.run(A::Redo);CHECK(s.track(0)->takes.size()==3);
    if(!s.takesOpen)s.run(A::ToggleTakes,0);
    d.hit(d.find(A::TakeSwipe,0,0),true);REQUIRE(s.headerPopup.open());
    d.hit(d.find(A::DeleteTake,0,0));
    CHECK(s.track(0)->takes.size()==2);REQUIRE(s.track(0)->clips.size()==1);
    const auto& c=s.track(0)->clips.front();
    CHECK(c.takeId.empty());CHECK(c.lengthQ==4);CHECK(c.mediaId=="di");CHECK(p.media.at("di")==media);
    CHECK(s.track(2)->takes.size()==1);CHECK(s.track(2)->clips[0].takeId=="mic-pass");
    CHECK(s.track(0)->editLink=="linked");CHECK(s.track(0)->slots[0]->takeId=="session");
    s.run(A::Undo);CHECK(s.track(0)->clips[0].takeId=="used");CHECK(s.track(0)->takes.size()==3);
    s.run(A::Redo);CHECK(s.track(0)->clips[0].takeId.empty());
    s.run(A::DeleteUnusedTakes,0);CHECK(s.past.size()==2);CHECK(s.track(0)->takes.size()==2);
}

TEST_CASE("Legacy missing take flag never enables recording and explicit choices survive","[placement][takecleanup]") {
    Arrange44 d;auto& s=d.s;auto& p=*d.p;
    d.audio(0,"di");auto& t=*s.track(0);t.takes=t.clips;t.takes[0].id="old";t.clips[0].takeId="old";
    t.takeLanesEnabled=true;p.tracks[1].takeLanesEnabled=true;
    namespace fs=std::filesystem;
    struct Temp {fs::path dir=fs::temp_directory_path()/("ghovlz-optin-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        ~Temp(){std::error_code ec;fs::remove_all(dir,ec);}} temp;
    REQUIRE(p.saveToFolder(temp.dir.string()));
    const auto path=temp.dir/"project.json";
    auto data=nlohmann::json::parse(std::ifstream(path));
    REQUIRE(data["tracks"].at(0).erase("takeLanesEnabled")==1);
    std::ofstream(path)<<data.dump();
    Project q;REQUIRE(q.loadFromFolder(temp.dir.string()));
    CHECK_FALSE(q.tracks[0].takeLanesEnabled);CHECK(q.tracks[1].takeLanesEnabled);
    REQUIRE(q.tracks[0].takes.size()==1);CHECK(q.tracks[0].clips[0].takeId=="old");
}
