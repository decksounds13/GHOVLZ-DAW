#include "ui/Paint.h"
#include "core/RtGuard.h"
#include "io/WavFile.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>

using namespace ghovlz;
namespace {
using A=Action;
struct RoutingDesk {
    Engine e;
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    Engine& setup() {p->metronome=false;e.setProject(p);e.prepare(48000,256);return e;}
    Studio s{setup()};
    std::unique_ptr<Canvas> canvas;
    RoutingDesk(int width=1440):canvas(makeSoftwareCanvas(width,width==960?620:900)) {
        s.navigate(View::Mixer);
        s.run(A::AudioTrack);
        s.run(A::AudioTrack);
    }
    void click(A a,int row=-1,int index=-1,bool ctrl=false) {
        paintFrame(*canvas,Frame{&s});
        CAPTURE(int(a),row,index);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& h){
            return h.action==a && h.row==row && h.index==index;
        });
        REQUIRE(it!=s.targets.end());
        auto box=it->box;
        float x=box.x+box.w/2,y=box.y+box.h/2;
        REQUIRE(s.hit(x,y).action==a);
        s.press(x,y,false,false,ctrl);s.release();
    }
    float sample() {
        std::array<float,512> input{},output{};
        input.fill(.125f);
        auto count=rtGuardHits().load();
        e.process(output.data(),input.data(),256);
        CHECK(rtGuardHits().load()==count);
        return output[32];
    }
};
}

TEST_CASE("Mixer routing works in tight and regular layouts and survives undo","[routing]") {
    for(int width:{960,1440}) {
        RoutingDesk d(width);
        auto& s=d.s;
        d.click(A::NewReturn);
        d.click(A::MixRack);
        d.click(A::NewGroup);
        REQUIRE(s.row==2);
        REQUIRE(s.track(2)->type==TrackType::Group);
        REQUIRE(s.track(3)->type==TrackType::Return);
        const auto parent=s.track(2)->id;
        d.click(A::BrowseOutput,0);
        REQUIRE(s.picking);
        d.click(A::RouteOutput,0,2);
        CHECK_FALSE(s.picking);
        CHECK(s.track(0)->output==parent);
        s.select(0);
        const auto history=s.past.size();
        d.click(A::BrowseOutput,0,-1,true);
        CHECK(s.row==2);
        CHECK_FALSE(s.picking);
        CHECK(s.past.size()==history);
        d.click(A::BrowseOutput,0);
        d.click(A::NewGroup,0);
        REQUIRE(s.row==3);
        CHECK(s.track(3)->output==parent);
        CHECK(s.track(0)->output==s.track(3)->id);
        auto count=s.past.size();
        for(int invalid:{0,2,3,4}) s.run(A::RouteOutput,2,invalid);
        CHECK(s.track(2)->output=="master");
        CHECK(s.past.size()==count);
        s.run(A::RemoveTrack);
        CHECK(s.track(0)->output==parent);
        s.run(A::Undo);
        CHECK(s.track(0)->output==s.track(3)->id);
        s.run(A::Undo);
        CHECK(s.track(0)->output==parent);
        s.run(A::Redo);
        CHECK(s.track(0)->output==s.track(3)->id);
        d.click(A::BrowseOutput,0);
        d.click(A::RouteOutput,0,int(s.p.tracks.size()));
        CHECK(s.track(0)->output=="master");
    }
}

