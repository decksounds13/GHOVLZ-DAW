#include "dsp/Devices.h"
#include "dsp/Distortion.h"
#include "dsp/Presets.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <array>
#include <cmath>

using namespace ghovlz;
namespace {
AudioBuffer signal(int n) {
    AudioBuffer a(2,n);
    for (int i=0; i<n; ++i) {
        a.ch(0)[i] = .32f*std::sin(i*.07f) + .16f*std::cos(i*.42f);
        a.ch(1)[i] = .25f*std::cos(i*.16f);
    }
    return a;
}
}

TEST_CASE("Single routing preserves the original saturator sample for sample","[drive]") {
    auto d = createDevice("saturator");
    REQUIRE(d->params.size()==25);
    REQUIRE(d->params[0].id=="drive");
    REQUIRE(d->params[1].id=="tone");
    REQUIRE(d->params[2].id=="mix");
    REQUIRE(d->params[3].id=="output");
    d->set("drive",9); d->set("tone",.45f); d->set("mix",.6f); d->set("output",-2);
    d->prepare(48000,512);
    auto a=signal(512), original=a;
    MidiBuffer midi;
    d->process(a,midi);
    const float gain=dbToGain(9), pole=std::exp(-2.f*3.14159265359f*1200.f/48000.f);
    for(int c=0;c<2;++c) {
        float lp=0;
        for(int i=0;i<512;++i) {
            float dry=original.ch(c)[i], wet=std::tanh(dry*gain)/std::tanh(gain);
            lp+=(1-pole)*(wet-lp);
            const float expected=(dry*(1.f-.6f)+(wet+.45f*(lp-wet))*.6f)*dbToGain(-2);
            REQUIRE(a.ch(c)[i]==Catch::Approx(expected).margin(1e-6));
        }
    }
}

TEST_CASE("Drive routes preserve dry and disabled paths and maintain history across buffers", "[drive]") {
    MidiBuffer midi;
    for (int mode=1;mode<=4;++mode) {
        CAPTURE(mode);
        auto d=createDevice("saturator");
        d->set("routing",float(mode));
        d->prepare(48000,512);
        auto block=signal(512);
        const auto dry=block;
        const int before=rtGuardHits().load();
        { RtScope scope; d->process(block,midi); }
        REQUIRE(rtGuardHits().load()==before);
        REQUIRE(block.data!=dry.data);
        d->prepare(48000,128);
        for (int offset=0;offset<512;offset+=128) {
            AudioBuffer piece(2,128);
            for(int c=0;c<2;++c) std::copy_n(dry.ch(c)+offset,128,piece.ch(c));
            d->process(piece,midi);
            for(int c=0;c<2;++c)
                REQUIRE(std::equal(piece.ch(c),piece.ch(c)+128,block.ch(c)+offset));
        }
        d->set("mix",0);
        block=dry;
        d->process(block,midi);
        CHECK(block.data==dry.data);
        d->set("mix",1);
        for (auto* key:{"s1on","s2on","s3on"}) d->set(key,0);
        d->process(block,midi);
        CHECK(block.data==dry.data);
    }
}

TEST_CASE("Each shaper is bounded, silent at rest and available in multi-stage presets", "[drive]") {
    std::array<bool,5> seen{};
    for(const auto& preset:factoryPresets("saturator")) seen.at(int(preset.params.at("routing")))=true;
    for(bool found:seen) REQUIRE(found);
    for(int shape=0;shape<6;++shape) {
        for(float bias : {-1.f,-.35f,0.f,.6f,1.f}) {
            REQUIRE(distortionTransfer(shape,0,63,bias)==0);
            for(int i=-100;i<=100;++i)
                REQUIRE(std::abs(distortionTransfer(shape,.02f*i,63,bias))<=2.00001f);
        }
        auto d=createDevice("saturator");
        d->set("routing",1);
        for (int j=1;j<=3;++j) {
            auto key="s"+std::to_string(j);
            d->set(key+"shape",float(shape)); d->set(key+"bias",.8f); d->set(key+"drive",36);
        }
        d->prepare(44100,256);
        MidiBuffer midi;
        AudioBuffer block(1,256);
        d->process(block,midi);
        REQUIRE(block.peak()==0);
        block=signal(256);
        d->process(block,midi);
        for (float x:block.data) REQUIRE(std::isfinite(x));
    }
}

TEST_CASE("ARC forwards appended drive controls to its internal saturator", "[drive]") {
    auto arc=createDevice("arc");
    auto* d=arc->internalFx(0);
    REQUIRE(d);
    REQUIRE(arc->params.size()==83+distortionParameterCount+6+3*6);
    CHECK(arc->params.at(83+distortionParameterCount).id=="fx1style");
    CHECK(arc->params.at(84+distortionParameterCount).id=="pressureCut");
    for(int i=0;i<distortionParameterCount;++i)
        REQUIRE(arc->params.at(83+i).id=="fx0"+d->params.at(4+i).id);
    arc->set("fx0on",1);
    arc->set("fx0routing",3);
    arc->set("fx0s2shape",5);
    arc->set("fx0s2drive",11);
    arc->prepare(48000,256);
    MidiBuffer midi;
    AudioBuffer block(2,256);
    arc->process(block,midi);
    CHECK(d->get("routing")==3);
    CHECK(d->get("s2shape")==5);
    CHECK(d->get("s2drive")==11);
}
