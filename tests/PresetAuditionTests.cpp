#include "ui/PresetAudition.h"
#include "ui/DeviceSearch.h"
#include "dsp/Chains.h"
#include "dsp/Presets.h"
#include "model/Project.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>

using namespace ghovlz;
namespace {
int auditionId(std::string_view type,std::string_view name) {
    const auto& entries=presetLibrary();
    const auto found=std::find_if(entries.begin(),entries.end(),[&](const auto& p) {
        return p.item.path==type && p.item.name==name;
    });
    REQUIRE(found!=entries.end());
    return presetBase+int(found-entries.begin());
}

void checkClip(int id,int rate,double tempo) {
    auto clip=renderPresetAudition(id,rate,tempo);
    REQUIRE(clip);
    CHECK(clip->sampleRate==rate);
    CHECK(clip->channels==2);
    const auto& x=clip->interleaved;
    REQUIRE(x.size()>=size_t(rate)*2);
    REQUIRE(x.size()<=size_t(rate)*12);
    CHECK(x.size()%2==0);
    CHECK(x.front()==0);
    CHECK(x.back()==0);
    CHECK(std::all_of(x.begin(),x.end(),[](float v){return std::isfinite(v) && std::abs(v)<=.431f;}));
    CHECK(std::any_of(x.begin(),x.end(),[](float v){return std::abs(v)>.01f;}));
    if(presetAuditionCompare(id)) {
        const auto wet=std::lround(presetAuditionWetStart(rate,tempo)*(x.size()/2));
        REQUIRE(wet>0);
        REQUIRE(size_t(2*wet)<x.size());
        CHECK(std::any_of(x.begin()+2*wet,x.end(),[](float v){return std::abs(v)>.0001f;}));
    }
}
}

TEST_CASE("Factory previews reject non-presets, invalid rates and cancelled jobs","[audition28]") {
    const auto id=auditionId("arc","Hoover Lift");
    for(int bad:{-1,0,20,1000,1008}) {
        CHECK_FALSE(renderPresetAudition(bad,48000,120));
        CHECK_FALSE(presetAuditionCompare(bad));
    }
    CHECK_FALSE(renderPresetAudition(id,7999,120));
    CHECK_FALSE(renderPresetAudition(id,192001,120));
    CHECK_FALSE(renderPresetAudition(id,44100,0));
    CHECK_FALSE(renderPresetAudition(id,44100,std::numeric_limits<double>::quiet_NaN()));
    std::stop_source cancelled;
    cancelled.request_stop();
    CHECK_FALSE(renderPresetAudition(id,48000,120,cancelled.get_token()));
}

TEST_CASE("Library auditions play stock instruments, drum kits and MIDI effects","[audition28]") {
    for(int id:{auditionId("arc","Hoover Lift"),auditionId("arc","City of Ash"),
                auditionId("sampler","Soft Swell"),auditionId("drumrack","Low Thump"),
                auditionId("beatbox","Deep 808"),auditionId("wavetable","Pulse Lead"),
                auditionId("arpeggiator","Octave Ladder"),auditionId("chord","Minor Triad"),
                auditionId("velocity","Accent Lift")}) {
        CAPTURE(id);
        CHECK_FALSE(presetAuditionCompare(id));
        checkClip(id,24000,168);
    }
    auto deep=renderPresetAudition(auditionId("arc","Foundation 808"),44100,120);
    auto grit=renderPresetAudition(auditionId("arc","Redline 808"),44100,120);
    REQUIRE(deep);
    REQUIRE(grit);
    REQUIRE(deep->interleaved.size()==size_t(44100*5));
    CHECK(deep->interleaved!=grit->interleaved);
    const auto& x=deep->interleaved;
    int cycles=0;
    for(int i=4410;i<4410*5;++i) {
        if(x[2*i-2]<=0 && x[2*i]>0) ++cycles;
    }
    // F1, just over 17 periods in 400 ms. The other channel stays centred.
    CHECK(std::abs(cycles-17)<=1);
    bool mono=true;
    for(size_t i=0;i<x.size();i+=2) mono&=x[i]==x[i+1];
    CHECK(mono);
}

