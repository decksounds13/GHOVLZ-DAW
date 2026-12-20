#include "ui/Paint.h"
#include <catch2/catch_test_macros.hpp>
using namespace ghovlz;

TEST_CASE("Performance monitor navigation, freeze and channel order at both sizes","[performance21]") {
    using A=Action;
    for(int w:{960,1440}) {
        auto p=std::make_shared<Project>(Project::makeShowcase());
        for(int i=0;i<24;++i) {
            Track t;t.id=p->newId("track");t.name="Empty "+std::to_string(i);p->tracks.push_back(t);
        }
        Engine e;e.prepare(48000,256);e.setProject(p);
        Studio s(e);
        float audio[512]{};
        e.play();e.process(audio,nullptr,256);
        auto canvas=makeSoftwareCanvas(w,w==960?620:900);
        Frame f{&s};f.usage={10,123456,654321};
        auto click=[&](A a,int i=-9) {
            paintFrame(*canvas,f);
            auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& t){return t.action==a && (i==-9 || t.row==i);});
            CAPTURE(w,int(a),i);
            REQUIRE(it!=s.targets.end());
            const auto b=it->box;
            CHECK((b.x>=0 && b.y>=0 && b.x+b.w<=w && b.y+b.h<=canvas->height()));
            float x=b.x+b.w/2,y=b.y+b.h/2;
            REQUIRE(s.hit(x,y).action==a);
            s.press(x,y);s.release();
        };
        auto& m=s.monitor;
        click(A::Performance);
        REQUIRE(m.open);
        click(A::PerfFreeze);
        REQUIRE(m.frozen);
        CHECK(m.audio.callbacks==1);
        CHECK(m.usage.residentBytes==123456);
        REQUIRE(m.rows.size()==p->tracks.size()+1);
        CHECK(m.rows.back().id=="master");
        CHECK(m.memory.total.total>0);
        f.usage.residentBytes=900000;
        e.process(audio,nullptr,256);
        click(A::PerfSort,5);
        CHECK(m.audio.callbacks==1);
        CHECK(m.usage.residentBytes==123456);
        CHECK(std::is_sorted(m.rows.begin(),m.rows.end(),[](auto& a,auto& b){return a.bytes()>b.bytes();}));
        click(A::PerfReset);
        CHECK_FALSE(m.frozen);
        click(A::PerfSort,1);
        CHECK(m.audio.callbacks==2);
        CHECK(m.audio.peak==0);
        CHECK(std::is_sorted(m.rows.begin(),m.rows.end(),[](auto& a,auto& b){return a.audio.load>b.audio.load;}));
        click(A::PerfSort,0);
        s.wheel(-1,false,false);
        REQUIRE(m.first>0);
        s.run(A::PerfScroll,1000);
        CHECK(m.first==m.limit());
        click(A::PerfTrack,int(p->tracks.size()));
        CHECK_FALSE(m.open);
        CHECK(s.row==int(p->tracks.size()));
        CHECK(s.view==View::Device);
        click(A::Performance);
        s.run(A::Performance);
        CHECK_FALSE(m.open);
    }
}
