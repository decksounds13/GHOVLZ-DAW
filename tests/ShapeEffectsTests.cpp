#include "dsp/Devices.h"
#include "ui/EffectGraph.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>

using namespace ghovlz;
namespace {
AudioBuffer shapeTone(float frequency,int frames=12000) {
    AudioBuffer a(2,frames);
    for(int i=0;i<frames;++i) {
        a.ch(0)[i]=.5f*std::sin(6.283185307179586*frequency*i/48000.);
        a.ch(1)[i]=-.25f*a.ch(0)[i];
    }
    return a;
}
float shapeRms(const AudioBuffer& a,int c,int first,int end) {
    double sum=0;
    for(int i=first;i<end;++i) sum+=a.ch(c)[i]*a.ch(c)[i];
    return float(std::sqrt(sum/(end-first)));
}
}

TEST_CASE("Shape effects preserve bypass and stereo ratios across arbitrary callbacks", "[shape]") {
    MidiBuffer midi;
    for(auto* type:{"deesser","transient"}) {
        CAPTURE(type);
        auto d=createDevice(type);
        REQUIRE(d);
        REQUIRE(d->latency()==0);
        const auto source=shapeTone(6500,4096);
        auto a=source;
        d->prepare(48000,4096);
        d->bypass=true;
        d->process(a,midi);
        CHECK(a.data==source.data);
        d->bypass=false;
        d->set("mix",0);
        d->process(a,midi);
        CHECK(a.data==source.data);
        d->prepare(48000,4096);
        d->set("mix",1);
        const int hits=rtGuardHits().load();
        { RtScope scope; d->process(a,midi); }
        CHECK(rtGuardHits().load()==hits);
        CHECK(a.data!=source.data);
        CHECK(std::equal(a.ch(0),a.ch(0)+a.frames,a.ch(1),
                         [](float l,float r){return std::abs(.25f*l+r)<1.e-6f;}));
        d->prepare(48000,73);
        for(int i=0;i<a.frames;i+=73) {
            AudioBuffer b(2,std::min(73,a.frames-i));
            for(int c=0;c<2;++c) std::copy_n(source.ch(c)+i,b.frames,b.ch(c));
            d->process(b,midi);
            for(int c=0;c<2;++c)
                REQUIRE(std::equal(b.ch(c),b.ch(c)+b.frames,a.ch(c)+i));
        }
        for(int index=0;index<132;++index) REQUIRE(std::isfinite(shapeReading(*d,index)));
    }
}

TEST_CASE("De-esser reduces only the sibilant band unless wide mode is selected", "[shape]") {
    auto d=createDevice("deesser");
    MidiBuffer midi;
    d->set("freq",6000); d->set("q",2); d->set("threshold",-40); d->set("range",12);
    const auto ess=shapeTone(6000), vowel=shapeTone(200);
    for(int mode=0;mode<2;++mode) {
        d->set("mode",float(mode));
        d->prepare(48000,12000);
        auto a=ess;
        std::copy_n(vowel.ch(0),a.frames,a.ch(1));
        d->process(a,midi);
        const float ratio=shapeRms(a,0,6000,12000)/shapeRms(ess,0,6000,12000);
        CHECK(std::abs(ratio-dbToGain(-12))<.001f);
        const float low=shapeRms(a,1,6000,12000)/shapeRms(vowel,0,6000,12000);
        CHECK(std::abs(low-(mode ? dbToGain(-12) : 1.f))<.001f);
        CHECK(std::abs(shapeReading(*d,0)+12)<.01f);
        CHECK(shapeReading(*d,1)>-7);
    }
    d->prepare(48000,12000);
    d->set("threshold",-20);
    auto a=vowel;
    d->process(a,midi);
    CHECK(a.data==vowel.data);
    d->set("listen",1); d->set("mix",0);
    a=ess;
    std::copy_n(vowel.ch(0),a.frames,a.ch(1));
    d->process(a,midi);
    CHECK(shapeRms(a,0,6000,12000)>.34f);
    CHECK(shapeRms(a,1,6000,12000)<.01f);
}

TEST_CASE("Transient attack, sustain, length and sidechain independently shape a burst", "[shape]") {
    auto d=createDevice("transient");
    MidiBuffer midi;
    d->set("attack",12); d->set("body",-9); d->set("sensitivity",1);
    const auto input=shapeTone(1000,24000);
    auto render=[&]{
        d->prepare(48000,24000);
        auto a=input;
        d->process(a,midi);
        return a;
    };
    const auto a=render();
    CHECK(shapeRms(a,0,48,144)>3*shapeRms(input,0,48,144));
    CHECK(shapeRms(a,0,18000,24000)<.38f*shapeRms(input,0,18000,24000));
    CHECK(shapeReading(*d,0)<-8.8f);
    CHECK(shapeReading(*d,3)==100);
    CHECK(shapeReading(*d,4)>11);
    d->set("length",100);
    const auto longer=render();
    CHECK(shapeRms(longer,0,1200,1600)>2*shapeRms(a,0,1200,1600));
    d->set("sensitivity",0); d->set("hpf",2000);
    d->prepare(48000,24000);
    auto bass=shapeTone(50,24000);
    d->process(bass,midi);
    CHECK(shapeReading(*d,1)<-60);
    CHECK(std::abs(shapeReading(*d,0))<.5f);
    d->set("attack",0); d->set("body",0);
    CHECK(render().data==input.data);
}

TEST_CASE("Dynamic shape graphs draw at compact and expanded sizes with live audio", "[shape]") {
    MidiBuffer midi;
    auto canvas=makeSoftwareCanvas(480,180);
    REQUIRE(canvas);
    canvas->begin();
    for(auto* type:{"deesser","transient"}) {
        auto d=createDevice(type);
        d->prepare(44100,1024);
        auto a=shapeTone(6400,1024);
        d->process(a,midi);
        for(Rect r: {Rect{0,0,145,58},Rect{0,0,480,180}}) {
            canvas->clear({0,0,0});
            drawEffectGraph(*canvas,r,*d,{240,150,70});
            const auto* pixels=softwarePixels(*canvas);
            REQUIRE(pixels);
            int lit=0;
            for(int i=0;i<480*180;++i) if(pixels[4*i]>100 || pixels[4*i+2]>100) ++lit;
            CHECK(lit>60);
        }
    }
    canvas->end();
}
