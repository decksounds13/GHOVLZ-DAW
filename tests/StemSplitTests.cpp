#include "engine/StemSplit.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <numbers>

using namespace ghovlz;
namespace {
constexpr double tau=2*std::numbers::pi;
float sine(double cycles) {return float(std::sin(tau*cycles));}
}

TEST_CASE("Stem analysis preserves stereo, aligns fast attacks and reconstructs both ends","[stems]") {
    for(int rate:{44100,48000,96000}) {
        const int length=rate+97;
        std::vector<float> audio(2*length);
        // Opposite-polarity drums are deliberately absent in a simple mono sum.
        for(int i=0;i<length;++i) {
            const double t=double(i)/rate;
            const float music=.21f*sine(79*t)+.15f*sine(622*t);
            float drum=0;
            for(double start:{.32,.4}) if(t>=start) {
                const double a=t-start;
                drum+=float(.71*sine(52*a+1.2*(1-std::exp(-57*a)))*std::exp(-23*a));
            }
            audio[2*i]=music+drum;
            audio[2*i+1]=music-drum;
        }
        for(int i:{0,rate*7/10,length-1}) {
            audio[2*i]+=.8f; audio[2*i+1]-=.8f;
        }
        std::atomic<float> progress=0;
        const auto result=splitStems({audio,2,rate,120,.5f,nullptr,&progress});
        CAPTURE(rate);
        for(auto& track:result.pcm) REQUIRE(track.size()==audio.size());
        CHECK(progress.load()==1);
        float error=0;
        for(size_t i=0;i<audio.size();++i) {
            float mix=0;
            for(auto& track:result.pcm) mix+=track[i];
            error=std::max(error,std::abs(mix-audio[i]));
        }
        CHECK(error<2e-6f);
        const auto& drums=result.pcm[0];
        for(int i:{0,rate*7/10,length-1}) {
            CAPTURE(i);
            // The backing signal is common to L and R. Measure the
            // impulse in its own side channel, even at a cut boundary.
            CHECK(drums[2*i]>.5f);
            CHECK(drums[2*i+1]<-.5f);
            CHECK((drums[2*i]-drums[2*i+1])*.5f>.76f);
        }
        for(double start:{.32,.4}) {
            double original=0,isolated=0;
            for(int i=int(start*rate);i<int((start+.04)*rate);++i) {
                original+=std::pow(audio[2*i]-audio[2*i+1],2);
                isolated+=std::pow(drums[2*i]-drums[2*i+1],2);
            }
            CAPTURE(start,isolated,original);
            CHECK(isolated>original*.42);
        }
    }
}
TEST_CASE("Sustained backing stays out of drums and bass is isolated from upper partials","[stems]") {
    constexpr int rate=48000;
    std::vector<float> audio(rate);
    for(int i=0;i<rate;++i) audio[i]=.3f*sine(72.*i/rate)+.4f*sine(660.*i/rate);
    const auto result=splitStems({audio,1,rate,112});
    double leakage=0,bassError=0,musicError=0;
    for(int i=rate/8;i<rate*7/8;++i) {
        leakage+=std::pow(result.pcm[0][i],2);
        bassError+=std::pow(result.pcm[1][i]-.3f*sine(72.*i/rate),2);
        musicError+=std::pow(result.pcm[2][i]-.4f*sine(660.*i/rate),2);
    }
    const double rms=std::sqrt(leakage/(rate*.75));
    CAPTURE(rms);
    CHECK(rms<.018);
    CHECK(std::sqrt(bassError/(rate*.75))<.021);
    CHECK(std::sqrt(musicError/(rate*.75))<.021);
}
TEST_CASE("Stem analysis handles silence, sub-window material, invalid inputs and cancellation","[stems]") {
    std::vector<float> mono(47);
    auto silent=splitStems({mono,1,44100,120});
    for(auto& stem:silent.pcm) CHECK(stem==mono);
    mono[18]=1;
    auto click=splitStems({mono,1,48000,90});
    CHECK(click.pcm[0][18]>.99f);
    std::atomic<bool> cancel=true;
    CHECK(splitStems({mono,1,44100,90,.5f,&cancel}).pcm[0].empty());
    CHECK(splitStems({mono,2,44100,90}).pcm[0].empty());
    CHECK(splitStems({mono,0,44100,90}).pcm[0].empty());
    CHECK(splitStems({mono,1,1,90}).pcm[0].empty());
}
