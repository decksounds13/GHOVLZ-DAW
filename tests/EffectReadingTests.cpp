#include "dsp/Devices.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>

using namespace ghovlz;
namespace {
struct ReadingFixture {
    std::unique_ptr<Device> device;
    AudioBuffer audio{2,480};
    MidiBuffer midi;
    explicit ReadingFixture(const char* kind):device(createDevice(kind)) {
        device->prepare(48000,480);
    }
    void run(float l,float r) {
        std::fill_n(audio.ch(0),audio.frames,l);
        std::fill_n(audio.ch(1),audio.frames,r);
        const int before=rtGuardHits().load();
        {
            RtScope scope;
            device->process(audio,midi);
        }
        CHECK(rtGuardHits().load()==before);
    }
    float meter(int index=0) const {return effectReading(*device,index);}
};
}

TEST_CASE("Utility reports output correlation and mid/side RMS including silence","[readings]") {
    ReadingFixture fx("utility");
    fx.run(.5f,.5f);
    CHECK(fx.meter()==1.f);
    CHECK(fx.meter(1)==.5f);
    CHECK(fx.meter(2)==0.f);
    fx.run(.5f,-.5f);
    CHECK(fx.meter()==-1.f);
    CHECK(fx.meter(2)==.5f);
    fx.device->set("mono",1);
    fx.run(.5f,-.5f);
    CHECK(fx.meter()==0.f);
    CHECK(fx.meter(1)==0.f);
    CHECK(fx.meter(2)==0.f);
}

TEST_CASE("Dynamics readings match wet attenuation and limiter lookahead","[readings]") {
    ReadingFixture comp("compressor");
    comp.device->set("attack",.1f);
    comp.device->set("makeup",6);
    comp.run(1,1);
    CHECK(comp.meter()==Catch::Approx(13.5).margin(.01));
    CHECK(gainToDb(comp.audio.ch(0)[479])==Catch::Approx(6-comp.meter()).margin(.01));
    ReadingFixture gate("gate");
    gate.device->set("range",-36);
    gate.run(0,0);
    CHECK(gate.meter()==Catch::Approx(36).margin(.01));
    ReadingFixture limiter("limiter");
    limiter.device->set("ceiling",-12);
    limiter.device->set("lookahead",10);
    limiter.device->prepare(48000,480);
    limiter.run(1,1);
    CHECK(limiter.meter()==0.f);
    limiter.run(0,0);
    CHECK(limiter.meter()==Catch::Approx(12).margin(.01));
    CHECK(limiter.audio.ch(0)[0]==Catch::Approx(dbToGain(-12)));
}

TEST_CASE("MB Dynamics separates boost and cut and clears unused bands","[readings]") {
    ReadingFixture fx("dyn");
    fx.device->set("bands",1);
    fx.device->set("attack",.1f);
    fx.device->set("lowDepth",.5f);
    fx.run(1,0);
    CHECK(fx.meter()==Catch::Approx(6.75).margin(.01));
    CHECK(fx.meter(6)==0);
    fx.device->prepare(48000,480);
    fx.device->set("upRatio",2);
    fx.run(.001f,.001f);
    CHECK(fx.meter()==0);
    CHECK(fx.meter(6)==Catch::Approx(5).margin(.01));
    fx.device->set("amount",0);
    fx.run(1,1);
    for(int i=0;i<12;++i) CHECK(fx.meter(i)==0);
}

TEST_CASE("Modulation phase follows rate, bypass and prepare","[readings]") {
    for(const char* type:{"chorus","flanger","phaser"}) {
        CAPTURE(type);
        ReadingFixture fx(type);
        fx.device->set("rate",2);
        fx.run(.1f,.1f);
        CHECK(fx.meter()==Catch::Approx(.02).margin(.0001));
        CHECK(fx.meter(-1)==0);
        CHECK(fx.meter(1)==0);
        fx.device->bypass.store(true);
        CHECK(fx.meter()==0);
        fx.device->bypass.store(false);
        fx.device->prepare(48000,480);
        CHECK(fx.meter()==0);
    }
}