TEST_CASE("Effect audition compares identical dry and processed grooves at the indicated boundary","[audition28]") {
    const int id=auditionId("utility","Trim -6 dB"),rate=48000;
    const double tempo=139;
    CHECK(presetAuditionCompare(id));
    const int span=int(std::lround(120.*rate/tempo));
    auto clip=renderPresetAudition(id,rate,tempo);
    REQUIRE(clip);
    const auto& x=clip->interleaved;
    REQUIRE(x.size()==size_t(2*(span*2+rate*3/4)));
    CHECK(std::lround(presetAuditionWetStart(rate,tempo)*(x.size()/2))==span);
    double dry=0,wet=0;
    for(int i=rate/100;i<span;++i) {
        dry+=x[2*i]*x[2*i];
        wet+=x[2*(i+span)]*x[2*(i+span)];
    }
    REQUIRE(dry>0);
    CHECK(std::abs(10*std::log10(wet/dry)+6)<.01);
    checkClip(auditionId("imager","Side Check"),rate,tempo);
    checkClip(auditionId("delay","Echo Send"),rate,tempo);
}

TEST_CASE("Every preset in the Library produces a bounded audible clip","[.allpresets28]") {
    const auto& entries=presetLibrary();
    REQUIRE(entries.size()>100);
    for(int i=0;i<int(entries.size());++i) {
        CAPTURE(i,entries[i].item.name,entries[i].item.path);
        checkClip(presetBase+i,48000,140);
    }
}

TEST_CASE("Saved instrument, kit and MIDI effect settings select the correct preview phrase","[render29]") {
    for(const int id:{auditionId("arc","South Slide"),auditionId("beatbox","Deep 808"),
                      auditionId("chord","Minor Triad"),auditionId("wavetable","Pulse Lead")}) {
        const auto& entry=*libraryPreset(id);
        CAPTURE(entry.item.name);
        DeviceState state;
        state.type=entry.item.path;
        state.params=factoryPresets(state.type).at(entry.patch).params;
        CHECK_FALSE(bankAuditionCompare({state}));
        const auto reference=renderPresetAudition(id,24000,142);
        REQUIRE(reference);
        if(state.type=="beatbox")
            for(int i=0;i<8;++i) state.params["note"+std::to_string(i)]=float(96+i);
        const auto saved=renderBankAudition({state},24000,142);
        REQUIRE(saved);
        CHECK(std::ranges::equal(saved->interleaved,reference->interleaved));
        if(state.type=="arc") {
            state.params["pitchEnv"]=11.6f;
            const auto changed=renderBankAudition({state},24000,142);
            REQUIRE(changed);
            CHECK_FALSE(std::ranges::equal(changed->interleaved,reference->interleaved));
        }
    }
}

TEST_CASE("Chain audition respects stage order, bypass, trims and saved controls","[render29]") {
    DeviceState gain;
    gain.type="utility";
    gain.params={{"gain",-6}};
    gain.inputTrim=-4;
    gain.outputTrim=3;
    DeviceState other=gain;
    other.params["gain"]=15;
    other.bypass=true;
    REQUIRE(bankAuditionCompare({gain,other}));
    auto clip=renderBankAudition({gain,other},24000,120);
    REQUIRE(clip);
    const auto& data=clip->interleaved;
    double dry=0,wet=0;
    for(int i=0;i<48000;++i) {
        dry+=data[i]*data[i];
        wet+=data[i+48000]*data[i+48000];
    }
    REQUIRE(dry>0);
    CHECK(std::abs(10*std::log10(wet/dry)+7)<.01);
    DeviceState clipper;
    clipper.type="clipper";
    other.bypass=false;
    const auto before=renderBankAudition({other,clipper},24000,120);
    const auto after=renderBankAudition({clipper,other},24000,120);
    REQUIRE(before);
    REQUIRE(after);
    CHECK_FALSE(std::ranges::equal(before->interleaved,after->interleaved));
}

