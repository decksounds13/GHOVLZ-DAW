#include "dsp/EnvelopeFit.h"
#include "io/WavFile.h"
#include "ui/ArcEditor.h"
#include "ui/Paint.h"
#include "ui/WaveEdit.h"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>

using namespace ghovlz;
namespace {
std::vector<float> testNote(bool stereo=false) {
    EnvelopeFit note;
    note.onsetMs=45;note.attackMs=70;note.decayMs=250;note.sustain=.44f;note.gateMs=570;note.releaseMs=210;
    std::vector<float> wave(stereo?96000:48000);
    for(int i=0;i<48000;++i) {
        float value=note.level(i/48.f)*std::sin(6.2831853*i*350/48000.);
        if(stereo) {wave[2*i]=value;wave[2*i+1]=-value;}
        else wave[i]=value;
    }
    return wave;
}
}
TEST_CASE("ARC estimates attack, decay, sustain and release even from anti-phase stereo","[fit33]") {
    auto wave=testNote(true);
    EnvelopeSource src;
    EnvelopeFit f;
    std::string err;
    REQUIRE(envelopeSource(wave.data(),48000,2,48000,src,err));
    REQUIRE(src.lengthMs()==1000);
    REQUIRE(fitEnvelope(src,f,err));
    CAPTURE(f.onsetMs,f.attackMs,f.decayMs,f.sustain,f.gateMs,f.releaseMs,f.error);
    CHECK(std::abs(f.onsetMs-45)<12);
    CHECK(std::abs(f.attackMs-70)<18);
    CHECK(std::abs(f.decayMs-250)<90);
    CHECK(std::abs(f.sustain-.44f)<.07f);
    CHECK(std::abs(f.gateMs-570)<45);
    CHECK(std::abs(f.releaseMs-210)<55);
    CHECK(f.error<.055f);
    CHECK_FALSE(f.cropped);
    CHECK(f.level(f.onsetMs)==0);
    CHECK(f.level(999)<.01f);
    REQUIRE(fitEnvelope(src,f,err,20,890,2));
    CHECK(f.measured.size()==870);
    CHECK(f.error<.06f);
    REQUIRE(fitEnvelope(src,f,err,130,410));
    CHECK(f.cropped);
}
TEST_CASE("ADSR estimation rejects invalid selections, silence and bad inputs","[fit33]") {
    std::vector<float> data(48000);
    std::string err;
    EnvelopeSource src;
    EnvelopeFit f;
    CHECK_FALSE(envelopeSource(nullptr,48000,1,48000,src,err));
    CHECK_FALSE(envelopeSource(data.data(),48000,3,48000,src,err));
    CHECK_FALSE(envelopeSource(data.data(),48000,1,0,src,err));
    REQUIRE(envelopeSource(data.data(),48000,1,48000,src,err));
    CHECK_FALSE(fitEnvelope(src,f,err));
    CHECK_FALSE(fitEnvelope(src,f,err,20,22));
    CHECK_FALSE(fitEnvelope(src,f,err,0,-1,5));
    CHECK_FALSE(fitEnvelope(src,f,err,0,std::numeric_limits<double>::infinity()));
    data[20]=std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(envelopeSource(data.data(),48000,1,48000,src,err));
}
TEST_CASE("ADSR Vowel isolates a narrow 700 Hz contour over a sustained bass and high layer","[fit33]") {
    auto wave=testNote();
    for(int i=0;i<48000;++i) {
        const double phase=6.28318530718*i/48000;
        wave[i]=float(.4*wave[i]*std::cos(350*phase)+.55*std::sin(80*phase)+.21*std::sin(4100*phase));
    }
    EnvelopeSource src;EnvelopeFit fit;
    std::string err;
    REQUIRE(envelopeSource(wave.data(),48000,1,48000,src,err));
    CHECK(src.levels.at(4)[116]>.11f);
    CHECK(src.levels.at(4)[900]<.003f);
    REQUIRE(fitEnvelope(src,fit,err,0,-1,4));
    CHECK(fit.error<.06f);
    CHECK(std::abs(fit.attackMs-70)<20);
    CHECK(std::abs(fit.sustain-.44f)<.08f);
}
TEST_CASE("ADSR analysis loads a WAV without changing ARC and applies one undoable envelope","[fit33]") {
    namespace fs=std::filesystem;
    struct Temp {
        fs::path path=fs::temp_directory_path()/("ghovlz-fit-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".wav");
        ~Temp() {std::error_code ec;fs::remove(path,ec);}
    } file;
    auto utf8=file.path.u8string();
    const std::string path(utf8.begin(),utf8.end());
    const auto samples=testNote();
    REQUIRE(writeWav24(path,samples.data(),1,48000,48000));
    Engine engine;
    auto project=std::make_shared<Project>(Project::makeShowcase());
    engine.prepare(48000,256);engine.setProject(project);
    Studio s(engine);
    s.select(4,0);
    s.arcId=project->tracks.at(4).devices.at(0).id;
    auto press=[&](WT cmd,int index=0) {wavePress(s,{{},Action::WaveEdit,int(cmd),index},false,false);};
    press(WT::Open);
    auto* dev=engine.device(s.arcId);
    REQUIRE(dev);
    const float oldAmp=dev->get("ampA"),oldMod=dev->get("modA");
    const auto previous=s.past.size();
    press(WT::Analyze);
    REQUIRE(s.file(Action::WaveImport,path));
    REQUIRE(s.wt->fit.valid);
    const float expected=s.wt->fit.result.attackMs;
    auto canvas=makeSoftwareCanvas(960,620);
    paintArcWindow(*canvas,s);
    CHECK(dev->get("ampA")==oldAmp);
    CHECK(previous==s.past.size());
    press(WT::FitTool,int(FitAction::Amp));
    CHECK(dev->get("ampA")==expected);
    CHECK(dev->get("modA")==oldMod);
    CHECK(previous+1==s.past.size());
    press(WT::FitTool,int(FitAction::Mod));
    CHECK(dev->get("modA")==expected);
    press(WT::Undo);
    CHECK(engine.device(s.arcId)->get("modA")==oldMod);
}

TEST_CASE("Extensible WAV imports honor the full subtype GUID and validate the extension","[fit33][wav]") {
    namespace fs=std::filesystem;
    struct Temp {
        fs::path path=fs::temp_directory_path()/("ghovlz-ext-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".wav");
        ~Temp() {std::error_code ec;fs::remove(path,ec);}
    } file;
    auto utf8=file.path.u8string();
    const std::string path(utf8.begin(),utf8.end());
    std::ostringstream original;
    const auto samples=testNote(true);
    REQUIRE(writeWav24(original,samples.data(),2,48000,48000));
    auto data=original.str();
    REQUIRE(data.substr(36,4)=="data");
    constexpr unsigned char extension[]{
        22,0,24,0,3,0,0,0,1,0,0,0,0,0,16,0,128,0,0,170,0,56,155,113};
    data.insert(36,reinterpret_cast<const char*>(extension),sizeof(extension));
    auto put32=[&](int i,uint32_t v) {
        for(int n=0;n<4;++n) data[i+n]=char(v>>(8*n));
    };
    put32(4,uint32_t(data.size()-8));put32(16,40);
    data[20]=char(0xfe);data[21]=char(0xff);
    WavData decoded;int frames=0;
    auto read=[&](int seconds) {
        std::ofstream(file.path,std::ios::binary).write(data.data(),data.size());
        return readWavPrefix(path,decoded,seconds,frames);
    };
    REQUIRE(read(0));
    CHECK(frames==48000);
    CHECK(decoded.interleaved.empty());
    REQUIRE(read(-1));
    REQUIRE(decoded.interleaved.size()==samples.size());
    CHECK(std::abs(decoded.interleaved[13728]-samples[13728])<.00001f);
    EnvelopeFit fit;std::string err;
    REQUIRE(fitEnvelopeWav(path,fit,err,0,-1,2));
    CHECK(fit.error<.06f);
    data[59]^=1;CHECK_FALSE(read(0));data[59]^=1;
    data[36]=19;CHECK_FALSE(read(0));data[36]=22;
    data[38]=32;CHECK_FALSE(read(0));data[38]=24;
    data[44]=6;CHECK_FALSE(read(0));
    data[44]=3;data[34]=32;data[38]=32;data[32]=8;
    CHECK(read(0)); // Float subtype and matching 32-bit container
    data[32]=6;CHECK_FALSE(read(0));
}
