#include "engine/StemSplit.h"
#include "engine/Transcribe.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
using namespace ghovlz;

TEST_CASE("Stem analysis separates ringing cymbals from short hats in mono and stereo","[transcribe][drums][stems]") {
    for(int channels:{1,2}) {
        CAPTURE(channels);
        const int rate=channels==1?44100:48000;
        std::vector<float> pcm(rate*3*channels);
        unsigned seed=242432;
        auto strike=[&](double when,float level,float decay) {
            float last=0;
            for(int j=0;j<rate/2;++j) {
                seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
                const float noise=float(seed>>8)/8388608.f-1.f;
                float v=level*(noise-last)*std::exp(-decay*j/rate);
                last=noise;
                const int index=(int(when*rate)+j)*channels;
                pcm[index]+=v;
                if(channels==2) pcm[index+1]+=v*.73f;
            }
        };
        strike(.12,.44f,4.3f);
        for(double t:{.65,1.05,1.45}) strike(t,.21f,5.1f);
        strike(2.1,.30f,96.f);
        strike(2.45,.31f,18.f);
        AnalysisAudio mix{pcm,channels,rate,120};
        auto stems=splitStems(mix);
        AnalysisAudio drums{stems.pcm[0],channels,rate,120};
        auto notes=analyzeDrumStem(drums,mix,gmMap);
        auto found=[&](DrumVoice v,double at) {
            return std::any_of(notes.begin(),notes.end(),[&](const auto& n){
                return n.pitch==gmMap[int(v)] && std::abs(n.startQ*.5-at)<.030;
            });
        };
        CHECK(found(DrumVoice::Crash,.12));
        for(double t:{.65,1.05,1.45}) {
            CAPTURE(t);
            CHECK(found(DrumVoice::Ride,t));
        }
        CHECK(found(DrumVoice::ClosedHat,2.1));
        CHECK(found(DrumVoice::OpenHat,2.45));
        CHECK(std::count_if(notes.begin(),notes.end(),[](const auto& n) {
            return n.pitch==gmMap[int(DrumVoice::Crash)] || n.pitch==gmMap[int(DrumVoice::Ride)];
        })==4);
    }
}

TEST_CASE("Soft ride strikes over a continuous wash preserve a rest","[transcribe][drums][stems]") {
    constexpr int rate=44100;
    std::vector<float> pcm(rate*4);
    unsigned seed=157932;
    auto noise=[&]{
        seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
        return float(seed>>8)/8388608.f-1.f;
    };
    for(auto& v:pcm) v=.085f*noise();
    for(int k=0;k<12;++k) {
        if(k==6) continue;
        const int start=int((.22+.285*k)*rate);
        for(int j=0;j<rate/2;++j) {
            const float t=float(j)/rate;
            pcm[start+j]+=.18f*noise()*std::exp(-6.f*t);
        }
    }
    AnalysisAudio mix{pcm,1,rate,60};
    auto stems=splitStems(mix);
    auto notes=analyzeDrumStem({stems.pcm[0],1,rate,60},mix,halpernMap);
    int matched=0;
    for(int k=0;k<12;++k) {
        bool found=std::any_of(notes.begin(),notes.end(),[&](const auto& n){
            return n.pitch==halpernMap[int(DrumVoice::Ride)] && std::abs(n.startQ-(.22+.285*k))<.030;
        });
        if(k==6) CHECK_FALSE(found);
        else if(found) ++matched;
    }
    CHECK(matched>=10);
}
TEST_CASE("A continuous bright backing does not hold closed hats open","[transcribe][drums][stems]") {
    constexpr int rate=48000;
    std::vector<float> pcm(rate*2);
    unsigned seed=1234567;
    float last=0;
    for(int i=0;i<int(pcm.size());++i) {
        seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;
        const float noise=float(seed>>8)/8388608.f-1.f;
        float t=float(i)/rate;
        float amp=.045f;
        if(t>=.3f) amp+=.22f*std::exp(-90.f*(t-.3f));
        if(t>=1.1f) amp+=.30f*std::exp(-15.f*(t-1.1f));
        pcm[i]=amp*(noise-last);
        last=noise;
    }
    AnalysisAudio a{pcm,1,rate,60};
    auto stems=splitStems(a);
    auto notes=analyzeDrumStem({stems.pcm[0],1,rate,60},a,gmMap);
    auto has=[&](DrumVoice voice,double t){
        return std::any_of(notes.begin(),notes.end(),[&](const auto& n){
            return n.pitch==gmMap[int(voice)] && std::abs(n.startQ-t)<.03;
        });
    };
    CHECK(has(DrumVoice::ClosedHat,.3));
    CHECK(has(DrumVoice::OpenHat,1.1));
}