TEST_CASE("All factory effect chains have finite dry and processed previews","[render29]") {
    const auto& chains=factoryChains();
    REQUIRE(chains.size()>=16);
    for(const auto& chain:chains) {
        CAPTURE(chain.name);
        REQUIRE(bankAuditionCompare(chain.devices));
        const auto clip=renderBankAudition(chain.devices,24000,160);
        REQUIRE(clip);
        const auto& x=clip->interleaved;
        const int split=2*int(std::lround(clip->sampleRate*120./160));
        REQUIRE(x.size()>size_t(split));
        CHECK(std::all_of(x.begin(),x.end(),[](float v){return std::isfinite(v) && std::abs(v)<=.431f;}));
        CHECK(std::any_of(x.begin(),x.begin()+split,[](float v){return std::abs(v)>.001f;}));
        CHECK(std::any_of(x.begin()+split,x.end(),[](float v){return std::abs(v)>.001f;}));
    }
}

TEST_CASE("Loaded external devices receive MIDI or latency-aligned stereo input","[render29]") {
    struct TestInstrument final: Device {
        bool hit=false;
        int pitch=36,firstKey=-1;
        void prepare(double,int) override {hit=false;firstKey=-1;}
        void process(AudioBuffer& audio,MidiBuffer& midi) override {
            for(const auto& event:midi.events) {
                if(firstKey<0) firstKey=event.data1;
                if(event.data1==pitch) hit=event.isNoteOn();
            }
            if(hit) std::fill(audio.ch(0),audio.ch(0)+audio.frames,.5f);
        }
    } kit;
    kit.type="vst3";
    kit.name="Generic Sampler";
    const auto sound=renderDeviceAudition(kit,true,24000,120);
    REQUIRE(sound);
    CHECK(sound->interleaved[512]>.01f);
    CHECK(kit.firstKey==53);
    kit.name="Kontakt / Modern & Massive";
    kit.pitch=24;
    REQUIRE(renderDeviceAudition(kit,true,24000,120));
    CHECK(kit.firstKey==24);
    kit.name="Synth / Slide 808";
    kit.pitch=29;
    REQUIRE(renderDeviceAudition(kit,true,24000,120));
    CHECK(kit.firstKey==29);
    struct Delayed final: Device {
        float buffer[2][317]{};
        int head=0;
        void prepare(double,int) override {}
        int latency() const override {return 317;}
        void process(AudioBuffer& audio,MidiBuffer&) override {
            for(int i=0;i<audio.frames;++i) {
                for(int c=0;c<2;++c) std::swap(audio.ch(c)[i],buffer[c][head]);
                head=(head+1)%317;
            }
        }
    } effect;
    effect.type="vst2";
    const auto comparison=renderDeviceAudition(effect,false,24000,120);
    REQUIRE(comparison);
    const auto& x=comparison->interleaved;
    REQUIRE(x.size()>=96000);
    CHECK(std::equal(x.begin(),x.begin()+48000,x.begin()+48000));
}

TEST_CASE("Invalid, cancelled and unsupported auditions produce no clip","[render29]") {
    DeviceState state;
    CHECK_FALSE(renderBankAudition({},48000,120));
    state.type="vst3";
    CHECK_FALSE(renderBankAudition({state},48000,120));
    state.type="arc";
    CHECK_FALSE(renderBankAudition({state,state},48000,120));
    state.type="utility";
    CHECK_FALSE(renderBankAudition(std::vector<DeviceState>(33,state),48000,120));
    CHECK_FALSE(renderBankAudition({state},48000,0));
    std::stop_source cancelled;
    cancelled.request_stop();
    CHECK_FALSE(renderBankAudition({state},48000,120,cancelled.get_token()));
    state.params["gain"]=std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(renderBankAudition({state},48000,120));
}
