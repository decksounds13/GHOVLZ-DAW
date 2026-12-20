#include "dsp/Arc.h"
#include "dsp/Presets.h"
#include "ui/ArcEditor.h"
#include "ui/Paint.h"
#include <catch2/catch_test_macros.hpp>
#include <set>
using namespace ghovlz;

TEST_CASE("Every ARC patch is unique and addressable by bank and device library","[arc26]") {
    const auto& bank=arcPresets();
    const auto& rack=factoryPresets("arc");
    REQUIRE(bank.size()==rack.size());
    CHECK(bank.front().name=="Solar Lead");
    CHECK(bank.back().name=="Init Saw");
    std::set<int> slots;
    std::set<std::string> names;
    for(int group=0;group<int(arcBankNames.size());++group) {
        const auto& entries=arcBankSlots(group);
        REQUIRE(entries.size()==(group==0?10:8));
        for(int i:entries) {
            CAPTURE(group,i);
            REQUIRE(i>=0);
            REQUIRE(i<int(bank.size()));
            REQUIRE(slots.insert(i).second);
            REQUIRE(names.insert(bank[i].name).second);
            CHECK(arcBankFor(i)==group);
            CHECK(bank[i].params==rack[i].params);
            CHECK(bank[i].name==rack[i].name);
            if(group==0) continue;
            REQUIRE_FALSE(bank[i].character.empty());
            CHECK(bank[i].params.at("pressureCut")>0);
            for(int j=0;j<i;++j) REQUIRE(bank[i].params!=bank[j].params);
        }
    }
    CHECK(slots.size()==bank.size());
}

TEST_CASE("Vintage sound tags and instrument aliases resolve through the library","[arc26]") {
    DeviceSearch search;
    auto matches=[&](const std::string& text) {
        std::set<std::string> names;
        for(const auto& p:presetLibrary()) if(search.matches(p.item,text)) names.insert(p.item.name);
        return names;
    };
    CHECK(matches("#vintage #arc").size()==32);
    CHECK(matches("juno #chorus").contains("June Strings"));
    CHECK(matches("blade runner #cs80 brass")==std::set<std::string>{"Offworld Brass"});
    CHECK(matches("cs-80 #lead").contains("Rooftop Horn"));
    CHECK(matches("#moog bass").contains("Model Bass"));
    CHECK(matches("oberheim brass").contains("Arena Brass"));
}

TEST_CASE("Compact rack and ARC editor load all banks with a single undo per sound","[arc26]") {
    auto song=std::make_shared<Project>(Project::makeShowcase());
    Engine e; e.setProject(song); e.prepare(48000,256);
    Studio s(e); Frame f{&s}; auto cv=makeSoftwareCanvas(960,620);
    const auto id=song->tracks.at(4).devices.at(0).id;
    s.select(4,0);
    s.navigate(View::Device);
    s.run(Action::BrowsePresets,4,0);
    for(int b=0;b<int(arcBankNames.size());++b) {
        s.run(Action::PresetBank,b);
        paintFrame(*cv,f);
        int cells=0;
        for(auto& target:s.targets) if(target.action==Action::ApplyPreset) {
            CHECK(target.box.y>0);
            CHECK(target.box.y+target.box.h<620);
            CHECK(arcBankFor(target.sub)==b);
            ++cells;
        }
        REQUIRE(cells==int(arcBankSlots(b).size()));
    }
    const int last=arcBankSlots(int(ArcBank::Mono)).back();
    s.run(Action::ApplyPreset,-1,-1,last);
    REQUIRE(matchingPreset(*e.device(id))==last);
    s.run(Action::EditDevice,4,0);
    auto click=[&](const std::string& hint) {
        paintArcWindow(*cv,s);
        for(auto t:s.editorTargets) if(t.action==Action::Arc && t.hint.find(hint)!=std::string::npos) {
            REQUIRE(t.box.y>=0);
            REQUIRE(t.box.y+t.box.h<=620);
            s.run(t.action,t.row,t.index,t.sub);
            return;
        }
        FAIL("Missing editor control "+hint);
    };
    click("Browse factory patches");
    REQUIRE(s.arcBank==int(ArcBank::Mono));
    click("Browse Cinema");
    auto edits=s.past.size();
    click("Offworld Brass");
    CHECK(s.arcPage==3);
    CHECK(s.past.size()==edits+1);
    CHECK(arcPresets().at(matchingPreset(*e.device(id))).name=="Offworld Brass");
    s.run(Action::Undo);
    CHECK(matchingPreset(*e.device(id))==last);
}

TEST_CASE("ARC stereo Ensemble has isolated wet channels and a clean mono fold","[arc26]") {
    for(int rate:{44100,48000,96000}) {
        auto chorus=createArcChorus();
        chorus->set("style",1); chorus->set("mix",1); chorus->set("depth",.8f);
        chorus->prepare(rate,1024);
        MidiBuffer midi;
        AudioBuffer stereo(2,1024);
        stereo.ch(1)[0]=1;
        chorus->process(stereo,midi);
        CHECK(stereo.peak()>.08f);
        for(int i=0;i<1024;++i) REQUIRE(stereo.ch(0)[i]==0);
        chorus->prepare(rate,1024);
        AudioBuffer mono(1,1024);
        mono.ch(0)[0]=1;
        chorus->process(mono,midi);
        CHECK(mono.peak()>.04f);
        CHECK(mono.peak()<=1);
    }
}

TEST_CASE("ARC pressure is per note or channel, smooth and opt-in","[arc26]") {
    auto render=[](int command,int key,float depth) {
        auto d=createArc();
        for(const auto& [id,v]:arcPresets().back().params) d->set(id,v);
        d->set("type1",5); d->set("cut1",130); d->set("env1",0);
        d->set("pressureCut",depth); d->prepare(48000,4096);
        AudioBuffer a(2,4096); MidiBuffer midi;
        midi.add(0,0x91,60,112);
        if(command) midi.add(480,command,key,127);
        d->process(a,midi);
        return a.data;
    };
    const auto none=render(0,0,3);
    CHECK(render(0xd0,127,3)==none);
    CHECK(render(0xa1,61,3)==none);
    CHECK(render(0xa1,60,0)==none);
    auto pressed=render(0xa1,60,3);
    CHECK(render(0xd1,127,3)==pressed);
    CHECK(std::equal(none.begin(),none.begin()+480,pressed.begin()));
    CHECK(std::abs(none[480]-pressed[480])<.001f);
    CHECK(pressed!=none);
}
