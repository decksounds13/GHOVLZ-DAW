#include "dsp/LayerRack.h"
#include "dsp/Devices.h"
#include "ui/Paint.h"
#include <catch2/catch_test_macros.hpp>

using namespace ghovlz;
namespace {
using A=Action;
struct LayerDesk {
    Engine e;
    Engine& setup() {
        auto p=std::make_shared<Project>(Project::makeEmpty());
        Track t;t.id="t";t.type=TrackType::Midi;t.name="Lead";t.output="master";
        p->tracks.push_back(t);e.setProject(p);e.prepare(48000,256);
        return e;
    }
    Studio s{setup()};
    DeviceState& state() {return s.track(0)->devices[0];}
    RackLayout layout() {
        std::string err;RackLayout l;
        bool ok=decodeRack(state().state,state().type=="instrumentrack",l,err);
        INFO(err);REQUIRE(ok);return l;
    }
    Device& live(){return *e.device(state().id);}
    void press(Canvas& c,A action,int index=-999) {
        paintFrame(c,Frame{&s});
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& t){
            return t.action==action && (index==-999 || t.index==index);
        });
        CAPTURE(int(action),index,s.status,s.wideDevice);
        REQUIRE(it!=s.targets.end());
        auto b=it->box;
        float x=b.x+b.w*.5f,y=b.y+b.h*.5f;
        REQUIRE(s.hit(x,y).action==action);
        s.press(x,y);s.release();
    }
};
}
TEST_CASE("Grouping remaps automation and MIDI across clips, slots and takes","[rackedit31]") {
    LayerDesk d;
    auto& s=d.s;
    s.run(A::Insert,14);s.run(A::Insert,7);
    auto* track=s.track(0);
    REQUIRE(track->devices.size()==2);
    auto id=track->devices[0].id;
    d.e.setDeviceParam(id,"cutoff",750);
    std::string key="device:"+id+":cutoff";
    Lane lane{key,{{0,880}}};
    s.p.automation.push_back(lane);
    s.p.midiBindings.push_back({0,54,key});
    Clip c;c.id="testclip";c.automation.push_back(lane);
    track->clips.push_back(c);track->slots.push_back(c);track->takes.push_back(c);
    s.run(A::LayerGroup);
    REQUIRE(track->devices.size()==1);
    auto l=d.layout();
    REQUIRE(l.layers.front().stages.size()==2);
    const auto param=stageKey(l.layers[0].stages[0].uid,"cutoff");
    const auto updated="device:"+d.state().id+":"+param;
    REQUIRE(d.live().get(param)==750);
    CHECK(s.p.automation[0].id==updated);
    CHECK(track->clips[0].automation[0].id==updated);
    CHECK(track->slots[0]->automation[0].id==updated);
    CHECK(track->takes[0].automation[0].id==updated);
    CHECK(s.p.midiBindings[0].id==updated);
    s.run(A::LayerExtract,0);
    REQUIRE(track->devices.size()==2);
    CHECK(s.p.automation[0].id=="device:"+track->devices[0].id+":cutoff");
    CHECK(d.live().get("cutoff")==750);
    s.run(A::Undo);CHECK(d.state().type=="instrumentrack");
    s.run(A::Undo);CHECK(d.state().id==id);
}

TEST_CASE("Building, mapping, duplicating and saving work in compact and wide editors","[rackedit31]") {
    for(int width:{960,1600}) {
        LayerDesk d;auto& s=d.s;
        auto canvas=makeSoftwareCanvas(width,width==960?620:960);
        s.run(A::Insert,31);
        s.run(A::EditDevice,0,0);
        d.press(*canvas,A::LayerAdd);
        d.press(*canvas,A::StageAdd,14);
        auto l=d.layout();REQUIRE(l.layers.size()==2);
        REQUIRE(l.layers[1].stages.front().type=="wavetable");
        auto key=stageKey(l.layers[1].stages[0].uid,"@input");
        int at=int(d.live().find(key)-d.live().params.data());
        d.press(*canvas,A::LayerMap,2);
        d.press(*canvas,A::LayerAssign,at);
        REQUIRE(d.layout().mappings.size()==1);
        CHECK(d.layout().mappings[0].target==key);
        s.run(A::LayerRange,0,2);
        CHECK(d.layout().mappings[0].low==1.f);
        d.press(*canvas,A::LayerMap,2);
        d.press(*canvas,A::LayerCopy);
        CHECK(d.layout().mappings.size()==2);
        d.press(*canvas,A::LayerDelete);
        CHECK(d.layout().mappings.size()==1);
        d.press(*canvas,A::LayerSave);
        CHECK(s.request==A::LayerSave);
        s.run(A::StageRemove,0);
        CHECK(d.layout().mappings.empty());
        CHECK_FALSE(d.live().find(key));
        s.run(A::Undo);
        CHECK(d.live().find(key));
    }
}

TEST_CASE("A native effect can be dropped into a layer, serial order and automation IDs survive moves","[rackedit31]") {
    LayerDesk d;auto& s=d.s;
    auto canvas=makeSoftwareCanvas(1440,900);
    s.run(A::Insert,30);s.run(A::EditDevice,0,0);
    s.run(A::StageAdd,0,1);s.run(A::LayerAdd,0);
    paintFrame(*canvas,Frame{&s});
    auto it=std::find_if(s.targets.begin(),s.targets.end(),[](auto& h){return h.action==A::LayerSelect && h.index==1;});
    REQUIRE(it!=s.targets.end());
    s.mx=it->box.x+10;s.my=it->box.y+8;
    s.movingDevice=s.libraryDrag=true;s.drag.action=A::RackDrag;s.drag.row=3;
    s.release();
    auto l=d.layout();
    REQUIRE(l.layers[1].stages.size()==1);
    auto first=l.layers[1].stages[0];
    CHECK(first.type=="compressor");
    s.run(A::StageAdd,0,6);
    s.run(A::StageMove,0,-1);
    REQUIRE(d.layout().layers[1].stages[1].uid==first.uid);
    s.run(A::StageAdd,0,20);
    CHECK(d.layout().layers[1].stages.size()==2);
    s.run(A::StageAdd,0,31);
    CHECK(d.layout().layers[1].stages.size()==2);
    CHECK(s.track(0)->devices.size()==1);
}
