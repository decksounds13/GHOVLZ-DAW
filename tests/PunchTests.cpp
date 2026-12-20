#include "engine/Engine.h"
#include "core/RtGuard.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>
#include <array>
#include <cmath>

using namespace ghovlz;
namespace {
struct PunchDesk {
    Engine e;
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    std::array<float,512> in{},out{};
    static constexpr int rate=8000,spq=4000;
    int elapsed=0;
    explicit PunchDesk(int from=37,int to=149) {
        p->bpm=120;p->metronome=false;
        p->loop=p->punchIn=p->punchOut=true;
        p->loopStart=double(from)/spq;p->loopEnd=double(to)/spq;
        Track t;
        t.arm=true;t.id="di";t.monitoring=Monitoring::Off;t.pan=-1;
        p->tracks.push_back(t);
        t.type=TrackType::Midi;t.id="keys";
        p->tracks.push_back(t);
    }
    void start(int offset=0,int count=0) {
        e.prepare(rate,32);e.setProject(p);e.seek(double(offset)/spq);
        e.setRecording(true,count);REQUIRE(e.recording());
        e.play();
    }
    void run(int n) {
        REQUIRE(n<=256);
        for(int i=0;i<n;++i) {in[i*2]=float(elapsed+i);in[i*2+1]=-in[i*2];}
        const auto hits=rtGuardHits().load();
        e.process(out.data(),in.data(),n);
        CHECK(rtGuardHits().load()==hits);
        elapsed+=n;
    }
    void audio(int first,int end,int firstSample) {
        REQUIRE(p->tracks[0].clips.size()==1);
        const auto& c=p->tracks[0].clips.front();
        CHECK(c.startQ*spq==Catch::Approx(first));
        CHECK(c.lengthQ*spq==Catch::Approx(end-first));
        CHECK(c.offsetQ==0.);
        const auto& samples=p->media.at(c.mediaId)->interleaved;
        REQUIRE(samples.size()==size_t(2*(end-first)));
        for(int i=0;i<end-first;++i) {
            CHECK(samples[2*i]==float(firstSample+i));
            CHECK(samples[2*i+1]==-float(firstSample+i));
        }
    }
};
}


TEST_CASE("Punch captures sample-exact slices with the same result for different driver block sizes","[punch25]") {
    for(int block:{1,16,37,61,149,203}) {
        CAPTURE(block);
        PunchDesk d;d.start();
        REQUIRE(d.e.waitingForPunch());
        while(!d.e.recordingStopPending() && d.elapsed<256) d.run(block);
        REQUIRE(d.e.recordingStopPending());
        CHECK_FALSE(d.e.playing());CHECK_FALSE(d.e.waitingForPunch());
        CHECK(d.e.playhead()==d.p->loopEnd);
        CHECK(d.e.recordingSeconds()==Catch::Approx(112./d.rate));
        CHECK(d.p->media.empty());
        d.run(32);
        CHECK(d.e.playhead()==d.p->loopEnd);
        d.e.stop();
        REQUIRE(d.e.lastTakeCount()==1);
        CHECK(d.e.takeStatus().find("Punch out")!=std::string::npos);
        d.audio(37,149,37);
        CHECK(d.p->loop);CHECK(d.p->punchIn);CHECK(d.p->punchOut);
        // Looping resumes for ordinary playback.
        d.e.seek(148./d.spq);d.e.play();d.run(2);
        CHECK(d.e.playhead()*d.spq==Catch::Approx(38.));
    }
}

