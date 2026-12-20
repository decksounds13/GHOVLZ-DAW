#include "dsp/WaveModifiers.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace ghovlz;
namespace {
WaveTable layerTestSource() {
    WaveTable table;
    table.keys[0]=basicWave(2);table.keys[151]=basicWave(3);table.keys[255]=basicWave(0);
    return table;
}
}
TEST_CASE("ARC layers preserve the source and their order, range and bypass survive reload","[wavemod33]") {
    WaveSet set;
    auto& t=set[1];
    t=layerTestSource();
    auto dry=t;
    for(auto op:{WaveLayer::Noise,WaveLayer::Drive,WaveLayer::Vowel})
        t.modifiers.push_back(newWaveModifier(op));
    t.modifiers[1].enabled=false;
    for(auto& m:t.modifiers) {m.first=100;m.last=187;}
    REQUIRE(renderWaveModifiers(t));
    REQUIRE(t.keys.size()==256);
    CHECK(t.sourceKeys==dry.keys);
    CHECK(t.keys.at(99)==sampleWaveFrame(dry,99));
    CHECK(t.keys.at(188)==sampleWaveFrame(dry,188));
    CHECK(t.keys.at(100)!=sampleWaveFrame(dry,100));
    CHECK(t.keys.at(187)!=sampleWaveFrame(dry,187));
    const auto state=encodeWaveTables(set);
    REQUIRE(state.starts_with("GHWT2:"));
    REQUIRE(state.size()<40000);
    WaveSet restored;
    REQUIRE(decodeWaveTables(state,restored));
    auto& copy=restored[1];
    CHECK(copy.sourceKeys==dry.keys);
    CHECK(copy.modifiers==t.modifiers);
    CHECK(copy.keys==t.keys);
    CHECK(encodeWaveTables(restored)==state);
    auto corrupt=state;
    corrupt[10]=corrupt[10]=='A'?'B':'A';
    CHECK_FALSE(decodeWaveTables(corrupt,restored));
    CHECK(copy.keys==t.keys);
    std::swap(copy.modifiers[0],copy.modifiers[2]);
    REQUIRE(renderWaveModifiers(copy));
    CHECK(copy.keys.at(140)!=t.keys.at(140));
    std::swap(copy.modifiers[0],copy.modifiers[2]);
    REQUIRE(renderWaveModifiers(copy));
    CHECK(copy.keys==t.keys);
    copy.modifiers.clear();
    REQUIRE(renderWaveModifiers(copy));
    CHECK(copy.keys==dry.keys);
    CHECK(encodeWaveTables(restored).starts_with("GHWT1:"));
}
TEST_CASE("ARC dry editing, effect bypass and flattening each preserve the intended samples","[wavemod33]") {
    WaveSet set;
    auto& t=set[0];
    t=layerTestSource();
    t.modifiers={newWaveModifier(WaveLayer::Drive)};
    const auto original=t.keys;
    REQUIRE(renderWaveModifiers(t));
    t.editSource=true;
    REQUIRE(renderWaveModifiers(t));
    CHECK(t.keys==original);
    CHECK(t.sourceKeys.empty());
    t.keys[42]=basicWave(4);
    WaveSet loaded;
    REQUIRE(decodeWaveTables(encodeWaveTables(set),loaded));
    auto& u=loaded[0];
    CHECK(u.editSource);
    CHECK(u.keys==t.keys);
    u.editSource=false;
    u.modifiers[0].enabled=false;
    REQUIRE(renderWaveModifiers(u));
    CHECK(u.keys==t.keys);
    u.modifiers[0].enabled=true;
    REQUIRE(renderWaveModifiers(u));
    CHECK(u.sourceKeys==t.keys);
    CHECK(u.keys.at(42)!=t.keys.at(42));
    const auto wet=u.keys;
    flattenWaveModifiers(u);
    CHECK(u.modifiers.empty());
    CHECK(u.sourceKeys.empty());
    CHECK(u.keys==wet);
    CHECK(encodeWaveTables(loaded).starts_with("GHWT1:"));
}
TEST_CASE("ARC processors are deterministic, bounded and respect dry mix and frame ranges","[wavemod33]") {
    for(size_t i=0;i<waveLayerNames.size();++i) {
        CAPTURE(waveLayerNames[i]);
        auto m=newWaveModifier(WaveLayer(i));
        auto src=basicWave(4),a=src,b=src;
        m.first=24;m.last=61;
        processWaveModifier(a,m,62);
        CHECK(a==src);
        m.mix=0;processWaveModifier(a,m,48);
        CHECK(a==src);
        m.mix=.94f;processWaveModifier(a,m,48);processWaveModifier(b,m,48);
        CHECK(a==b);
        CHECK(std::all_of(a.begin(),a.end(),[](float v){return std::isfinite(v) && std::abs(v)<=1.f;}));
    }
    WaveSet bad;
    auto& t=bad[0];
    t=layerTestSource();
    t.modifiers.resize(waveLayerLimit+1);
    CHECK_FALSE(renderWaveModifiers(t));CHECK(encodeWaveTables(bad).empty());
    t.modifiers.resize(1);
    t.modifiers[0].mix=std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(renderWaveModifiers(t));CHECK(encodeWaveTables(bad).empty());
    t.modifiers[0]=newWaveModifier(WaveLayer::Comb);
    t.modifiers[0].first=222;t.modifiers[0].last=180;
    CHECK_FALSE(renderWaveModifiers(t));CHECK(encodeWaveTables(bad).empty());
}
