#include "ui/Paint.h"
#include "ui/ArcEditor.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>

using namespace ghovlz;
namespace {
using A=Action;
struct Desk {
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeShowcase());
    Engine engine;
    Studio s;
    std::unique_ptr<Canvas> canvas=makeSoftwareCanvas(1440,900);
    Engine& prepare(){engine.setProject(p);engine.prepare(48000,256);return engine;}
    Desk():s(prepare()){s.select(4,0);}
    void paint(){paintFrame(*canvas,Frame{&s});}
    Rect target(A a,int r,int index=-99) {
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& t){
            return t.action==a && t.row==r && (index==-99 || t.index==index);
        });
        REQUIRE(it!=s.targets.end());
        return it->box;
    }
    void start(int r,int j,bool copy=false) {
        paint();
        auto b=target(A::EditDevice,r,j);
        s.press(b.x+8,b.y+9,false,false,copy);
        REQUIRE(s.drag.action==A::RackDrag);
    }
};
}

TEST_CASE("Move an ARC between channels without breaking its editor and mappings","[transfer]") {
    Desk d;auto& s=d.s;
    const auto id=s.track(4)->devices[0].id;
    const auto lane="device:"+id+":cut1";
    d.p->automation={{lane,{{0,600},{8,3200}}}};
    d.p->midiBindings={{0,74,lane}};
    REQUIRE(!s.track(4)->clips.empty());
    s.track(4)->clips[0].automation=d.p->automation;
    const auto count=s.track(5)->devices.size();
    s.run(A::EditDevice,4,0);
    d.start(4,0);
    auto b=d.target(A::Track,5);
    s.move(b.x+12,b.y+11);
    d.paint();
    REQUIRE(s.deviceDrop().row==5);
    s.release();
    CHECK(s.editorRow()==5);
    CHECK(s.editorSlot()==int(count));
    CHECK(s.track(5)->devices.back().id==id);
    CHECK(s.track(4)->devices[0].id!=id);
    CHECK(d.p->automation[0].id==lane);
    CHECK(d.p->midiBindings.at(0).id==lane);
    CHECK(s.track(4)->clips[0].automation.at(0).id==lane);
    CHECK(s.status.find("envelopes now inactive")!=std::string::npos);
    CHECK(s.past.size()==1);
    s.run(A::Undo);
    CHECK(s.editorRow()==4);
    CHECK(s.track(5)->devices.size()==count);
    s.run(A::Redo);
    CHECK(s.editorRow()==5);
    s.run(A::RemoveDevice,5,int(count));
    CHECK(s.track(4)->clips[0].automation.empty());
    CHECK(d.p->midiBindings.empty());
}

TEST_CASE("Ctrl-drag copies settings and track lanes to an independent device on master","[transfer]") {
    Desk d;auto& s=d.s;
    const int master=int(d.p->tracks.size());
    const auto id=s.track(4)->devices[0].id;
    auto* live=d.engine.device(id);
    REQUIRE(live);
    d.engine.setDeviceParam(id,"cut1",321.f);
    live->find("cut1")->playback.write(4000.f);
    live->inputTrim.store(-4.f);
    live->outputTrim.store(2.f);
    d.engine.setBypass(id,true);
    d.p->automation={{"device:"+id+":cut1",{{0,4000},{4,8000}}}};
    d.p->midiBindings={{0,74,d.p->automation[0].id}};
    s.navigate(View::Device);
    d.start(4,0,true);
    const int initial=int(s.track(master)->devices.size());
    auto b=d.target(A::Track,master);
    s.move(b.x+12,b.y+8);
    REQUIRE(s.deviceDrop().row==master);
    s.release();
    CHECK(s.row==master);
    REQUIRE(int(d.p->master.devices.size())==initial+1);
    const auto copy=d.p->master.devices.back();
    CHECK(copy.id!=id);
    CHECK(copy.params.at("cut1")==321.f);
    CHECK(copy.inputTrim==-4.f);
    CHECK(copy.outputTrim==2.f);
    CHECK(copy.bypass);
    CHECK(d.engine.device(id)==live);
    CHECK(d.engine.device(copy.id)!=live);
    CHECK(d.p->midiBindings.size()==1);
    REQUIRE(d.p->automation.size()==2);
    CHECK(d.p->automation.back().id=="device:"+copy.id+":cut1");
    d.engine.setDeviceParam(copy.id,"cut1",1234.f);
    CHECK(live->find("cut1")->target.load()==321.f);
    s.run(A::Undo);
    CHECK_FALSE(d.engine.device(copy.id));
    CHECK(d.p->automation.size()==1);
    s.run(A::Redo);
    REQUIRE(d.engine.device(copy.id));
    CHECK(d.engine.device(copy.id)->find("cut1")->target.load()==1234.f);
}

TEST_CASE("Mixer drops choose the nearer slot edge and support same-channel copies","[transfer]") {
    Desk d;auto& s=d.s;
    s.navigate(View::Mixer);
    const int master=int(d.p->tracks.size());
    const auto before=d.p->master.devices.size();
    REQUIRE(before>0);
    const auto id=s.track(4)->devices[1].id;
    d.start(4,1);
    auto b=d.target(A::EditDevice,master,0);
    s.move(b.x+7,b.y+2);d.paint();
    CHECK(s.deviceDrop().slot==0);
    s.deviceCopy=true;
    s.release();
    REQUIRE(d.p->master.devices.size()==before+1);
    const auto copy=d.p->master.devices[0];
    CHECK(copy.type==s.track(4)->devices[1].type);
    CHECK(copy.id!=id);
    d.start(master,0);
    b=d.target(A::EditDevice,4,0);
    s.move(b.x+6,b.y+b.h-2);
    CHECK(s.deviceDrop().slot==1);
    s.release();
    CHECK(s.track(4)->devices[1].id==copy.id);
    CHECK(s.track(4)->devices[2].id==id);
    CHECK(d.p->master.devices.size()==before);
    d.start(4,0,true);
    b=d.target(A::EditDevice,4,0);
    s.move(b.x+39,b.y+b.h-2);
    s.release();
    CHECK(s.track(4)->devices[1].type=="arc");
    CHECK(s.track(4)->devices[1].id!=s.track(4)->devices[0].id);
    CHECK(s.past.size()==3);
}

TEST_CASE("Custom tags can be reused across devices without project history","[search][transfer]") {
    Desk d;auto& s=d.s;
    s.run(A::NativeTags,20);
    s.tagQuery="Vocal Lead";
    s.run(A::TagAdd);
    REQUIRE(s.libraryDirty);
    CHECK(s.deviceSearch.matches(nativeSearchItem(20),"#vocal-lead"));
    s.tagQuery="vocal-lead";
    s.run(A::TagAdd);
    CHECK_FALSE(s.tagError.empty());
    s.run(A::TagClose);
    s.run(A::NativeTags,0);
    s.tagQuery="voc";s.run(A::TagComplete,0);
    REQUIRE(s.tagQuery=="vocal-lead");
    s.run(A::TagAdd);
    s.run(A::TagFilter,0);
    CHECK_FALSE(s.tagOpen);
    REQUIRE(s.libraryResults().size()==2);
    s.run(A::NativeTags,0);
    s.run(A::TagRemove,0);
    CHECK(s.libraryResults().size()==1);
    CHECK_FALSE(s.dirty);
    CHECK(s.past.empty());
}