TEST_CASE("Audio input and monitoring follow strip settings independently of arm","[routing][inputs]") {
    for(int width:{960,1440}) {
        RoutingDesk d(width);
        auto& s=d.s;
        d.click(A::MixRack);
        d.click(A::BrowseOutput,0);
        d.click(A::AudioSource,0,2);
        d.click(A::MonitorMode,0,1);
        REQUIRE(s.picking);
        s.run(A::BrowseInsert,-1);
        CHECK(s.track(0)->inputSource==InputSource::Right);
        CHECK(s.track(0)->monitoring==Monitoring::In);
        std::array<float,512> input{},out{};
        for(int i=0;i<256;++i) {input[i*2]=.125f;input[i*2+1]=.5f;}
        auto pump=[&] {
            const auto count=rtGuardHits().load();
            d.e.process(out.data(),input.data(),256);
            CHECK(rtGuardHits().load()==count);
        };
        pump();
        const float right=out[33];
        REQUIRE(right>0.f);
        CHECK(out[32]==Catch::Approx(right));
        s.run(A::Undo);pump();
        CHECK(s.track(0)->monitoring==Monitoring::Auto);
        CHECK(out[33]==0.f);
        s.run(A::Arm,0);pump();
        CHECK(out[32]==Catch::Approx(right));
        s.run(A::AudioSource,0,0);pump();
        CHECK(out[32]==Catch::Approx(right*.25f));
        CHECK(out[33]==Catch::Approx(right));
        d.click(A::BrowseOutput,0);
        d.click(A::AudioSource,0,3);
        s.run(A::BrowseInsert,-1);
        pump();
        CHECK(out[32]==Catch::Approx(right*.625f));
        CHECK(out[33]==Catch::Approx(right*.625f));
        for(int i=0;i<256;++i) input[2*i]=-.5f;
        pump();
        CHECK(out[32]==0.f);
        CHECK(out[33]==0.f);
        s.run(A::MonitorMode,0,2);pump();
        CHECK(out[32]==0.f);
        CHECK(out[33]==0.f);
    }
}

TEST_CASE("Mono mix takes preserve the recorded sum through monitoring, preview and playback","[routing][inputs]") {
    RoutingDesk d;
    auto& s=d.s;
    std::array<float,512> in{},out{};
    for(int i=0;i<256;++i) {in[2*i]=.125f;in[2*i+1]=.5f;}
    s.run(A::Arm,0);s.run(A::AudioSource,0,3);s.run(A::Record);
    REQUIRE(d.e.recording());
    d.e.process(out.data(),in.data(),256);
    const float monitored=out[32];REQUIRE(monitored>0);
    CHECK(out[33]==monitored);
    CHECK(d.e.stripMeter(s.track(0)->id).inputPeak==Catch::Approx(.3125f));
    const auto* v=d.e.takePreview();REQUIRE(v);REQUIRE(!v->audio.empty());
    CHECK(v->audio.front().sum==Catch::Approx(.3125f));
    s.run(A::Stop);
    REQUIRE(s.track(0)->clips.size()==1);
    CHECK(s.track(0)->clips[0].recordedSource==InputSource::Sum);
    s.run(A::AudioSource,0,1);s.run(A::MonitorMode,0,2);
    d.e.seek(0);d.e.play();d.e.process(out.data(),in.data(),256);
    CHECK(out[32]==Catch::Approx(monitored));
    CHECK(out[33]==Catch::Approx(monitored));
}

TEST_CASE("Horizontal fine sends and independent removal preserve the return","[routing]") {
    RoutingDesk d(960);
    auto& s=d.s;
    d.click(A::NewReturn);
    d.click(A::AddSend,0,2);
    d.click(A::AddSend,1,2);
    paintFrame(*d.canvas,Frame{&s});
    auto it=std::find_if(s.targets.begin(),s.targets.end(),[](auto& h){return h.action==A::Send && h.row==0;});
    REQUIRE(it!=s.targets.end());
    const auto box=it->box;
    s.press(box.x+5,box.y+5,false,false,false,true);
    s.move(box.x+25,box.y+5);s.release();
    CHECK(s.track(0)->sends.front().levelDb==Catch::Approx(-17.f));
    paintFrame(*d.canvas,Frame{&s});
    s.press(box.x+5,box.y+5,false,true);s.release();
    CHECK(s.track(0)->sends.empty());
    CHECK(s.track(1)->sends.size()==1);
    CHECK(s.track(2)->type==TrackType::Return);
    s.run(A::Undo);
    REQUIRE(s.track(0)->sends.size()==1);
    CHECK(s.track(0)->sends.front().levelDb==Catch::Approx(-17.f));
}