TEST_CASE("Punch pre-roll carries only held MIDI keys and excludes the right edge","[punch25]") {
    PunchDesk d;d.start();
    d.e.pushMidi(4,0x90,49,55);d.e.pushMidi(5,0x80,49,0);
    d.e.pushMidi(6,0x91,60,90); // held across callbacks and the punch
    d.e.pushMidi(8,0x90,62,81);
    d.run(19);
    CHECK(d.e.recordingSeconds()==0);
    CHECK_FALSE(d.e.takePreview());
    d.e.pushMidi(18,0x80,62,0); // ends exactly at IN
    d.e.pushMidi(18,0x90,65,45); // starts exactly at IN
    d.e.pushMidi(42,0x81,60,0);
    d.e.pushMidi(129,0x90,72,82);
    d.e.pushMidi(130,0x90,78,83); // exactly at OUT
    d.e.pushMidi(148,0x80,65,0);
    d.run(180);
    REQUIRE(d.e.recordingStopPending());
    const auto* v=d.e.takePreview();
    REQUIRE(v);REQUIRE(v->notes.size()==3);
    CHECK(v->startQ==d.p->loopStart);
    d.e.stop();
    d.audio(37,149,37);
    REQUIRE(d.p->tracks[1].clips.size()==1);
    const auto& clip=d.p->tracks[1].clips[0];
    REQUIRE(clip.notes.size()==3);
    CHECK(clip.startQ==d.p->loopStart);
    CHECK(clip.notes[0].pitch==60);CHECK(clip.notes[0].startQ==0.);
    CHECK(clip.notes[0].lengthQ*d.spq==Catch::Approx(24.));
    CHECK(clip.notes[1].pitch==65);CHECK(clip.notes[1].startQ==0.);
    CHECK(clip.notes[1].lengthQ*d.spq==Catch::Approx(112.));
    CHECK(clip.notes[2].pitch==72);CHECK(clip.notes[2].startQ*d.spq==Catch::Approx(111.));
    CHECK(clip.notes[2].lengthQ*d.spq==Catch::Approx(1.));
}

TEST_CASE("Compensated punch waits for the dry tail without extending transport or MIDI","[punch25]") {
    for(int latency:{7,48,175}) {
        CAPTURE(latency);
        PunchDesk d;
        d.e.setRecordingLatencyFrames(latency);d.start();
        d.e.pushMidi(39,0x90,66,110);
        d.run(152);
        REQUIRE(d.e.finishingPunch());
        CHECK_FALSE(d.e.recordingStopPending());CHECK_FALSE(d.e.playing());
        CHECK(d.e.playhead()==d.p->loopEnd);
        const auto* v=d.e.takePreview();
        REQUIRE(v);
        CHECK(v->audioStartQ==d.p->loopStart);
        CHECK(v->audioLengthQ*d.spq==Catch::Approx(std::max(0,115-latency)));
        CHECK(v->lengthQ*d.spq==Catch::Approx(112.));
        d.e.pushMidi(2,0x90,77,85);
        d.run(latency-4);
        CHECK_FALSE(d.e.recordingStopPending());
        d.run(64);
        REQUIRE(d.e.recordingStopPending());
        CHECK_FALSE(d.e.finishingPunch());
        CHECK(d.e.playhead()==d.p->loopEnd);
        d.e.stop();
        d.audio(37,149,37+latency);
        REQUIRE(d.p->tracks[1].clips.size()==1);
        const auto& notes=d.p->tracks[1].clips[0].notes;
        REQUIRE(notes.size()==1);
        CHECK(notes[0].lengthQ*d.spq==Catch::Approx(110.));
    }
}

