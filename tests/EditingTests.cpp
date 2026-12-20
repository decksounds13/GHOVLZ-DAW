#include "ui/Envelope.h"
#include "ui/Paint.h"
#include "ui/ArcEditor.h"
#include "dsp/Devices.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>

using namespace ghovlz;

TEST_CASE("Curve handles are editable for both ARC envelopes, Wavetable and Sampler") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    Engine e;e.setProject(p);e.prepare(48000,256);
    Studio s(e);Frame f{&s}; auto cv=makeSoftwareCanvas(1440,900);
    for (int type:{20,14,15}) {
        s.select(4,0);
        s.navigate(View::Device);
        if (type!=20) s.run(Action::Insert,type);
        auto& devices=p->tracks[4].devices;
        int slot=type==20?0:int(devices.size()-1);
        const auto id=devices[slot].id;
        if(type==20) {
            s.run(Action::EditDevice,4,0);
            s.arcPage=1;
            paintArcWindow(*cv,s);
            s.targets=s.editorTargets;
        } else paintFrame(*cv,f);
        std::vector<Target> handles;
        for(auto& t:s.targets) if(t.action==Action::EnvelopeBend && t.index==slot) handles.push_back(t);
        CAPTURE(type);
        REQUIRE(handles.size()==(type==20?6:type==14?3:2));
        auto h=handles.front();
        auto x=h.box.x+6,y=h.box.y+6;
        REQUIRE(s.hit(x,y).action==Action::EnvelopeBend);
        s.press(x,y);s.move(x,y-32);s.release();
        REQUIRE(e.device(id)->params[h.sub].target.load() < -.3f);
        s.run(Action::Undo);
        REQUIRE(e.device(id)->params[h.sub].target.load()==0);
        s.closeEditor();
    }
}

TEST_CASE("Splitting an automated clip maintains the bend and moves the tail to local time") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    auto& t=p->tracks.front();
    auto& c=t.clips.front();
    c.automation={{"track:"+t.id+":pan",{{0,0,.7f},{16,1,0}}}};
    Engine e;e.setProject(p);e.prepare(48000,256);
    Studio s(e);s.select(0,0);
    e.seek(8);
    s.run(Action::Split);
    const auto& a=t.clips.front().automation.front().points;
    const auto& b=t.clips.back().automation.front().points;
    REQUIRE(a.size()==2);REQUIRE(b.size()==2);
    REQUIRE(a.back().value==Catch::Approx(automationShape(.5f,.7f)));
    REQUIRE(b.front().quarter==0);
    REQUIRE(b.front().value==a.back().value);
    REQUIRE(b.back().quarter==Catch::Approx(8.));
    REQUIRE(automationShape(.5f,a.front().curve)*a.back().value==Catch::Approx(automationShape(.25f,.7f)));
    REQUIRE(b.front().value+(1-b.front().value)*automationShape(.5f,b.front().curve)==Catch::Approx(automationShape(.75f,.7f)));
}

TEST_CASE("Every native parameter accepts a track lane without changing its preset") {
    auto p=std::make_shared<Project>(Project::makeEmpty());
    p->loop=false;
    Track t;t.id="all";t.type=TrackType::Midi;
    size_t controls=0;
    for(const auto& type:nativeDeviceTypes()) {
        DeviceState state;state.type=type;state.id="insert-"+type;state.name=type;
        t.devices.push_back(state);
        auto d=createDevice(type);
        for(const auto& param:d->params) {
            ++controls;
            const float v=param.steps()?param.minV:param.minV+(param.maxV-param.minV)*.32f;
            p->automation.push_back({"device:"+state.id+":"+param.id,{{0,v}}});
        }
    }
    p->tracks.push_back(t);
    Engine e;e.prepare(48000,256);e.setProject(p);
    float output[512]{};
    e.play();e.process(output,nullptr,256);
    size_t found=0;
    for (const auto& state:t.devices) {
        auto* live=e.device(state.id);
        REQUIRE(live);
        for (const auto& param:live->params) {
            CAPTURE(state.type,param.id);
            REQUIRE(param.automated());
            REQUIRE(param.effectiveTarget()==Catch::Approx(p->automation[found].points[0].value));
            REQUIRE(param.target.load()==param.value);
            ++found;
        }
    }
    REQUIRE(controls==found);
}

