#include "host/PluginHost.h"
#include "host/PluginPrograms.h"
#include "host/AuditionWorker.h"
#include "model/Project.h"
#include <catch2/catch_test_macros.hpp>
#include <bit>
#include <chrono>
#include <fstream>

using namespace ghovlz;
namespace {
namespace fs=std::filesystem;
struct PresetFixture {
    fs::path file;
    explicit PresetFixture(const std::string& extension):
        file(fs::temp_directory_path()/("ghovlz-program-"+std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count())+extension)) {}
    ~PresetFixture() {std::error_code ec;fs::remove(file,ec);}
    void write(const std::string& bytes) {
        std::ofstream out(file,std::ios::binary|std::ios::trunc);
        out.write(bytes.data(),std::streamsize(bytes.size()));
        out.close();
        REQUIRE(out.good());
    }
};
void integer(std::string& dst,size_t offset,uint64_t word,int n=4,bool big=false) {
    for(int i=0;i<n;++i) dst[offset+(big?n-1-i:i)]=char((word>>(i*8))&255);
}
void checkWorker(const fs::path& file,const std::string& plugin,const std::string& type,float value) {
    DeviceState patch;
    patch.type=type;
    patch.pluginPath=plugin;
    const auto path=file.u8string();
    patch.state="file:"+std::string(path.begin(),path.end());
    std::string error;
    const auto success=resolvePluginPreset(GHOVLZ_TEST_SCANNER,patch,{},error);
    INFO(error);
    REQUIRE(success);
    CHECK_FALSE(patch.state.starts_with("file:"));
    CHECK_FALSE(patch.state.empty());
    CHECK(patch.params.at(type=="vst3"?"Gain":"p0")==value);
}
void checkLevel(Device& d,float expected) {
    d.prepare(48000,256);
    MidiBuffer midi;
    AudioBuffer buf(2,128);
    for(auto& sample:buf.data) sample=.5f;
    d.process(buf,midi);
    CHECK(buf.ch(0)[0]==expected);
    CHECK(buf.ch(1)[127]==expected);
}
void recallProgram(const std::string& path,const std::string& gain) {
    PluginHost host;
    std::string error;
    auto device=host.instantiate(path,error);
    INFO(error);
    REQUIRE(device);
    REQUIRE(pluginPrograms(*device)==std::vector<std::string>{"Unity","Half","Boost"});
    CHECK_FALSE(selectPluginProgram(*device,-1,error));
    CHECK_FALSE(selectPluginProgram(*device,3,error));
    REQUIRE(selectPluginProgram(*device,1,error));
    CHECK(error.empty());
    REQUIRE(device->find(gain));
    CHECK(device->find(gain)->target.load()==.25f);
    const auto state=device->pluginState();
    REQUIRE_FALSE(state.empty());
    checkLevel(*device,.25f);
    auto fresh=host.instantiate(path,error);
    REQUIRE(fresh);
    fresh->setPluginState(state);
    CHECK(fresh->find(gain)->target.load()==.25f);
    checkLevel(*fresh,.25f);
    // A restored program parameter must not overwrite edits made on top
    // of the recalled patch after the track is reloaded.
    auto edited=host.instantiate(path,error);
    REQUIRE(edited);
    edited->setPluginState(state);
    for(const auto& p:device->params) edited->set(p.id,p.target.load());
    edited->set(gain,.875f);
    checkLevel(*edited,.875f);
}
}

TEST_CASE("VST3 programs enumerate, play and restore in another instance","[program29]") {
    recallProgram(GHOVLZ_TEST_GAIN,"Gain");
}

TEST_CASE("VST3 preset files are checked for component identity and chunk bounds","[program29]") {
    PresetFixture file(".vstpreset");
    PluginHost host;
    std::string error;
    auto device=host.instantiate(GHOVLZ_TEST_GAIN,error);
    REQUIRE(device);
    std::string bytes(80,'\0');
    bytes.replace(0,4,"VST3");
    integer(bytes,4,1);
    bytes.replace(8,32,"A1B2C3D4111122223333444455556666");
    integer(bytes,40,52,8);
    integer(bytes,48,std::bit_cast<uint32_t>(1.5f));
    bytes.replace(52,4,"List");
    integer(bytes,56,1);
    bytes.replace(60,4,"Comp");
    integer(bytes,64,48,8);
    integer(bytes,72,4,8);
    auto wrong=bytes;
    wrong[8]='0';
    file.write(wrong);
    CHECK_FALSE(loadPluginPreset(*device,file.file,error));
    wrong=bytes;
    integer(wrong,72,64,8);
    file.write(wrong);
    CHECK_FALSE(loadPluginPreset(*device,file.file,error));
    CHECK(device->get("Gain")==.5f);
    file.write(bytes);
    REQUIRE(loadPluginPreset(*device,file.file,error));
    CHECK(error.empty());
    CHECK(device->get("Gain")==.75f);
    checkWorker(file.file,GHOVLZ_TEST_GAIN,"vst3",.75f);
    checkLevel(*device,.75f);
}

#if defined(GHOVLZ_TEST_VST2) && defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__))
TEST_CASE("VST2 indexed programs enumerate and survive chunk recall","[program29]") {
    recallProgram(GHOVLZ_TEST_VST2,"p0");
}

TEST_CASE("VST2 FXP accepts parameter and private chunk presets from the same plugin","[program29]") {
    PresetFixture file(".fxp");
    PluginHost host;
    std::string error;
    auto device=host.instantiate(GHOVLZ_TEST_VST2,error);
    REQUIRE(device);
    std::string bytes(60,'\0');
    bytes.replace(0,4,"CcnK");
    integer(bytes,4,52,4,true);
    bytes.replace(8,4,"FxCk");
    integer(bytes,12,1,4,true);
    integer(bytes,24,1,4,true);
    integer(bytes,56,std::bit_cast<uint32_t>(.75f),4,true);
    file.write(bytes);
    CHECK_FALSE(loadPluginPreset(*device,file.file,error));
    CHECK(device->get("p0")==.5f);
    integer(bytes,16,0x47484c47,4,true);
    file.write(bytes);
    REQUIRE(loadPluginPreset(*device,file.file,error));
    CHECK(device->get("p0")==.75f);
    checkWorker(file.file,GHOVLZ_TEST_VST2,"vst2",.75f);
    bytes.replace(8,4,"FPCh");
    integer(bytes,56,8,4,true);
    file.write(bytes);
    CHECK_FALSE(loadPluginPreset(*device,file.file,error));
    bytes.resize(68);
    integer(bytes,4,60,4,true);
    integer(bytes,60,std::bit_cast<uint32_t>(.5f));
    integer(bytes,64,std::bit_cast<uint32_t>(.25f));
    file.write(bytes);
    REQUIRE(loadPluginPreset(*device,file.file,error));
    CHECK(device->get("p0")==.5f);
    checkWorker(file.file,GHOVLZ_TEST_VST2,"vst2",.5f);
    checkLevel(*device,.125f);
}
#endif
