#include "ui/Studio.h"
#include "ui/Automation.h"
#include "ui/Paint.h"
#include "ui/ArcEditor.h"
#include "dsp/Devices.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>

using namespace ghovlz;
namespace {
using A=Action;
struct RecDesk {
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeShowcase());
    Engine e;
    Studio s;
    Frame f;
    std::unique_ptr<Canvas> canvas;
    std::string id;
    RecDesk():s((e.prepare(48000,256),e.setProject(p),e)),canvas(makeSoftwareCanvas(1440,900)) {
        s.select(4,0);
        f.studio=&s;
        id=s.track(4)->devices.front().id;
    }
    Rect target(A a,int j=-99,int k=-99,bool editor=false) {
        if (editor) {
            paintArcWindow(*canvas,s);
            s.targets=s.editorTargets;
        } else paintFrame(*canvas,f);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const Target& h) {
            return h.action==a && (j==-99||h.index==j) && (k==-99||h.sub==k);
        });
        CAPTURE(int(a),j,k);
        REQUIRE(it!=s.targets.end());
        Rect r=it->box;
        REQUIRE(s.hit(r.x+r.w/2,r.y+r.h/2).action==a);
        return r;
    }
    void click(A a) {
        auto r=target(a);
        s.press(r.x+r.w/2,r.y+r.h/2);s.release();
    }
    int control(const std::string& key) {
        auto* d=e.device(id);
        return int(d->find(key)-d->params.data());
    }
};
}

TEST_CASE("Touch recording on a rack knob preserves the manual value and is undoable","[recording]") {
    RecDesk desk;
    auto& s=desk.s;auto& e=desk.e;
    desk.click(A::AutoRecord);
    REQUIRE(s.automationArm);
    REQUIRE_FALSE(s.dirty);
    e.seek(65);e.play();
    auto r=desk.target(A::Parameter,0,desk.control("cut1"));
    auto* live=e.device(desk.id);
    const float manual=live->find("cut1")->target.load();
    const float x=r.x+r.w/2,y=r.y+r.h/2;
    s.press(x,y);
    s.move(x,y-18);
    REQUIRE(s.writing());
    REQUIRE(live->find("cut1")->effectiveTarget()>manual);
    REQUIRE(s.p.automation.empty());
    e.seek(66);s.tickAutomation();
    e.seek(67);s.move(x,y+12);
    e.seek(68);s.release();
    REQUIRE_FALSE(s.writing());
    REQUIRE(s.past.size()==1);
    REQUIRE(s.p.automation.size()==1);
    REQUIRE(s.p.automation[0].id=="device:"+desk.id+":cut1");
    REQUIRE(e.device(desk.id)==live);
    REQUIRE(live->find("cut1")->target.load()==manual);
    REQUIRE(s.automationPins.size()==2);
    auto& points=s.p.automation[0].points;
    REQUIRE(points.front().value==manual);
    REQUIRE(points.back().value==manual);
    REQUIRE(std::any_of(points.begin(),points.end(),[&](auto& point){return point.value<manual;}));
    s.run(A::Undo);
    REQUIRE(s.p.automation.empty());
    s.run(A::Redo);
    REQUIRE(s.p.automation.size()==1);
}

TEST_CASE("ARC editor gestures write clip-local time only inside the selected clip","[recording]") {
    RecDesk desk;
    auto& s=desk.s;auto& e=desk.e;
    desk.click(A::AutoRecord);
    desk.click(A::ToggleClipAutomation);
    REQUIRE(s.clipAutomation);
    REQUIRE(s.selected());
    double start=s.selected()->startQ;
    double end=start+s.selected()->lengthQ;
    s.run(A::EditDevice,4,0);
    s.arcPage=1;
    const auto r=desk.target(A::Parameter,0,desk.control("ampA"),true);
    float x=r.x+r.w/2,y=r.y+r.h/2;
    auto* live=e.device(desk.id);
    float manual=live->find("ampA")->target.load();
    e.seek(end+1);e.play();
    s.press(x,y);s.move(x,y-30);s.release();
    REQUIRE_FALSE(s.dirty);
    REQUIRE(live->find("ampA")->target.load()==manual);
    e.seek(start+2);
    s.press(x,y);s.move(x,y-30);
    REQUIRE(s.writing());
    e.seek(start+3);s.move(x,y-45);
    e.seek(end+.5);s.tickAutomation();
    REQUIRE_FALSE(s.writing());
    REQUIRE(e.playing());
    REQUIRE(s.p.automation.empty());
    REQUIRE(s.selected()->automation.size()==1);
    auto& lane=s.selected()->automation.front();
    REQUIRE(lane.id=="device:"+desk.id+":ampA");
    REQUIRE(lane.points.front().quarter>=0);
    REQUIRE(lane.points.front().quarter<=2);
    REQUIRE(lane.points.back().quarter<=end-start);
    REQUIRE(live->find("ampA")->target.load()==manual);
    REQUIRE(s.past.size()==1);
}

