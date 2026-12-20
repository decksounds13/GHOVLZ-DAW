#include "ui/Paint.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>

using namespace ghovlz;
namespace {
using A=Action;
struct GroupDesk {
    Engine e;
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    Engine& setup() {
        p->metronome=false;
        for(int r=0;r<4;++r) {
            Track t;
            t.id=t.name="part"+std::to_string(r);
            t.type=r==3?TrackType::Return:r==2?TrackType::Midi:TrackType::Audio;
            t.arm=r==0;
            t.output=r==0?"":"master";
            if(r==0) t.sends.push_back({"part3",-16.f,true});
            if(r!=1 && r!=3) t.editLink="linked";
            p->tracks.push_back(t);
        }
        e.setProject(p);e.prepare(48000,128);
        return e;
    }
    Studio s{setup()};
    GroupDesk() {s.panel=0;s.select(0);}
    void group(std::set<std::string> ids) {
        const auto count=s.past.size();
        s.trackSelection=std::move(ids);
        s.run(A::GroupTracks);
        REQUIRE(s.past.size()==count+1);
        REQUIRE(s.track(s.row)->type==TrackType::Group);
    }
    float level() {
        std::array<float,256> input,out;
        input.fill(.125f);
        e.process(out.data(),input.data(),128);
        return out[64];
    }
};
}

TEST_CASE("Group and fold use real bus routes without changing edit links or muting members","[groups25]") {
    GroupDesk d;auto& s=d.s;
    const auto baseline=d.level();
    REQUIRE(baseline>0.f);
    d.group({"part0","part2"});
    REQUIRE(s.row==3);
    const auto group=s.track(3)->id;
    CHECK(s.track(3)->name=="Group 1");
    CHECK(s.track(3)->output=="master");
    CHECK(s.track(0)->output==group);
    CHECK(s.track(2)->output==group);
    CHECK(s.track(1)->output=="master");
    CHECK(s.track(0)->editLink=="linked");
    CHECK(s.track(2)->editLink=="linked");
    REQUIRE(s.track(0)->sends.size()==1);
    CHECK(s.track(0)->sends.front().target=="part3");
    CHECK(s.groupDepth(0)==1);CHECK(s.groupDepth(3)==0);
    CHECK(s.groupSize(3)==2);
    CHECK((s.arrangeRows(false)==std::vector<int>{3,0,2,1}));
    CHECK((s.arrangeRows(true)==std::vector<int>{3,0,2,1,4,5}));
    CHECK(d.level()==Catch::Approx(baseline));
    s.select(2);
    s.run(A::FoldGroup,3);
    CHECK(s.row==3);CHECK(s.track(3)->folded);
    CHECK((s.arrangeRows(true)==std::vector<int>{3,1,4,5}));
    CHECK(d.level()==Catch::Approx(baseline));
    CHECK(s.past.size()==1);
    s.run(A::Undo);
    CHECK(d.p->tracks.size()==4);
    CHECK(s.track(0)->output.empty());
    CHECK((s.arrangeRows(false)==std::vector<int>{0,1,2}));
    s.run(A::Redo);
    REQUIRE(d.p->tracks.size()==5);
    CHECK(s.track(3)->folded);
    s.run(A::FoldGroup,3);
    CHECK((s.arrangeRows(false)==std::vector<int>{3,0,2,1}));
}