TEST_CASE("Clip automation can be suspended without losing the shape and reactivated or cleared") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    auto& t=p->tracks[4];
    auto& d=t.devices.front();
    const auto id=d.id;
    const auto key="device:"+id+":cut1";
    p->automation.push_back({key,{{0,1500}}});
    auto& c=t.clips[0];
    c.automation.push_back({key,{{0,400,.65f},{4,7300}}});
    Engine e;e.prepare(48000,128);e.setProject(p);
    Studio s(e);s.select(4,0);
    auto* arc=e.device(id);
    s.chooseAutomation(4,0,int(arc->find("cut1")-arc->params.data()));
    s.run(Action::ToggleClipAutomation);
    auto checkCutoff=[&](float expected){
        float samples[256]{};
        e.seek(c.startQ);e.play();e.process(samples,nullptr,128);
        REQUIRE(e.device(id)->find("cut1")->effectiveTarget()==Catch::Approx(expected));
    };
    checkCutoff(400);
    s.run(Action::EnableAutomation);
    checkCutoff(1500);
    REQUIRE_FALSE(c.automation.front().enabled);
    s.run(Action::EnableAutomation);
    checkCutoff(400);
    REQUIRE(c.automation.front().points.front().curve==.65f);
    s.run(Action::ClearAutomation);
    checkCutoff(1500);
    REQUIRE(c.automation.empty());
}

TEST_CASE("Settings scale is adjustable, bounded and outside project history") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    Engine e;e.prepare(48000,128);e.setProject(p);
    Studio s(e);Frame f{&s};
    for (int width:{960,1440,1920}) {
        auto c=makeSoftwareCanvas(width,width==960?620:900);
        auto hit=[&](Action a,int i=-1) {
            paintFrame(*c,f);
            auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const Target& t){return t.action==a && t.row==i;});
            REQUIRE(it!=s.targets.end());
            auto b=it->box;
            REQUIRE(s.hit(b.x+b.w/2,b.y+b.h/2).action==a);
            return b;
        };
        auto click=[&](Action a,int i=-1){
            auto b=hit(a,i);s.press(b.x+b.w/2,b.y+b.h/2);s.release();
        };
        click(Action::Settings);
        REQUIRE(s.settingsOpen);
        for(auto theme:{UiTheme::NeutralDark,UiTheme::WarmDark,UiTheme::CoolDark}) {
            click(Action::ChooseTheme,int(theme));
            REQUIRE(s.theme==theme);
            paintFrame(*c,f);
            CHECK(c->theme==theme);
            const auto surface=c->themed({25,27,32,142});
            CHECK(surface.a==142);
            if(theme==UiTheme::NeutralDark) {
                CHECK(surface.r==surface.g);
                CHECK(surface.g==surface.b);
            } else if(theme==UiTheme::WarmDark) {
                CHECK(surface.r>surface.g);
                CHECK(surface.g>surface.b);
            } else {
                CHECK(surface.r==25);
                CHECK(surface.b==32);
            }
            const auto accent=c->themed({248,187,97});
            CHECK(accent.r==248);
            CHECK(accent.g==187);
            CHECK(accent.b==97);
        }
        click(Action::UiScale,85);
        REQUIRE(s.uiScale==85);
        auto slider=hit(Action::ScaleSlider);
        s.press(slider.x,slider.y+10);
        REQUIRE(s.uiScale==75);
        s.move(slider.x+slider.w+20,slider.y);
        s.release();
        REQUIRE(s.uiScale==150);
        s.press(slider.x+50,slider.y+10,true);
        s.release();
        REQUIRE(s.uiScale==100);
        click(Action::Settings);
        REQUIRE_FALSE(s.picking);
        REQUIRE_FALSE(s.dirty);
        REQUIRE(s.past.empty());
    }
}

