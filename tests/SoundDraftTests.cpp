#include "ui/Paint.h"
#include "dsp/Presets.h"
#include <catch2/catch_test_macros.hpp>
using namespace ghovlz;
TEST_CASE("Assistant examples are local, explicit and undoable at either size","[agent]") {
    using A=Action;
    for(int w:{960,1440}) {
        auto p=std::make_shared<Project>(Project::makeShowcase());
        Engine e;e.prepare(48000,256);e.setProject(p);
        Studio s(e);s.select(0);s.navigate(View::Assistant);
        auto canvas=makeSoftwareCanvas(w,w==960?620:900);
        auto click=[&](A a,int i=-9) {
            paintFrame(*canvas,Frame{&s});
            auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& t){return t.action==a && (i==-9 || t.row==i);});
            CAPTURE(w,int(a));
            REQUIRE(it!=s.targets.end());
            const auto b=it->box;
            CHECK((b.x>=0 && b.y>=0 && b.x+b.w<=w && b.y+b.h<=canvas->height()));
            float x=b.x+b.w/2,y=b.y+b.h/2;
            REQUIRE(s.hit(x,y).action==a);
            s.press(x,y);s.release();
        };
        const auto count=p->tracks.size(),old=s.track(0)->devices.size();
        s.chainAppend=false;
        click(A::AgentDemo);CHECK_FALSE(s.sound.pending);
        REQUIRE(s.sound.plan.devices.size()==3);
        CHECK(s.track(0)->devices.size()==old);
        s.sound.plan.edits={{"a","b","c","d","e","f"}};
        click(A::AgentInspect,0);
        click(A::AgentInspect,101);
        CHECK(s.sound.offset==5);
        click(A::AgentInspect,100);
        CHECK(s.sound.offset==0);
        click(A::AgentInspect,-1);
        CHECK(s.sound.inspect==-1);
        s.select(1);s.run(A::AgentApply);
        CHECK(s.view==View::Assistant);
        s.select(0);click(A::AgentApply);
        REQUIRE(s.track(0)->devices.size()==old+3);
        CHECK(s.track(0)->devices.back().type=="tape");
        CHECK_FALSE(s.chainAppend);
        s.run(A::Undo);
        CHECK(s.track(0)->devices.size()==old);
        s.navigate(View::Assistant);
        click(A::AgentMode,1);
        click(A::AgentDemo);
        REQUIRE(s.sound.plan.devices.size()==1);
        auto params=s.sound.plan.devices[0].params;
        click(A::AgentApply);
        REQUIRE(p->tracks.size()==count+1);
        REQUIRE(s.track(s.row)->devices.size()==1);
        CHECK(s.track(s.row)->devices[0].type=="arc");
        CHECK(s.track(s.row)->devices[0].params==params);
        s.run(A::Undo);CHECK(p->tracks.size()==count);
        s.navigate(View::Assistant);
        s.sound.prompt="Soft pad";
        s.run(A::AgentRequest);
        CHECK_FALSE(s.sound.pending);
        s.sound.configured=true;
        click(A::AgentRequest);
        CHECK(s.sound.pending);
        auto rev=s.sound.revision;
        click(A::AgentDismiss);
        CHECK_FALSE(s.sound.pending);
        CHECK(s.sound.revision>rev);
        CHECK(s.sound.plan.devices.empty());
    }
}