TEST_CASE("Grouping a range containing a bus preserves its subtree and ungroup restores its parent","[groups25]") {
    GroupDesk d;auto& s=d.s;
    d.group({"part0","part2"});
    const auto inner=s.track(3)->id;
    d.group({inner,"part0","part1","part2"});
    REQUIRE(s.row==4);
    const auto outer=s.track(4)->id;
    CHECK(s.track(4)->name=="Group 2");
    CHECK(s.groupSize(4)==2);
    CHECK(s.groupDepth(0)==2);
    CHECK(s.track(0)->output==inner);
    CHECK(s.track(3)->output==outer);
    CHECK((s.arrangeRows(false)==std::vector<int>{4,3,0,2,1}));
    s.run(A::FoldGroup,3);s.run(A::FoldGroup,4);
    CHECK((s.arrangeRows(false)==std::vector<int>{4}));
    s.run(A::FoldGroup,4);
    CHECK((s.arrangeRows(false)==std::vector<int>{4,3,1}));
    s.run(A::UngroupTracks,3);
    REQUIRE(d.p->tracks.size()==5);
    CHECK_FALSE(d.p->findTrack(inner));
    CHECK(s.track(0)->output==outer);
    CHECK(s.track(2)->output==outer);
    CHECK((s.arrangeRows(false)==std::vector<int>{3,0,1,2}));
    s.run(A::Undo);
    REQUIRE(d.p->tracks.size()==6);
    CHECK(s.track(0)->output==inner);
    CHECK(s.track(3)->output==outer);
    CHECK(s.track(3)->folded);
    s.run(A::Redo);
    s.run(A::UngroupTracks,0);
    CHECK(d.p->tracks.size()==4);
    CHECK(s.track(2)->output=="master");
}

TEST_CASE("Mixed destinations, returns, stale selections and excessive depth fail atomically","[groups25]") {
    GroupDesk d;auto& s=d.s;
    d.group({"part0","part2"});
    const auto first=s.track(s.row)->id;
    auto reject=[&](std::set<std::string> selected) {
        const auto n=s.past.size(),size=d.p->tracks.size();
        s.trackSelection=std::move(selected);
        s.run(A::GroupTracks);
        CHECK(s.past.size()==n);
        CHECK(d.p->tracks.size()==size);
        CHECK(s.track(0)->output==first);
        CHECK(s.track(1)->output=="master");
    };
    reject({"part0","part1"});reject({"part3","part1"});
    reject({"part0","missing"});reject({"master"});
    // A route may use up to sixteen groups. Wrapping it again would exceed
    // both the graph depth and the arrangement's ancestry limit.
    for(int n=1;n<16;++n) d.group({s.track(s.row)->id});
    CHECK(s.groupDepth(0)==16);
    reject({s.track(s.row)->id});
    reject({"part0"});
    CHECK(s.arrangeRows(false).size()==19);
}

TEST_CASE("Ungroup releases child outputs and retains a configured group bus","[groups25]") {
    GroupDesk d;auto& s=d.s;
    d.group({"part0","part2"});
    const auto bus=s.track(3)->id;
    SECTION("return sends") {s.run(A::AddSend,3,4);}
    SECTION("automation") {d.p->automation.push_back({"track:"+bus+":gain",{{0,-8}}});}
    SECTION("device rack") {
        DeviceState device;
        device.type="utility";device.name="Utility";device.id="group-gain";
        s.track(3)->devices.push_back(device);
    }
    SECTION("MIDI mappings") {REQUIRE(d.p->bindMidi(0,14,"track:"+bus+":pan"));}
    const auto count=s.past.size();
    s.run(A::UngroupTracks,3);
    REQUIRE(d.p->tracks.size()==5);
    CHECK(s.track(3)->id==bus);
    CHECK(s.groupSize(3)==0);
    CHECK(s.track(0)->output=="master");
    CHECK(s.track(2)->output=="master");
    s.run(A::UngroupTracks,3);
    CHECK(s.past.size()==count+1);
    s.run(A::Undo);
    CHECK(s.groupSize(3)==2);
}

TEST_CASE("Nested group disclosure and membership survive project reopen","[groups25]") {
    namespace fs=std::filesystem;
    GroupDesk d;auto& s=d.s;
    d.group({"part0","part2"});
    d.group({s.track(3)->id,"part1"});
    s.run(A::FoldGroup,3);
    auto folder=fs::temp_directory_path()/("ghovlz-groups-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(d.p->saveToFolder(folder.string()));
    Project copy;
    REQUIRE(copy.loadFromFolder(folder.string()));
    s.reset(std::move(copy));
    REQUIRE(s.track(3)->folded);
    CHECK(s.groupDepth(2)==2);
    CHECK((s.arrangeRows(true)==std::vector<int>{4,3,1,5,6}));
    fs::remove(folder/"project.json");fs::remove(folder/"audio");fs::remove(folder);
}
