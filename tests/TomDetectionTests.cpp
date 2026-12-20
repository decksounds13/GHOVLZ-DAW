#include "engine/StemSplit.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>

using namespace ghovlz;

TEST_CASE("Drum stem keeps rack and floor resonances at mapped pitches","[transcribe][drums][stems]") {
    for(int rate:{22050,44100,48000}) {
        std::vector<float> pcm(rate*2);
        // A drum head drops slightly in pitch, with a short higher mode.
        auto strike=[&](double at,float hz) {
            for(int j=0;j<rate/4;++j) {
                float t=float(j)/rate;
                float phase=6.2831853f*(hz*t+.34f*(1-std::exp(-48*t)));
                pcm[int(rate*at)+j]+=.6f*std::sin(phase)*std::exp(-15*t)+
                    .08f*std::sin(1.61f*phase)*std::exp(-28*t);
            }
        };
        strike(.15,163);
        strike(.55,102);
        strike(.95,163);
        strike(1.08,102);
        AnalysisAudio mix{pcm,1,rate,120};
        auto stems=splitStems(mix);
        auto map=gmMap;
        map[int(DrumVoice::Rack)]=55;
        map[int(DrumVoice::Floor)]=56;
        auto notes=analyzeDrumStem({stems.pcm[0],1,rate,120},mix,map);
        auto check=[&](double at,int key) {
            CAPTURE(rate,at,key);
            CHECK(std::count_if(notes.begin(),notes.end(),[&](const Note& note) {
                return note.pitch==key && std::abs(note.startQ-2*at)<.055;
            })==1);
        };
        check(.15,55);
        check(.55,56);
        check(.95,55);
        check(1.08,56);
        CHECK(std::none_of(notes.begin(),notes.end(),[&](const Note& n){
            return n.pitch==map[int(DrumVoice::Kick)] || n.pitch==map[int(DrumVoice::Snare)];
        }));
    }
}

TEST_CASE("A held bass note and repeated kick sweeps do not turn into toms","[transcribe][drums][stems]") {
    constexpr int rate=44100;
    std::vector<float> pcm(rate*2);
    for(int j=0;j<int(pcm.size());++j) {
        float t=float(j)/rate;
        float age=std::fmod(t,.125f);
        pcm[j]=.12f*std::sin(6.2831853f*110*t)+
            .7f*std::sin(6.2831853f*(49*age+1.5f*(1-std::exp(-54*age))))*std::exp(-23*age);
    }
    AnalysisAudio mix{pcm,1,rate,120};
    auto stems=splitStems(mix);
    auto notes=analyzeDrumStem({stems.pcm[0],1,rate,120},mix,halpernMap);
    CHECK(std::none_of(notes.begin(),notes.end(),[](const Note& n){
        return n.pitch==halpernMap[int(DrumVoice::Rack)] || n.pitch==halpernMap[int(DrumVoice::Floor)];
    }));
}

TEST_CASE("A damped floor tom flam retains both attacks beside a bright snare","[transcribe][drums][stems]") {
    constexpr int rate=44100;
    std::vector<float> pcm(rate);
    unsigned int seed=72;
    auto play=[&](double at,bool snare,float level) {
        for(int j=0;j<rate/4;++j) {
            seed=1664525u*seed+1013904223u;
            const float noise=float(seed>>8)/8388608.f-1.f;
            const float t=float(j)/rate;
            const float phase=6.2831853f*t;
            float sample=snare?
                (.6f*std::sin(190*phase)+.28f*noise)*std::exp(-23*t):
                .55f*std::sin(112*phase)*std::exp(-11*t)+
                .23f*std::sin(176*phase)*std::exp(-28*t)+
                .22f*std::sin(520*phase)*std::exp(-52*t)+
                .25f*noise*std::exp(-135*t);
            pcm[int(at*rate)+j]+=level*sample;
        }
    };
    play(.12,true,1);
    play(.54,false,1);
    play(.59,false,.7f);
    AnalysisAudio mix{pcm,1,rate,60};
    auto stems=splitStems(mix);
    auto notes=analyzeDrumStem({stems.pcm[0],1,rate,60},mix,gmMap);
    std::vector<double> times;
    for(auto& n:notes)
        if(n.pitch==gmMap[int(DrumVoice::Floor)] || n.pitch==gmMap[int(DrumVoice::Rack)])
            times.push_back(n.startQ);
    CAPTURE(times);
    REQUIRE(times.size()==2);
    CHECK(std::abs(times[0]-.54)<.020);
    CHECK(std::abs(times[1]-.59)<.020);
}

