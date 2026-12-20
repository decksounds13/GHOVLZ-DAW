#include "dsp/LayerRack.h"
#include "dsp/Devices.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>

using namespace ghovlz;
namespace {
void fillSignal(AudioBuffer& audio,float level=.25f) {
    std::fill(audio.data.begin(),audio.data.end(),level);
}
float energy(const AudioBuffer& signal,int channel) {
    float sum=0;
    for(int i=0;i<signal.frames;++i) sum+=std::abs(signal.ch(channel)[i]);
    return sum;
}
}

TEST_CASE("Parallel rack lanes feed independent serial stages, balance and sum","[layers31]") {
    RackLayout layout;
    layout.layers={{1,"Dry",{}},{2,"Return",{{3,"utility"},{4,"utility"}}}};
    auto d=makeLayerRack("effectrack",layout);
    REQUIRE(d);
    REQUIRE(d->params.size()==8+2*8+2*(3+3));
    CHECK(d->params[7].id=="macro8");
    CHECK(d->find("l1.velLow")->steps()==126);
    CHECK(d->find("l2.keyHigh")->steps()==127);
    CHECK(d->find("d3.@bypass")->steps()==1);
    d->set("l1.pan",-1);
    d->set("l2.pan",1);
    d->set("l2.gain",-1);
    d->set("d3.gain",-6);
    d->set("d3.@input",-2);
    d->set("d3.@output",3);
    d->set("d4.gain",-3);
    d->prepare(48000,64);
    AudioBuffer a(2,127);
    MidiBuffer midi;
    fillSignal(a);
    d->process(a,midi);
    CHECK(a.ch(0)[126]==.25f);
    CHECK(std::abs(a.ch(1)[126]-.25f*dbToGain(-9))<1e-6f);
    d->set("l2.solo",1);d->set("d3.@bypass",1);
    fillSignal(a);
    d->process(a,midi);
    CHECK(energy(a,0)==0);
    CHECK(std::abs(a.ch(1)[0]-.25f*dbToGain(-4))<1e-6f);
    d->set("l2.solo",0);d->set("l2.mute",1);
    fillSignal(a);
    d->process(a,midi);
    CHECK(energy(a,1)==0);
    CHECK(a.ch(0)[0]==.25f);
    d->bypass.store(true);
    fillSignal(a);
    d->processMetered(a,midi,48000);
    CHECK(a.ch(1)[0]==.25f);
}

TEST_CASE("Normalized macros allow inverted spans, stepped controls and target automation","[layers31]") {
    RackLayout layout;
    layout.layers={{1,"Gain",{{2,"utility"}}}};
    layout.mappings={{0,"d2.gain",.75f,.25f},{1,"d2.@bypass",0,1},
                    {2,"d2.@input",.5f,1},{7,"d2.@output",1,.5f}};
    auto d=makeLayerRack("effectrack",layout);
    REQUIRE(d);
    d->set("macro1",.75f); // +12 to -12, yielding -6 dB
    d->set("macro3",0);    // -9 dB input
    d->set("macro8",.5f);  // +4.5 dB output
    d->prepare(48000,64);
    AudioBuffer a(2,64);
    MidiBuffer midi;
    auto render=[&] {
        fillSignal(a);
        d->process(a,midi);
        return a.ch(0)[63];
    };
    CHECK(std::abs(render()-.25f*dbToGain(-10.5f))<1e-6f);
    d->find("macro1")->playback.write(.5f);
    CHECK(std::abs(render()-.25f*dbToGain(-4.5f))<1e-6f);
    d->find("d2.gain")->playback.write(1);
    CHECK(std::abs(render()-.25f*dbToGain(-3.5f))<1e-6f);
    CHECK(d->get("macro1")==.5f);
    CHECK(d->find("d2.gain")->target.load()==0);
    d->set("macro2",.51f);
    CHECK(render()==.25f);
}

