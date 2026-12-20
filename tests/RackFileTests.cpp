#include "dsp/LayerRack.h"
#include "dsp/Chains.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <limits>
#include <set>

using namespace ghovlz;
namespace {
using Json=nlohmann::json;
struct RackTemp {
    std::filesystem::path path=std::filesystem::temp_directory_path()/
        ("ghovlz-rack-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".ghrack");
    ~RackTemp() {std::error_code ec;std::filesystem::remove(path,ec);}
    void write(const std::string& data) {
        std::ofstream out(path,std::ios::binary|std::ios::trunc);
        out.write(data.data(),std::streamsize(data.size()));
        out.close();
        REQUIRE(out.good());
    }
};
}

TEST_CASE("Default racks have stable IDs and only admit supported native stages","[rackfile31]") {
    for(const bool synth:{true,false}) {
        const auto initial=defaultRack(synth);
        REQUIRE(initial.layers.size()==1);
        CHECK(initial.layers[0].uid==1);
        CHECK(initial.nextUid==(synth?3:2));
        CHECK(initial.layers[0].stages.size()==size_t(synth));
        if(synth) CHECK(initial.layers[0].stages[0].type=="arc");
        const auto text=encodeRack(initial);
        RackLayout decoded;
        std::string error;
        REQUIRE(decodeRack(text,synth,decoded,error));
        CHECK(error.empty());
        CHECK(encodeRack(decoded)==text);
        for(const auto& type:{"vst2","vst3","sampler","missing","instrumentrack","effectrack","velocity","chord"})
            CHECK_FALSE(allowedRackStage(type,synth));
        for(const auto& type:{"arc","wavetable","drumrack","beatbox"})
            CHECK(allowedRackStage(type,synth)==synth);
        for(const auto& chain:factoryChains()) for(const auto& d:chain.devices)
            CHECK(allowedRackStage(d.type,synth));
    }
}

TEST_CASE("Rack decoding bounds layer and device counts and rejects ambiguous identities","[rackfile31]") {
    RackLayout full;
    for(int i=0;i<8;++i) {
        auto& layer=full.layers.emplace_back();
        layer.uid=full.nextUid++;
        layer.name="Parallel "+std::to_string(i+1);
        if(i<4) for(int n=0;n<8;++n) layer.stages.push_back({full.nextUid++,"utility"});
    }
    const auto us=full.layers.front().stages.front().uid;
    full.mappings={{0,stageKey(us,"gain"),.8f,.2f},{0,stageKey(us,"@input"),0,1},
                   {7,stageKey(us,"@bypass"),0,1},{2,stageKey(us,"@output"),.1f,.9f}};
    std::string error;
    RackLayout out;
    const auto valid=encodeRack(full);
    REQUIRE(decodeRack(valid,false,out,error));
    CHECK(encodeRack(out)==valid);
    auto bad=[&](const RackLayout& layout,bool synth=false) {
        CHECK_FALSE(decodeRack(encodeRack(layout),synth,out,error));
        CHECK_FALSE(error.empty());
        CHECK(encodeRack(out)==valid);
    };
    bad({});
    auto invalid=full;
    invalid.layers.push_back({invalid.nextUid++,"Extra",{}});
    bad(invalid);
    invalid=full;
    invalid.layers[4].stages.push_back({invalid.nextUid++,"filter"});
    bad(invalid);
    invalid=full;
    invalid.layers[0].stages.push_back(invalid.layers[1].stages.back());
    invalid.layers[1].stages.pop_back();
    bad(invalid);
    invalid=full;
    --invalid.nextUid;
    bad(invalid);
    invalid=full;
    invalid.layers[1].uid=us;
    bad(invalid);
    invalid=full;
    invalid.layers[0].stages.back().uid=us;
    bad(invalid);
    invalid=full;
    invalid.layers[0].name="  ";
    bad(invalid);
    invalid=defaultRack(true);
    bad(invalid);
    invalid.layers[0].stages.push_back({invalid.nextUid++,"wavetable"});
    bad(invalid,true);
    invalid.layers[0].stages.front().type="filter";
    bad(invalid,true);
    invalid.layers[0].stages.back().type="instrumentrack";
    bad(invalid,true);
    invalid.layers[0].stages.back().type="vst3";
    bad(invalid,true);
    for(const auto& target:{"macro1","l1.gain","d2.unknown","d999.gain","d2.@output"}) {
        invalid=full;
        invalid.mappings[0].target=target;
        bad(invalid);
    }
    invalid=full;
    invalid.mappings[0].macro=8;
    bad(invalid);
    invalid=full;
    invalid.mappings[0].low=-.1f;
    bad(invalid);
    invalid=full;
    invalid.mappings[0].high=1.1f;
    bad(invalid);
    auto json=Json::parse(valid);
    json["nextUid"]=std::numeric_limits<uint64_t>::max();
    CHECK_FALSE(decodeRack(json.dump(),false,out,error));
    CHECK_FALSE(decodeRack("{\"version\":1,"+valid.substr(1),false,out,error));
    CHECK_FALSE(decodeRack(std::string(24,'[')+std::string(24,']'),false,out,error));
    CHECK(encodeRack(out)==valid);
}

TEST_CASE("Rack files complete sparse snapshots, strip project identity and reject corrupt edits","[rackfile31]") {
    RackTemp file;
    DeviceState d;
    d.type="effectrack";
    d.name="Parallel Test";
    d.id="track-10-device-3";
    d.inputTrim=-11;
    d.outputTrim=2;
    d.bypass=true;
    auto layout=defaultRack(false);
    layout.layers.push_back({3,"Width",{{4,"utility"}}});
    layout.nextUid=5;
    layout.mappings={{1,"d4.width",1,0}};
    d.state=encodeRack(layout);
    d.params={{"l3.gain",-8},{"l3.solo",1},{"macro2",.25f},{"d4.@input",-3},{"d4.width",1.5f}};
    std::string error;
    REQUIRE(saveRackFile(file.path,d,error));
    DeviceState actual;
    actual.id="old";
    REQUIRE(loadRackFile(file.path,actual,error));
    CHECK(actual.name==d.name);
    CHECK(actual.type==d.type);
    CHECK(actual.state==d.state);
    CHECK(actual.bypass);
    CHECK(actual.inputTrim==-11);
    CHECK(actual.outputTrim==2);
    CHECK(actual.id.empty());
    CHECK(actual.pluginPath.empty());
    CHECK(actual.params.at("l1.gain")==0);
    CHECK(actual.params.at("d4.@bypass")==0);
    for(const auto& [key,value]:d.params) CHECK(actual.params.at(key)==value);
    const auto before=actual;
    auto broken=d;
    broken.params.at("macro2")=std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(saveRackFile(file.path,broken,error));
    broken=d;
    broken.pluginPath="external.dll";
    CHECK_FALSE(saveRackFile(file.path,broken,error));
    broken=d;
    broken.params["unknown"]=1;
    CHECK_FALSE(saveRackFile(file.path,broken,error));
    broken=d;
    broken.params["l1.velLow"]=93;
    broken.params["l1.velHigh"]=80;
    CHECK_FALSE(saveRackFile(file.path,broken,error));
    REQUIRE(loadRackFile(file.path,actual,error));
    CHECK(actual.params==before.params);
    Json json;
    {std::ifstream in(file.path);in>>json;}
    CHECK_FALSE(json.contains("id"));
    CHECK_FALSE(json.contains("pluginPath"));
    auto bad=[&](const Json& input) {
        file.write(input.dump());
        CHECK_FALSE(loadRackFile(file.path,actual,error));
        CHECK_FALSE(error.empty());
        CHECK(actual.params==before.params);
        CHECK(actual.state==before.state);
    };
    auto j=json;
    j["type"]="utility";
    bad(j);
    j=json;
    j["layout"]["layers"][1]["stages"][0]["type"]="vst2";
    bad(j);
    j=json;
    j["params"].erase("l3.gain");
    bad(j);
    j=json;
    j["params"]["l3.solo"]=.5;
    bad(j);
    j=json;
    j["params"]["l3.keyLow"]=128;
    bad(j);
    j=json;
    j["outputTrim"]=19;
    bad(j);
    file.write("{\"version\":1,"+json.dump().substr(1));
    CHECK_FALSE(loadRackFile(file.path,actual,error));
    file.write(std::string(1024*1024+1,' '));
    CHECK_FALSE(loadRackFile(file.path,actual,error));
    CHECK(actual.params==before.params);
}

TEST_CASE("Factory racks round trip, wire their controls and process real signals","[rackfile31]") {
    int instruments=0,effects=0;
    std::set<std::string> names;
    RackTemp temp;
    for(const auto& d:factoryRacks()) {
        INFO(d.name);
        const bool synth=d.type=="instrumentrack";
        REQUIRE(isLayerRack(d.type));
        CHECK(names.insert(d.name).second);
        synth?++instruments:++effects;
        std::string error;
        RackLayout layout;
        const bool valid=decodeRack(d.state,synth,layout,error);
        INFO(error);
        REQUIRE(valid);
        REQUIRE(layout.layers.size()>=2);
        std::set<int> macros;
        for(const auto& m:layout.mappings) macros.insert(m.macro);
        CHECK(macros.size()==8);
        const bool saved=saveRackFile(temp.path,d,error);
        INFO(error);
        REQUIRE(saved);
        DeviceState copy;
        REQUIRE(loadRackFile(temp.path,copy,error));
        CHECK(copy.state==d.state);
        CHECK(copy.params==d.params);
        auto live=makeLayerRack(copy.type,layout);
        REQUIRE(live);
        for(const auto& [key,value]:copy.params) live->set(key,value);
        live->prepare(48000,256);
        AudioBuffer audio(2,256);
        MidiBuffer midi;
        midi.add(0,0x90,36,72);
        midi.add(0,0x90,46,108);
        midi.add(0,0x90,60,103);
        float peak=0;
        for(int block=0;block<64;++block) {
            audio.clear();
            if(!synth) for(int i=0;i<audio.frames;++i)
                audio.ch(0)[i]=audio.ch(1)[i]=.2f*std::sin((256*block+i)*.056f);
            live->process(audio,midi);
            midi.clear();
            REQUIRE(std::all_of(audio.data.begin(),audio.data.end(),[](float v){return std::isfinite(v);}));
            peak=std::max(peak,audio.peak());
        }
        CHECK(peak>.001f);
    }
    REQUIRE(instruments>=3);
    REQUIRE(effects>=3);
}
