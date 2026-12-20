#include "engine/Transcribe.h"
#include "engine/StemSplit.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
using namespace ghovlz;

namespace {
constexpr float tau=6.28318530718f;
using V=DrumVoice;
struct Beat {
    int rate;
    std::vector<float> pcm;
    explicit Beat(int r):rate(r),pcm(size_t(rate)*2) {}
    void drum(double time,V v,float volume) {
        unsigned seed=72391;
        float previous=0;
        for(int j=int(time*rate);j<rate;++j) {
            const float t=float(j-int(time*rate))/rate;
            seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
            const float noise=float(seed>>8)/8388608.f-1.f;
            float value{};
            switch(v) {
                case V::Kick:
                    value=std::sin(tau*(52*t+1.2f*(1-std::exp(-57*t))))*std::exp(-21*t);
                    break;
                case V::Snare:
                    value=(noise+.65f*std::sin(tau*186*t))*std::exp(-27*t);
                    break;
                case V::Rack: case V::Floor:
                    value=std::sin(tau*(v==V::Rack?162:104)*t)*std::exp(-15*t);
                    break;
                default:
                    value=(noise-previous)*std::exp(-(v==V::ClosedHat?85.f:v==V::OpenHat?18.f:6.f)*t);
                    break;
            }
            // Opposite polarity forces the analysis to handle stereo energy.
            pcm[2*j]+=volume*value;
            pcm[2*j+1]-=volume*value;
            previous=noise;
        }
    }
    void tone(float hz,float gain) {
        for(int j=0;j<rate;++j) {
            float x=gain*std::sin(tau*hz*j/rate);
            pcm[2*j]+=x;
            pcm[2*j+1]+=x;
        }
    }
};
}

TEST_CASE("Stereo drum pass recovers fast kicks, overlapping hats and a snare above music","[transcribe][drums]") {
    for(int rate:{44100,48000}) {
        Beat b(rate);
        b.tone(330,.09f);
        b.tone(73,.055f);
        b.drum(0,V::Kick,.74f);
        b.drum(0,V::ClosedHat,.18f);
        b.drum(.08,V::Kick,.52f);
        b.drum(.25,V::Snare,.48f);
        b.drum(.50,V::ClosedHat,.19f);
        b.drum(.72,V::Kick,.35f);
        const AnalysisAudio audio{b.pcm,2,rate,120};
        for(const auto& map:{halpernMap,massive2Map,gmMap}) {
            auto notes=analyzeDrums(audio,map);
            CAPTURE(rate,map[0],notes.size());
            for(auto& n:notes) {
                CAPTURE(n.pitch,n.startQ);
                CHECK(n.lengthQ>0);
                CHECK(n.velocity>0);
                CHECK(n.velocity<=1);
                CHECK(n.startQ+n.lengthQ<=2.00001);
            }
            auto find=[&](V voice,double at) {
                auto it=std::find_if(notes.begin(),notes.end(),[&](const auto& n) {
                    return n.pitch==map[int(voice)] && std::abs(n.startQ-at*2)<.042;
                });
                CAPTURE(map[int(voice)],at);
                REQUIRE(it!=notes.end());
                return it->velocity;
            };
            float first=find(V::Kick,0);
            float second=find(V::Kick,.08);
            float third=find(V::Kick,.72);
            CHECK(second<first);
            CHECK(third<first);
            find(V::ClosedHat,0);
            find(V::ClosedHat,.50);
            find(V::Snare,.25);
            CHECK(notes.size()==6);
        }
    }
}

TEST_CASE("Steady bass and pitched audio do not produce a drum pattern","[transcribe][drums]") {
    Beat b(48000);
    std::atomic<float> progress{};
    std::atomic<bool> stopped{};
    AnalysisAudio a{b.pcm,2,b.rate,95,.5f,&stopped,&progress};
    CHECK(analyzeDrums(a,halpernMap).empty());
    CHECK(progress.load()==1);
    b.tone(61,.4f);
    b.tone(220,.3f);
    b.tone(1100,.07f);
    CHECK(analyzeDrums(a,halpernMap).empty());
    b.drum(.5,V::Snare,.6f);
    stopped=true;
    CHECK(analyzeDrums(a,halpernMap).empty());
}

