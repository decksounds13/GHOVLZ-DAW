#include "ui/Paint.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>

using namespace ghovlz;

TEST_CASE("Mixer playback offsets preview, commit once and reset in the dock","[mixer][offset]") {
    using A=Action;
    for(int width:{960,1440}) {
        CAPTURE(width);
        Engine engine;
        auto project=std::make_shared<Project>(Project::makeEmpty());
        project->bpm=120;
        engine.setProject(project);
        engine.prepare(48000,256);
        Studio s{engine};
        auto canvas=makeSoftwareCanvas(width,width==960?620:900);
        s.navigate(View::Mixer);
        s.run(A::AudioTrack);
        s.run(A::MidiTrack);
        s.run(A::NewGroup);
        s.run(A::NewReturn);
        s.run(A::NewReturn);
        s.select(0);
        s.mixRack=width==960;
        REQUIRE(s.track(0)->type==TrackType::Audio);
        REQUIRE(s.track(1)->type==TrackType::Midi);
        REQUIRE(s.end()==Catch::Approx(16.));

        auto pressOffset=[&](int row,bool fine=false,bool reset=false) {
            paintFrame(*canvas,Frame{&s});
            // Master, groups and returns have no independent clips to offset.
            REQUIRE(std::count_if(s.targets.begin(),s.targets.end(),[](const Target& h) {
                return h.action==A::TrackOffset;
            })==2);
            auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const Target& h) {
                return h.action==A::TrackOffset && h.row==row;
            });
            REQUIRE(it!=s.targets.end());
            const Rect box=it->box;
            const float x=box.x+box.w*.5f, y=box.y+box.h*.5f;
            REQUIRE(s.hit(x,y).action==A::TrackOffset);
            REQUIRE(s.hit(x,y).row==row);
            REQUIRE(std::any_of(s.targets.begin(),s.targets.end(),[&](const Target& h) {
                return h.action==A::Fader && h.row==row && h.box.h>=60;
            }));
            s.press(x,y,reset,false,false,fine);
        };

        const auto before=s.past.size();
        pressOffset(1);
        const float y=s.my;
        s.move(s.mx,y-4);
        s.move(s.mx,y-10);
        CHECK(s.offsetPreviewMs==10.);
        CHECK(s.track(1)->offsetMs==0.);
        CHECK(s.past.size()==before);
        s.release();
        CHECK(s.track(1)->offsetMs==10.);
        CHECK(s.past.size()==before+1);
        CHECK(s.end()==Catch::Approx(16.02));
        s.run(A::Undo);
        CHECK(s.end()==Catch::Approx(16.));
        s.run(A::Redo);
        CHECK(s.track(1)->offsetMs==10.);

        s.navigate(View::Arrangement);
        s.panel=2;
        pressOffset(0,true);
        s.move(s.mx,s.my+13);
        s.release();
        CHECK(s.track(0)->offsetMs==Catch::Approx(-1.3));
        CHECK(s.track(1)->offsetMs==10.);
        pressOffset(1,false,true);
        CHECK(s.track(1)->offsetMs==0.);
        CHECK(s.end()==Catch::Approx(16.));
        const auto afterReset=s.past.size();
        pressOffset(1,false,true);
        pressOffset(0);
        s.release();
        CHECK(s.past.size()==afterReset);
        pressOffset(1);
        s.move(s.mx,s.my-1000);
        s.release();
        CHECK(s.track(1)->offsetMs==500.);
        pressOffset(1);
        s.move(s.mx,s.my+1200);
        s.release();
        CHECK(s.track(1)->offsetMs==-500.);
        CHECK(s.end()==Catch::Approx(16.));
    }
}
