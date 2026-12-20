#include "ui/Rebuild.h"
#include "dsp/LayerRack.h"
#include "dsp/Presets.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <set>

using namespace ghovlz;
namespace {
RebuildInput source() {
    RebuildInput input;
    input.bpm=130;input.lengthQ=12;
    input.map=massive2Map;
    input.notes[0]={{.08,.12,input.map[0],.8f},{1.04,.15,input.map[1],.9f},
                    {2.47,.13,input.map[3],.6f},{3.74,.11,input.map[4],.7f},
                    {8.1,.12,input.map[6],.45f},{9.15,.12,input.map[0],.39f}};
    input.notes[1]={{.38,.6,29,.9f},{1.42,.5,41,.8f},{3.77,.7,29,.81f}};
    input.notes[2]={{.48,.32,67,.7f},{3.37,.2,65,.76f},{11.89,.9,60,.7f}};
    return input;
}
int countPitch(const Clip& clip,int pitch) {
    return int(std::count_if(clip.notes.begin(),clip.notes.end(),[=](const auto& n){return n.pitch==pitch;}));
}
}

TEST_CASE("Hard drop restores mapped drums inside active bars and keeps fills and breaks","[rebuild31]") {
    const auto input=source();
    RebuildRecipe r;
    r.quantize=1;
    auto plan=makeRebuild(input,r);
    REQUIRE(plan.tracks.size()==4);
    const auto& drums=plan.tracks[0];
    const auto& clip=drums.clips.at(0);
    CHECK(drums.volumeDb==r.drumsDb);
    REQUIRE(drums.devices.at(0).type=="beatbox");
    for(int i=0;i<8;++i) CHECK(drums.devices[0].params.at("note"+std::to_string(i))==input.map[i]);
    CHECK(countPitch(clip,input.map[0])==5);
    CHECK(countPitch(clip,input.map[1])==2);
    CHECK(countPitch(clip,input.map[3])==1);
    CHECK(countPitch(clip,input.map[4])==1);
    CHECK(countPitch(clip,input.map[6])==1);
    CHECK(std::none_of(clip.notes.begin(),clip.notes.end(),[](auto& n){return n.startQ>=4 && n.startQ<8;}));
    CHECK(clip.notes.front().startQ==0);
    CHECK(input.notes[0].front().startQ==.08);
    CHECK(plan.tracks[1].clips.front().notes.front().startQ==.5);
    CHECK(plan.tracks.back().clips.front().notes.front().pitch==29);
    CHECK(plan.tracks.back().clips.front().notes.front().startQ>.1);
}

TEST_CASE("Rebuild respects missing parts, filtered pads, original timing and compound meters","[rebuild31]") {
    auto input=source();
    RebuildRecipe r;
    r.sub=r.fourFloor=r.backbeat=false;
    r.movement=r.quantize=0;
    auto plan=makeRebuild(input,r);
    REQUIRE(plan.tracks.size()==3);
    for(int i=0;i<3;++i) {
        const auto& clip=plan.tracks[i].clips.front();
        CHECK(clip.automation.empty());
        REQUIRE(clip.notes.size()==input.notes[i].size());
        for(size_t j=0;j<clip.notes.size();++j) CHECK(clip.notes[j].startQ==input.notes[i][j].startQ);
    }
    input.notes[1].clear();input.notes[2].clear();
    input.numerator=6;input.denominator=8;
    input.notes[0]={{0,.1,input.map[0],1}};
    plan=makeRebuild(input,{});
    REQUIRE(plan.tracks.size()==1);
    const auto& clip=plan.tracks[0].clips.front();
    REQUIRE(clip.notes.size()==2);
    CHECK(clip.notes.back().startQ==1.5);
    CHECK(countPitch(clip,input.map[1])==0);
    input.notes[0]={{1,.1,input.map[1],.8f}};
    const auto missingKick=makeRebuild(input,{});
    REQUIRE(missingKick.tracks.size()==1);
    CHECK(countPitch(missingKick.tracks[0].clips.front(),input.map[0])==0);
}

