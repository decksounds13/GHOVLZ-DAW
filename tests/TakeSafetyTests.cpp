#include "engine/Engine.h"
#include "core/RtGuard.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <thread>
#include <vector>

using namespace ghovlz;

namespace {
struct TakeDesk {
    Engine e;
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    std::array<float,514> out{}, input{};
    static constexpr int rate=8000, spq=4000;
    TakeDesk() {
        p->bpm=120;
        p->metronome=false;
        p->loop=false;
        input.fill(.25f);
    }
    void add(TrackType type,bool arm=true) {
        Track t;
        t.type=type;
        t.arm=arm;
        t.id="take"+std::to_string(p->tracks.size());
        p->tracks.push_back(t);
    }
    void start(double q=0,int hz=rate) {
        e.prepare(hz,128);
        e.setProject(p);
        e.seek(q);
        e.setRecording(true);
        e.play();
    }
};
}

TEST_CASE("Linear MIDI takes preserve input timing, channel pairing and held notes over transport wraps") {
    TakeDesk d;
    d.add(TrackType::Midi);
    d.add(TrackType::Midi,false);
    d.add(TrackType::Midi);
    d.p->loop=true;
    d.p->loopStart=2;
    d.p->loopEnd=3;
    const double start=3.-32./d.spq;
    d.start(start);
    const int hits=rtGuardHits().load();
    d.e.pushMidi(8,0x90,60,95);
    d.e.pushMidi(40,0x91,60,113);
    d.e.pushMidi(110,0x81,60,0);
    d.e.pushMidi(171,0x90,60,0);
    d.e.pushMidi(132,0x93,72,127);
    d.e.process(d.out.data(),nullptr,200);
    d.e.process(d.out.data(),nullptr,57);
    CHECK(rtGuardHits().load()==hits);
    CHECK_FALSE(d.e.recordingStopPending());
    CHECK(d.e.recordingSeconds()==Catch::Approx(257./d.rate));
    d.e.stop();
    REQUIRE(d.e.lastTakeCount()==2);
    CHECK(d.p->tracks[1].clips.empty());
    for (int i:{0,2}) {
        REQUIRE(d.p->tracks[i].clips.size()==1);
        const auto& c=d.p->tracks[i].clips.front();
        CHECK(c.startQ==Catch::Approx(start));
        CHECK(c.lengthQ==Catch::Approx(257./d.spq));
        REQUIRE(c.notes.size()==3);
        CHECK(c.notes[0].velocity==Catch::Approx(95.f/127));
        CHECK(c.notes[0].startQ==Catch::Approx(8./d.spq));
        CHECK(c.notes[0].lengthQ==Catch::Approx(163./d.spq));
        CHECK(c.notes[1].lengthQ==Catch::Approx(70./d.spq));
        CHECK(c.notes[2].pitch==72);
        CHECK(c.notes[2].lengthQ==Catch::Approx(125./d.spq));
    }
}

TEST_CASE("Silence without an input and empty takes never create phantom media") {
    TakeDesk d;
    d.add(TrackType::Audio);
    d.start();
    d.e.stop();
    CHECK(d.e.lastTakeCount()==0);
    CHECK(d.e.takeStatus().find("No frames")!=std::string::npos);
    d.start();
    d.e.process(d.out.data(),nullptr,128);
    CHECK(d.e.recordingStopPending());
    CHECK_FALSE(d.e.playing());
    d.e.stop();
    CHECK_FALSE(d.e.recordingStopPending());
    CHECK(d.e.lastTakeCount()==0);
    CHECK(d.e.takeStatus().find("No audio input")!=std::string::npos);
    CHECK(d.p->media.empty());
    CHECK(d.p->tracks[0].clips.empty());
    d.p->tracks[0].type=TrackType::Midi;
    d.start();
    d.e.process(d.out.data(),nullptr,128);
    d.e.stop();
    CHECK(d.e.lastTakeCount()==0);
    CHECK(d.e.takeStatus().find("No MIDI notes")!=std::string::npos);
}