TEST_CASE("Rack frequency mappings follow the child knob skew","[layers31]") {
    RackLayout layout;
    layout.layers={{1,"Tone",{{2,"filter"}}}};
    layout.mappings={{3,"d2.cutoff",.2f,.8f}};
    auto d=makeLayerRack("effectrack",layout);
    auto reference=createDevice("filter");
    REQUIRE(d);
    d->set("macro4",.5f);
    auto cutoff=*reference->find("cutoff");
    cutoff.setNorm(.5f);
    reference->set("cutoff",cutoff.value);
    d->prepare(48000,64);
    reference->prepare(48000,64);
    AudioBuffer a(2,64),b(2,64);
    a.ch(0)[0]=b.ch(0)[0]=.5f;
    MidiBuffer midi;
    d->process(a,midi);
    reference->processMetered(b,midi,48000);
    for(int i=0;i<64;++i) CHECK(std::abs(a.ch(0)[i]-b.ch(0)[i])<1e-6f);
}

TEST_CASE("Rack delay compensation aligns summed paths over partial buffers","[layers31]") {
    RackLayout layout;
    layout.layers={{1,"Dry",{}},{2,"Wet",{{3,"limiter"},{4,"limiter"}}}};
    auto d=makeLayerRack("effectrack",layout);
    REQUIRE(d);
    d->set("d3.lookahead",2);
    d->set("d4.lookahead",3);
    d->prepare(48000,63);
    CHECK(d->latency()==240);
    AudioBuffer a(2,275);
    MidiBuffer midi;
    a.ch(0)[7]=.25f;
    d->process(a,midi);
    CHECK(std::abs(a.ch(0)[247]-.5f)<1e-6f);
    CHECK(std::abs(energy(a,0)-.5f)<1e-6f);
    CHECK(energy(a,1)==0);
    d->set("d3.@bypass",1);
    d->prepare(48000,256);
    CHECK(d->latency()==144);
    a.clear();a.ch(0)[7]=.25f;
    d->process(a,midi);
    CHECK(std::abs(a.ch(0)[151]-.5f)<1e-6f);
}

TEST_CASE("Instrument zones copy MIDI, route by key and velocity, and always release held notes","[layers31]") {
    RackLayout layout;
    layout.layers={{1,"Left",{{2,"wavetable"}}},{3,"Right",{{4,"wavetable"}}},{5,"Empty",{}}};
    auto d=makeLayerRack("instrumentrack",layout);
    REQUIRE(d);
    d->set("l1.pan",-1);
    d->set("l3.pan",1);
    d->set("l1.keyHigh",60);
    d->set("l3.keyLow",60);
    d->set("l1.velHigh",96);
    d->set("l3.velLow",96);
    d->set("d2.release",.01f);
    d->set("d4.release",.01f);
    d->prepare(48000,128);
    AudioBuffer a(2,128);
    MidiBuffer midi;
    fillSignal(a);
    d->process(a,midi);
    CHECK(a.ch(0)[0]==.25f);
    CHECK(a.ch(1)[127]==.25f);
    a.clear();midi.add(0,0x90,59,100);
    d->process(a,midi);
    CHECK(energy(a,0)==0);
    CHECK(energy(a,1)==0);
    midi.clear();midi.add(0,0x90,60,96);
    a.clear();
    d->process(a,midi);
    REQUIRE(midi.events.size()==1);
    CHECK(midi.events.front().data2==96);
    CHECK(energy(a,0)>.01f);
    CHECK(energy(a,1)>.01f);
    d->set("l1.keyHigh",55);
    d->set("l3.keyLow",67);
    midi.clear();midi.add(0,0x90,60,0);
    for(int i=0;i<10;++i) {
        a.clear();
        d->process(a,midi);
        midi.clear();
    }
    CHECK(energy(a,0)<.00001f);
    CHECK(energy(a,1)<.00001f);
    d->previewNote(68);
    d->process(a,midi);
    CHECK(energy(a,0)<.00001f);
    CHECK(energy(a,1)>.01f);
    d->allNotesOff();
    a.clear();
    d->process(a,midi);
    CHECK(std::abs(a.ch(1)[127])<.00001f);
}

