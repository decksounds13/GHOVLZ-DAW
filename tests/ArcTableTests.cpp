#include "dsp/ArcTables.h"
#include "dsp/ArcResonance.h"
#include "dsp/Devices.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <thread>

using namespace ghovlz;
namespace {
constexpr float tau=6.283185307179586f;
int custom() {return arcCustomTable;}

TEST_CASE("ARC Room and Vowel plots agree with steady-state DSP and stay finite under modulation","[arc33]") {
    for(int mode:{6,7}) for(float sr:{44100.f,48000.f,96000.f}) {
        for(int hz:{300,700,870,2480}) {
            ArcResonance r;
            ArcResonance::Params p(mode,700,.81f,sr);
            double in=0,out=0;
            for(int i=0;i<int(sr/5);++i) {
                float x=float(std::sin(6.28318530718*hz*i/sr));
                float y=r.tick(mode,x,p);
                if(i>=int(sr/10)) {in+=x*x;out+=y*y;}
            }
            CHECK(std::abs(std::sqrt(out/in)-ArcResonance::magnitude(mode,700,.81f,float(hz),sr))<.002);
        }
        ArcResonance voice;
        float peak=0;
        for(int i=0;i<9600;++i) {
            float v=voice.tick(mode,std::sin(.241f*i),{mode,20*std::exp2((i%1000)*.0099f),1,sr});
            if(!std::isfinite(v)) {FAIL("Nonfinite output");break;}
            peak=std::max(peak,std::abs(v));
        }
        REQUIRE(peak>0);
        REQUIRE(peak<32);
    }
}
std::vector<float> render(const std::map<std::string,float>& patch,int pitch=43) {
    auto d=createArc();
    for(auto& [id,v]:patch) d->set(id,v);
    d->prepare(48000,128);
    AudioBuffer audio(2,128);
    MidiBuffer midi;
    midi.add(0,0x90,uint8_t(pitch),112);
    std::vector<float> result;
    for(int i=0;i<40;++i) {
        audio.clear();
        d->process(audio,midi);
        midi.clear();
        result.insert(result.end(),audio.ch(0),audio.ch(0)+audio.frames);
    }
    return result;
}
float difference(const std::vector<float>& a,const std::vector<float>& b) {
    float result=0;
    for(size_t i=0;i<a.size();++i) result+=std::abs(a[i]-b[i]);
    return result/a.size();
}
}

TEST_CASE("ARC factory tables prime once and expose three independent sets of controls","[arctables32][prime32]") {
    const auto start=std::chrono::steady_clock::now();
    primeArcTable(0);
    const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    INFO("Factory wavetable cache startup "<<ms<<" ms");
    REQUIRE(arcTableNames().size()==16);
    CHECK(arcTableNames().at(12)=="Custom");
    for(int table=0;table<int(arcTableNames().size());++table) {
        if(table==custom()) continue;
        CAPTURE(table);
        const auto& source=arcFactoryTable(table);
        CHECK(&source==&arcFactoryTable(table));
        REQUIRE(source.keys.size()>=8);
        CHECK(source.keys.begin()->first==0);
        CHECK(source.keys.rbegin()->first==255);
        CHECK_FALSE(std::ranges::equal(source.keys.begin()->second,source.keys.rbegin()->second));
        for(const auto& [key,wave]:source.keys) {
            double mean=0;
            for(float x:wave) mean+=x;
            CHECK(std::abs(mean/2048)<.00001);
            CHECK(std::all_of(wave.begin(),wave.end(),[](float x){return std::isfinite(x) && std::abs(x)<=1;}));
        }
    }
    auto arc=createArc();
    REQUIRE(arc->params.size()==128);
    CHECK(legacyArcSize(110));
    CHECK_FALSE(legacyArcSize(128));
    CHECK(arc->params[109].id=="legato");
    for(int i=0;i<3;++i) {
        const auto osc="osc"+std::to_string(i+1);
        const int off=110+i*6;
        CHECK(arc->params[off].id==osc+"table");
        CHECK(arc->params[off].choices==arcTableNames());
        CHECK(arc->params[off+1].id==osc+"pos");
        CHECK(arc->params[off+2].id==osc+"wtEnv");
        CHECK(arc->params[off+3].id==osc+"wtLfo");
        CHECK(arc->params[off+4].id==osc+"warp");
        CHECK(arc->params[off+5].id==osc+"amount");
        CHECK(arc->find(osc+"wave")->choices.at(4)=="Wavetable");
    }
}

TEST_CASE("ARC custom cycles strip DC and filter harmonics by absolute playback frequency","[arctables32]") {
    WaveSet set;
    auto& wave=set[0].keys[0];
    for(int i=0;i<2048;++i) {
        const float x=tau*i/2048;
        wave[i]=.15f+.4f*std::sin(x)+.35f*std::sin(128*x);
    }
    ArcTablePlayback player;
    player.prepare();
    REQUIRE(player.replace(encodeWaveTables(set)));
    player.begin(custom(),0,0);
    double lowError=0,highError=0,reverseError=0;
    for(int i=0;i<2048;++i) {
        const float phase=i/2048.f;
        const float slow=player.read(0,phase,.00012f,0,0,0);
        const float fast=player.read(0,phase,.013f,0,0,0);
        lowError+=std::abs(slow-(wave[i]-.15f));
        highError+=std::abs(fast-.4f*std::sin(tau*phase));
        reverseError+=std::abs(fast-player.read(0,phase,-.013f,0,0,0));
    }
    CHECK(lowError/2048<.0001);
    CHECK(highError/2048<.0003);
    CHECK(reverseError==0);
    CHECK(player.read(0,.25f,.25f,0,0,0)==0);
    player.end();
}

