#include "ui/Studio.h"
#include "ui/Paint.h"
#include "ui/EffectGraph.h"
#include "ui/ArcEditor.h"
#include "dsp/Devices.h"
#include "dsp/PresetFile.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>

using namespace ghovlz;
namespace {
using A=Action;
struct ControllerDesk {
    Engine e;
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeShowcase());
    Studio s;
    Frame frame;
    std::unique_ptr<Canvas> canvas;
    std::string id;
    ControllerDesk():s((e.prepare(48000,256),e.setProject(p),e)),canvas(makeSoftwareCanvas(1440,900)) {
        frame.studio=&s;s.select(4,0);
        id=s.track(4)->devices.front().id;
    }
    std::string lane(const std::string& key) const {return "device:"+id+":"+key;}
    Rect hit(A a,const std::string& key={},bool arc=false,int sub=-99) {
        if(arc) {paintArcWindow(*canvas,s);s.targets=s.editorTargets;}
        else paintFrame(*canvas,frame);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const Target& h) {
            return h.action==a && (key.empty() || s.controlId(h)==lane(key)) && (sub==-99 || h.sub==sub);
        });
        CAPTURE(int(a),key,arc,sub);
        REQUIRE(it!=s.targets.end());
        const auto r=it->box;
        auto target=s.hit(r.x+r.w/2,r.y+r.h/2);
        REQUIRE(target.action==a);
        if(!key.empty()) REQUIRE(s.controlId(target)==lane(key));
        return r;
    }
    void click(Rect r,bool right=false) {s.press(r.x+r.w/2,r.y+r.h/2,false,right);s.release();}
};
}
TEST_CASE("Effect knobs keep their hue as brightness and chroma rise","[controller]") {
    auto previous=effectKnobFill(0);
    for(int step=1;step<=100;++step) {
        const auto col=effectKnobFill(step/100.f);
        REQUIRE(col.r>previous.r);
        REQUIRE(col.r-col.b>previous.r-previous.b);
        REQUIRE(std::abs(60.f*(col.g-col.b)/(col.r-col.b)-28.f)<1.5f);
        previous=col;
    }
    REQUIRE(previous.r==255);
    REQUIRE(previous.b==0);
}

TEST_CASE("Learn arms actual controls, ignores channel mode, maps logarithmically and removes by right-click","[controller]") {
    ControllerDesk d;auto& s=d.s;
    auto* p=d.e.device(d.id)->find("cut1");
    float manual=p->target.load();
    d.click(d.hit(A::MidiLearn));
    REQUIRE(s.midiLearn);
    d.click(d.hit(A::Parameter,"cut1"));
    REQUIRE(s.learnTarget==d.lane("cut1"));
    s.midiCC(0,123,0);REQUIRE(d.p->midiBindings.empty());
    s.midiCC(2,74,30);s.midiCC(2,74,31);
    REQUIRE(d.p->midiBindings.size()==1);
    REQUIRE(p->target.load()==manual);
    d.click(d.hit(A::MidiLearn));
    s.midiCC(0,74,127);
    REQUIRE(p->target.load()==manual);
    s.midiCC(2,74,0);REQUIRE(p->target.load()==Catch::Approx(p->minV));
    s.midiCC(2,74,64);REQUIRE(p->target.load()==Catch::Approx(p->minV*std::pow(p->maxV/p->minV,64.f/127.f)));
    s.midiCC(2,74,127);REQUIRE(p->target.load()==Catch::Approx(p->maxV));
    s.flushControls();
    REQUIRE(s.past.size()==2);
    s.run(A::Undo);
    REQUIRE(d.e.device(d.id)->find("cut1")->target.load()==manual);
    s.run(A::MidiLearn);
    d.click(d.hit(A::Parameter,"cut1"),true);
    REQUIRE(d.p->midiBindings.empty());
    s.run(A::Undo);
    REQUIRE(d.p->midiBindings.size()==1);
}
TEST_CASE("Learning an occupied MIDI CC reports replacement and restores the old mapping on undo","[controller]") {
    ControllerDesk d;auto& s=d.s;
    REQUIRE(d.p->bindMidi(0,74,d.lane("cut1")));
    s.run(A::MidiLearn);
    s.learnTarget=d.lane("res1");
    s.midiCC(0,74,20);
    REQUIRE(d.p->midiBindings.size()==1);
    CHECK(d.p->midiBindings[0].id==d.lane("res1"));
    CHECK(s.midiStatus.find("Reassigned Ch 1 CC 74")!=std::string::npos);
    CHECK(s.midiStatus.find("Ctrl+Z")!=std::string::npos);
    s.run(A::Undo);
    REQUIRE(d.p->midiBindings.size()==1);
    CHECK(d.p->midiBindings[0].id==d.lane("cut1"));
}

