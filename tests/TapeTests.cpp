#include "dsp/Devices.h"
#include "dsp/Tape.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace ghovlz;
namespace {
AudioBuffer tapeSignal(int frames,int channels=2) {
    AudioBuffer a(channels,frames);
    for (int c=0;c<channels;++c)
        for (int i=0;i<frames;++i)
            a.ch(c)[i]=.62f*std::sin(.042f*i)+.24f*std::cos(.71f*i);
    return a;
}
float tapeEnergy(const AudioBuffer& a) {
    double energy=0;
    for (int i=a.frames/2;i<a.frames;++i) energy+=a.ch(0)[i]*a.ch(0)[i];
    return float(std::sqrt(2*energy/a.frames));
}
}

TEST_CASE("Tape has no fixed latency and respects silence, dry mix and bypass","[tape]") {
    auto d=createDevice("tape");
    REQUIRE(d->params.size()==12);
    REQUIRE(d->params[0].steps()==2);
    REQUIRE(d->latency()==0);
    d->prepare(48000,128);
    MidiBuffer midi;
    AudioBuffer block(1,128);
    d->process(block,midi);
    CHECK(block.peak()==0);
    block.ch(0)[0]=.5f;
    d->process(block,midi);
    CHECK(block.ch(0)[0]>0);
    auto dry=tapeSignal(128);
    block=dry;
    d->set("hiss",1);
    d->set("mix",0);
    d->process(block,midi);
    CHECK(block.data==dry.data);
    d->set("mix",1);
    d->bypass=true;
    d->process(block,midi);
    CHECK(block.data==dry.data);
}

TEST_CASE("Tape renders repeatably across callback sizes including transport, wear and hiss","[tape]") {
    auto d=createDevice("tape");
    d->set("wow",.73f);
    d->set("flutter",.62f);
    d->set("wear",.81f);
    d->set("memory",.9f);
    d->set("bias",.5f);
    d->set("hiss",.6f);
    auto block=tapeSignal(8192), dry=block;
    MidiBuffer midi;
    d->prepare(44100,8192);
    const int hits=rtGuardHits().load();
    {RtScope scope;d->process(block,midi);}
    CHECK(rtGuardHits().load()==hits);
    CHECK(block.data!=dry.data);
    d->prepare(44100,137);
    for (int pos=0;pos<block.frames;pos+=137) {
        AudioBuffer part(2,std::min(137,block.frames-pos));
        for (int c=0;c<2;++c) std::copy_n(dry.ch(c)+pos,part.frames,part.ch(c));
        d->process(part,midi);
        for (int c=0;c<2;++c)
            REQUIRE(std::equal(part.ch(c),part.ch(c)+part.frames,block.ch(c)+pos));
    }
}

TEST_CASE("Tape color responds to speed, loss, head bump and magnetic memory","[tape]") {
    auto d=createDevice("tape");
    MidiBuffer midi;
    d->set("drive",0);
    d->set("memory",0);
    auto measure=[&](float hz) {
        d->prepare(48000,16384);
        AudioBuffer a(1,16384);
        for (int i=0;i<a.frames;++i) a.ch(0)[i]=.05f*std::sin(6.2831853f*hz*i/48000);
        d->process(a,midi);
        return tapeEnergy(a);
    };
    d->set("speed",2);
    const float fast=measure(12000);
    d->set("speed",0);
    CHECK(measure(12000)<.87f*fast);
    d->set("loss",1);
    CHECK(measure(12000)<.2f*fast);
    d->set("bump",0);
    const float flat=measure(50);
    d->set("bump",6);
    CHECK(measure(50)>1.85f*flat);
    auto plain=tapeSignal(512),magnetic=plain;
    d->prepare(48000,512);
    d->process(plain,midi);
    d->set("memory",1);
    d->prepare(48000,512);
    d->process(magnetic,midi);
    CHECK(plain.data!=magnetic.data);
    CHECK(TapeTransfer(24,1)(0)==0);
    CHECK(TapeTransfer(18,0)(.5f)==Catch::Approx(-TapeTransfer(18,0)(-.5f)));
    CHECK(TapeTone(48000,1,0,6,0,0).magnitude(80)>1.8f);
}

TEST_CASE("Tape transport stays stereo linked while hiss is decorrelated and optional","[tape]") {
    auto d=createDevice("tape");
    auto dry=tapeSignal(8192),still=dry;
    MidiBuffer midi;
    d->prepare(48000,8192);
    d->process(still,midi);
    for (auto key:{"wow","flutter"}) {
        auto moving=dry;
        d->set(key,1);
        d->prepare(48000,8192);
        d->process(moving,midi);
        CHECK(moving.data!=still.data);
        CHECK(std::equal(moving.ch(0),moving.ch(0)+moving.frames,moving.ch(1)));
        d->set(key,0);
    }
    d->set("hiss",1);
    d->prepare(48000,8192);
    AudioBuffer noise(2,8192);
    d->process(noise,midi);
    CHECK(noise.peak()>.001f);
    CHECK(noise.peak()<.05f);
    CHECK_FALSE(std::equal(noise.ch(0),noise.ch(0)+noise.frames,noise.ch(1)));
}

TEST_CASE("Tape remains bounded at extreme settings and multiple sample rates","[tape]") {
    auto d=createDevice("tape");
    for (auto& p:d->params) d->set(p.id,p.maxV);
    MidiBuffer midi;
    for (auto rate:{8000,44100,96000,192000,384000}) {
        CAPTURE(rate);
        d->prepare(rate,8192);
        auto block=tapeSignal(8192);
        block.ch(1)[5]=std::numeric_limits<float>::quiet_NaN();
        block.ch(1)[8]=std::numeric_limits<float>::infinity();
        d->process(block,midi);
        CHECK(std::all_of(block.data.begin(),block.data.end(),[](float v){return std::isfinite(v) && std::abs(v)<8.f;}));
        CHECK(block.peak()>0);
    }
}