TEST_CASE("Dry input enters instrument racks once and stays on the same timeline","[layers31]") {
    RackLayout layout;
    layout.layers={{1,"Empty",{}},{2,"Second",{{3,"arc"},{4,"limiter"}}}};
    auto d=makeLayerRack("instrumentrack",layout);
    REQUIRE(d);
    d->set("d4.lookahead",1);
    d->prepare(48000,32);
    AudioBuffer a(2,73);
    MidiBuffer midi;
    a.ch(0)[0]=.125f;
    d->process(a,midi);
    CHECK(d->latency()==48);
    CHECK(std::abs(a.ch(0)[48]-.125f)<1e-6f);
    CHECK(std::abs(energy(a,0)-.125f)<1e-6f);
}

TEST_CASE("Block-based voices start on the MIDI timestamp inside each rack layer","[layers31]") {
    RackLayout layout;
    layout.layers={{1,"Keys",{{2,"wavetable"}}},{3,"Kick",{{4,"drumrack"}}}};
    auto d=makeLayerRack("instrumentrack",layout);
    REQUIRE(d);
    d->set("l1.pan",-1);
    d->set("l3.pan",1);
    d->prepare(48000,128);
    AudioBuffer a(2,128);
    MidiBuffer midi;
    midi.add(101,0x80,36,0);
    midi.add(61,0x90,36,100);
    const auto hits=rtGuardHits().load();
    {RtScope scope;d->process(a,midi);}
    CHECK(rtGuardHits().load()==hits);
    for(int ch=0;ch<2;++ch) {
        CHECK(std::all_of(a.ch(ch),a.ch(ch)+61,[](float x){return x==0;}));
        CHECK(energy(a,ch)>.01f);
    }
    CHECK(midi.events.front().sample==101);
}

TEST_CASE("Tempo reaches synced stage delays, with no heap work in the audio callback","[layers31]") {
    RackLayout layout;
    layout.layers={{1,"Echo",{{2,"delay"}}}};
    auto d=makeLayerRack("effectrack",layout);
    REQUIRE(d);
    d->set("d2.timeMs",125);
    d->set("d2.sync",1);
    d->set("d2.mix",1);
    d->set("d2.feedback",0);
    d->prepare(48000,128);
    setRackTempo(*d,240);
    AudioBuffer a(2,3072);
    MidiBuffer midi;
    a.ch(0)[0]=1;
    const auto before=d->workingBytes();
    const int hits=rtGuardHits().load();
    {RtScope scope;d->process(a,midi);}
    CHECK(rtGuardHits().load()==hits);
    CHECK(d->workingBytes()==before);
    CHECK(a.ch(0)[3000]==1);
    CHECK(energy(a,0)==1);
}

TEST_CASE("Rack callbacks keep independent buffers and reject overload without allocating","[layers31]") {
    RackLayout layout;
    layout.layers={{1,"A",{{2,"arc"},{3,"eq"}}},{4,"B",{{5,"beatbox"},{6,"limiter"}}}};
    layout.mappings={{2,"d2.cut1",1,0},{4,"d6.lookahead",0,1}};
    auto d=makeLayerRack("instrumentrack",layout);
    REQUIRE(d);
    d->prepare(48000,256);
    AudioBuffer a(2,256);
    MidiBuffer notes,overflow;
    notes.add(0,0x90,36,110);
    for(int i=0;i<4096;++i) overflow.add(0,0x90,48,90);
    const auto bytes=d->workingBytes();
    const auto hits=rtGuardHits().load();
    auto* macro=d->find("macro5");
    auto* phase=d->find("d3.phase");
    {
        RtScope scope;
        d->process(a,notes);
        macro->playback.write(.8f);
        phase->playback.write(1);
        d->process(a,overflow);
        d->allNotesOff();
        a.resize(2,47);
        d->process(a,notes);
    }
    CHECK(rtGuardHits().load()==hits);
    CHECK(d->workingBytes()==bytes);
    CHECK(d->latency()==768);
    CHECK(overflow.events.size()==4096);
}