TEST_CASE("Punch controls operate independently and support starting inside the window","[punch25]") {
    SECTION("IN only ignores the old loop end") {
        PunchDesk d;d.p->punchOut=false;
        d.start();d.run(199);
        CHECK(d.e.playing());CHECK_FALSE(d.e.recordingStopPending());
        CHECK(d.e.playhead()*d.spq==Catch::Approx(199.));
        d.e.stop();d.audio(37,199,37);
    }
    SECTION("OUT only starts at cursor") {
        PunchDesk d;d.p->punchIn=false;
        d.start(11);CHECK_FALSE(d.e.waitingForPunch());
        d.run(153);
        REQUIRE(d.e.recordingStopPending());
        d.e.stop();d.audio(11,149,0);
    }
    SECTION("Joining running transport skips the count-in") {
        PunchDesk d;
        d.e.prepare(d.rate,32);d.e.setProject(d.p);
        d.e.play();d.run(66);
        d.e.setRecording(true,2);
        CHECK_FALSE(d.e.waitingForPunch());CHECK(d.e.countInBeats()==0);
        d.run(128);
        REQUIRE(d.e.recordingStopPending());
        d.e.stop();d.audio(66,149,66);
    }
    SECTION("OUT behind cursor cannot create an empty take") {
        PunchDesk d;
        d.e.prepare(d.rate,32);d.e.setProject(d.p);
        d.e.seek(149./d.spq);d.e.setRecording(true);
        CHECK_FALSE(d.e.recording());CHECK_FALSE(d.e.playing());
        CHECK(d.e.takeStatus().find("before punch out")!=std::string::npos);
        d.p->loopStart=d.p->loopEnd;
        d.e.seek(0);d.e.setRecording(true);CHECK_FALSE(d.e.recording());
    }
    SECTION("Escaping early leaves no clip or media") {
        PunchDesk d;d.start();d.run(36);d.e.stop();
        CHECK(d.e.lastTakeCount()==0);
        CHECK(d.e.takeStatus().find("canceled")!=std::string::npos);
        CHECK(d.p->media.empty());
    }
}

TEST_CASE("Count-in and pre-roll may both end inside the same callback","[punch25]") {
    PunchDesk d;
    d.p->numerator=1;d.p->denominator=16; // 1000-frame count-in.
    d.start(0,1);
    for(int i=0;i<4;++i) d.run(240);
    REQUIRE(d.e.countInBeats()==1);REQUIRE(d.e.playhead()==0.);
    d.e.pushMidi(39,0x90,60,100); // count-in, ignored even if held
    d.e.pushMidi(77,0x90,65,100);
    d.e.pushMidi(87,0x80,65,0);
    d.run(210);
    REQUIRE(d.e.recordingStopPending());
    d.e.stop();d.audio(37,149,1037);
    REQUIRE(d.p->tracks[1].clips.size()==1);
    const auto& notes=d.p->tracks[1].clips[0].notes;
    REQUIRE(notes.size()==1);
    CHECK(notes[0].pitch==65);
    CHECK(notes[0].lengthQ*d.spq==Catch::Approx(10.));
}

TEST_CASE("The prior comp is heard up to IN while the live monitor continues across both boundaries","[punch25]") {
    PunchDesk d;
    auto m=std::make_shared<Media>();
    m->id="old";m->sampleRate=d.rate;m->interleaved.assign(512,.125f);
    d.p->media[m->id]=m;
    Clip clip;clip.id="old-comp";clip.name="Old";clip.takeId="old-take";clip.mediaId=m->id;
    d.p->tracks[0].clips.push_back(clip);d.p->tracks[0].monitoring=Monitoring::Auto;
    d.start();d.in.fill(.25f);d.e.process(d.out.data(),d.in.data(),180);
    REQUIRE(d.e.recordingStopPending());
    for(int i=0;i<180;++i)
        CHECK(d.out[i*2]==Catch::Approx(i<37?.375f:.25f));
    d.e.stop();
}


TEST_CASE("Punch locators between samples capture the same interval as arrangement playback","[punch25]") {
    for(int block:{38,61,160}) {
        CAPTURE(block);
        PunchDesk d;d.p->bpm=137.;
        const double spq=d.rate*60./d.p->bpm;
        d.p->loopStart=37.2/spq;d.p->loopEnd=149.8/spq;
        d.start();
        while(d.elapsed<160 && !d.e.recordingStopPending()) d.run(block);
        REQUIRE(d.e.recordingStopPending());
        CHECK(d.e.playhead()==d.p->loopEnd);
        d.e.stop();
        REQUIRE(d.p->tracks[0].clips.size()==1);
        const auto& c=d.p->tracks[0].clips.front();
        CHECK(c.startQ==d.p->loopStart);
        CHECK(c.startQ+c.lengthQ==Catch::Approx(d.p->loopEnd));
        const auto& samples=d.p->media.at(c.mediaId)->interleaved;
        REQUIRE(samples.size()==224);
        CHECK(samples.front()==38.f);
        CHECK(samples.back()==-149.f);
    }
}

