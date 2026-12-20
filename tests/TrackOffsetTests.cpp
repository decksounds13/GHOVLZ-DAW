#include "engine/Engine.h"
#include "io/WavFile.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>

using namespace ghovlz;
namespace {
constexpr double spq=24000.;
namespace fs=std::filesystem;
struct OffsetProject {
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    Engine e;
    fs::path dir=fs::temp_directory_path()/("ghovlz-offset-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    OffsetProject() {
        p->loop=p->metronome=false;
        p->bpm=120;
        auto m=std::make_shared<Media>();
        m->id="pulse";
        m->channels=1;
        m->interleaved.resize(240);
        m->interleaved[0]=.5f;
        p->media[m->id]=m;
        Track t;
        t.id="audio";
        t.pan=-1;
        Clip c;
        c.id="clip";
        c.mediaId=m->id;
        c.lengthQ=240/spq;
        t.clips.push_back(c);
        p->tracks.push_back(t);
        e.prepare(48000,64);
    }
    ~OffsetProject() {std::error_code ec;fs::remove_all(dir,ec);}
    std::vector<float> render(const float* input=nullptr) {
        std::vector<float> out(1024);
        e.process(out.data(),input,512);
        return out;
    }
};
DeviceState limiter(std::string id,float ms) {
    DeviceState state;
    state.id=id;
    state.type="limiter";
    state.params["lookahead"]=ms;
    return state;
}
}

TEST_CASE("Track delay shifts audio and clip gain across block boundaries and includes the delayed export end","[track-offset]") {
    OffsetProject d;
    auto& t=d.p->tracks[0];
    t.offsetMs=2.5;
    t.clips[0].automation={{"track:audio:gain",{{0,-6}}}};
    d.p->automation={{"track:audio:gain",{{0,-50}}}};
    d.e.setProject(d.p);
    d.e.play();
    auto out=d.render();
    CHECK(out[0]==0);
    CHECK(out[240]==Catch::Approx(.25059).margin(.0001));
    CHECK(t.clips[0].startQ==0);
    CHECK(d.e.playhead()==Catch::Approx(512/spq));
    fs::create_directories(d.dir);
    auto file=(d.dir/"delayed.wav").string();
    ExportOptions opts;
    opts.tailSeconds=0;
    ExportReport report;
    REQUIRE(d.e.renderToWav(file,opts,report));
    REQUIRE(report.frames==360);
    WavData wav;
    REQUIRE(readWav(file,wav));
    CHECK(wav.interleaved.at(240)==Catch::Approx(out[240]).margin(.0001));
}

TEST_CASE("Device rate switches snap clip timing and automation to the nearest sample","[track-offset]") {
    OffsetProject d;
    auto& t=d.p->tracks[0];
    t.offsetMs=.1;
    t.clips[0].automation={{"track:audio:gain",{{0,-6}}}};
    d.e.setProject(d.p);
    d.e.prepare(44100,64);
    d.e.play();
    auto out=d.render();
    CHECK(out[6]==0);
    CHECK(out[8]==Catch::Approx(.25059).margin(.0001));
}

TEST_CASE("Negative track delay reads ahead across song zero, seek and loop","[track-offset]") {
    OffsetProject d;
    d.p->tracks[0].offsetMs=-1;
    auto m=std::make_shared<Media>(*d.p->media.at("pulse"));
    m->interleaved[48]=.25f;
    d.p->media["pulse"]=m;
    d.p->loop=true;
    d.p->loopEnd=130/spq;
    d.e.setProject(d.p);
    d.e.play();
    auto out=d.render();
    CHECK(out[0]==Catch::Approx(.25));
    CHECK(out[260]==Catch::Approx(.25));
    d.e.seek(129/spq);
    out=d.render();
    CHECK(out[0]==0);
    CHECK(out[2]==Catch::Approx(.25));
}

TEST_CASE("Session delay waits once and retains the original cycle length","[track-offset]") {
    OffsetProject d;
    auto& t=d.p->tracks[0];
    t.offsetMs=1;
    t.slots={t.clips.front()};
    t.clips.clear();
    d.e.setProject(d.p);
    d.e.launchSlot(t.id,0);
    d.e.play();
    auto out=d.render();
    CHECK(out[0]==0);
    CHECK(out[96]==Catch::Approx(.5));
    CHECK(out[576]==Catch::Approx(.5));
}

TEST_CASE("Track offsets move scheduled drum hits without moving MIDI notes","[track-offset]") {
    auto onset=[](double offset) {
        OffsetProject d;
        auto& t=d.p->tracks[0];
        t.type=TrackType::Midi;
        t.offsetMs=offset;
        t.clips[0].mediaId.clear();
        t.clips[0].notes={{120/spq,96/spq,36,1}};
        t.devices.push_back({"drums","beatbox"});
        d.e.setProject(d.p);
        d.e.play();
        auto out=d.render();
        CHECK(t.clips[0].notes.front().startQ==120/spq);
        return int(std::find_if(out.begin(),out.end(),[](float x){return std::abs(x)>1e-6f;})-out.begin())/2;
    };
    const int reference=onset(0);
    REQUIRE(reference<200);
    CHECK(onset(-1.5)==reference-72);
    CHECK(onset(2)==reference+96);
}

