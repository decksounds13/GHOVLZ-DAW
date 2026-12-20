#include "ui/Paint.h"
#include "app/StudioCodex.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
using namespace ghovlz;
namespace {
using J=nlohmann::json;
using A=Action;
void prepareMix(Studio& s) {
    s.run(A::MixMidi);
    auto& m=s.analysis;
    m.source=2;m.fileName="PRIVATE_FILENAME";m.filePath="PRIVATE_PATH";m.bpm=s.p.bpm;
    m.result.lengthQ=8;
    m.result.original=std::make_shared<Media>();
    m.result.original->interleaved.resize(48000*8);
    m.result.notes[0]={{0,.1,24,.8f},{.5,.1,26,.5f},{1,.1,24,.8f}};
    m.result.notes[1]={{0,.5,42,.65f},{1,.5,45,.51f}};
    m.result.notes[2]={{.5,.25,66,.75f}};
    m.map=massive2Map;
    m.enabled[1]=false;m.map[1]=m.map[0];
    s.run(A::MixRebuild);
    REQUIRE(s.sound.source);
    CHECK_FALSE(s.analysis.open);
    CHECK(s.view==View::Assistant);
    CHECK(s.sound.source->input.notes[0].size()==2);
    CHECK(s.sound.source->input.notes[0][0].pitch==36);
}
J answer() {
    return {{"kit","Steel Room"},{"bass","Gargoyle"},{"lead","Glass Keys"},{"sub",false},
        {"fourFloor",false},{"backbeat",false},{"movement",20},{"quantize",0},
        {"drumsDb",-6},{"bassDb",-8},{"leadDb",-18},
        {"edits",J::array({{{"part",1},{"index",1},{"start",96},{"duration",48},{"pitch",43},{"velocity",102}}})}};
}
std::string envelope(const J& data) {
    return J{{"output",J::array({{{"type","function_call"},{"name","rebuild_mix"},{"arguments",data.dump()}}})}}.dump();
}
}
TEST_CASE("Mix to Rebuild protects the source and confirms unsaved changes","[remake31]") {
    Engine e;e.prepare(48000,256);
    auto p=std::make_shared<Project>(Project::makeShowcase());e.setProject(p);
    Studio s(e);s.select(0);prepareMix(s);
    const auto count=s.p.tracks.size();
    s.run(A::AgentDemo);
    REQUIRE(s.sound.take);
    CHECK(s.sound.take->plan.tracks.size()==4);
    CHECK(s.p.tracks.size()==count);
    CHECK_FALSE(s.sound.pending);
    s.run(A::AgentListen);CHECK(s.sound.previewPending);
    s.dirty=true;
    s.run(A::AgentApply);
    CHECK_FALSE(s.sound.previewPending);
    CHECK(s.request==A::RebuildNew);
    CHECK(s.p.tracks.size()==count);
    s.request=A::None;
    s.p.bpm+=5;s.applyRebuild();CHECK(s.p.tracks.size()==count);
    s.p.bpm-=5;s.applyRebuild();
    REQUIRE(s.p.tracks.size()==5);
    REQUIRE(s.p.tracks[0].mute);
    CHECK(s.p.media.count(s.p.tracks[0].clips.at(0).mediaId)==1);
    CHECK(s.p.tracks[1].devices.front().params.at("note0")==36);
    CHECK(s.p.tracks[2].devices.front().type=="instrumentrack");
    CHECK_FALSE(s.p.tracks[2].clips.front().automation.empty());
    CHECK(s.view==View::Arrangement);CHECK(s.row==1);
    CHECK_FALSE(s.sound.reference);
}
TEST_CASE("Rebuild prompts share bounded note data, accept the same plan on both routes and revert","[remake31]") {
    Engine e;e.prepare(48000,256);e.setProject(std::make_shared<Project>(Project::makeShowcase()));
    Studio s(e);s.select(0);prepareMix(s);
    s.sound.configured=true;
    s.sound.prompt="Fix second bass note";s.run(A::AgentRequest);
    auto job=s.sound.job();
    REQUIRE(s.sound.pending);
    auto raw=job.request("offline");
    CHECK(raw.find("PRIVATE_")==std::string::npos);
    auto request=J::parse(raw);
    CHECK(request.at("store")==false);
    studioCodex::Proposal proposal;
    REQUIRE(studioCodex::prepare(raw,proposal));
    std::string wrapped;
    REQUIRE(studioCodex::wrap(proposal,answer().dump(),wrapped));
    for(auto& body:{wrapped,envelope(answer())}) {
        auto reply=decodeSoundJob(job,body);
        REQUIRE(reply.take);
        CHECK(reply.take->input.notes[1].at(1).pitch==43);
        CHECK(reply.take->plan.tracks.size()==3);
        CHECK(reply.take->plan.tracks[2].volumeDb==-18);
    }
    auto bad=answer();bad["kit"]="untrusted.vst3";CHECK_FALSE(decodeSoundJob(job,envelope(bad)).take);
    bad=answer();bad["edits"][0]["index"]=3;CHECK_FALSE(decodeSoundJob(job,envelope(bad)).take);
    bad=answer();bad["drumsDb"]=12;CHECK_FALSE(decodeSoundJob(job,envelope(bad)).take);
    bad=answer();bad["edits"][0]["part"]=0;CHECK_FALSE(decodeSoundJob(job,envelope(bad)).take);
    bad=answer();bad["unknown"]=true;CHECK_FALSE(decodeSoundJob(job,envelope(bad)).take);
    s.receiveSound(decodeSoundJob(job,wrapped));
    REQUIRE(s.sound.take);
    CHECK(s.sound.source->input.notes[1][1].pitch==45);
    CHECK(s.sound.job().take->input.notes[1][1].pitch==43);
    s.run(A::AgentDemo);REQUIRE(s.sound.take);CHECK(s.sound.take->recipe.sub);
    s.run(A::AgentRevert);REQUIRE(s.sound.take);CHECK_FALSE(s.sound.take->recipe.sub);
    s.run(A::AgentDismiss);CHECK_FALSE(s.sound.take);CHECK(s.sound.source);
    s.run(A::AgentMode,WriteMidi);CHECK_FALSE(s.sound.source);
}
TEST_CASE("Studio hides credential controls, public users can configure or forget without a request","[remake31]") {
    Engine e;e.prepare(48000,256);e.setProject(std::make_shared<Project>(Project::makeShowcase()));
    Studio s(e);s.select(0);s.navigate(View::Assistant);
    s.run(A::AgentKey);CHECK(s.request==A::AgentKey);s.request=A::None;
    s.run(A::AgentForget);CHECK(s.request==A::AgentForget);s.request=A::None;
    s.sound.studio=true;s.sound.configured=true;
    s.run(A::AgentKey);CHECK(s.request==A::None);
    s.run(A::AgentForget);CHECK(s.request==A::None);
    s.run(A::AgentMode,RebuildMix);CHECK(s.analysis.open);s.run(A::MixClose);
    prepareMix(s);s.run(A::AgentDemo);
    for(auto w:{960,1440}) {
        auto canvas=makeSoftwareCanvas(w,w==960?620:900);
        paintFrame(*canvas,Frame{&s});
        for(auto action:{A::AgentRequest,A::AgentListen,A::AgentApply,A::AgentDemo}) {
            auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& t){return t.action==action;});
            REQUIRE(it!=s.targets.end());
            auto r=it->box;CHECK(s.hit(r.x+r.w/2,r.y+r.h/2).action==action);
        }
        for(auto& t:s.targets) CHECK_FALSE((t.action==A::AgentKey || t.action==A::AgentForget));
    }
}