TEST_CASE("Ten minutes of audio and MIDI seal on the last frame and wait for UI commit") {
    TakeDesk d;
    d.add(TrackType::Audio);
    d.add(TrackType::Audio);
    d.add(TrackType::Midi);
    constexpr int hz=48000;
    d.start(4,hz);
    REQUIRE(d.e.recordingLimitSeconds()==600);
    const int cap=hz*Engine::maxTakeSeconds;
    const int hits=rtGuardHits().load();
    // This offline driver can advance several minutes before the OS schedules
    // the worker once. Pace the driver only, never the real-time callback.
    int frontier=d.e.preparedRecordingFrames();
    for(int pos=0;pos<cap-13;pos+=257) {
        const int block=std::min(cap-13-pos,257);
        if(pos+block>frontier) {
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(3);
            while((frontier=d.e.preparedRecordingFrames())<pos+block && std::chrono::steady_clock::now()<deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            REQUIRE(frontier>=pos+block);
        }
        d.e.process(d.out.data(),d.input.data(),block);
    }
    CHECK_FALSE(d.e.recordingStopPending());
    d.e.pushMidi(5,0x90,67,127);
    d.e.pushMidi(15,0x90,64,127);
    d.input[25]=.7f;
    d.e.process(d.out.data(),d.input.data(),128);
    d.e.process(d.out.data(),d.input.data(),128);
    CHECK(rtGuardHits().load()==hits);
    CHECK(d.e.recordingStopPending());
    CHECK_FALSE(d.e.playing());
    CHECK(d.e.recording());
    CHECK(d.e.recordingSeconds()==Catch::Approx(600.));
    CHECK(d.e.playhead()==Catch::Approx(1204.));
    CHECK(d.p->media.empty());
    d.e.stop();
    CHECK(d.e.lastTakeCount()==3);
    CHECK(d.e.takeStatus().find("600 s")!=std::string::npos);
    REQUIRE(d.p->media.size()==1);
    const auto& data=d.p->media.begin()->second->interleaved;
    REQUIRE(data.size()==size_t(cap*2));
    CHECK(std::all_of(data.begin(),data.end()-1,[](float v){return v==.25f;}));
    CHECK(data.back()==.7f);
    REQUIRE(d.p->tracks[2].clips.size()==1);
    const auto& notes=d.p->tracks[2].clips[0].notes;
    REQUIRE(notes.size()==1);
    CHECK(notes[0].lengthQ==Catch::Approx(8./(hz/2)));
    d.e.stop();
    CHECK(d.p->tracks[2].clips.size()==1);
}

TEST_CASE("The take limit follows the active input and short recordings release spare space") {
    TakeDesk d;
    d.add(TrackType::Audio);
    d.add(TrackType::Midi);
    for(int rate:{44100,48000,96000,192000,384000}) {
        CAPTURE(rate);
        d.start(0,rate);
        REQUIRE(d.e.recording());
        CHECK(d.e.recordingLimitSeconds()==std::min(600,28800000/rate));
        d.e.process(d.out.data(),d.input.data(),257);
        d.e.stop();
        CHECK(d.e.recordingLimitSeconds()==0);
        REQUIRE(d.e.lastTakeCount()==1);
        const auto& media=d.p->media.at(d.p->tracks.front().clips.back().mediaId);
        CHECK(media->sampleRate==rate);
        CHECK(media->interleaved.size()==514);
        CHECK(media->interleaved.capacity()<=1024);
    }
    d.p->tracks[0].arm=false;
    d.start(0,192000);
    CHECK(d.e.recordingLimitSeconds()==600);
    d.e.stop();
}

TEST_CASE("An oversized recording callback commits the safe prefix without blocking for more pages") {
    TakeDesk d;
    d.add(TrackType::Audio);
    d.add(TrackType::Midi);
    d.start();
    // Force a producer stall deterministically: a single synthetic callback
    // asks for more than the initial page before any cursor can be published.
    constexpr int frames=2*1024*1024;
    std::vector<float> input(2*frames,.375f);
    d.e.pushMidi(0,0x90,60,100);
    d.e.pushMidi(frames-1,0x90,74,100);
    const int hits=rtGuardHits().load();
    d.e.process(nullptr,input.data(),frames);
    CHECK(rtGuardHits().load()==hits);
    REQUIRE(d.e.recordingStopPending());
    const double elapsed=d.e.recordingSeconds();
    CHECK(elapsed>0.);
    CHECK(elapsed<frames/double(d.rate));
    d.e.stop();
    CHECK(d.e.takeStatus().find("buffer exhausted")!=std::string::npos);
    REQUIRE(d.e.lastTakeCount()==2);
    REQUIRE(d.p->media.size()==1);
    const auto& data=d.p->media.begin()->second->interleaved;
    REQUIRE(data.size()==size_t(std::round(elapsed*d.rate))*2);
    CHECK(data.back()==.375f);
    const auto& midi=d.p->tracks[1].clips;
    REQUIRE(midi.size()==1);
    REQUIRE(midi.front().notes.size()==1);
    CHECK(midi.front().notes.front().lengthQ==Catch::Approx(elapsed*2));
}

TEST_CASE("Partial input loss and MIDI overflow keep captured events and surface explicit reasons") {
    TakeDesk d;
    d.add(TrackType::Midi);
    d.add(TrackType::Audio);
    d.start();
    d.e.pushMidi(1,0x90,61,100);
    d.e.process(d.out.data(),d.input.data(),64);
    d.e.process(d.out.data(),nullptr,64);
    REQUIRE(d.e.recordingStopPending());
    d.e.stop();
    CHECK(d.e.takeStatus().find("No audio input")!=std::string::npos);
    REQUIRE(d.e.lastTakeCount()==2);
    REQUIRE(d.p->media.size()==1);
    CHECK(d.p->media.begin()->second->interleaved.size()==128);
    d.start();
    for(int i=0;i<300;++i) d.e.pushMidi(i,0x90,60,100);
    d.e.process(d.out.data(),d.input.data(),257);
    REQUIRE(d.e.recordingStopPending());
    d.e.stop();
    CHECK(d.e.takeStatus().find("MIDI buffer full")!=std::string::npos);
}

TEST_CASE("Count-in splits the exact input frame for audio and MIDI and keeps the cursor fixed","[take23]") {
    TakeDesk d;
    d.add(TrackType::Audio);d.add(TrackType::Midi);
    d.p->numerator=3;d.p->denominator=8;
    d.e.prepare(d.rate,64);d.e.setProject(d.p);d.e.seek(12);
    d.e.setRecording(true,1);d.e.play();
    REQUIRE(d.e.countInBeats()==3);
    const int before=rtGuardHits().load();
    // 6000 frames of 3/8. First two beats finish, then cross the downbeat
    // 41 frames into the final hardware buffer.
    auto run=[&](int frames){
        while(frames>0) {
            int n=std::min(frames,127);
            d.e.process(d.out.data(),d.input.data(),n);frames-=n;
        }
    };
    run(4000);CHECK(d.e.countInBeats()==1);
    run(1959);
    CHECK(d.e.recordingSeconds()==0);
    CHECK(d.e.playhead()==12);
    d.input[82]=.9f;
    d.e.pushMidi(8,0x90,70,99);d.e.pushMidi(32,0x80,70,0);
    d.e.pushMidi(41,0x90,62,110);d.e.pushMidi(91,0x80,62,0);
    d.e.process(d.out.data(),d.input.data(),197);
    CHECK(d.e.countInBeats()==0);
    CHECK(d.e.playhead()==Catch::Approx(12.+156./d.spq));
    CHECK(d.e.recordingSeconds()==Catch::Approx(156./d.rate));
    CHECK(rtGuardHits().load()==before);
    d.e.stop();REQUIRE(d.e.lastTakeCount()==2);
    const auto& audio=d.p->tracks[0].clips.at(0);
    const auto& captured=d.p->media.at(audio.mediaId)->interleaved;
    REQUIRE(captured.size()==312);
    CHECK(captured[0]==.9f);CHECK(audio.startQ==12);
    const auto& midi=d.p->tracks[1].clips.at(0);
    REQUIRE(midi.notes.size()==1);
    CHECK(midi.notes[0].startQ==0);
    CHECK(midi.notes[0].lengthQ==Catch::Approx(50./d.spq));
    CHECK(midi.startQ==12);
}

TEST_CASE("Count-in can be canceled without an edit and skips a running transport","[take23]") {
    TakeDesk d;d.add(TrackType::Midi);
    d.e.prepare(d.rate,64);d.e.setProject(d.p);d.e.seek(5);
    d.e.setRecording(true,2);d.e.play();
    CHECK(d.e.countInBeats()==8);
    d.e.process(d.out.data(),nullptr,128);
    CHECK(std::abs(d.out[2])>.01f);
    d.e.stop();
    CHECK(d.e.lastTakeCount()==0);CHECK(d.e.playhead()==5);
    CHECK(d.e.takeStatus()=="Count-in canceled");CHECK(d.p->tracks[0].clips.empty());
    d.e.play();d.e.setRecording(true,4);
    CHECK(d.e.countInBeats()==0);
    d.e.pushMidi(0,0x90,63,80);
    d.e.process(d.out.data(),nullptr,100);
    d.e.stop();
    CHECK(d.e.lastTakeCount()==1);
}

TEST_CASE("Click length and pitch are independent of driver block size","[take23]") {
    auto clicks=[](int size,bool count) {
        TakeDesk d;d.add(TrackType::Midi);
        d.p->metronome=!count;d.p->bpm=137;d.p->numerator=5;d.p->denominator=8;
        d.e.prepare(48000,size);d.e.setProject(d.p);
        if(count) d.e.setRecording(true,1);
        d.e.play();
        const int n=int(std::lround(5*48000*60./137/2));
        std::vector<float> signal(2*n);
        for(int f=0;f<n;f+=size) d.e.process(signal.data()+2*f,nullptr,std::min(size,n-f));
        if(count) {
            CHECK(d.e.countInBeats()==0);
            CHECK(d.e.playhead()==0);
            CHECK(d.e.recordingSeconds()==0);
        }
        d.e.stop();return signal;
    };
    auto ref=clicks(1024,false);
    REQUIRE(std::abs(ref[2*333])>.001f);
    CHECK(ref[2*961]==0);
    CHECK((clicks(32,false)==ref));
    CHECK((clicks(63,true)==ref));
    CHECK((clicks(256,true)==ref));
}

TEST_CASE("Live takes expose only committed stereo samples and MIDI edges before Stop","[take23]") {
    TakeDesk d;
    d.add(TrackType::Audio);d.add(TrackType::Midi);
    d.e.setRecordingLatencyFrames(45);
    d.start(8);
    CHECK_FALSE(d.e.takePreview());
    d.input[12]=-.5f;
    d.e.pushMidi(11,0x90,66,105);
    d.e.process(d.out.data(),d.input.data(),100);
    auto* view=d.e.takePreview();
    REQUIRE(view);
    CHECK(view->startQ==8);
    CHECK(view->audioStartQ==Catch::Approx(8.-45./d.spq));
    REQUIRE(view->audio.size()==1);
    CHECK(view->audio[0].left==.5f);CHECK(view->audio[0].right==.25f);
    REQUIRE(view->notes.size()==1);
    CHECK(view->notes[0].held);CHECK(view->notes[0].pitch==66);
    CHECK(view->notes[0].start==Catch::Approx(11./d.spq));
    CHECK(view->notes[0].end==Catch::Approx(100./d.spq));
    d.input[1]=-.87f;d.input[120]=.94f;
    d.e.pushMidi(21,0x80,66,0);
    d.e.process(d.out.data(),d.input.data(),100);
    view=d.e.takePreview();
    REQUIRE(view);REQUIRE(view->notes.size()==1);
    REQUIRE(view->audio.size()==2);
    CHECK(view->audio[0].right==.87f);
    CHECK(view->audio[1].left==.94f);
    CHECK_FALSE(view->notes[0].held);
    CHECK(view->notes[0].end==Catch::Approx(121./d.spq));
    CHECK(d.p->tracks[0].clips.empty());CHECK(d.p->tracks[1].clips.empty());
    d.e.stop();CHECK_FALSE(d.e.takePreview());CHECK(d.e.lastTakeCount()==2);
    CHECK(d.p->tracks[0].clips.at(0).startQ==Catch::Approx(8.-45./d.spq));
    CHECK(d.p->tracks[1].clips.at(0).notes.at(0).lengthQ==Catch::Approx(110./d.spq));
}

TEST_CASE("Live preview can refresh while new note releases and peaks arrive","[take23]") {
    TakeDesk d;d.add(TrackType::Audio);d.add(TrackType::Midi);d.start();
    std::atomic<bool> done=false;
    std::thread callback([&]{
        for(int i=0;i<3000;++i) {
            d.e.pushMidi(i%33,(i%2)?0x80:0x90,60,93);
            d.e.process(d.out.data(),d.input.data(),64);
        }
        done=true;
    });
    bool valid=true;
    while(!done) {
        auto* v=d.e.takePreview();
        if(!v) continue;
        valid=valid && !v->audio.empty() && v->audio.back().left==.25f;
        if(!v->notes.empty()) valid=valid && v->notes.back().end<=v->lengthQ;
        std::this_thread::yield();
    }
    callback.join();
    CHECK(valid);
    auto* v=d.e.takePreview();REQUIRE(v);
    CHECK(v->notes.size()==1500);
    CHECK(v->audio.size()==1500);
    d.e.stop();
}