TEST_CASE("ARC sparse keyframes and spectral modes agree with the wavetable editor","[arctables32]") {
    WaveSet set;
    for(int k=0;k<3;++k) {
        auto& t=set[k];
        t.keys[28]=basicWave(0);
        auto& top=t.keys[85];
        for(int i=0;i<2048;++i) top[i]=.5f*std::cos(tau*i/2048)+.25f*std::sin(tau*(k+2)*i/2048);
    }
    ArcTablePlayback player;
    player.prepare();
    for(int morph=0;morph<4;++morph) {
        for(auto& t:set) t.morph=morph;
        REQUIRE(player.replace(encodeWaveTables(set)));
        player.begin(custom(),custom(),custom());
        for(int osc=0;osc<3;++osc) for(int frame:{0,28,47,63,85,255}) {
            CAPTURE(morph,osc,frame);
            const auto expected=sampleWaveFrame(set[osc],frame);
            float error=0;
            for(int i=0;i<2048;i+=11) {
                const float actual=player.read(osc,i/2048.f,.0001f,frame/255.f,0,0);
                error=std::max(error,std::abs(actual-expected[i]));
            }
            CHECK(error<.001f);
        }
        player.end();
    }
}

TEST_CASE("Wavetable oscillators respond independently to position, modulation, warp and FM","[arctables32]") {
    for(int i=1;i<=3;++i) {
        CAPTURE(i);
        auto p=arcPresets().back().params;
        const auto osc="osc"+std::to_string(i);
        p.at("osc1level")=0;
        p.at(osc+"wave")=4;
        p.at(osc+"level")=.8f;
        p.at(osc+"table")=1;
        p.at(osc+"pos")=.1f;
        const auto a=render(p);
        p.at(osc+"pos")=.72f;
        const auto b=render(p);
        CHECK(difference(a,b)>.005f);
        p.at(osc+"wtEnv")=-.4f;
        const auto c=render(p);
        CHECK(difference(b,c)>.001f);
        p.at(osc+"wtLfo")=.3f;
        const auto d=render(p);
        CHECK(difference(c,d)>.001f);
        p.at(osc+"amount")=.55f;
        for(int warp=1;warp<=5;++warp) {
            p.at(osc+"warp")=float(warp);
            const auto e=render(p);
            CHECK(difference(d,e)>.001f);
            CHECK(std::all_of(e.begin(),e.end(),[](float x){return std::isfinite(x) && std::abs(x)<=1;}));
        }
    }
    auto patch=arcWobblePatch().params;
    CHECK(patch.at("type1")==3);
    REQUIRE(patch.size()==128);
    const auto basic=render(patch,29);
    CHECK(std::any_of(basic.begin(),basic.end(),[](float x){return std::abs(x)>.01f;}));
    patch.at("fm21")=8;patch.at("fm32")=5;
    const auto fm=render(patch,29);
    CHECK(difference(basic,fm)>.001f);
}

TEST_CASE("Custom wave state swaps preserve active readers and clear on factory selection","[arctables32]") {
    auto synth=createArc();
    auto fx=createDevice("eq");
    WaveSet a,b;
    a[0].keys[0]=basicWave(0);b[0].keys[0]=basicWave(2);
    const auto first=encodeWaveTables(a),second=encodeWaveTables(b);
    CHECK_FALSE(loadArcTables(*fx,first));
    REQUIRE(loadArcTables(*synth,first));
    CHECK_FALSE(loadArcTables(*synth,"invalid"));
    CHECK(synth->pluginState()==first);
    REQUIRE(loadArcTables(*synth,first));
    synth->set("osc1wave",4);
    synth->set("osc1table",float(custom()));
    synth->prepare(48000,128);
    AudioBuffer audio(2,128);
    MidiBuffer midi;
    midi.add(0,0x90,41,112);
    auto* which=synth->find("osc1table");
    auto* move=synth->find("osc1pos");
    const int hits=rtGuardHits().load();
    std::atomic<bool> ready{false},done{false};
    std::thread writer([&] {
        while(!ready.load()) std::this_thread::yield();
        for(int i=0;i<36;++i) loadArcTables(*synth,i%2==0?first:second);
        done.store(true);
    });
    bool finite=true;
    int blocks=0;
    {
        RtScope rt;
        ready.store(true);
        do {
            which->playback.write(float(blocks%2?custom():blocks/2%custom()));
            move->playback.write((blocks%17)/16.f);
            audio.clear();
            synth->process(audio,midi);
            midi.clear();
            for(float x:audio.data) finite&=std::isfinite(x);
            ++blocks;
        } while(!done.load() || blocks<32);
    }
    writer.join();
    CHECK(finite);
    CHECK(rtGuardHits().load()==hits);
    CHECK(synth->pluginState()==second);
    REQUIRE(loadArcTables(*synth,""));
    CHECK(synth->pluginState().empty());
    CHECK(loadArcTables(*synth,""));
}
