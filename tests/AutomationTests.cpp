#include "ui/Automation.h"
#include "ui/Paint.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>

using namespace ghovlz;
namespace {
using A=Action;

std::shared_ptr<Project> makeLaneProject() {
    auto p=std::make_shared<Project>(Project::makeEmpty());
    Track t;
    t.type=TrackType::Midi;
    t.id="other"; t.name="Other"; t.output="master";
    p->tracks.push_back(t);
    t.id="keys"; t.name="Keys";
    Clip clip;
    clip.id="loop";clip.name="Loop";
    clip.startQ=6;clip.offsetQ=1;clip.lengthQ=4;
    t.clips.push_back(clip);
    DeviceState d;
    d.type="arc";d.name="ARC";d.id="synth";
    t.devices.push_back(d);
    p->tracks.push_back(t);
    return p;
}

struct LaneSession {
    Engine engine;
    std::shared_ptr<Project> project=makeLaneProject();
    std::unique_ptr<Canvas> canvas=makeSoftwareCanvas(960,620);
    Studio studio;
    LaneSession():studio(prepare()) {}
    Engine& prepare() {
        engine.setProject(project);
        engine.prepare(48000,256);
        return engine;
    }
    Rect target(A action,int index=-1) {
        paintFrame(*canvas,Frame{&studio});
        auto it=std::find_if(studio.targets.begin(),studio.targets.end(),[&](const Target& t){
            return t.action==action && t.row==studio.row && t.index==index;
        });
        REQUIRE(it!=studio.targets.end());
        return it->box;
    }
    void pressLane(float x,float y) {
        const auto lane=target(A::AutomationLane);
        studio.press(lane.x+x*lane.w,lane.y+y*lane.h);
        studio.release();
    }
};
} // namespace

TEST_CASE("Device lanes track the selected row, scale parameters and delete only the focused point","[automation]") {
    LaneSession session;
    auto& s=session.studio;
    auto* d=s.e.device("synth");
    REQUIRE(d);
    auto* cut=d->find("cut1");
    REQUIRE(cut);
    const int control=int(cut-d->params.data());
    s.chooseAutomation(1,0,control);
    REQUIRE(s.row==1);
    REQUIRE(s.automationOpen);
    REQUIRE(automationLaneId(s,1)=="device:synth:cut1");
    REQUIRE(automationLaneId(s,0).empty());
    const auto device=session.target(A::BrowseAutomation);
    REQUIRE(device.w>40);
    session.pressLane(.5f,.5f);
    REQUIRE(s.p.automation.size()==1);
    REQUIRE(s.p.automation.front().points.front().value==Catch::Approx(std::sqrt(20.f*20000.f)).margin(.1));
    s.chooseAutomation(1,0,0);
    session.pressLane(.3f,.06f);
    REQUIRE(s.p.automation.size()==2);
    REQUIRE(s.p.automation.back().id=="device:synth:osc1wave");
    REQUIRE(s.p.automation.back().points.front().value==4.f);
    s.run(A::Delete);
    REQUIRE(s.p.automation.size()==1);
    REQUIRE(s.p.automation.front().id=="device:synth:cut1");
    s.chooseAutomation(1,0,-1);
    session.pressLane(.25f,0.02f);
    REQUIRE(s.p.automation.back().id=="device:synth:@input");
    REQUIRE(s.p.automation.back().points.front().value==18.f);
    s.chooseAutomation(1,0,-2);
    session.pressLane(.25f,.98f);
    REQUIRE(s.p.automation.back().id=="device:synth:@output");
    REQUIRE(s.p.automation.back().points.front().value==-36.f);
    s.chooseAutomation(1,0,-3);
    session.pressLane(.25f,.25f);
    REQUIRE(s.p.automation.back().id=="device:synth:@bypass");
    REQUIRE(s.p.automation.back().points.front().value==1.f);
    REQUIRE_FALSE(s.track(1)->devices[0].bypass);
}

