#include "ui/DeviceSearch.h"
#include "dsp/Devices.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>

using namespace ghovlz;
namespace {
const auto delay=pluginSearchItem({"C:\\Plugins\\Spaces\\Echo Bloom.vst3","Echo Bloom","Amber Audio","Fx|Delay"});
const auto keys=pluginSearchItem({"C:\\Plugins\\Keys\\Glass.DLL","Glass Keys","Violet","Instrument|Synth"});
bool has(const std::vector<std::string>& values,const std::string& target) {
    return std::find(values.begin(),values.end(),target)!=values.end();
}
}

TEST_CASE("Shared device search ANDs independent metadata fields, partial terms and tags","[search]") {
    DeviceSearch search;
    CHECK(search.matches(delay,"  \t  "));
    CHECK(search.matches(delay,"vSt3  amBER dElAY bloom spaces"));
    CHECK(search.matches(delay,"c:/plugins/Spaces #delay"));
    CHECK_FALSE(search.matches(delay,"echo violet"));
    CHECK_FALSE(search.matches(delay,"#amber"));
    CHECK(search.matches(keys,"VST2 glass #instrument #sy"));
    CHECK_FALSE(search.matches(keys,"VST3 glass"));
    auto other=pluginSearchItem({"c:/plugins/tmp/../spaces/echo bloom.VST3","Any","Other","Other"});
    CHECK(other.key==delay.key);
    REQUIRE(search.toggleTag(delay.key,"#Late  Night"));
    CHECK(search.matches(other,"#late-night"));
    CHECK(search.matches(delay,"ECHO late Night"));
    CHECK_FALSE(search.matches(keys,"#late-night"));
    CHECK_FALSE(search.matches(delay,"#night"));
}

TEST_CASE("Native names, type IDs and production terms are all searchable","[search]") {
    DeviceSearch search;
    const auto types=nativeDeviceTypes();
    for (int i=0;i<int(types.size());++i) {
        const auto item=nativeSearchItem(i);
        CAPTURE(item.name);
        CHECK(item.key==types[i]);
        CHECK(search.matches(item,item.name));
        CHECK(search.matches(item,"native "+types[i]));
        CHECK_FALSE(search.factoryTags(item).empty());
        if (item.key=="compressor") CHECK(search.matches(item,"glue comp #dynamics"));
        if (item.key=="dyn") CHECK(search.matches(item,"OTT #multiband compression"));
        if (item.key=="arc") CHECK(search.matches(item,"#synth analog va fm oscillator sub"));
        if (item.key=="eq") CHECK(search.matches(item,"equaliser parametric EQ"));
        if (item.key=="arpeggiator") CHECK(search.matches(item,"arp #midi sequence"));
        if (item.key=="drumrack") CHECK(search.matches(item,"kit percussion drum rack"));
    }
    CHECK(nativeSearchItem(-1).key.empty());
    CHECK(nativeSearchItem(int(types.size())).key.empty());
}

TEST_CASE("Suggestions rank name prefixes, respect prior filters and deduplicate common tags","[search]") {
    DeviceSearch search;
    REQUIRE(search.toggleTag(delay.key,"warm"));
    REQUIRE(search.toggleTag(keys.key,"Warm"));
    REQUIRE(search.toggleTag(keys.key,"wavy"));
    const std::vector<SearchItem> items{keys,delay,delay};
    auto suggestions=search.suggestions(items,"Amber ec");
    REQUIRE_FALSE(suggestions.empty());
    CHECK(suggestions.front()=="Echo");
    CHECK(completeQuery("Amber ec",suggestions.front())=="Amber Echo");
    CHECK(completeQuery("Amber  ","#warm")=="Amber  #warm");
    CHECK(completeQuery("Amber #wa","warm")=="Amber #warm");
    CHECK(completeQuery("gl","Glass")=="Glass");
    CHECK(search.suggestions(items,"violet ec").empty());
    suggestions=search.suggestions(items,"vst3 #WA");
    REQUIRE(suggestions.size()==1);
    CHECK(suggestions[0]=="#warm");
    suggestions=search.suggestions({},"wa",true);
    REQUIRE(suggestions.size()==2);
    CHECK(suggestions[0]=="#warm");
    CHECK(suggestions[1]=="#wavy");
    CHECK(has(search.suggestions(items,"glass #ins"),"#instrument"));
    CHECK(has(search.suggestions(items,"amb"),"Amber"));
    CHECK(search.suggestions(items,"").size()<=12);
}

TEST_CASE("Custom tag normalization and limits are deterministic and reversible","[search]") {
    CHECK(normalizeTag(" #Hi  Hat  ")=="hi-hat");
    CHECK(normalizeTag("##bad").empty());
    CHECK(normalizeTag("#").empty());
    CHECK(normalizeTag("a/b").empty());
    CHECK(normalizeTag(std::string(25,'x')).empty());
    CHECK(normalizeTag(std::string(24,'x')).size()==24);
    DeviceSearch search;
    REQUIRE(search.toggleTag("eq","Bright"));
    CHECK(search.tags("eq")==std::vector<std::string>{"bright"});
    REQUIRE(search.toggleTag("eq","#BRIGHT"));
    CHECK(search.tags("eq").empty());
    CHECK_FALSE(search.toggleTag("","orphan"));
    for (int i=0;i<16;++i) REQUIRE(search.toggleTag("arc","tag"+std::to_string(i)));
    CHECK_FALSE(search.toggleTag("arc","overflow"));
    CHECK(search.tags("arc").size()==16);
    REQUIRE(search.toggleTag("arc","tag14"));
    CHECK(search.toggleTag("arc","replacement"));
}

TEST_CASE("Native stars and cross-format tags survive atomic updates and corrupt files","[search]") {
    namespace fs=std::filesystem;
    auto dir=fs::temp_directory_path()/("ghovlz-search-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup {
        fs::path directory;
        ~Cleanup() { std::error_code ec; fs::remove_all(directory,ec); }
    } cleanup{dir};
    auto path=dir/u8"pr\u00e9f\u00e9rences"/"devices.json";
    auto u8=path.u8string();
    std::string file(u8.begin(),u8.end());
    DeviceSearch search;
    search.favorites={"eq","arc",delay.key,"preset:dyn:OTT+"};
    REQUIRE(search.toggleTag("arc","#Bass"));
    REQUIRE(search.toggleTag(delay.key,"deep space"));
    REQUIRE(search.save(file));
    REQUIRE(search.toggleTag(keys.key,"chimes"));
    REQUIRE(search.save(file));
    DeviceSearch loaded;
    REQUIRE(loaded.load(file));
    CHECK(loaded.favorites.size()==3);
    CHECK(loaded.favorites.contains("preset:dyn:OTT+"));
    CHECK(loaded.favorites.contains("eq"));
    CHECK(loaded.favorites.contains("arc"));
    CHECK(has(loaded.tags("arc"),"bass"));
    CHECK(loaded.matches(delay,"#deep-space"));
    CHECK(loaded.matches(keys,"#chimes"));
    std::ofstream(path,std::ios::binary)<<"{";
    CHECK_FALSE(loaded.load(file));
    CHECK(loaded.matches(keys,"#chimes"));
    for (const auto& entry:fs::directory_iterator(path.parent_path())) CHECK(entry.path()==path);
}
