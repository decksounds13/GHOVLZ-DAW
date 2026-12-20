#include "ui/Paint.h"
#include "host/PluginHost.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
using namespace ghovlz;
namespace fs=std::filesystem;
namespace {
struct OutputsFixture {
    static void set(const char* value) {
#ifdef _WIN32
        _putenv_s("GHOVLZ_TEST_SPLIT",value);
#else
        if(*value) setenv("GHOVLZ_TEST_SPLIT",value,1);
        else unsetenv("GHOVLZ_TEST_SPLIT");
#endif
    }
    std::string previous;
    OutputsFixture() {
        if(auto* old=std::getenv("GHOVLZ_TEST_SPLIT"))previous=old;
        set("1");
    }
    ~OutputsFixture(){set(previous.c_str());}
};
struct Scratch {
    fs::path root=fs::temp_directory_path()/("ghovlz-routing-"+Project::makeEmpty().newId("run")+"-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Scratch(){fs::create_directories(root);}
    ~Scratch(){std::error_code ec;fs::remove_all(root,ec);}
};
}
TEST_CASE("MIDI instrument stereo and mono return strips process once independent of mixer order","[multiout]") {
    OutputsFixture fixture;
    auto p=std::make_shared<Project>(Project::makeEmpty());p->loop=false;p->metronome=false;
    auto& src=p->tracks.emplace_back();src.type=TrackType::Midi;src.id="m";src.name="Sampler";src.output="master";
    auto& d=src.devices.emplace_back();d.id="inst";d.name="Drum kit";d.type="vst3";d.pluginPath=GHOVLZ_TEST_GAIN;
    Engine e;e.setPluginHost(std::make_shared<PluginHost>());e.prepare(48000,128);e.setProject(p);
    Studio s(e);
    auto* live=e.device("inst");REQUIRE(live);REQUIRE(live->outputBuses()==3);
    float output[256]{};
    e.play();e.process(output,nullptr,128);
    const float dry=output[0];REQUIRE(dry>.01f);CHECK(std::abs(output[1]-dry*2)<1e-5);
    bool legacy=false;
    SECTION("the MIDI track mixes the first pair independently") {
        CHECK(p->tracks.size()==1);
    }
    SECTION("a saved separate first return is retained") {
        legacy=true;
        Track old;old.type=TrackType::Audio;old.id="old";old.output="master";
        old.name="KICK IN";old.pluginSource="inst";old.pluginBus=0;
        p->tracks.push_back(old);e.publishRack();
    }
    s.run(Action::SplitOutputs,0,0);s.run(Action::SplitOutputs,0,0);
    REQUIRE(p->tracks.size()==(legacy?4u:3u));CHECK(e.device("inst")==live);
    for(int b=1;b<3;++b) {
        CHECK(p->tracks[b].pluginSource=="inst");CHECK(p->tracks[b].pluginBus==b);
        CHECK(p->tracks[b].monitoring==Monitoring::Off);
    }
    if(legacy){CHECK(p->tracks[3].id=="old");CHECK(p->tracks[3].name=="KICK IN");}
    const auto close=p->tracks[1].id, room=p->tracks[2].id;
    auto check=[&](float l,float r,int n=128) {
        e.process(output,nullptr,n);
        CHECK(std::abs(output[0]-l*dry)<1e-5);
        CHECK(std::abs(output[2*n-1]-r*dry)<1e-5);
    };
    check(7,10); // 1+2+4 and 2+4+4. Main must not play twice.
    e.setSolo(close,true);check(2,4,47);e.setSolo(close,false);
    e.setMute(room,true);check(3,6);e.setMute(room,false);
    e.setSolo("m",true);if(legacy)check(7,10);else check(1,2);e.setSolo("m",false);
    e.setMute("m",true);if(legacy)check(0,0);else check(6,8);
    e.setSolo(room,true);if(legacy)check(0,0);else check(4,4);
    e.setSolo(room,false);e.setMute("m",false);
    e.setVolumeDb("m",-6.0206f);if(legacy)check(7,10);else check(6.5f,9);
    e.setVolumeDb("m",0);
    if(legacy){e.setSolo("old",true);check(1,2);e.setSolo("old",false);}
    e.setBypass("inst",true);check(0,0);e.setBypass("inst",false);
    std::rotate(p->tracks.begin(),p->tracks.begin()+1,p->tracks.end());
    const auto sourceIndex=p->tracks.size()-1;
    for(auto& t:p->tracks)t.output="kit";
    auto& group=p->tracks.emplace_back();group.type=TrackType::Group;group.id="kit";group.output="master";
    e.publishRack();check(7,10);
    e.setSolo("kit",true);check(7,10);e.setSolo("kit",false);
    e.setMute("kit",true);check(0,0);e.setMute("kit",false);
    Scratch temp;
    REQUIRE(p->saveToFolder(temp.root.string()));
    auto copy=std::make_shared<Project>();REQUIRE(copy->loadFromFolder(temp.root.string()));
    e.setProject(copy);check(7,10);
    e.setSolo("m",true);if(legacy)check(7,10);else check(1,2);e.setSolo("m",false);
    copy->tracks[sourceIndex].devices.clear();e.publishRack();check(0,0);
}
TEST_CASE("Mixer channel selection stays local to each instrument bus and survives recall","[multiout][inputs]") {
    OutputsFixture fixture;
    auto p=std::make_shared<Project>(Project::makeEmpty());p->loop=false;p->metronome=false;
    auto& src=p->tracks.emplace_back();src.type=TrackType::Midi;src.id="m";src.name="Sampler";src.output="master";
    auto& d=src.devices.emplace_back();d.id="inst";d.name="Drum kit";d.type="vst3";d.pluginPath=GHOVLZ_TEST_GAIN;
    Engine e;e.setPluginHost(std::make_shared<PluginHost>());e.prepare(48000,128);e.setProject(p);
    Studio s(e);s.navigate(View::Mixer);
    auto* live=e.device("inst");REQUIRE(live);
    float out[256]{};e.play();e.process(out,nullptr,128);
    const float u=out[0];REQUIRE(u>.01f);
    s.run(Action::SplitOutputs,0,0);
    REQUIRE(p->tracks.size()==3);
    auto canvas=makeSoftwareCanvas(1280,800);
    auto check=[&](float l,float r) {
        e.process(out,nullptr,101);
        CHECK(std::abs(out[0]-l*u)<1e-5);
        CHECK(std::abs(out[201]-r*u)<1e-5);
    };
    for(int i=0;i<3;++i) {
        CAPTURE(i);
        s.run(Action::BrowseOutput,i);
        paintFrame(*canvas,Frame{&s});
        CHECK(std::count_if(s.targets.begin(),s.targets.end(),[&](auto& h){
            return h.action==Action::AudioSource && h.row==i;
        })==4);
        CHECK(std::none_of(s.targets.begin(),s.targets.end(),[](auto& h){return h.action==Action::MonitorMode;}));
        s.run(Action::BrowseInsert,-1);
        const float l=float(1<<i),r=i==2?l:2*l;
        const auto id=p->tracks[i].id;
        e.setSolo(id,true);check(l,r);
        s.run(Action::AudioSource,i,1);check(l,l);
        s.run(Action::AudioSource,i,2);check(r,r);
        s.run(Action::AudioSource,i,3);check((l+r)/2,(l+r)/2);
        s.run(Action::AudioSource,i,0);check(l,r);
        e.setSolo(id,false);check(7,10);
        CHECK(e.device("inst")==live);
    }
    s.run(Action::AudioSource,0,1);check(7,9);
    s.run(Action::AudioSource,1,3);check(8,8);
    Scratch temp;
    REQUIRE(p->saveToFolder(temp.root.string()));
    auto copy=std::make_shared<Project>();REQUIRE(copy->loadFromFolder(temp.root.string()));
    CHECK(copy->tracks[0].inputSource==InputSource::Left);
    CHECK(copy->tracks[1].inputSource==InputSource::Sum);
    CHECK(copy->tracks[2].inputSource==InputSource::Stereo);
    e.setProject(copy);check(8,8);
}
TEST_CASE("Mixer Solo passes each selected instrument bus through an unmuted Master","[multiout][solo]") {
    OutputsFixture fixture;
    auto p=std::make_shared<Project>(Project::makeEmpty());p->loop=false;p->metronome=false;
    auto& src=p->tracks.emplace_back();src.type=TrackType::Midi;src.id="m";src.name="Sampler";src.output="master";
    auto& d=src.devices.emplace_back();d.id="inst";d.name="Drum kit";d.type="vst3";d.pluginPath=GHOVLZ_TEST_GAIN;
    Engine e;e.setPluginHost(std::make_shared<PluginHost>());e.prepare(48000,128);e.setProject(p);
    Studio s(e);s.navigate(View::Mixer);s.run(Action::SplitOutputs,0,0);
    REQUIRE(p->tracks.size()==3);
    auto canvas=makeSoftwareCanvas(1366,820);
    auto solo=[&](int row) {
        paintFrame(*canvas,Frame{&s});
        auto button=std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& h){
            return h.action==Action::Solo && h.row==row;
        });
        REQUIRE(button!=s.targets.end());
        const auto r=button->box;
        const bool before=p->tracks[row].solo;
        s.press(r.x+r.w*.5f,r.y+r.h*.5f);s.release();
        CHECK(p->tracks[row].solo!=before);
    };
    float out[256]{};e.play();
    auto peak=[&] {e.process(out,nullptr,128);return std::max(std::abs(out[0]),std::abs(out[1]));};
    const float mix=peak();REQUIRE(mix>0.f);
    for(int row=0;row<3;++row) {
        solo(row);CHECK_FALSE(p->master.mute);
        const auto isolated=peak();CHECK(isolated>0.f);CHECK(isolated<mix);
        solo(row);CHECK_FALSE(p->master.mute);CHECK(peak()==mix);
    }
    // A deliberate Master mute is independent and must also survive Solo.
    e.setMute("master",true);
    solo(1);CHECK(p->master.mute);CHECK(peak()==0.f);
    e.setMute("master",false);CHECK(peak()>0.f);
    solo(1);CHECK_FALSE(p->master.mute);CHECK(peak()==mix);
}
TEST_CASE("Removing an explicit first return restores the instrument bus and Outs keeps it there","[multiout]") {
    OutputsFixture fixture;
    auto p=std::make_shared<Project>(Project::makeEmpty());p->loop=false;p->metronome=false;
    Track source;source.type=TrackType::Midi;source.id="m";source.name="KICK IN";source.output="drums";
    auto& d=source.devices.emplace_back();d.id="kit";d.name="Sampler";d.type="vst3";d.pluginPath=GHOVLZ_TEST_GAIN;
    Track bus;bus.type=TrackType::Group;bus.id="drums";bus.output="master";
    Track first;first.id="old";first.pluginSource="kit";first.output=bus.id;first.monitoring=Monitoring::Off;
    Track room=first;room.id="room";room.name="ROOM FAR";room.pluginBus=2;room.pan=.25f;
    p->tracks={bus,source,room,first};
    Engine e;e.setPluginHost(std::make_shared<PluginHost>());e.prepare(48000,128);e.setProject(p);
    Studio s(e);auto* live=e.device("kit");REQUIRE(live);
    float out[256]{};e.play();e.process(out,nullptr,128);
    CHECK(e.meter("m")==0);CHECK(e.meter("old")>0);
    p->tracks.pop_back();e.publishRack();
    s.run(Action::SplitOutputs,1,0);
    REQUIRE(p->tracks.size()==4);
    CHECK(e.device("kit")==live);
    CHECK(p->tracks[2].pluginBus==1);CHECK(p->tracks[2].output=="drums");
    CHECK(p->tracks[3].id=="room");CHECK(p->tracks[3].pluginBus==2);
    CHECK(p->tracks[3].name=="ROOM FAR");CHECK(p->tracks[3].pan==.25f);
    CHECK(p->tracks[1].name=="KICK IN");
    e.process(out,nullptr,128);
    CHECK(e.meter("m")>0);
    CHECK(e.meter("room")>0);
    const auto undoDepth=s.past.size();
    s.run(Action::SplitOutputs,1,0);
    CHECK(s.past.size()==undoDepth);
    s.run(Action::Undo);
    REQUIRE(p->tracks.size()==3);
    CHECK(p->tracks[2].id=="room");
}
TEST_CASE("File menu keeps only valid successful opens, honors project trust and forgets without deleting","[recent]") {
    Scratch temp;
    auto p=std::make_shared<Project>(Project::makeEmpty());Engine e;e.prepare(48000,128);e.setProject(p);Studio s(e);
    auto file=(temp.root/"list.json").string();s.loadRecents(file);
    for(int j=0;j<10;++j) REQUIRE(s.file(Action::SaveAs,(temp.root/("Song "+std::to_string(j))).string()));
    auto last=(temp.root/"Song 7").string();
    REQUIRE(s.file(Action::Open,last));
    REQUIRE_FALSE(s.file(Action::Open,(temp.root/"missing").string()));
    s.loadRecents(file);
    REQUIRE(s.recents.size()==8);CHECK(s.recents.front()==last);
    auto canvas=makeSoftwareCanvas(960,620);Frame frame{&s};
    auto click=[&](Action a,int r) {
        paintFrame(*canvas,frame);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& t){return t.action==a && t.row==r;});
        REQUIRE(it!=s.targets.end());
        auto b=it->box;CHECK(b.y>=0);CHECK(b.y+b.h<=620);
        s.press(b.x+b.w/2,b.y+b.h/2);s.release();
    };
    click(Action::FileMenu,-1);REQUIRE(s.fileMenu);
    click(Action::OpenRecent,0);
    REQUIRE(s.request==Action::OpenRecent);REQUIRE(s.requestedProject==last);CHECK_FALSE(s.fileMenu);s.request=Action::None;
    click(Action::FileMenu,-1);click(Action::ForgetRecent,0);
    s.loadRecents(file);CHECK(s.recents.size()==7);CHECK(fs::exists(fs::path(last)/"project.json"));
    paintFrame(*canvas,frame);s.press(900,590);s.release();CHECK_FALSE(s.fileMenu);
    Project q=Project::makeEmpty();auto& track=q.tracks.emplace_back();track.id="t";
    auto& dev=track.devices.emplace_back();dev.id="d";dev.type="vst3";dev.pluginPath="absent.vst3";
    auto third=(temp.root/"untrusted").string();REQUIRE(q.saveToFolder(third));
    REQUIRE_FALSE(s.file(Action::Open,third));CHECK(s.request==Action::OpenPlugins);CHECK(s.recents.size()==7);
    std::ofstream(file)<<"bad data";s.loadRecents(file);CHECK(s.recents.empty());
}