TEST_CASE("Clip pencil draws locally over a track lane, simplifies and undoes the stroke in one step","[automation]") {
    LaneSession session;
    auto& s=session.studio;
    s.select(1,0);
    s.left=4;s.span=8;s.grid=0;
    s.p.automation={{"track:keys:gain",{{0,-9},{12,0}}}};
    s.run(A::ToggleDraw);
    s.run(A::ToggleClipAutomation);
    const auto area=session.target(A::AutomationLane);
    REQUIRE(area.x==Catch::Approx(s.timeline.x+s.timeline.w*.25f));
    REQUIRE(area.w==Catch::Approx(s.timeline.w*.5f));
    REQUIRE(s.hit(area.x-10,area.y+14).action!=A::AutomationLane);
    const float low=area.y+area.h-14;
    s.press(area.x,low);
    for (int i=1;i<=80;++i) {
        const float f=i/80.f;
        s.move(area.x+f*area.w,low-(area.h-30)*(1-std::abs(2*f-1)));
    }
    s.move(area.x+area.w+20,low);
    s.release();
    REQUIRE(s.past.size()==1);
    REQUIRE(s.selected()->automation.size()==1);
    const auto points=s.selected()->automation.front().points;
    REQUIRE(points.size()>=3);
    REQUIRE(points.size()<=6);
    REQUIRE(points.front().quarter==Catch::Approx(0.).margin(.001));
    REQUIRE(points.back().quarter==Catch::Approx(4.));
    REQUIRE(points[1].quarter==Catch::Approx(2.).margin(.1));
    REQUIRE(points[1].value>points.front().value);
    REQUIRE(s.p.automation.front().points.front().value==-9.f);
    s.run(A::Undo);
    REQUIRE(s.selected());
    REQUIRE(s.selected()->automation.empty());
    s.run(A::Redo);
    REQUIRE(s.selected()->automation.front().points.size()==points.size());
    s.run(A::ClearAutomation);
    REQUIRE(s.selected()->automation.empty());
    REQUIRE(s.p.automation.size()==1);
}