TEST_CASE("Show used pages through stacked automation without deleting hidden curves","[automation]") {
    RecDesk desk;
    auto& s=desk.s;
    desk.canvas=makeSoftwareCanvas(960,620);
    s.run(A::ToggleAutomation);
    desk.click(A::AddLane);
    desk.target(A::AddStripLane);
    auto plus=std::find_if(s.targets.rbegin(),s.targets.rend(),[](const Target& t){return t.action==A::AddStripLane;})->box;
    s.press(plus.x+8,plus.y+8);s.release();
    REQUIRE(automationLaneOrder(s,4).size()==2);
    auto prefix="device:"+desk.id+":";
    for(auto key:{"cut1","res1","ampA","ampR","ampS","ampD"})
        s.p.automation.push_back({prefix+key,{{0,1},{8,0}}});
    desk.click(A::ShowUsedLanes);
    REQUIRE(automationLaneOrder(s,4).size()==6);
    desk.target(A::ScrollLanes);
    REQUIRE(s.automationVisible>=2);
    REQUIRE(s.automationVisible<6);
    s.run(A::ScrollLanes,1);
    REQUIRE(s.automationFirst==1);
    desk.click(A::HideLane);
    REQUIRE(automationLaneOrder(s,4).size()==5);
    REQUIRE(s.p.automation.size()==6);
    REQUIRE_FALSE(s.dirty);
}

TEST_CASE("Rack bypass and trim automation each create a single undo step","[recording]") {
    RecDesk desk;
    auto& s=desk.s;auto& e=desk.e;
    desk.click(A::AutoRecord);
    e.seek(65);e.play();
    auto& device=s.track(4)->devices[0];
    const bool bypass=device.bypass;
    desk.click(A::Bypass);
    REQUIRE(device.bypass==bypass);
    REQUIRE(s.p.automation.size()==1);
    REQUIRE(s.p.automation[0].id=="device:"+desk.id+":@bypass");
    const float manual=device.inputTrim;
    s.run(A::ViewTab,int(View::Device));
    auto r=desk.target(A::GainTrim,0,0);
    const float x=r.x+r.w/2,y=r.y+r.h/2;
    s.press(x,y);s.move(x,y-10);
    e.seek(66);s.run(A::Play);
    REQUIRE_FALSE(s.writing());
    REQUIRE(device.inputTrim==manual);
    REQUIRE(s.p.automation.size()==2);
    REQUIRE(s.past.size()==2);
}

TEST_CASE("Stereo meters flank the controls in both rack layouts and each ARC effect","[meter]") {
    RecDesk desk;
    auto& s=desk.s;
    auto check=[&](const std::vector<Target>& hits,int fx,bool controls) {
        std::vector<Rect> pair;
        for(const auto& h:hits) if(h.action==A::ResetMeters && h.index==0 && h.sub==fx) pair.push_back(h.box);
        CAPTURE(fx);
        REQUIRE(pair.size()==2);
        REQUIRE(pair[0].h>pair[0].w);
        REQUIRE(pair[1].h>pair[1].w);
        REQUIRE(pair[0].x+pair[0].w<pair[1].x);
        REQUIRE(pair[0].y==pair[1].y);
        for(const auto& edge:pair) {
            auto target=s.hit(edge.x+edge.w/2,edge.y+edge.h/2);
            REQUIRE(target.action==A::ResetMeters);
            REQUIRE(target.sub==fx);
        }
        if(controls) for(const auto& h:hits)
            if(h.index==0 && (h.action==A::Parameter || h.action==A::GainTrim)) {
                REQUIRE(h.box.x>=pair[0].x+pair[0].w);
                REQUIRE(h.box.x+h.box.w<=pair[1].x);
            }
    };
    for(auto [w,h]:{std::pair{960,620},std::pair{1440,900}}) {
        CAPTURE(w,h);
        desk.canvas=makeSoftwareCanvas(w,h);
        for(auto view:{View::Arrangement,View::Device}) {
            s.run(A::ViewTab,int(view));
            paintFrame(*desk.canvas,desk.f);
            check(s.targets,-1,true);
        }
        s.run(A::EditDevice,4,0);
        s.arcPage=2;
        paintArcWindow(*desk.canvas,s);
        s.targets=s.editorTargets;
        check(s.targets,-1,false);
        for(int fx=0;fx<4;++fx) check(s.targets,fx,false);
    }
}

TEST_CASE("Mixer pan audition follows the current lane and leaves the preset untouched","[recording]") {
    RecDesk desk;
    auto& s=desk.s;auto& e=desk.e;
    auto& lead=*s.track(4);
    auto id="track:"+lead.id+":pan";
    const float manual=lead.pan;
    s.p.automation={{id,{{0,-.65f},{100,-.65f}}}};
    e.publishAutomation();
    desk.click(A::AutoRecord);
    s.run(A::ViewTab,int(View::Mixer));
    e.seek(65);e.play();
    float buffer[512]{};
    e.process(buffer,nullptr,256);
    REQUIRE(e.stripValue(lead,true)==Catch::Approx(-.65f));
    paintFrame(*desk.canvas,desk.f);
    auto it=std::find_if(s.targets.begin(),s.targets.end(),[](const Target& h){return h.action==A::Pan && h.row==4;});
    REQUIRE(it!=s.targets.end());
    auto r=it->box;
    float x=r.x+r.w/2,y=r.y+r.h/2;
    s.press(x,y);s.move(x+18,y);
    REQUIRE(e.stripValue(lead,true)==Catch::Approx(-.45f));
    e.process(buffer,nullptr,256);
    e.seek(67);s.release();
    REQUIRE(lead.pan==manual);
    e.seek(69);e.process(buffer,nullptr,256);
    REQUIRE(e.stripValue(lead,true)==Catch::Approx(-.65f));
    REQUIRE(e.playing());
}