TEST_CASE("Simultaneous MIDI controls record separate lanes and retain manual values","[controller]") {
    ControllerDesk d;auto& s=d.s;
    int n=0;
    for(auto key:{"res1","cut1","@input","@bypass"}) REQUIRE(d.p->bindMidi(0,++n,d.lane(key)));
    auto* live=d.e.device(d.id);
    auto manual=live->find("cut1")->target.load();
    s.run(A::AutoRecord);
    d.e.seek(65);d.e.play();
    for(int j=1;j<=4;++j) s.midiCC(0,j,127);
    REQUIRE(live->effectivelyBypassed());
    REQUIRE(live->effectiveInputTrim()==18);
    REQUIRE(live->find("cut1")->effectiveTarget()==Catch::Approx(live->find("cut1")->maxV));
    REQUIRE(live->find("res1")->effectiveTarget()==1);
    REQUIRE(s.externalValues.size()==4);
    REQUIRE(d.p->automation.empty());
    d.e.seek(66);s.tickControls();
    s.midiCC(0,2,13);
    d.e.seek(67);s.run(A::Play);
    REQUIRE(d.p->automation.size()==4);
    REQUIRE(s.externalValues.empty());
    REQUIRE(d.e.device(d.id)->find("cut1")->target.load()==manual);
    s.run(A::Undo);
    REQUIRE(d.p->automation.size()==3);
    s.run(A::RemoveDevice,4,0);
    REQUIRE(d.p->midiBindings.empty());
    s.run(A::Undo);
    REQUIRE(d.p->midiBindings.size()==4);
}
TEST_CASE("MIDI clip scope respects boundaries and local time, manual switches obey their steps","[controller]") {
    ControllerDesk d;auto& s=d.s;
    REQUIRE(d.p->bindMidi(0,9,d.lane("type1")));
    s.midiCC(0,9,64);s.flushControls();
    const float manual=d.e.device(d.id)->find("type1")->target.load();
    REQUIRE(manual==std::round(manual));
    s.run(A::AutoRecord);s.run(A::ToggleClipAutomation);
    auto start=s.selected()->startQ, duration=s.selected()->lengthQ;
    d.e.seek(start-1);d.e.play();s.midiCC(0,9,0);
    REQUIRE_FALSE(s.recordingControls());
    d.e.seek(start+1);s.midiCC(0,9,127);
    d.e.seek(start+duration+.1);s.tickControls();
    REQUIRE_FALSE(s.recordingControls());
    REQUIRE(d.p->automation.empty());
    REQUIRE(s.selected()->automation.size()==1);
    auto& points=s.selected()->automation.front().points;
    REQUIRE(points.front().quarter<=1);
    REQUIRE(points.back().quarter<=duration);
    REQUIRE(d.e.device(d.id)->find("type1")->target.load()==manual);
}
TEST_CASE("Compact maps, rack paging and multi-stage controls remain reachable","[controller]") {
    ControllerDesk d;auto& s=d.s;
    d.canvas=makeSoftwareCanvas(960,620);
    s.run(A::MidiBindings);
    d.hit(A::MidiInput);
    s.run(A::MidiBindings);
    REQUIRE(d.p->bindMidi(1,2,d.lane("cut1")));
    s.run(A::MidiBindings);d.click(d.hit(A::RemoveBinding));
    REQUIRE(d.p->midiBindings.empty());
    s.run(A::MidiBindings);
    s.run(A::ViewTab,int(View::Device));
    paintFrame(*d.canvas,d.frame);
    s.mx=700;s.my=252;
    s.wheel(-1,false,true);
    REQUIRE(s.rack==1);
    s.wheel(1,false,true);
    REQUIRE(s.rack==0);
    s.run(A::EditDevice,4,0);s.arcPage=2;
    d.click(d.hit(A::Parameter,"fx0routing",true));
    d.click(d.hit(A::DriveStage,"",true,2));
    REQUIRE(s.driveStages[d.id]==2);
    d.hit(A::Parameter,"fx0s2drive",true);
    d.hit(A::Parameter,"fx0s2shape",true);
    d.hit(A::Parameter,"fx0s2cut",true);
}

TEST_CASE("Legacy drive and ARC banks restore the original single stage sound","[controller]") {
    namespace fs=std::filesystem;
    ControllerDesk d;
    d.s.run(A::EditDevice,4,0);
    auto base=fs::temp_directory_path()/("ghovlz-bank-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    for(int count:{4,77,83,104,106}) {
        CAPTURE(count);
        const std::string type=count==4?"saturator":"arc";
        auto live=createDevice(type);
        auto write=[&](const fs::path& file,bool arc) {
            std::ofstream out(file);
            out<<std::setprecision(9)<<"{\"version\":1,"<<(arc?"\"name\":\"Legacy\"":"\"type\":\""+type+"\"")<<",\"params\":{";
            for(int i=0;i<count;++i) {
                const auto& p=live->params.at(i);
                out<<(i?",":"")<<std::quoted(p.id)<<":"<<p.target.load();
            }
            out<<"}}";
        };
        fs::path file=base.string()+".ghpreset.json";
        write(file,false);
        std::map<std::string,float> values;
        std::string error;
        const bool loaded=loadPresetFile(file,*live,values,error);
        fs::remove(file);
        INFO(error);
        REQUIRE(loaded);
        REQUIRE(values.size()==live->params.size());
        REQUIRE(values.at(count==4?"routing":"fx0routing")==0);
        if(count==4) continue;
        auto patch=base.string()+".arc.json";
        write(patch,true);
        d.e.setDeviceParam(d.id,"fx1style",1);
        d.e.setDeviceParam(d.id,"pressureCut",2);
        d.e.setDeviceParam(d.id,"pitchEnv",35);
        d.e.setDeviceParam(d.id,"legato",1);
        d.e.setDeviceParam(d.id,"fx0routing",3);
        const bool ok=d.s.file(A::LoadPatch,patch);
        fs::remove(patch);
        INFO(d.s.status);
        REQUIRE(ok);
        REQUIRE(d.e.device(d.id)->find("fx0routing")->target.load()==0);
        REQUIRE(d.e.device(d.id)->find("fx1style")->target.load()==0);
        REQUIRE(d.e.device(d.id)->find("pressureCut")->target.load()==0);
        REQUIRE(d.e.device(d.id)->find("pitchEnv")->target.load()==0);
        REQUIRE(d.e.device(d.id)->find("legato")->target.load()==0);
    }
}
