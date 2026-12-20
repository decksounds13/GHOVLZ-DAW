#include "host/AuditionWorker.h"
#include "model/Project.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace ghovlz;
namespace {
const std::string scanner=GHOVLZ_TEST_SCANNER;
double wetRatio(const Media& clip) {
    const auto& x=clip.interleaved;
    // Two beats at 120 BPM. Skip the fade and tail.
    const size_t span=2*clip.sampleRate;
    REQUIRE(x.size()>=2*span);
    double dry=0,wet=0;
    for(size_t i=1000;i<span-1000;++i) {
        dry+=x[i]*x[i];
        wet+=x[i+span]*x[i+span];
    }
    REQUIRE(dry>0);
    return std::sqrt(wet/dry);
}
void workerFixture(const std::string& path,bool legacy) {
    std::string error;
    const auto names=queryPluginPrograms(scanner,path,{},error);
    INFO(error);
    REQUIRE(error.empty());
    REQUIRE(names==std::vector<std::string>{"Unity","Half","Boost"});
    DeviceState state;
    state.type=legacy?"vst2":"vst3";
    state.name="Half";
    state.pluginPath=path;
    state.state="program:1";
    const auto audio=auditionPlugin(scanner,state,false,44100,120,{},error);
    INFO(error);
    REQUIRE(audio);
    CHECK(error.empty());
    CHECK(audio->sampleRate==44100);
    CHECK(audio->channels==2);
    CHECK(std::abs(wetRatio(*audio)-.5)<.001);
    CHECK(state.pluginPath==path);
    CHECK(state.name=="Half");
    CHECK_FALSE(state.state.empty());
    CHECK_FALSE(state.state.starts_with("program:"));
    CHECK(state.params.at(legacy?"p0":"Gain")==.25f);
    auto saved=state;
    auto replay=auditionPlugin(scanner,saved,false,48000,120,{},error);
    REQUIRE(replay);
    CHECK(std::abs(wetRatio(*replay)-.5)<.001);
    // Direct dragging skips audio rendering but must recall the same program.
    state.state="program:2";
    REQUIRE(resolvePluginPreset(scanner,state,{},error));
    CHECK(state.params.at(legacy?"p0":"Gain")==.75f);
    CHECK_FALSE(state.state.starts_with("program:"));
    replay=auditionPlugin(scanner,state,false,48000,120,{},error);
    REQUIRE(replay);
    CHECK(std::abs(wetRatio(*replay)-1.5)<.001);
}
}

TEST_CASE("Isolated VST3 program preview returns the patch actually heard","[worker29]") {
    workerFixture(GHOVLZ_TEST_GAIN,false);
}
#if defined(_WIN32)
TEST_CASE("Isolated VST2 preview recalls the chunk and saved host controls","[worker29]") {
    workerFixture(GHOVLZ_TEST_VST2,true);
    DeviceState state;
    state.pluginPath=GHOVLZ_TEST_VST2;
    state.params["p0"]=.125f;
    std::string error;
    auto clip=auditionPlugin(scanner,state,false,48000,120,{},error);
    REQUIRE(clip);
    CHECK(std::abs(wetRatio(*clip)-.25)<.001);
}
#endif
TEST_CASE("Cancelled and failed plug-in previews never overwrite an input snapshot","[worker29]") {
    std::string error;
    std::stop_source stop;
    stop.request_stop();
    DeviceState state;
    state.pluginPath=GHOVLZ_TEST_GAIN;
    state.state="program:0";
    state.params["Gain"]=.1f;
    CHECK_FALSE(auditionPlugin(scanner,state,false,48000,120,stop.get_token(),error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(resolvePluginPreset(scanner,state,stop.get_token(),error));
    CHECK_FALSE(auditionPlugin(scanner,state,false,0,120,{},error));
    CHECK_FALSE(auditionPlugin(scanner,state,false,48000,std::numeric_limits<double>::infinity(),{},error));
    CHECK_FALSE(auditionPlugin("",state,false,48000,120,{},error));
    CHECK(state.state=="program:0");
    for(const auto* malformed:{"program:x","program:99999","file:missing.vstpreset"}) {
        state.state=malformed;
        CHECK_FALSE(resolvePluginPreset(scanner,state,{},error));
        CHECK_FALSE(error.empty());
        CHECK(state.state==malformed);
        CHECK(state.params.at("Gain")==.1f);
    }
}

TEST_CASE("A crashing VST is contained and the next audition still works","[worker29]") {
    std::string error;
    CHECK(queryPluginPrograms(scanner,GHOVLZ_TEST_CRASH,{},error).empty());
    CHECK_FALSE(error.empty());
    CHECK_FALSE(queryPluginPrograms(scanner,GHOVLZ_TEST_GAIN,{},error).empty());
    CHECK(error.empty());
}
