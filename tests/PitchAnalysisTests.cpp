#include "engine/Transcribe.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <cmath>
#include <numbers>
#include <random>

using namespace ghovlz;
namespace {
float tone(double hz,double time) {
    return float(std::sin(2*std::numbers::pi*hz*time));
}
}

TEST_CASE("Full mix pitch pass separates bass from a changing anti-phase lead at song tempo","[pitch][transcribe]") {
    for(const int rate:{44100,48000,96000}) {
        CAPTURE(rate);
        std::vector<float> music(2*rate);
        for(int i=0;i<rate;++i) {
            const double t=double(i)/rate;
            float bass=.35f*tone(82.407,t);
            float lead=t<.125?0.f:t<.5?.17f*tone(440,t):t<.875?.42f*tone(523.251,t):0.f;
            const auto sinceBeat=std::fmod(t,.25);
            const float kick=float(.43*std::exp(-sinceBeat*55)*tone(120-600*sinceBeat,sinceBeat));
            music[2*i]=bass+lead+kick;
            music[2*i+1]=bass-lead+kick;
        }
        std::atomic<float> progress{0};
        auto result=analyzePitches({music,2,rate,96,.5f,nullptr,&progress});
        CHECK(progress.load()==1.f);
        REQUIRE(result.bass.size()==1);
        CHECK(result.bass.front().pitch==40);
        CHECK(result.bass.front().startQ<.05);
        CHECK(result.bass.front().lengthQ==Catch::Approx(1.6).margin(.08));
        REQUIRE(result.melody.size()==2);
        const auto& a=result.melody[0];
        const auto& b=result.melody[1];
        CHECK(a.pitch==69);
        CHECK(b.pitch==72);
        CHECK(a.startQ==Catch::Approx(.2).margin(.07));
        CHECK(a.lengthQ==Catch::Approx(.6).margin(.09));
        CHECK(b.startQ==Catch::Approx(.8).margin(.07));
        CHECK(b.lengthQ==Catch::Approx(.6).margin(.09));
        CHECK(b.startQ>=a.startQ+a.lengthQ-1e-9);
        CHECK(a.velocity>0);
        CHECK(a.velocity<b.velocity);
        CHECK(b.velocity<=1);
    }
}

TEST_CASE("A mono bass with strong overtones stays one voice, and a rest retriggers it","[pitch][transcribe]") {
    constexpr int rate=16000;
    std::vector<float> music(rate);
    for(int i=0;i<rate;++i) {
        const double t=double(i)/rate;
        if(t<.4 || t>=.6)
            music[i]=.45f*tone(110,t)+.22f*tone(220,t)+.1f*tone(330,t);
    }
    auto result=analyzePitches({music,1,rate,120});
    REQUIRE(result.bass.size()==2);
    for(auto note:result.bass) {
        CHECK(note.pitch==45);
        CHECK(note.lengthQ==Catch::Approx(.8).margin(.09));
    }
    CHECK(result.bass[1].startQ==Catch::Approx(1.2).margin(.08));
    CHECK(result.melody.empty());
}

TEST_CASE("Silence, short drum bursts, wrong formats and cancellation create no pitched notes","[pitch][transcribe]") {
    constexpr int rate=48000;
    std::vector<float> music(rate);
    std::mt19937 gen(404);
    for(int i=0;i<rate;++i) if(i%(rate/4)<rate/50)
        music[i]=float(gen())/float(gen.max())-.5f;
    auto empty=[](const AnalysisAudio& input) {
        auto result=analyzePitches(input);
        CHECK(result.bass.empty());
        CHECK(result.melody.empty());
    };
    empty({music,1,rate,100});
    empty({music,0,rate,100});
    empty({music,1,0,100});
    empty({music,1,rate,0});
    empty({{},1,rate,120});
    std::atomic<bool> cancel{true};
    for(int i=0;i<rate;++i) music[i]=tone(440,double(i)/rate);
    empty({music,1,rate,120,.5f,&cancel});
}