TEST_CASE("Track offsets round-trip, default to zero and reject invalid values","[track-offset]") {
    OffsetProject d;
    auto& t=d.p->tracks[0];
    t.offsetMs=-12.375;
    REQUIRE(d.p->saveToFolder(d.dir.string()));
    Project p;
    REQUIRE(p.loadFromFolder(d.dir.string()));
    CHECK(p.tracks.at(0).offsetMs==-12.375);
    std::ofstream(d.dir/"project.json") << R"({"tracks":[{"id":"a"},{"id":"b","offsetMs":"bad"},{"id":"c","offsetMs":900}]})";
    REQUIRE(p.loadFromFolder(d.dir.string()));
    CHECK(p.tracks.at(0).offsetMs==0);
    CHECK(p.tracks.at(1).offsetMs==0);
    CHECK(p.tracks.at(2).offsetMs==500);
    t.offsetMs=std::numeric_limits<double>::infinity();
    CHECK(t.playbackOffsetQ(120)==0);
}

TEST_CASE("Recording latches driver latency only for audio, trimming at zero without discarding DI","[track-offset]") {
    OffsetProject d;
    auto& t=d.p->tracks[0];
    t.arm=true;
    t.offsetMs=50;
    t.clips.clear();
    Track midi;
    midi.id="mid";
    midi.type=TrackType::Midi;
    midi.arm=true;
    d.p->tracks.push_back(midi);
    d.e.setProject(d.p);
    d.e.setRecordingLatencyFrames(100);
    d.e.setRecording(true);
    d.e.setRecordingLatencyFrames(20);
    d.e.play();
    d.e.pushMidi(20,0x90,60,90);
    d.e.pushMidi(200,0x80,60,0);
    std::vector<float> input(1024);
    input[200]=.5f;
    auto out=d.render(input.data());
    CHECK(out[200]==Catch::Approx(.5));
    d.e.stop();
    const auto& audio=d.p->tracks.at(0).clips.at(0);
    CHECK(audio.startQ==0);
    CHECK(audio.offsetQ*spq==Catch::Approx(100));
    CHECK(audio.lengthQ*spq==Catch::Approx(412));
    CHECK(d.p->media.at(audio.mediaId)->interleaved==input);
    const auto& notes=d.p->tracks.at(1).clips.at(0);
    CHECK(notes.startQ==0);
    CHECK(notes.notes.at(0).startQ*spq==Catch::Approx(20));
}

TEST_CASE("Audio takes compensate for backing route and master only when backing is audible","[track-offset]") {
    OffsetProject d;
    Track live;
    live.id="DI";
    live.arm=true;
    d.p->tracks.push_back(live);
    d.p->tracks[0].clips[0].lengthQ=1;
    d.p->tracks[0].devices={limiter("back",2)};
    d.p->master.devices={limiter("masterlim",1)};
    int expected=24+96+48;
    SECTION("Backing playing") {}
    SECTION("Automatic alignment disabled") {expected=0;}
    SECTION("Only metronome") {
        d.p->tracks[0].mute=true;
        d.p->metronome=true;
        expected=24;
    }
    d.e.setProject(d.p);
    d.e.setRecordingLatencyFrames(expected?24:0);
    d.e.seek(.5);
    d.e.setRecording(true);
    d.e.play();
    std::vector<float> input(1024);
    d.render(input.data());
    d.e.stop();
    const auto& audio=d.p->tracks[1].clips.at(0);
    CHECK(audio.startQ*spq==Catch::Approx(.5*spq-expected));
    CHECK(audio.offsetQ==0);
    CHECK(audio.lengthQ*spq==Catch::Approx(512));
}

TEST_CASE("Reduced monitoring removes padding only on live audio paths, including group children","[track-offset]") {
    OffsetProject d;
    Track live;
    live.id="DI";
    live.arm=true;
    live.pan=1;
    d.p->tracks[0].devices={limiter("back",2)};
    int expected=0;
    bool enable=true;
    SECTION("Default keeps padding") {enable=false;expected=96;}
    SECTION("Auto with armed input") {}
    SECTION("Monitor In, routed to group") {
        live.arm=false;
        live.monitoring=Monitoring::In;
        Track group;
        group.type=TrackType::Group;
        live.output=group.id="group";
        d.p->tracks.push_back(group);
    }
    SECTION("Insert processing remains") {live.devices={limiter("live",1)};expected=48;}
    d.p->tracks.push_back(live);
    d.e.setProject(d.p);
    if (enable) d.e.setLowLatencyMonitoring(true);
    d.e.play();
    std::vector<float> input(1024);
    input[1]=.25f;
    auto out=d.render(input.data());
    CHECK(out[2*expected+1]==Catch::Approx(.25));
    CHECK(out[192]==Catch::Approx(.5));
    if (expected) CHECK(std::abs(out[1])<1e-6f);
}
