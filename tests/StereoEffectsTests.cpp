#include "dsp/Devices.h"
#include "ui/EffectGraph.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace ghovlz;
namespace {
AudioBuffer stereoTone(int n,float hz,float polarity) {
    AudioBuffer a(2,n);
    for (int i=0;i<n;++i) {
        a.ch(0)[i]=.5f*std::sin(6.2831853f*hz*i/48000);
        a.ch(1)[i]=polarity*a.ch(0)[i];
    }
    return a;
}
float stereoPeak(const AudioBuffer& a) {
    float peak=0;
    for (int i=a.frames/2;i<a.frames;++i) peak=std::max(peak,std::abs(a.ch(0)[i]));
    return peak;
}
}

TEST_CASE("Imager meters distinguish centered, opposite and silent signals","[stereo-effects]") {
    auto d=createDevice("imager");
    REQUIRE(d->params.size()==7);
    MidiBuffer midi;
    for (float sign:{1.f,-1.f}) {
        auto a=stereoTone(8000,437,sign),dry=a;
        d->prepare(48000,8000);
        d->process(a,midi);
        CHECK(a.data==dry.data);
        CHECK(stereoReading(*d,0)==Catch::Approx(sign));
        CHECK(stereoReading(*d,sign>0?1:2)>.1f);
        CHECK(stereoReading(*d,sign>0?2:1)<.0001f);
        float vertical=0,horizontal=0;
        for(int i=0;i<96;++i) {
            horizontal+=std::abs(stereoReading(*d,4+i*2));
            vertical+=std::abs(stereoReading(*d,5+i*2));
        }
        CHECK((sign>0?vertical:horizontal)>1);
        CHECK((sign>0?horizontal:vertical)==0);
    }
    d->prepare(48000,64);
    CHECK(stereoReading(*d,0)==0);
    CHECK(stereoReading(*d,-1)==0);
    CHECK(stereoReading(*d,999)==0);
}

TEST_CASE("Imager centers bass and adds stereo spread without altering the mono fold-down","[stereo-effects]") {
    auto d=createDevice("imager");
    MidiBuffer midi;
    d->set("bass",200);
    auto low=stereoTone(12000,30,-1),high=stereoTone(12000,2000,-1);
    d->prepare(48000,12000);
    d->process(low,midi);
    CHECK(stereoPeak(low)<.015f);
    d->process(high,midi);
    CHECK(stereoPeak(high)>.48f);
    auto mono=stereoTone(4096,950,1),original=mono;
    d->set("spread",1);
    d->set("width",1.5f);
    d->process(mono,midi);
    CHECK(stereoReading(*d,2)>.1f);
    float error=0;
    for (int i=0;i<mono.frames;++i)
        error=std::max(error,std::abs(.5f*(mono.ch(0)[i]+mono.ch(1)[i])-original.ch(0)[i]));
    CHECK(error<1.e-6f);
    d->set("width",0);
    d->process(mono,midi);
    CHECK(std::equal(mono.ch(0),mono.ch(0)+mono.frames,mono.ch(1)));
}

TEST_CASE("Stereo audition modes isolate mid, side and swapped channels","[stereo-effects]") {
    auto d=createDevice("imager");
    MidiBuffer midi;
    d->prepare(48000,64);
    for(int mode=1;mode<=3;++mode) {
        d->set("listen",float(mode));
        AudioBuffer a(2,64);
        a.ch(0)[0]=.75f;
        a.ch(1)[0]=.25f;
        d->process(a,midi);
        CHECK(a.ch(0)[0]==(mode==1?.5f:.25f));
        CHECK(a.ch(1)[0]==(mode==1?.5f:mode==2?.25f:.75f));
    }
}

TEST_CASE("Auto Pan has complementary power, tremolo and a live phase readout","[stereo-effects]") {
    auto d=createDevice("autopan");
    REQUIRE(d->params.size()==8);
    MidiBuffer midi;
    d->prepare(48000,12000);
    d->set("depth",1);
    AudioBuffer a(2,12000);
    std::fill(a.data.begin(),a.data.end(),1);
    d->process(a,midi);
    CHECK(stereoReading(*d,0)==Catch::Approx(.25));
    CHECK(stereoReading(*d,1)<.001f);
    CHECK(stereoReading(*d,2)>1.41f);
    float error=0;
    for (int i=0;i<a.frames;++i)
        error=std::max(error,std::abs(a.ch(0)[i]*a.ch(0)[i]+a.ch(1)[i]*a.ch(1)[i]-2));
    CHECK(error<2.e-6f);
    d->set("phase",0);
    std::fill(a.data.begin(),a.data.end(),1);
    d->process(a,midi);
    CHECK(std::equal(a.ch(0),a.ch(0)+a.frames,a.ch(1)));
    CHECK(a.ch(0)[0]<.001f);
    CHECK(a.ch(0)[11999]>.99f);
}

TEST_CASE("Stereo processors preserve dry paths and render consistently across callback sizes","[stereo-effects]") {
    for (auto type:{"imager","autopan"}) {
        auto d=createDevice(type);
        MidiBuffer midi;
        CHECK(d->latency()==0);
        for (auto& p:d->params) d->set(p.id,p.maxV);
        d->set("balance",-.4f);
        d->set("phase",117);
        d->set("offset",-40);
        d->set("shape",.4f);
        auto original=stereoTone(4096,310,.3f),whole=original;
        d->prepare(48000,4096);
        const int before=rtGuardHits().load();
        {RtScope scope;d->process(whole,midi);}
        CHECK(rtGuardHits().load()==before);
        CHECK(whole.data!=original.data);
        d->prepare(48000,137);
        for(int start=0;start<4096;start+=137) {
            AudioBuffer part(2,std::min(137,4096-start));
            for(int c=0;c<2;++c) std::copy_n(original.ch(c)+start,part.frames,part.ch(c));
            d->process(part,midi);
            for(int c=0;c<2;++c)
                REQUIRE(std::equal(part.ch(c),part.ch(c)+part.frames,whole.ch(c)+start));
        }
        auto canvas=makeSoftwareCanvas(380,190);
        canvas->begin();
        drawEffectGraph(*canvas,{0,0,145,58},*d,{245,140,46});
        drawEffectGraph(*canvas,{0,60,360,128},*d,{245,140,46});
        canvas->end();
        CHECK(softwarePixels(*canvas)!=nullptr);
        d->set("mix",0);
        auto dry=original;
        d->process(dry,midi);
        CHECK(dry.data==original.data);
        d->set("mix",1);
        d->bypass=true;
        d->process(dry,midi);
        CHECK(dry.data==original.data);
    }
}
