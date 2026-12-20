#include "dsp/Tuner.h"
#include "dsp/Devices.h"
#include "core/RtGuard.h"
#include "ui/Studio.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
using namespace ghovlz;

TEST_CASE("Tuner is discoverable in the native library and inserts on an audio track","[tuner]") {
    Engine e; e.prepare(48000,128);e.setProject(std::make_shared<Project>(Project::makeEmpty()));
    Studio s(e);s.run(Action::AudioTrack);
    s.libraryFilter=1;s.nativeQuery="Tuner";
    const auto& hits=s.libraryResults();REQUIRE_FALSE(hits.empty());
    const int idx=hits.front();
    REQUIRE(nativeDeviceTypes().at(idx)=="tuner");
    s.run(Action::Insert,idx);
    REQUIRE(s.track(0)->devices.size()==1);
    CHECK(s.track(0)->devices[0].type=="tuner");
}

TEST_CASE("Tuner follows actual guitar and bass frequencies without changing the dry signal","[tuner]") {
    for(int sr:{44100,48000,96000,192000})for(float f:{27.5f,30.8677f,41.2034f,73.416f,82.407f,110.f,146.832f,196.f,246.942f,329.628f,440.f,659.255f,1318.51f}) {
        CAPTURE(sr,f);
        auto d=createDevice("tuner");
        REQUIRE(d->type=="tuner");d->prepare(sr,127);CHECK(d->latency()==0);
        AudioBuffer buf(2,127);MidiBuffer midi;
        for(int off=0;off<sr/5;off+=127) {
            for(int j=0;j<127;++j) {
                double t=6.283185307179586*f*(off+j)/sr;
                float wave=.25f*float(std::sin(t)+.7*std::sin(2*t)+.4*std::sin(3*t));
                buf.ch(0)[j]=wave;buf.ch(1)[j]=-wave;
            }
            const auto orig=buf.data;
            d->processMetered(buf,midi,sr);
            if(buf.data!=orig)FAIL("Tuner modified passthrough samples");
        }
        const auto r=readTuner(*d);
        CAPTURE(r.hz,r.cents);
        REQUIRE(r.midi>=0);
        CHECK(std::abs(1200*std::log2(r.hz/f))<(f>1000?9.f:3.f));
    }
}
TEST_CASE("Tuner handles right-only input, alternate A4, quiet signals, stage mute and release","[tuner]") {
    auto d=createDevice("tuner");d->prepare(48000,128);
    AudioBuffer buf(2,128);MidiBuffer midi;
    int sample=0;
    auto feed=[&](float hz,float gain){
        for(int i=0;i<65;++i){
            for(int k=0;k<128;++k){
                buf.ch(0)[k]=0;
                buf.ch(1)[k]=gain*std::sin(6.283185307179586*sample++*hz/48000.);
            }
            d->processMetered(buf,midi,48000);
        }
        return readTuner(*d);
    };
    CHECK(feed(440,0).midi==-1);
    CHECK(feed(440,1.e-5f).midi==-1);
    auto r=feed(442,.2f);CHECK(r.midi==69);CHECK(r.cents>7);CHECK(r.cents<9);
    d->set("reference",442);CHECK(std::abs(readTuner(*d).cents)<1);
    d->set("mute",1);CHECK(feed(221,.2f).midi==57);CHECK(buf.peak()==0.f);
    d->set("mute",0);CHECK(feed(219,.2f).cents<0);CHECK(buf.peak()>.1f);
    d->bypass=true;CHECK(readTuner(*d).midi==-1);
    d->bypass=false;CHECK(feed(0,0).midi==-1);
    unsigned rng=17;
    for(int n=0;n<100;++n){
        for(auto& x:buf.data){rng=1664525u*rng+1013904223u;x=(float(rng>>8)/16777216.f-.5f)*.1f;}
        d->process(buf,midi);
    }
    CHECK(readTuner(*d).midi==-1);
}
