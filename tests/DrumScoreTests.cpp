#include "engine/StemSplit.h"
#include "io/WavFile.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>
#include <vector>

namespace {
using namespace ghovlz;
using Times=std::vector<double>;
constexpr std::array<std::string_view,5> groups{"KD","SD","HH","TT","CY"};
constexpr std::array<int,8> drumGroup{0,1,2,2,3,3,4,4};
struct Tally {
    int hits=0,predictions=0,labels=0;
    void score(Times& actual,Times& expected) {
        std::sort(actual.begin(),actual.end());
        std::sort(expected.begin(),expected.end());
        predictions+=int(actual.size());
        labels+=int(expected.size());
        constexpr double tolerance=.05+1.e-9;
        for(size_t i=0,j=0;i<expected.size() && j<actual.size();) {
            if(expected[i]+tolerance<actual[j]) ++i;
            else if(actual[j]+tolerance<expected[i]) ++j;
            else {++i;++j;++hits;}
        }
    }
};
TEST_CASE("A drum prediction cannot match two close reference hits","[drum-score]") {
    Times expected{1.,1.04,1.4},actual{1.45,1.01,2.1};
    Tally t;
    t.score(actual,expected);
    CHECK(t.hits==2);
    CHECK(t.predictions==3);
    CHECK(t.labels==3);
}

// Opt in with a directory of local, licensed pairs. No network access or
// dataset dependency in the normal build or test run.
TEST_CASE("Compare local full mixes with annotated drum onsets","[.score-drums]") {
    namespace fs=std::filesystem;
    const auto* dir=std::getenv("GHOVLZ_DRUM_EVAL");
    if(!dir) SKIP("Set GHOVLZ_DRUM_EVAL to a directory of local WAV and label pairs");
    constexpr std::string_view suffix="_MIX.wav";
    std::vector<fs::path> mixes;
    for(auto& entry:fs::directory_iterator(fs::u8path(dir)))
        if(entry.is_regular_file() && entry.path().filename().string().ends_with(suffix)) mixes.push_back(entry.path());
    REQUIRE_FALSE(mixes.empty());
    std::sort(mixes.begin(),mixes.end());
    std::cout<<"mix,class,matched,predicted,labeled\n";
    for(auto& file:mixes) {
        const auto name=file.filename().string();
        const auto stem=name.substr(0,name.size()-suffix.size());
        CAPTURE(name);
        std::ifstream labels(file.parent_path()/(stem+"_class.txt"));
        REQUIRE(labels.is_open());
        std::array<Times,5> expected,actual;
        double seconds;
        std::string group;
        while(labels>>seconds) {
            REQUIRE(bool(labels>>group));
            REQUIRE(std::isfinite(seconds));
            if(group=="OT") continue;
            auto it=std::find(groups.begin(),groups.end(),group);
            REQUIRE(it!=groups.end());
            expected[it-groups.begin()].push_back(seconds);
        }
        REQUIRE(labels.eof());
        WavData wav;
        REQUIRE(readWav(file.string(),wav));
        // One quarter note equals one second, with no quantization.
        const AnalysisAudio source{wav.interleaved,wav.channels,wav.sampleRate,60.};
        auto stems=splitStems(source);
        auto drums=source;
        drums.pcm=stems.pcm[0];
        REQUIRE(drums.pcm.size()==source.pcm.size());
        for(const auto& n:analyzeDrumStem(drums,source,halpernMap)) {
            auto it=std::find(halpernMap.begin(),halpernMap.end(),n.pitch);
            REQUIRE(it!=halpernMap.end());
            actual[drumGroup[it-halpernMap.begin()]].push_back(n.startQ);
        }
        for(size_t k=0;k<groups.size();++k) {
            Tally t;
            t.score(actual[k],expected[k]);
            std::cout<<stem<<','<<groups[k]<<','<<t.hits<<','<<t.predictions<<','<<t.labels<<'\n';
        }
    }
}
}

