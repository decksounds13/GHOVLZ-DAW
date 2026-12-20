#include "dsp/AnalogCompatibility.h"
#include "dsp/Chains.h"
#include "dsp/PresetFile.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <fstream>

using namespace ghovlz;
namespace {
namespace fs=std::filesystem;
using Json=nlohmann::json;
struct AnalogFiles {
    fs::path dir=fs::temp_directory_path()/("ghovlz-analog-compat-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path project=dir/"project.json",preset=dir/"legacy.ghpreset",chain=dir/"legacy.ghchain";
    AnalogFiles(){fs::create_directories(dir);}
    ~AnalogFiles(){std::error_code ec;fs::remove_all(dir,ec);}
    void writeLegacy(const Json& params) const {
        std::ofstream(preset)<<Json{{"type","analog"},{"version",1},{"params",params}};
        Json item{{"type","analog"},{"inputTrim",-3},{"outputTrim",2},{"bypass",true},{"params",params}};
        std::ofstream(chain)<<Json{{"version",1},{"name","Old chain"},{"devices",Json::array({item})}};
    }
};

Json legacyControls() {
    return {{"lowX",180},{"highX",3200},{"lowDrive",5},{"lowFlavor",2},
        {"midDrive",9.25},{"midFlavor",0},{"highDrive",3},{"highFlavor",2},
        {"tolerance",.25f},{"drift",.2f},{"speed",.33f},{"react",.35f},
        {"mix",1},{"output",0},{"lowMotion",.3f},{"midMotion",.7f},{"highMotion",.57f}};
}
}

TEST_CASE("Sparse Analog projects preserve Classic controls, automation, device identity and MIDI mappings","[analog-compat]") {
    AnalogFiles files;
    std::ofstream(files.project)<<R"({
        "master":{"id":"master","type":"master","devices":[{"id":"untouched","type":"analog"}]},
        "tracks":[{"id":"gtr","devices":[
            {"id":"pre","type":"tape"},{"id":"color","type":"analog","params":{"midDrive":9.25,"highMotion":0.57}},
            {"id":"post","type":"analog","params":{"upperDrive":11}}],
            "clips":[{"id":"clip","automation":[{"id":"device:color:lowFlavor","points":[{"q":0,"v":2}]}]}]}],
        "automation":[{"id":"device:color:highMotion","points":[{"q":3,"v":0.4}]}],
        "midiBindings":[{"channel":1,"cc":18,"id":"device:color:midDrive"},
                        {"channel":2,"cc":19,"id":"device:untouched:highFlavor"}]
    })";
    Project p;
    for (int pass=0;pass<2;++pass) {
        REQUIRE(p.loadFromFolder(files.dir.string()));
        const auto& d=p.tracks.at(0).devices.at(1);
        CHECK(d.id=="color");
        CHECK(d.params.at("midDrive")==9.25f);
        CHECK(d.params.at("highMotion")==.57f);
        CHECK(d.params.at("bands")==0);
        CHECK(p.master.devices.at(0).params.at("bands")==0);
        const auto& current=p.tracks.at(0).devices.at(2).params;
        if (current.contains("bands")) CHECK(current.at("bands")==1);
        CHECK(p.automation.at(0).id=="device:color:highMotion");
        CHECK(p.tracks.at(0).clips.at(0).automation.at(0).id=="device:color:lowFlavor");
        REQUIRE(p.midiBindings.size()==2);
        CHECK(p.midiBindings[0].id=="device:color:midDrive");
        CHECK(p.midiBindings[1].id=="device:untouched:highFlavor");
        REQUIRE(p.saveToFolder(files.dir.string()));
    }
}