TEST_CASE("Alt-drag bends a clip segment, saves its shape and resets without inserting points","[automation]") {
    LaneSession session;
    auto& s=session.studio;
    s.select(1,0);
    s.run(A::ToggleAutomation);
    s.run(A::ToggleClipAutomation);
    session.pressLane(.25f,.8f);
    session.pressLane(.75f,.2f);
    const auto area=session.target(A::AutomationLane);
    const float x=area.x+area.w*.5f,y=area.y+area.h*.5f;
    s.altDown=true;
    s.press(x,y);
    s.move(x,y+24);
    s.release();
    REQUIRE(s.past.size()==3);
    const auto& lane=s.selected()->automation.front();
    REQUIRE(lane.points.size()==2);
    REQUIRE(lane.points[0].quarter==1.);
    REQUIRE(lane.points[1].quarter==3.);
    const float bend=lane.points[0].curve;
    REQUIRE(bend>0.f);
    REQUIRE(automationShape(.5f,bend)<.5f);
    namespace fs=std::filesystem;
    const auto dir=fs::temp_directory_path()/("ghovlz-bend-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(s.p.saveToFolder(dir.string()));
    Project loaded;
    REQUIRE(loaded.loadFromFolder(dir.string()));
    fs::remove_all(dir);
    const auto& saved=loaded.tracks.at(1).clips.at(0).automation.at(0);
    REQUIRE(saved.id==lane.id);
    REQUIRE(saved.points.at(0).curve==Catch::Approx(bend));
    session.target(A::AutomationLane);
    s.press(x,y,true);s.release();
    REQUIRE(s.selected()->automation.front().points[0].curve==0.f);
    s.altDown=false;
    for (int i=0;i<2;++i) {
        const auto r=session.target(A::AutomationPoint,0);
        s.press(r.x+r.w*.5f,r.y+r.h*.5f);s.release();
        s.run(A::Delete);
    }
    REQUIRE(s.selected()->automation.empty());
    REQUIRE(s.track(1)->clips.size()==1);
}

TEST_CASE("Pinned device lanes keep their rows during drags and address the correct point","[automation]") {
    LaneSession session;
    auto& s=session.studio;
    s.select(1,0);
    s.automationOpen=true;
    const std::string gain="track:keys:gain",input="device:synth:@input",output="device:synth:@output";
    s.p.automation={{input,{{4,-6}}},{output,{{4,3}}}};
    s.automationPins={gain,input,output};
    s.timeline={180,90,760,204};
    auto render=[&]() {
        s.targets.clear();
        session.canvas->begin();
        paintAutomationStack(*session.canvas,s,1,{0,90,180,204},s.timeline,Color{233,159,88},3);
        session.canvas->end();
    };
    auto find=[&](Action action,const std::string& id) {
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const Target& t){
            return t.action==action && t.laneId==id;
        });
        REQUIRE(it!=s.targets.end());
        return *it;
    };
    render();
    const auto order=automationLaneOrder(s,1);
    REQUIRE(order.size()==3);
    const auto upper=find(A::AutomationLane,input).box;
    const auto lower=find(A::AutomationLane,output).box;
    REQUIRE(lower.y==upper.y+upper.h+8);
    REQUIRE(find(A::HideLane,output).index==2);
    const auto node=find(A::AutomationPoint,output).box;
    s.press(node.x+node.w*.5f,node.y+node.h*.5f);
    REQUIRE(s.drag.laneId==output);
    REQUIRE(s.drag.box.y==lower.y);
    REQUIRE(automationLaneId(s,1)==output);
    render();
    REQUIRE(find(A::AutomationLane,output).box.y==lower.y);
    REQUIRE(find(A::BrowseAutomation,output).box.y>=lower.y);
    s.move(lower.x+lower.w*.5f,lower.y+lower.h-3);
    s.release();
    REQUIRE(automationLaneOrder(s,1)==order);
    REQUIRE(s.p.automation[0].points[0].value==-6.f);
    REQUIRE(s.p.automation[1].points[0].value==-36.f);
    REQUIRE(s.past.size()==1);
    focusAutomationLane(s,output);
    REQUIRE(s.automationPoint==0);
    render();
    const auto toggle=find(A::EnableAutomation,input).box;
    s.press(toggle.x+toggle.w*.5f,toggle.y+toggle.h*.5f);
    s.release();
    REQUIRE_FALSE(s.p.automation[0].enabled);
    REQUIRE(s.p.automation[1].enabled);
    REQUIRE(automationLaneOrder(s,1)==order);
}

TEST_CASE("Stacked clip lanes skip stale targets and scroll without changing the active envelope","[automation]") {
    LaneSession session;
    auto& s=session.studio;
    s.select(1,0);
    s.clipAutomation=s.automationOpen=true;
    const std::string gain="track:keys:gain",pan="track:keys:pan",cut="device:synth:cut1";
    s.automationPins={"track:other:gain",gain,pan,pan,"device:gone:rate",cut};
    const std::vector<std::string> order{gain,pan,cut};
    REQUIRE(automationLaneOrder(s,1)==order);
    s.automationFirst=1;
    s.timeline={180,90,760,136};
    session.canvas->begin();
    paintAutomationStack(*session.canvas,s,1,{0,90,180,136},s.timeline,Color{233,159,88},2);
    session.canvas->end();
    REQUIRE(automationLaneId(s,1)==gain);
    const float x=s.timeline.x+s.timeline.w*.5f;
    REQUIRE(s.hit(x,124).laneId==pan);
    REQUIRE(s.hit(x,192).laneId==cut);
    s.press(x,192);
    s.release();
    REQUIRE(automationLaneId(s,1)==cut);
    REQUIRE(automationLaneOrder(s,1)==order);
    REQUIRE(s.p.automation.empty());
    REQUIRE(s.selected()->automation.size()==1);
    REQUIRE(s.selected()->automation[0].id==cut);
    REQUIRE(s.selected()->automation[0].points[0].quarter==2.);
    s.run(A::Delete);
    REQUIRE(s.selected()->automation.empty());
    REQUIRE(automationLaneOrder(s,1)==order);
}
