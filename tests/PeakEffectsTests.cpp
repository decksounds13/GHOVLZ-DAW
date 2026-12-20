#include "dsp/Devices.h"
#include "dsp/DelayTime.h"
#include "dsp/PeakShape.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>

using namespace ghovlz;
TEST_CASE("Oversampled clipper has an aligned dry path and a bounded wet ceiling","[peaks]") {
    auto d=createDevice("clipper");
    MidiBuffer midi;
    REQUIRE(d->latency()==8);
    d->prepare(48000,64);
    d->set("drive",0);d->set("ceiling",-6);d->set("knee",0);
    AudioBuffer a(2,512);a.ch(0)[0]=.2f;
    d->process(a,midi);
    CHECK(a.ch(0)[8]==.2f);
    CHECK(a.peak()==.2f);
    d->set("drive",12);
    for(int j=0;j<512;++j) a.ch(0)[j]=std::sin(.15f*j);
    const int hits=rtGuardHits();
    {RtScope guard;d->process(a,midi);}
    CHECK(rtGuardHits()==hits);
    CHECK(a.peak()<=dbToGain(-6)+1.e-6f);
    CHECK(a.peak()>.48f);
    CHECK(effectReading(*d,0)>17);
    d->prepare(48000,64);
    a.clear();a.ch(0)[1]=1;d->set("mix",0);d->process(a,midi);
    CHECK(a.ch(0)[9]==1);
    CHECK(clipSample(-1,1,.4f)==-clipSample(1,1,.4f));
}

TEST_CASE("Bitcrusher quantizes into held steps and honors wet mix and bypass","[peaks]") {
    auto d=createDevice("crusher");MidiBuffer midi;
    d->prepare(48000,64);
    d->set("bits",4);d->set("hold",8);d->set("mix",1);d->set("cutoff",20000);
    AudioBuffer a(1,31);a.ch(0)[0]=.42f;
    d->process(a,midi);
    CHECK(std::abs(a.ch(0)[7]-.375f)<1.e-5f);
    CHECK(std::abs(a.ch(0)[15])<1.e-5f);
    d->set("mix",0);
    auto old=a.data;d->process(a,midi);CHECK(a.data==old);
    d->bypass=true;d->set("mix",1);d->process(a,midi);CHECK(a.data==old);
}

TEST_CASE("Synced delay follows the project tempo, free delay stays in milliseconds","[peaks]") {
    auto d=createDevice("delay");
    MidiBuffer midi;
    d->set("timeMs",375);d->set("mix",1);d->set("feedback",0);
    for(bool sync:{false,true}) {
        d->prepare(48000,128);
        d->set("sync",sync);
        setEffectBpm(*d,90);
        AudioBuffer a(1,25000);a.ch(0)[0]=1;
        d->process(a,midi);
        CHECK(a.ch(0)[sync?24000:18000]==1);
        CHECK(a.ch(0)[sync?18000:24000]==0);
    }
}

TEST_CASE("EQ third band LFO rate follows elapsed samples across buffer sizes","[peaks]") {
    for(int frames:{80,125,250}) {
        auto d=createDevice("eq");d->prepare(48000,frames);
        d->set("lfoRate",2);d->set("lfoDepth",1);
        AudioBuffer buffer(1,frames); MidiBuffer midi;
        for(int sample=0;sample<=6000;sample+=frames) d->process(buffer,midi);
        CHECK(std::abs(effectReading(*d,0)-800.f)<.01f);
        for(int sample=0;sample<12000;sample+=frames) d->process(buffer,midi);
        CHECK(std::abs(effectReading(*d,0)-200.f)<.01f);
    }
}

TEST_CASE("Arpeggiator respects input timestamps, note gates and project BPM","[peaks]") {
    for(int frames:{64,127,1024,24000}) {
        auto d=createDevice("arpeggiator");d->prepare(48000,frames);
        setEffectBpm(*d,90);
        AudioBuffer a(1,frames);MidiBuffer midi;
        std::vector<int> starts,ends;
        for(int pos=0;pos<34000;pos+=frames) {
            midi.clear();
            if(!pos) midi.add(21,0x90,60,112);
            if(pos<=32060 && pos+frames>32060) midi.add(32060-pos,0x80,60,0);
            d->process(a,midi);
            for(auto ev:midi.events) {
                REQUIRE((ev.sample>=0 && ev.sample<frames));
                (ev.isNoteOn()?starts:ends).push_back(pos+ev.sample);
            }
        }
        CHECK(starts==std::vector<int>{21,16021,32021});
        CHECK(ends==std::vector<int>{8021,24021,32060});
        midi.clear(); midi.add(0,0x90,60,120);d->process(a,midi);
        d->allNotesOff();midi.clear();d->process(a,midi);
        CHECK(midi.events.empty());
    }
}