TEST_CASE("Split-pair takes share media and keep their channels after save, re-routing and WAV export","[routing][inputs]") {
    namespace fs=std::filesystem;
    RoutingDesk d;
    auto& s=d.s;
    std::array<float,512> input{},out{};
    for(int i=0;i<256;++i) {input[i*2]=.125f;input[i*2+1]=.5f;}
    for(int i=0;i<2;++i) {
        s.run(A::Arm,i);
        s.run(A::AudioSource,i,i+1);
        s.run(A::MonitorMode,i,2);
        d.e.setVolumeDb(s.track(i)->id,0.f);
        // Cross-pan both inputs so ignoring the channel choice would be audible.
        d.e.setPan(s.track(i)->id,i?-1.f:1.f);
    }
    s.run(A::Record);
    REQUIRE(d.e.recording());
    s.run(A::AudioSource,0,0);
    CHECK(s.track(0)->inputSource==InputSource::Left);
    d.e.process(out.data(),input.data(),256);
    CHECK(d.e.stripMeter(s.track(0)->id).inputPeak==Catch::Approx(.125f));
    CHECK(d.e.stripMeter(s.track(1)->id).inputPeak==Catch::Approx(.5f));
    CHECK(out[32]==0.f);
    CHECK(out[33]==0.f);
    s.run(A::Stop);
    REQUIRE(s.p.media.size()==1);
    for(int i=0;i<2;++i) {
        REQUIRE(s.track(i)->clips.size()==1);
        CHECK(s.track(i)->clips[0].recordedSource==InputSource(i+1));
        s.track(i)->slots.push_back(s.track(i)->clips[0]);
    }
    s.run(A::AudioSource,0,0);
    const auto dir=fs::temp_directory_path()/("ghovlz-input-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(d.p->saveToFolder(dir.string()));
    auto p=std::make_shared<Project>();
    REQUIRE(p->loadFromFolder(dir.string()));
    CHECK(p->tracks[1].monitoring==Monitoring::Off);
    CHECK(p->tracks[1].inputSource==InputSource::Right);
    CHECK(p->tracks[0].inputSource==InputSource::Stereo);
    CHECK(p->tracks[0].clips[0].recordedSource==InputSource::Left);
    Engine e;
    e.prepare(48000,256);e.setProject(p);e.seek(0);e.play();
    auto verify=[&] {
        e.process(out.data(),input.data(),256);
        CHECK(out[32]==Catch::Approx(.5f).margin(.00001f));
        CHECK(out[33]==Catch::Approx(.125f).margin(.00001f));
    };
    verify();
    e.launchScene(0);
    verify();
    auto path=dir/"mix.wav";
    REQUIRE(e.renderToWav(path.string()));
    WavData wav;
    REQUIRE(readWav(path.string(),wav));
    REQUIRE(wav.interleaved.size()>=34);
    CHECK(wav.interleaved[32]==Catch::Approx(.5f).margin(.00001f));
    CHECK(wav.interleaved[33]==Catch::Approx(.125f).margin(.00001f));
    fs::remove(path);
    fs::remove(dir/"project.json");
    for(auto& [id,m]:p->media) fs::remove(dir/"audio"/(id+".wav"));
    fs::remove(dir/"audio");
    fs::remove(dir);
}

TEST_CASE("A group passes stereo at unity and honors parent and child solo, mute and gain","[routing]") {
    RoutingDesk d;
    auto& s=d.s;
    s.run(A::Arm,0);s.run(A::Arm,1);
    const float dry=d.sample();
    REQUIRE(dry>0.f);
    s.run(A::NewGroup);s.run(A::NewGroup);
    s.run(A::RouteOutput,0,2);s.run(A::RouteOutput,2,3);
    CHECK(d.sample()==Catch::Approx(dry));
    s.run(A::Solo,3);
    CHECK(d.sample()==Catch::Approx(dry*.5f));
    s.run(A::Solo,3);s.run(A::Solo,0);
    CHECK(d.sample()==Catch::Approx(dry*.5f));
    s.run(A::Mute,2);
    CHECK(d.sample()==0);
    s.run(A::Mute,2);
    d.e.setVolumeDb(s.track(2)->id,-6.0206f);
    CHECK(d.sample()==Catch::Approx(dry*.25f));
    s.run(A::Solo,0);
    CHECK(d.sample()==Catch::Approx(dry*.75f));
}

TEST_CASE("Invalid outputs fall back to Master during graph publication and project load","[routing]") {
    RoutingDesk d;
    auto& s=d.s;
    s.run(A::Arm,0);
    auto dry=d.sample();
    s.run(A::NewGroup);s.run(A::NewGroup);
    s.track(0)->output=s.track(2)->id;
    s.track(1)->output="missing";
    s.track(2)->output=s.track(3)->id;
    s.track(3)->output=s.track(2)->id;
    d.e.setProject(d.p);
    CHECK(d.sample()==Catch::Approx(dry));
    const auto dir=std::filesystem::temp_directory_path()/("ghovlz-route-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(d.p->saveToFolder(dir.string()));
    Project loaded;
    REQUIRE(loaded.loadFromFolder(dir.string()));
    REQUIRE(loaded.tracks.size()==4);
    for(const auto& t:loaded.tracks) CHECK(loaded.canRoute(t,t.output));
    CHECK(loaded.tracks[1].output=="master");
    s.track(2)->output="master";
    REQUIRE(d.p->saveToFolder(dir.string()));
    REQUIRE(loaded.loadFromFolder(dir.string()));
    CHECK(loaded.tracks[0].output==s.track(2)->id);
    CHECK(loaded.tracks[3].output==s.track(2)->id);
    std::filesystem::remove(dir/"project.json");
    std::filesystem::remove(dir/"project.previous.json");
    std::filesystem::remove(dir/"audio");
    std::filesystem::remove(dir);
}

TEST_CASE("Output picker pages, preserves existing sends and rejects excessive nesting","[routing]") {
    RoutingDesk d(960);
    auto& s=d.s;
    s.run(A::NewReturn);
    s.run(A::AddSend,0,2);
    auto send=s.track(2)->id;
    for(int i=0;i<16;++i) s.run(A::NewGroup);
    s.mixerTop=0;
    d.click(A::BrowseOutput,0);
    d.click(A::RoutePage,1);
    d.click(A::RouteOutput,0,9);
    CHECK(s.track(0)->output==s.track(9)->id);
    REQUIRE(s.track(0)->sends.size()==1);
    CHECK(s.track(0)->sends[0].target==send);
    for(int i=2;i<17;++i) s.run(A::RouteOutput,i,i+1);
    REQUIRE(s.p.canRoute(*s.track(0),s.track(2)->id));
    CHECK_FALSE(s.p.canRoute(*s.track(0),s.track(2)->id,true));
    CHECK_FALSE(s.p.canRoute(*s.track(17),"master",true));
    s.select(18);
    s.run(A::RemoveTrack);
    CHECK(s.track(0)->sends.empty());
    s.run(A::Undo);
    REQUIRE(s.track(0)->sends.size()==1);
    CHECK(s.track(0)->sends[0].target==send);
}

TEST_CASE("Group sources route multiple strips and bypass to the parent without feedback","[routing][routing24]") {
    for(int width:{960,1440}) {
        RoutingDesk d(width);
        auto& s=d.s;
        s.run(A::NewGroup);s.run(A::NewGroup);
        s.run(A::NewReturn);s.run(A::NewReturn);
        s.run(A::AddSend,0,4);
        s.run(A::RouteOutput,2,3);
        s.mixerTop=0;
        d.click(A::BrowseSources,2);
        REQUIRE(s.picking);
        const auto saved=s.past.size();
        for(int invalid:{2,3,4,5,6}) s.run(A::LinkSource,invalid,2,1);
        CHECK(s.past.size()==saved);
        d.click(A::LinkSource,0,2);
        d.click(A::LinkSource,1,2);
        REQUIRE(s.track(0)->output==s.track(2)->id);
        CHECK(s.track(1)->output==s.track(2)->id);
        d.click(A::BrowseSources,2,1);
        d.click(A::LinkSource,0,2);
        CHECK(s.track(0)->output==s.track(3)->id);
        REQUIRE(s.track(0)->sends.size()==1);
        CHECK(s.track(0)->sends.front().target==s.track(4)->id);
        paintFrame(*d.canvas,Frame{&s});
        CHECK(std::count_if(s.targets.begin(),s.targets.end(),[](const auto& t){
            return t.action==A::JumpSource;
        })==1);
        d.click(A::JumpSource,1);
        CHECK_FALSE(s.picking);
        CHECK(s.row==1);
        CHECK(s.past.size()==saved+3);
        s.run(A::Undo);
        CHECK(s.track(0)->output==s.track(2)->id);
        s.run(A::Redo);
        CHECK(s.track(0)->output==s.track(3)->id);
    }
}

TEST_CASE("Return sources edit level and tap in place and reveal the correct send page","[routing][routing24]") {
    RoutingDesk d(960);
    auto& s=d.s;
    for(int i=0;i<3;++i) s.run(A::NewReturn);
    s.sendPage=0;
    d.click(A::BrowseSources,4);
    d.click(A::LinkSource,0,4);
    const auto saved=s.past.size();
    s.run(A::LinkSource,0,4,1);
    s.run(A::LinkSource,2,4,1);
    CHECK(s.past.size()==saved);
    REQUIRE(s.track(0)->sends.size()==1);
    CHECK(s.track(0)->sends.front().levelDb==-18.f);
    CHECK_FALSE(s.track(0)->sends.front().pre);
    d.click(A::TapSend,0,0);
    CHECK(s.track(0)->sends.front().pre);
    paintFrame(*d.canvas,Frame{&s});
    const auto it=std::find_if(s.targets.begin(),s.targets.end(),[](const auto& t){
        return t.action==A::Send && t.row==0;
    });
    REQUIRE(it!=s.targets.end());
    const auto r=it->box;
    s.press(r.x+5,r.y+5,false,false,false,true);
    s.move(r.x+25,r.y+5);s.release();
    CHECK(s.track(0)->sends.front().levelDb==Catch::Approx(-17.f));
    d.click(A::LinkSource,0,4);
    CHECK(s.track(0)->sends.empty());
    s.run(A::Undo);
    REQUIRE(s.track(0)->sends.size()==1);
    CHECK(s.track(0)->sends.front().pre);
    CHECK(s.track(0)->sends.front().levelDb==Catch::Approx(-17.f));
    d.click(A::JumpSource,0);
    CHECK(s.sendPage==1);
    CHECK(s.row==0);
    CHECK(s.track(0)->output=="master");
}

TEST_CASE("Master sources page, filter direct paths and open the correct output picker","[routing][routing24]") {
    RoutingDesk d(960);
    auto& s=d.s;
    for(int i=0;i<10;++i) s.run(A::AudioTrack);
    s.run(A::NewGroup);
    s.run(A::NewReturn);
    s.run(A::RouteOutput,0,12);
    s.navigate(View::Arrangement);
    s.run(A::Panel,2);
    d.click(A::BrowseSources,14);
    d.click(A::RoutePage,1);
    d.click(A::JumpSource,11);
    REQUIRE(s.row==11);
    CHECK(s.mixerTop<=s.row);
    CHECK(s.row<s.mixerTop+s.channelsVisible);
    s.navigate(View::Mixer);
    d.click(A::BrowseSources,14);
    d.click(A::BrowseSources,14,1);
    paintFrame(*d.canvas,Frame{&s});
    CHECK(std::none_of(s.targets.begin(),s.targets.end(),[](const auto& t){
        return t.action==A::JumpSource && t.row==0;
    }));
    d.click(A::BrowseSources,14,0);
    d.click(A::LinkSource,0,14);
    CHECK(s.track(0)->output=="master");
    d.click(A::BrowseOutput,1);
    CHECK_FALSE(s.routeSources);
    d.click(A::RouteOutput,1,12);
    CHECK(s.track(1)->output==s.track(12)->id);
}
