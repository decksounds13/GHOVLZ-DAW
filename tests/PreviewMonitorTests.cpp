#include "core/RtGuard.h"
#include "engine/Engine.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

using namespace ghovlz;

namespace {
std::shared_ptr<Media> stereoPreview(float level) {
    auto clip=std::make_shared<Media>();
    clip->sampleRate=48000;
    clip->channels=2;
    clip->interleaved.assign(4096,level);
    return clip;
}

struct MonitorFixture {
    Engine engine;
    std::shared_ptr<Project> project=std::make_shared<Project>(Project::makeEmpty());
    std::array<float,128> buffer{};
    MonitorFixture() {
        project->metronome=project->loop=false;
        engine.prepare(48000,64);
        engine.setProject(project);
    }
    void process() { engine.process(buffer.data(),nullptr,64); }
};
}

TEST_CASE("Rapid monitor switches and stops ramp from the current sample without retaining voices","[monitor28]") {
    MonitorFixture m;
    auto& e=m.engine;
    auto first=stereoPreview(.6f);
    std::weak_ptr<Media> released=first;
    REQUIRE(e.playPreview(first));
    first.reset();
    const int hits=rtGuardHits();
    m.process();
    float last=m.buffer.back();
    REQUIRE(last==.6f);
    for(float next:{-.6f,.48f,-.46f}) {
        REQUIRE(e.playPreview(stereoPreview(next)));
        CHECK(released.expired());
        CHECK(e.previewProgress()==0);
        m.process();
        CHECK(std::abs(m.buffer.front()-last)<.00001f);
        CHECK(e.previewProgress()==64.f/2048);
        last=m.buffer.back();
    }
    m.process();m.process();
    last=m.buffer.back();
    CHECK(last==-.46f);
    e.stopPreview();
    CHECK(e.previewProgress()<0);
    m.process();
    CHECK(std::abs(m.buffer.front()-last)<.00001f);
    CHECK(std::abs(m.buffer.back())<std::abs(last));
    m.process();m.process();m.process();
    CHECK(std::all_of(m.buffer.begin(),m.buffer.end(),[](float v){return v==0;}));
    CHECK(rtGuardHits()==hits);
    CHECK_FALSE(e.playing());
    CHECK(e.playhead()==0);
}

TEST_CASE("Preview gain changes do not affect transport or the offline mix","[monitor28]") {
    MonitorFixture m;
    auto& e=m.engine;
    e.setPreviewGain(2);
    CHECK(e.previewGain()==1);
    e.setPreviewGain(std::numeric_limits<float>::quiet_NaN());
    CHECK(e.previewGain()==0);
    e.setPreviewGain(.5f);
    e.play();
    auto sound=stereoPreview(.5f);
    REQUIRE(e.playPreview(sound));
    m.process();
    CHECK(m.buffer[0]==.25f);
    auto ghost=e.analysisRenderer(nullptr);
    REQUIRE(ghost);
    CHECK_FALSE(ghost->playPreview(sound));
    ghost->process(m.buffer.data(),nullptr,64);
    CHECK(std::all_of(m.buffer.begin(),m.buffer.end(),[](float v){return v==0;}));
    e.setPreviewGain(0);
    m.process();
    CHECK(m.buffer[0]>.23f);
    CHECK(m.buffer.back()<m.buffer[0]);
    m.process();m.process();
    CHECK(m.buffer.back()==0);
    CHECK(e.previewProgress()>0);
    CHECK(e.playing());
    CHECK(e.playhead()>0);
    CHECK(m.project->tracks.empty());
    CHECK(m.project->master.volumeDb==0);
}

TEST_CASE("Recording excludes the current audition and any pending monitor fade","[monitor28]") {
    MonitorFixture m;
    Track armed;
    armed.type=TrackType::Midi;
    armed.id="keys";
    armed.output="master";
    armed.arm=true;
    m.project->tracks.push_back(armed);
    auto& e=m.engine;
    e.setProject(m.project);
    auto sound=stereoPreview(.75f);
    REQUIRE(e.playPreview(sound));
    m.process();
    REQUIRE(m.buffer.back()==.75f);
    e.setRecording(true);
    REQUIRE(e.recording());
    CHECK_FALSE(e.playPreview(sound));
    CHECK(e.previewProgress()<0);
    m.process();
    CHECK(m.buffer.front()==0);
    e.stop();
    m.process();
    CHECK(m.buffer.front()==0);
}

#include "audio/SignalGuard.h"
TEST_CASE("Invalid live input stays out of monitoring and capture without flattening finite peaks","[monitor28][signalguard]"){
    MonitorFixture m;
    Track t;t.id="di";t.type=TrackType::Audio;t.output="master";t.arm=true;
    t.inputSource=InputSource::Left;t.monitoring=Monitoring::Auto;t.pan=-1;
    m.project->tracks.push_back(t);auto& e=m.engine;e.setProject(m.project);
    std::array<float,128> input{};
    e.setRecording(true);REQUIRE(e.recording());e.play();
    for(int i=0;i<20;i++)e.process(m.buffer.data(),input.data(),64);
    input[4]=std::numeric_limits<float>::quiet_NaN();
    input[50]=std::numeric_limits<float>::infinity();
    input[72]=-std::numeric_limits<float>::max();input[82]=2.f;input[84]=-.35f;
    e.process(m.buffer.data(),input.data(),64);
    for(int k:{4,50,72})CHECK(m.buffer[k]==0);
    CHECK(std::abs(m.buffer[82]-2.f)<1.e-5f);
    CHECK(std::abs(m.buffer[84]+.35f)<1.e-5f);
    e.stop();
    bool found=false;
    for(auto& [id,media]:m.project->media) if(media){
        bool good=true;
        for(auto v:media->interleaved){
            if(!std::isfinite(v) || std::abs(v)>2.f)good=false;
            if(v==2.f)found=true;
        }
        CHECK(good);
    }
    CHECK(found);
}
TEST_CASE("Endpoint guard preserves quiet samples, limits overs and silences malformed output","[monitor28][signalguard]"){
    float samples[6]={.35f,-.5f,1.01f,-2.f,4.f,-1.f};
    guardHardwareOutput(samples,6);
    CHECK(samples[0]==.35f);CHECK(samples[1]==-.5f);
    CHECK(samples[2]==1.f);CHECK(samples[3]==-1.f);CHECK(samples[4]==1.f);CHECK(samples[5]==-1.f);
    for(float bad:{std::numeric_limits<float>::infinity(),std::numeric_limits<float>::quiet_NaN(),-1e24f}) {
        std::fill_n(samples,6,.2f);samples[4]=bad;guardHardwareOutput(samples,6);
        CHECK(std::all_of(samples,samples+6,[](float f){return f==0;}));
    }
}