TEST_CASE("New untouched Analog devices persist Four and preserve appended controls in chains and presets","[analog-compat]") {
    AnalogFiles files;
    auto live=createDevice("analog");
    REQUIRE(live->get("bands")==1);
    for (size_t i=0;i<classicAnalogControls.size();++i)
        CHECK(live->params.at(i).id==classicAnalogControls[i]);
    auto p=Project::makeEmpty();
    p.master.devices.push_back({"a","analog"});
    REQUIRE(p.saveToFolder(files.dir.string()));
    Project loaded;
    REQUIRE(loaded.loadFromFolder(files.dir.string()));
    CHECK(loaded.master.devices.at(0).params.at("bands")==1);
    live->set("upperDrive",13);
    std::string error;
    REQUIRE(savePresetFile(files.preset,*live,error));
    std::map<std::string,float> values;
    REQUIRE(loadPresetFile(files.preset,*live,values,error));
    CHECK(values.at("bands")==1);
    CHECK(values.at("upperDrive")==13);
    EffectChain chain{"Sparse",p.master.devices};
    REQUIRE(saveChainFile(files.chain,chain,error));
    REQUIRE(loadChainFile(files.chain,chain,error));
    CHECK(chain.devices.at(0).params.at("bands")==1);
}

TEST_CASE("Analog presets and chains restore Classic with deterministic defaults and 0.19 audio","[analog-compat]") {
    AnalogFiles files;
    files.writeLegacy(legacyControls());
    std::string error;
    auto live=createDevice("analog");
    const auto upper=live->get("upperDrive");
    live->set("upperDrive",29);
    std::map<std::string,float> values;
    EffectChain chain;
    REQUIRE(loadPresetFile(files.preset,*live,values,error));
    REQUIRE(loadChainFile(files.chain,chain,error));
    const auto& state=chain.devices.at(0);
    CHECK(state.inputTrim==-3);
    CHECK(state.outputTrim==2);
    CHECK(state.bypass);
    CHECK(state.params==values);
    CHECK(values.size()==live->params.size());
    CHECK(values.at("bands")==0);
    CHECK(values.at("upperDrive")==upper);
    for (const auto& [key,value]:values) live->set(key,value);
    REQUIRE(savePresetFile(files.preset,*live,error));
    REQUIRE(saveChainFile(files.chain,chain,error));
    REQUIRE(loadPresetFile(files.preset,*live,values,error));
    REQUIRE(loadChainFile(files.chain,chain,error));
    CHECK(values==chain.devices.at(0).params);
    CHECK(values.at("bands")==0);

    // Reference samples captured from the 17-control device before upgrading.
    AudioBuffer a(2,1024);
    for (int i=0;i<a.frames;++i)
        a.ch(0)[i]=a.ch(1)[i]=.35f*std::sin(.011f*i)+.23f*std::sin(.09f*i)+.2f*std::sin(.79f*i);
    MidiBuffer midi;
    live->prepare(48000,1024);
    live->process(a,midi);
    constexpr int frames[]={20,69,119,189,268,503,811,1023};
    constexpr float expected[2][8]={
        {.36061102f,-.15205231f,.09841232f,-.10044365f,-.32829067f,.17713739f,.066202126f,-.62304437f},
        {.35130426f,-.15205446f,.095536977f,-.10606726f,-.33947948f,.17188105f,.063764594f,-.61975247f}};
    for(int c=0;c<2;++c) for(int i=0;i<8;++i)
        CHECK(a.ch(c)[frames[i]]==Catch::Approx(expected[c][i]).margin(.00002));
}

TEST_CASE("Analog migration rejects incomplete, mixed and out-of-range legacy files atomically","[analog-compat]") {
    AnalogFiles files;
    auto live=createDevice("analog");
    auto params=legacyControls();
    SECTION("Incomplete") {params.erase("speed");}
    SECTION("Unknown control") {params.erase("speed");params["future"]=1;}
    SECTION("New key in old layout") {params.erase("speed");params["bands"]=1;}
    SECTION("Partial upgrade") {params["bands"]=0;}
    SECTION("Fractional choice") {params["midFlavor"]=.5;}
    SECTION("Invalid range") {params["midDrive"]=31;}
    files.writeLegacy(params);
    std::map<std::string,float> values{{"sentinel",1}};
    EffectChain chain{"Unchanged",{}};
    std::string error;
    CHECK_FALSE(loadChainFile(files.chain,chain,error));
    CHECK(chain.name=="Unchanged");
    CHECK_FALSE(loadPresetFile(files.preset,*live,values,error));
    CHECK(values.at("sentinel")==1);
}
