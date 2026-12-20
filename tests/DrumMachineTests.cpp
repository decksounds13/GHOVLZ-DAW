#include "dsp/Devices.h"
#include "dsp/Presets.h"
#include "engine/Transcribe.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>

using namespace ghovlz;
namespace {
void loadKit(Device& d,int index) {
    const auto& patch=factoryPresets("beatbox").at(index);
    for(const auto& [name,value]:patch.params) d.set(name,value);
}
float energy(const AudioBuffer& block) {
    float sum=0;
    for(float s:block.data) sum+=s*s;
    return sum;
}
}
TEST_CASE("Drum Machine produces distinct dynamic kits and respects MIDI offsets without allocating","[beatbox]") {
    REQUIRE(factoryPresets("beatbox").size()>=6);
    auto d=createDevice("beatbox");
    REQUIRE(d->type=="beatbox");
    AudioBuffer audio(2,2048);
    MidiBuffer events;
    std::vector<std::vector<float>> kicks;
    for(int kit=0;kit<6;++kit) {
        loadKit(*d,kit);
        CHECK(matchingPreset(*d)==kit);
        for(int pad=0;pad<8;++pad) {
            CAPTURE(kit,pad);
            d->prepare(48000,2048);
            audio.clear();
            events.add(61,0x99,gmMap[pad],125);
            events.add(62,0x89,gmMap[pad],0);
            int before=rtGuardHits().load();
            {RtScope scope;d->process(audio,events);}
            CHECK(rtGuardHits().load()==before);
            CHECK(events.events.empty());
            CHECK(std::all_of(audio.ch(0),audio.ch(0)+61,[](float f){return f==0;}));
            CHECK(std::abs(audio.ch(0)[61])+std::abs(audio.ch(0)[62])>0);
            CHECK(std::isfinite(energy(audio)));
            CHECK(audio.peak()<1);
            CHECK(audio.peak()>.015f);
            CHECK(drumPadLevel(*d,pad)>.9f);
            if(!pad) {
                for(const auto& old:kicks) CHECK(old!=audio.data);
                kicks.push_back(audio.data);
            }
            const auto loud=energy(audio);
            d->prepare(48000,2048);
            audio.clear();events.add(61,0x90,gmMap[pad],56);d->process(audio,events);
            CHECK(energy(audio)<loud*.4f);
        }
    }
}

TEST_CASE("Mapped pads trigger the right sound on all layouts, preview rings and panic silences","[beatbox]") {
    auto d=createDevice("beatbox");
    loadKit(*d,5);
    AudioBuffer audio(2,256);
    MidiBuffer events;
    for(auto& layout:drumMaps) {
        for(int j=0;j<8;++j) d->set("note"+std::to_string(j),float(layout[j]));
        CHECK(matchingPreset(*d)==5);
        for(int j=0;j<8;++j) {
            d->prepare(44100,256);
            audio.clear();
            events.add(0,0x90,layout[j],111);
            d->process(audio,events);
            for(int k=0;k<8;++k) CHECK((drumPadLevel(*d,k)>0)==(j==k));
            CHECK(audio.peak()>0);
        }
        d->allNotesOff();audio.clear();d->process(audio,events);CHECK(audio.peak()==0);
        d->previewNote(layout[0]);d->previewNote(layout[3]);d->previewNote(-1);
        d->process(audio,events);
        CHECK(drumPadLevel(*d,0)>0);
        CHECK(drumPadLevel(*d,3)>0);
        CHECK(audio.peak()>.01f);
    }
}
TEST_CASE("A silent closed hat chokes a ringing open hat and other voices remain audible","[beatbox]") {
    auto d=createDevice("beatbox");d->prepare(48000,2048);
    d->set("gain2",0);
    AudioBuffer audio(1,2048);
    MidiBuffer events;
    events.add(0,0x90,gmMap[3],125);d->process(audio,events);
    audio.clear();d->process(audio,events);CHECK(energy(audio)>.001f);
    audio.clear();events.add(0,0x90,gmMap[2],106);d->process(audio,events);
    audio.clear();d->process(audio,events);CHECK(audio.peak()==0);
    events.add(0,0x90,gmMap[1],110);d->process(audio,events);CHECK(audio.peak()>.01f);
}
