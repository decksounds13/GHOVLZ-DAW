#include "dsp/Arc.h"
#include "dsp/Presets.h"
#include "ui/ArcEditor.h"
#include "ui/Paint.h"
#include <catch2/catch_test_macros.hpp>
#include <set>
#include <algorithm>
using namespace ghovlz;

namespace {
auto cleanVoice() {
    auto d=createArc();
    for(const auto& [k,v]:arcPresets().back().params) d->set(k,v);
    d->set("osc1wave",3); d->set("osc1level",.95f); d->set("ampA",.5f);
    d->set("mode",1); d->set("legato",1);
    d->set("pitchTime",100); d->set("pitchCurve",0);
    return d;
}
int cycles(const AudioBuffer& b,int from,int end) {
    int count=0;
    auto* x=b.ch(0);
    for(int i=std::max(from,1);i<end;++i) count+=x[i]>0 && x[i-1]<=0;
    return count;
}
}

TEST_CASE("Modern ARC sounds have genre tags and resolve through the preset browser","[arc27]") {
    DeviceSearch search;
    auto matches=[&](const std::string& text){
        std::set<std::string> out;
        for(const auto& p:presetLibrary())
            if(search.matches(p.item,"#arc "+text)) out.insert(p.item.name);
        return out;
    };
    CHECK(matches("#modern").size()==48);
    CHECK(matches("wavetable wobble").contains("Hollow Wobble"));
    CHECK(matches("#modern #808").size()==8);
    CHECK(matches("#modern #rave").size()==8);
    CHECK(matches("#vintage #modern").empty());
    CHECK(matches("808 drill").contains("South Slide"));
    CHECK(matches("rave hoover").contains("Hoover Lift"));
    CHECK(matches("dnb reese").contains("Underpass"));
    CHECK(matches("trap bell").contains("Ice Chain"));
    CHECK(matches("tech house").contains("Back Room"));
}

TEST_CASE("Pitch envelopes settle to the played key at every sample rate","[arc27]") {
    for(int rate:{44100,48000,96000}) for(float amount:{-12.f,0.f,12.f}) {
        CAPTURE(rate,amount);
        auto d=cleanVoice();
        d->set("pitchEnv",amount);
        d->prepare(rate,127);
        AudioBuffer b(2,rate/5); MidiBuffer midi; midi.add(0,0x90,69,120);
        d->process(b,midi);
        const int attack=cycles(b,0,rate/10);
        CHECK(std::abs(attack-(amount<0?32:amount>0?63:44))<=1);
        CHECK(std::abs(cycles(b,rate/10,rate/5)-44)<=1);
    }
}

TEST_CASE("Legato keeps the first transient and returns to the held key on release","[arc27]") {
    for(bool connected:{true,false}) {
        auto d=cleanVoice();d->set("pitchEnv",24);d->set("pitchTime",45);
        d->set("legato",connected?1:0);d->prepare(48000,131);
        AudioBuffer b(2,14400); MidiBuffer m;
        m.add(0,0x90,57,100);
        m.add(4800,0x90,69,100);
        m.add(9600,0x80,69,0);
        d->process(b,m);
        const int high=cycles(b,4800,9600),low=cycles(b,9600,14400);
        if(connected) {
            CHECK(std::abs(high-44)<=1);
            CHECK(std::abs(low-22)<=1);
        } else {
            CHECK(high>55);
            CHECK(low>26);
        }
    }
}

TEST_CASE("The 808 bank stays mono and smooth when a new hit cuts a release","[arc27]") {
    for(auto i:arcBankSlots(int(ArcBank::EightOhEight))) {
        const auto& patch=arcPresets()[i]; CAPTURE(patch.name);
        auto d=createArc();
        for(auto& [k,v]:patch.params)d->set(k,v);
        d->prepare(48000,128);
        MidiBuffer m; AudioBuffer b(2,24000);
        m.add(0,0x90,29,119);m.add(15800,0x80,29,0);m.add(16935,0x90,36,113);
        d->process(b,m);
        CHECK(b.peak()>.05f);
        CHECK(b.peak()<.96f);
        CHECK(std::equal(b.ch(0),b.ch(0)+b.frames,b.ch(1)));
        CHECK(std::abs(b.ch(0)[16935]-b.ch(0)[16934])<.025f);
    }
}

TEST_CASE("ARC pitch controls remain accessible at minimum editor size","[arc27]") {
    auto song=std::make_shared<Project>(Project::makeShowcase());
    Engine e; e.setProject(song); e.prepare(48000,256);
    Studio s(e); auto c=makeSoftwareCanvas(960,620);
    s.select(4,0); s.run(Action::EditDevice,4,0);
    const auto id=s.arcId;
    const int hit=arcBankSlots(int(ArcBank::EightOhEight)).front();
    s.applyPresetValues(id,arcPresets()[hit].params);
    REQUIRE(s.arcOctave==1);
    REQUIRE(s.arcPitchView);
    paintArcWindow(*c,s);
    auto* d=e.device(id);
    REQUIRE(d);
    std::set<std::string> found;
    for(auto t:s.editorTargets) {
        if(t.action!=Action::Parameter && t.action!=Action::EnvelopeBend && t.action!=Action::EnvelopeNode) continue;
        auto& p=d->params.at(t.sub);
        if(!p.id.starts_with("pitch") && p.id!="legato") continue;
        CHECK(t.box.x>=0);
        CHECK(t.box.y+t.box.h<620);
        found.insert(p.id);
    }
    CHECK(found==std::set<std::string>{"pitchEnv","pitchTime","pitchCurve","legato"});
    s.applyPresetValues(id,arcPresets().front().params);
    CHECK(s.arcOctave==3);
    paintArcWindow(*c,s);
    for(auto t:s.editorTargets) if(t.hint=="Lower keyboard one octave") {
        s.run(t.action,t.row,t.index,t.sub);
        break;
    }
    REQUIRE(s.arcOctave==2);
    s.applyPresetValues(id,arcPresets()[hit].params);
    CHECK(s.arcOctave==2);
}