namespace {
struct Groove {
    static constexpr int sr=44100;
    static constexpr double bpm=142;
    std::vector<float> mix=std::vector<float>(sr*4*2);
    std::vector<Note> truth;
    // Two bars, syncopation and double kicks over a picked bass and
    // overlapping, wide distorted guitar chords. Independent hit dynamics.
    Groove() {
        unsigned rng=12345678;
        auto noise=[&] {
            rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;
            return float(rng>>8)/8388608-1;
        };
        auto beat=[](int step) {return .1+step*15./bpm;};
        auto add=[&](int step,V voice,float amp) {
            const double start=beat(step);
            truth.push_back({start*bpm/60.,.1,halpernMap[int(voice)],amp});
            float prev=0;
            for(int j=0;j<sr/3;++j) {
                const int i=int(start*sr)+j;
                float t=float(j)/sr, n=noise(), hit;
                if(voice==V::Kick)
                    hit=(std::sin(tau*(51*t+1.24f*(1-std::exp(-63*t))))+.12f*n*std::exp(-190*t))*std::exp(-19*t);
                else if(voice==V::Snare)
                    hit=.58f*std::sin(tau*(191*t+.12f*(1-std::exp(-80*t))))*std::exp(-27*t)+
                        (.72f*n+.23f*prev)*std::exp(-25*t);
                else hit=(n-prev)*std::exp(-(voice==V::OpenHat?17.f:88.f)*t);
                prev=n;
                mix[i*2]+=hit*amp;
                mix[i*2+1]+=hit*amp*(voice==V::Kick || voice==V::Snare?1.f:.63f);
            }
        };
        for(int j:{0,3,6,7,8,10,14,16,17,19,22,24,27,30}) add(j,V::Kick,j%2?.36f:.52f);
        for(int j:{4,12,15,20,26,28}) add(j,V::Snare,j==15 || j==26?.22f:.50f);
        for(int j=0;j<32;j+=2) add(j,j==14 || j==30?V::OpenHat:V::ClosedHat,j%4?.14f:.19f);
        const float roots[]={55,65.41f,73.42f,49};
        for(int step:{0,2,5,8,11,13,16,18,20,23,24,26,29,31}) {
            float f=roots[step/8];
            for(int j=0;j<sr/3;++j) {
                int i=int(beat(step)*sr)+j;
                float t=float(j)/sr;
                float x=tau*t*f;
                float bass=(std::sin(x)+.34f*std::sin(2*x)+.18f*std::sin(3*x))*std::exp(-5*t);
                for(int side=0;side<2;++side) {
                    float phase=x*(side?1.003f:.997f);
                    float chord=std::sin(2*phase)+std::sin(3*phase)+std::sin(4*phase);
                    mix[i*2+side]+=(.32f*bass+.19f*std::tanh(2*chord)*std::exp(-4*t))*(1-std::exp(-310*t));
                }
            }
        }
        for(float& s:mix) s=std::tanh(s*1.2f);
    }
    struct Score {
        int hits=0,excess=0,missing=0;
        double error=0;
        double precision() const {return double(hits)/std::max(1,hits+excess);}
        double recall() const {return double(hits)/std::max(1,hits+missing);}
        double meanMs() const {return error/std::max(1,hits);}
    };
    Score score(const std::vector<Note>& notes) const {
        Score s;auto expected=truth;
        for(auto& n:notes) {
            auto it=std::find_if(expected.begin(),expected.end(),[&](auto& ref){
                return n.pitch==ref.pitch && std::abs(n.startQ-ref.startQ)*60/bpm<=.025;
            });
            if(it==expected.end()) ++s.excess;
            else {
                ++s.hits;
                s.error+=std::abs(n.startQ-it->startQ)*60000/bpm;
                expected.erase(it);
            }
        }
        s.missing=int(expected.size());
        return s;
    }
};
}

TEST_CASE("Separated drums improve onset precision and recall in a stereo guitar mix","[transcribe][drums][stems]") {
    Groove g;
    AnalysisAudio a{g.mix,2,g.sr,g.bpm};
    const auto baseline=g.score(analyzeDrums(a,halpernMap));
    auto parts=splitStems(a);
    REQUIRE(parts.pcm[0].size()==g.mix.size());
    std::atomic<float> progress{};
    std::atomic<bool> cancel{};
    AnalysisAudio d{parts.pcm[0],2,g.sr,g.bpm,.5f,&cancel,&progress};
    auto notes=analyzeDrumStem(d,a,halpernMap);
    const auto score=g.score(notes);
    CAPTURE(baseline.precision(),baseline.recall(),baseline.meanMs());
    CAPTURE(score.precision(),score.recall(),score.meanMs());
    CHECK(score.precision()>baseline.precision());
    CHECK(score.recall()>baseline.recall());
    CHECK(score.precision()>.80);
    CHECK(score.recall()>.78);
    CHECK(score.meanMs()<3);
    CHECK(progress.load()==1);
    CHECK(std::is_sorted(notes.begin(),notes.end(),[](auto& a,auto& b){return a.startQ<b.startQ;}));
    for(auto& n:notes) {
        CHECK(n.startQ>=0);
        CHECK(n.lengthQ>0);
        CHECK(n.velocity>0);
        CHECK(n.velocity<=1);
    }
    cancel=true;
    CHECK(analyzeDrumStem(d,a,halpernMap).empty());
    cancel=false;
    a.channels=1;
    CHECK(analyzeDrumStem(d,a,halpernMap).empty());
}

TEST_CASE("A swelling stereo crash shares the kick attack without adding a second note at the peak","[transcribe][drums][stems]") {
    constexpr int rate=44100;
    Beat mix(rate);
    mix.drum(.18,V::Kick,.7f);
    unsigned seed=129876;
    float prev=0;
    for(int j=0;j<rate;++j) {
        const float t=float(j)/rate-.18f;
        seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
        const float x=float(seed>>8)/8388608.f-1.f;
        // Sustained high-frequency wash after the stick attack. The centre
        // and sides share the swell. A quiet midrange tone stays constant.
        const float amp=t<0?0.f:(.18f+.82f*std::clamp(t/.29f,0.f,1.f))*std::exp(-5*std::max(0.f,t-.29f));
        const float value=.16f*amp*(x-prev);
        const float bed=.045f*std::sin(tau*2500*j/rate);
        mix.pcm[2*j]+=value+bed;
        mix.pcm[2*j+1]+=.82f*value-bed;
        prev=x;
    }
    AnalysisAudio a{mix.pcm,2,rate,120.};
    auto separated=splitStems(a);
    AnalysisAudio d{separated.pcm[0],2,rate,120.};
    const auto notes=analyzeDrumStem(d,a,halpernMap);
    int crashes=0,kicks=0;
    for(auto& n:notes) {
        if(n.pitch==halpernMap[int(V::Crash)]) {
            ++crashes;
            CHECK(std::abs(.5*n.startQ-.18)<.04);
        }
        if(n.pitch==halpernMap[int(V::Kick)] && std::abs(.5*n.startQ-.18)<.04) ++kicks;
    }
    CHECK(crashes==1);
    CHECK(kicks==1);
}