TEST_CASE("Detached rebuilds have real instruments and editable clip-local movement","[rebuild31]") {
    for(int part=0;part<3;++part) {
        const auto& bank=factoryPresets(part?"arc":"beatbox");
        const auto names=rebuildPresets(part);
        REQUIRE_FALSE(names.empty());
        for(const auto& name:names) {
            CAPTURE(name);
            CHECK(std::any_of(bank.begin(),bank.end(),[&](const auto& p){return p.name==name;}));
        }
    }
    const auto in=source();
    RebuildRecipe r;
    r.lead="Laser Choir";r.kit="Deep 808";r.bass="Depth Charge";
    auto plan=makeRebuild(in,r);
    REQUIRE(plan.tracks.size()==4);
    CHECK(plan.tracks[0].devices[0].params.at("kit")==0);
    CHECK(plan.tracks[2].devices[0].name.find(r.lead)!=std::string::npos);
    std::set<std::string> ids;
    for(const auto& track:plan.tracks) {
        REQUIRE(track.type==TrackType::Midi);
        CHECK(track.output=="master");
        CHECK(ids.insert(track.id).second);
        for(const auto& d:track.devices) {
            CHECK(ids.insert(d.id).second);
            CHECK(d.pluginPath.empty());
        }
        const auto& clip=track.clips.at(0);
        CHECK(ids.insert(clip.id).second);
        CHECK(clip.lengthQ==in.lengthQ);
        for(const auto& n:clip.notes) {
            CHECK(n.startQ>=0);
            CHECK(n.lengthQ>0);
            CHECK(n.startQ+n.lengthQ<=clip.lengthQ);
        }
        const auto& d=track.devices.at(0);
        const auto prefix="device:"+d.id+":";
        for(const auto& lane:clip.automation) {
            REQUIRE(lane.id.starts_with(prefix));
            CHECK(d.params.contains(lane.id.substr(prefix.size())));
            REQUIRE_FALSE(lane.points.empty());
            double last=-1;
            for(const auto& p:lane.points) {
                CHECK(p.quarter>last);
                CHECK(p.quarter<clip.lengthQ);
                CHECK(std::isfinite(p.value));
                last=p.quarter;
            }
        }
    }
    const auto& bass=plan.tracks[1];
    const auto& d=bass.devices[0];
    REQUIRE(d.type=="instrumentrack");
    CHECK(bass.clips[0].automation.size()==3);
    CHECK(plan.tracks[2].clips[0].automation.size()==1);
    RackLayout layout;
    std::string error;
    REQUIRE(decodeRack(d.state,true,layout,error));
    CHECK(layout.layers.size()==2);
    CHECK(layout.layers[0].name==r.bass);
    CHECK(layout.mappings.size()==8);
    auto device=makeLayerRack(d.type,layout);
    REQUIRE(device);
    REQUIRE(device->params.size()==d.params.size());
    for(const auto& p:device->params) {
        const auto value=d.params.at(p.id);
        CHECK(value>=p.minV);
        CHECK(value<=p.maxV);
    }
}

TEST_CASE("Rebuild monitor plays the actual rack and lanes with finite stereo output","[rebuild31]") {
    auto input=source();
    input.lengthQ=2;
    auto plan=makeRebuild(input,{});
    REQUIRE(plan.tracks.size()==4);
    const auto clip=renderRebuildPreview(plan,input,24000);
    REQUIRE(clip);
    CHECK(clip->sampleRate==24000);
    CHECK(clip->channels==2);
    const auto& x=clip->interleaved;
    REQUIRE_FALSE(x.empty());
    CHECK(x.front()==0);
    CHECK(x.back()==0);
    CHECK(std::all_of(x.begin(),x.end(),[](float v){return std::isfinite(v) && std::abs(v)<.681f;}));
    CHECK(std::any_of(x.begin(),x.end(),[](float v){return std::abs(v)>.01f;}));
    plan.tracks[1].clips[0].automation.clear();
    const auto still=renderRebuildPreview(plan,input,24000);
    REQUIRE(still);
    CHECK_FALSE(std::ranges::equal(x,still->interleaved));
    plan.tracks[0].devices[0].type="vst3";
    CHECK_FALSE(renderRebuildPreview(plan,input,24000));
    input.notes[1].clear();input.notes[2].clear();input.lengthQ=180;
    const auto bounded=renderRebuildPreview(makeRebuild(input,{}),input,8000);
    REQUIRE(bounded);
    CHECK(bounded->interleaved.size()==2*30*8000);
}

TEST_CASE("Rebuild rejects invalid timing, missing sounds, mismatched maps and empty input","[rebuild31]") {
    auto input=source();
    auto invalid=RebuildRecipe{};
    invalid.kit="not a kit";
    CHECK(makeRebuild(input,invalid).tracks.empty());
    CHECK_FALSE(renderRebuildPreview({},input,48000));
    CHECK_FALSE(renderRebuildPreview(makeRebuild(input,{}),input,0));
    input.map[2]=input.map[3];
    CHECK(makeRebuild(input,{}).tracks.empty());
    input=source();
    input.denominator=0;
    CHECK(makeRebuild(input,{}).tracks.empty());
    input=source();
    input.bpm=0;
    CHECK(makeRebuild(input,{}).tracks.empty());
    input=source();
    input.notes={};
    CHECK(makeRebuild(input,{}).tracks.empty());
}