TEST_CASE("Rack titles reorder with one undo and keep ARC, automation and MIDI bindings together","[rack]") {
    auto project=std::make_shared<Project>(Project::makeShowcase());
    Engine e;e.setProject(project);e.prepare(48000,256);
    Studio s(e);Frame frame{&s};
    CHECK(s.theme==UiTheme::NeutralDark);
    auto canvas=makeSoftwareCanvas(1440,900);
    s.select(4,0);
    auto& devices=s.track(4)->devices;
    REQUIRE(devices.size()>=3);
    const auto arc=devices[0].id, filter=devices[1].id, sat=devices[2].id;
    auto* originalSynth=e.device(arc);
    const auto param="device:"+arc+":cut1";
    project->automation.push_back({param,{{0,440},{4,880}}});
    s.run(Action::MidiLearn);
    s.learnTarget=param;
    s.midiCC(0,74,60);
    if(s.midiLearn) s.run(Action::MidiLearn);
    const auto previous=s.past.size();
    auto pressTitle=[&](int slot) {
        paintFrame(*canvas,frame);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const Target& t){
            return t.action==Action::EditDevice && t.index==slot && t.sub==0;
        });
        REQUIRE(it!=s.targets.end());
        auto b=it->box;
        s.press(b.x+12,b.y+14);
        REQUIRE(s.drag.action==Action::RackDrag);
    };
    pressTitle(0);s.release();
    REQUIRE(s.arcId==arc);
    pressTitle(0);
    s.move(s.rackArea.x+s.rackArea.w-5,s.rackArea.y+42);
    REQUIRE(s.movingDevice);
    REQUIRE(s.rackBoundary()==3);
    paintFrame(*canvas,frame);
    REQUIRE(s.track(4)->devices[0].id==arc);
    s.release();
    CHECK(s.past.size()==previous+1);
    CHECK(s.track(4)->devices[0].id==filter);
    CHECK(s.track(4)->devices[1].id==sat);
    CHECK(s.track(4)->devices[2].id==arc);
    CHECK(e.device(arc)==originalSynth);
    CHECK(s.editorSlot()==2);
    REQUIRE_FALSE(project->midiBindings.empty());
    CHECK(project->midiBindings.back().id==param);
    CHECK(project->automation.back().id==param);
    s.run(Action::Undo);
    CHECK(s.editorSlot()==0);
    s.run(Action::Redo);
    CHECK(s.editorSlot()==2);
    pressTitle(2);
    s.move(2,2);s.release();
    CHECK(s.past.size()==previous+1);
    pressTitle(2);
    s.move(s.rackArea.x+2,s.rackArea.y+50);
    paintFrame(*canvas,frame);
    s.cancelRackDrag();s.release();
    CHECK(s.editorSlot()==2);
    CHECK(s.past.size()==previous+1);
    s.press(s.rackArea.x+s.rackArea.w/s.rackSlots,s.rackArea.y+40);
    s.release();
    REQUIRE(s.picking);
    REQUIRE(s.insertBefore==1);
    s.run(Action::BrowseInsert,-1);
    pressTitle(2);
    s.move(s.rackArea.x+2,s.rackArea.y+50);s.release();
    CHECK(s.editorSlot()==0);
    CHECK(s.past.size()==previous+2);
}

TEST_CASE("Rack gaps and the position picker insert precisely and support scrolling during drag","[rack]") {
    auto project=std::make_shared<Project>(Project::makeShowcase());
    Engine e;e.setProject(project);e.prepare(48000,256);
    Studio s(e);Frame frame{&s};
    auto canvas=makeSoftwareCanvas(960,620);
    s.select(4,0);
    paintFrame(*canvas,frame);
    auto& devices=s.track(4)->devices;
    REQUIRE(devices.size()>=3);
    const auto first=devices[0].id,second=devices[1].id;
    const float gap=s.rackArea.x+s.rackArea.w/s.rackSlots;
    s.press(gap,s.rackArea.y+45);
    s.release();
    CHECK(s.picking);
    CHECK(s.insertBefore==1);
    paintFrame(*canvas,frame);
    s.run(Action::Insert,0);
    CHECK(devices[0].id==first);
    CHECK(devices[1].type==nativeDeviceTypes()[0]);
    CHECK(devices[2].id==second);
    CHECK(s.insertBefore==-1);
    s.run(Action::Undo);
    s.run(Action::BrowseInsert,4,0);
    s.run(Action::BrowseInsert,-1);
    CHECK(s.insertBefore==-1);
    s.run(Action::Insert,0);
    CHECK(s.track(4)->devices[0].id==first);
    CHECK(s.track(4)->devices.back().type==nativeDeviceTypes()[0]);
    s.rack=0;
    paintFrame(*canvas,frame);
    REQUIRE(s.rackSlots==2);
    s.press(s.rackArea.x+59,s.rackArea.y+14);
    REQUIRE(s.drag.action==Action::RackDrag);
    s.move(s.rackArea.x+s.rackArea.w-9,s.rackArea.y+30);
    s.wheel(-1,false,true);
    s.wheel(-1,false,true);
    paintFrame(*canvas,frame);
    CHECK(s.rack==2);
    s.release();
    CHECK(s.track(4)->devices.back().id==first);
}
