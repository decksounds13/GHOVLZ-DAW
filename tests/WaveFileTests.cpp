#include "dsp/WaveData.h"
#include "io/WavFile.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <numbers>

using namespace ghovlz;
namespace {
using Import=WaveImport;
struct WaveTemp {
    std::filesystem::path path=std::filesystem::temp_directory_path()/
        ("arc-wave-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".wav");
    ~WaveTemp() {std::error_code ec;std::filesystem::remove(path,ec);}
    std::string name() const {auto s=path.u8string();return {s.begin(),s.end()};}
    void write(const std::vector<float>& samples,int channels=1,int rate=48000) const {
        REQUIRE(writeWav24(name(),samples.data(),channels,int(samples.size())/channels,rate));
    }
};
float sine(double phase) {return float(std::sin(2*std::numbers::pi*phase));}
void expectSine(const WaveFrame& f,float amplitude,double phase=0) {
    float difference=0;
    for(int i=0;i<2048;++i)
        difference=std::max(difference,std::abs(f[i]-amplitude*sine(phase+double(i)/2048)));
    CHECK(difference<.012f);
}
}

TEST_CASE("ARC state preserves every edited sample, sparse positions and morph modes","[wavefile32]") {
    WaveSet waves;
    CHECK(encodeWaveTables(waves).empty());
    waves[0].morph=0;
    waves[1].morph=2;
    waves[2].morph=3;
    auto& pcm16=waves[0].keys[0];
    auto& pcm24=waves[0].keys[255];
    auto& exact=waves[1].keys[120];
    for(int i=0;i<2048;++i) {
        pcm16[i]=(i-1024)/1024.f;
        pcm24[i]=(523*i-476819)/8388608.f;
        exact[i]=.71f*sine(i*.00081);
    }
    exact[0]=-0.f;
    exact[201]=1.f;
    waves[1].keys[121]=exact;
    waves[2].keys[239].fill(-.37f);
    const auto saved=encodeWaveTables(waves);
    REQUIRE_FALSE(saved.empty());
    CHECK(saved.size()<26000);
    WaveSet restored;
    REQUIRE(decodeWaveTables(saved,restored));
    for(size_t osc=0;osc<waves.size();++osc) {
        CHECK(restored[osc].morph==waves[osc].morph);
        REQUIRE(restored[osc].keys.size()==waves[osc].keys.size());
        for(const auto& [index,frame]:waves[osc].keys) {
            const auto& read=restored[osc].keys.at(index);
            CHECK(std::memcmp(frame.data(),read.data(),sizeof(frame))==0);
        }
    }
    CHECK(encodeWaveTables(restored)==saved);
    auto changed=saved;
    changed[30]=changed[30]=='A'?'B':'A';
    for(const auto& bad:{changed,saved.substr(0,saved.size()-4),saved+"AAAA",std::string("foreign")}) {
        CHECK_FALSE(decodeWaveTables(bad,restored));
        CHECK(encodeWaveTables(restored)==saved);
    }
    CHECK_FALSE(decodeWaveTables(std::string(9*1024*1024,'A'),restored));
    CHECK(encodeWaveTables(restored)==saved);
    waves[1].morph=4;
    CHECK(encodeWaveTables(waves).empty());
    waves[1].morph=1;
    waves[1].keys[256]=exact;
    CHECK(encodeWaveTables(waves).empty());
    waves[1].keys.erase(256);
    exact[60]=std::numeric_limits<float>::quiet_NaN();
    CHECK(encodeWaveTables(waves).empty());
    exact[60]=-1.1f;
    CHECK(encodeWaveTables(waves).empty());
    REQUIRE(decodeWaveTables("",restored));
    CHECK(encodeWaveTables(restored).empty());
}

TEST_CASE("Maximum ARC wavetable state fits the project and preset envelope","[wavefile32]") {
    WaveSet full;
    for(auto& osc:full) for(int i=0;i<256;++i) {
        auto& f=osc.keys[i];
        f[0]=1;
        f[1]=(i-128)/128.f;
        f[2047]=.00000013f;
    }
    const auto state=encodeWaveTables(full);
    REQUIRE(state.size()>8*1024*1024);
    CHECK(state.size()<8*1024*1024+3072);
    WaveSet result;
    REQUIRE(decodeWaveTables(state,result));
    for(size_t i=0;i<3;++i) CHECK(result[i].keys==full[i].keys);
}

TEST_CASE("Table WAVs retain the original key levels and phase, including sparse and stereo imports","[wavefile32]") {
    WaveTemp wav;
    std::string error;
    WaveTable table;
    std::vector<float> stereo(2*3*2048);
    for(int i=0;i<3*2048;++i) {
        stereo[i*2]=.625f*sine(i/2048.+.125);
        stereo[i*2+1]=.125f*sine(i/2048.+.125);
    }
    wav.write(stereo,2);
    REQUIRE(importWaveFile(wav.path,Import::Table,0,table,error));
    REQUIRE(table.keys.size()==3);
    for(auto key:{0,128,255}) expectSine(table.keys.at(key),.375f,.125);
    std::vector<float> mono(256*2048);
    for(int i=0;i<int(mono.size());++i) mono[i]=((i*131)%32768-16384)/32768.f;
    wav.write(mono);
    REQUIRE(importWaveFile(wav.path,Import::Table,0,table,error));
    CHECK(table.keys.size()==256);
    REQUIRE(exportWaveFile(wav.path,table,-1,error));
    WavData exported;
    REQUIRE(readWav(wav.name(),exported));
    CHECK(exported.channels==1);
    CHECK(exported.interleaved==mono);
    REQUIRE(exportWaveFile(wav.path,table,206,error));
    REQUIRE(readWav(wav.name(),exported));
    REQUIRE(exported.interleaved.size()==2048);
    CHECK(std::equal(exported.interleaved.begin(),exported.interleaved.end(),mono.begin()+206*2048));
}

TEST_CASE("Export renders interpolated keys and supports single-cycle import","[wavefile32]") {
    WaveTemp wav;
    WaveTable table;
    table.keys[0].fill(.25f);
    table.keys[255].fill(-.25f);
    const auto expected=sampleWaveFrame(table,100);
    std::string error;
    REQUIRE(exportWaveFile(wav.path,table,100,error));
    WaveTable imported;
    REQUIRE(importWaveFile(wav.path,Import::Single,0,imported,error));
    REQUIRE(imported.keys.size()==1);
    CHECK(std::abs(imported.keys.at(0)[50]-expected[50])<.000001f);
    REQUIRE(exportWaveFile(wav.path,table,-1,error));
    REQUIRE(importWaveFile(wav.path,Import::Table,0,imported,error));
    REQUIRE(imported.keys.size()==256);
    CHECK(std::abs(imported.keys.at(100)[50]-expected[50])<.000001f);
    std::vector<float> tone(6731);
    for(size_t i=0;i<tone.size();++i) tone[i]=.83f*sine(double(i)/tone.size()+.31);
    wav.write(tone);
    REQUIRE(importWaveFile(wav.path,Import::Single,0,imported,error));
    expectSine(imported.keys.at(0),.83f,.31);
}

TEST_CASE("Fixed cycles span a long input and pitch extraction follows changes across the sample","[wavefile32]") {
    WaveTemp wav;
    std::string error;
    WaveTable table;
    std::vector<float> cycles(302*111+3);
    for(size_t i=0;i<cycles.size();++i)
        cycles[i]=(.1f+.002f*int(i/111))*sine(double(i)/111+.23);
    wav.write(cycles);
    REQUIRE(importWaveFile(wav.path,Import::Cycle,111,table,error));
    REQUIRE(table.keys.size()==256);
    expectSine(table.keys.at(0),.1f,.23);
    expectSine(table.keys.at(255),.702f,.23);
    for(int rate:{44100,96000}) {
        CAPTURE(rate);
        std::vector<float> tone(rate);
        for(int i=0;i<rate;++i) tone[i]=i<rate/2?
            .66f*sine(.37+220.*i/rate):.35f*sine(.37+440.*i/rate);
        wav.write(tone,1,rate);
        REQUIRE(importWaveFile(wav.path,Import::Pitch,0,table,error));
        REQUIRE(table.keys.size()>100);
        REQUIRE(table.keys.size()<=256);
        expectSine(table.keys.at(0),.66f);
        expectSine(table.keys.at(255),.35f);
    }
}

TEST_CASE("Invalid WAV and export requests preserve the previous sound and file","[wavefile32]") {
    WaveTemp wav;
    WaveTable original;
    original.morph=3;
    original.keys[16].fill(-.5f);
    auto table=original;
    std::string error;
    wav.write(std::vector<float>(512,0.f));
    CHECK_FALSE(importWaveFile(wav.path,Import::Table,0,table,error));
    CHECK_FALSE(importWaveFile(wav.path,Import::Pitch,0,table,error));
    CHECK_FALSE(importWaveFile(wav.path,Import::Cycle,1,table,error));
    CHECK_FALSE(importWaveFile(wav.path,Import::Cycle,513,table,error));
    CHECK_FALSE(exportWaveFile(wav.path,table,-2,error));
    CHECK_FALSE(exportWaveFile(wav.path,table,256,error));
    CHECK_FALSE(exportWaveFile(wav.path,WaveTable{},-1,error));
    WavData audio;
    REQUIRE(readWav(wav.name(),audio));
    CHECK(audio.interleaved==std::vector<float>(512,0.f));
    wav.write(std::vector<float>(257*2048,0.f));
    CHECK_FALSE(importWaveFile(wav.path,Import::Table,0,table,error));
    {std::ofstream out(wav.path,std::ios::binary);out<<"RIFFbroken";}
    CHECK_FALSE(importWaveFile(wav.path,Import::Single,0,table,error));
    CHECK_FALSE(error.empty());
    CHECK(table.keys==original.keys);
    CHECK(table.morph==original.morph);
}
