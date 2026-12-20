#include "ui/Paint.h"
#include "ui/MidiAudition.h"
#include "dsp/Devices.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>

using namespace ghovlz;
namespace {
using A=Action;
using Json=nlohmann::json;
std::string edited(const Json& effects,const Json& order=Json::array()) {
    const Json args={{"devices",effects},{"order",order}};
    const Json call={{"type","function_call"},{"name","propose_edits"},{"status","completed"},{"arguments",args.dump()}};
    return Json{{"status","completed"},{"error",nullptr},{"output",Json::array({call})}}.dump();
}
Json change(int slot,const std::string& id,float v) {
    Json item={{"slot",slot},{"params",Json::array({Json{{"id",id},{"value",v}}})}};
    return Json::array({item});
}
struct Rack {
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    Engine e;
    Rack() {
        Track t;t.type=TrackType::Midi;t.id="t";t.name="Sensitive project name";
        t.devices={{"arc0","arc","ARC"},{"t1","tape","Tape #1"},{"t2","tape","Tape #2"}};
        t.devices[1].bypass=true;t.devices[1].inputTrim=-3;t.devices[1].outputTrim=-1;
        t.devices[1].params["drive"]=3;t.devices[2].params["drive"]=8;
        Clip clip;clip.id="c";clip.startQ=8;clip.lengthQ=4;
        clip.automation.push_back({"device:t2:drive",{{1,9}}});t.clips.push_back(clip);
        p->tracks.push_back(t);p->automation.push_back({"device:t1:drive",{{0,2}}});
        e.prepare(48000,128);e.setProject(p);
    }
};
}

TEST_CASE("Two follow-ups accumulate parameter and order changes on duplicate native devices","[assistant21]") {
    Rack r;
    Studio s(r.e);s.select(0);s.navigate(View::Assistant);
    s.run(A::AgentMode,EditRack);
    auto& a=s.sound;
    a.configured=true;
    a.prompt="Soften the second Tape";
    s.run(A::AgentRequest);
    REQUIRE(a.pending);
    const auto first=a.job();
    REQUIRE(first.base.size()==3);
    CHECK(first.request("fixture").find("Sensitive project name")==std::string::npos);
    s.receiveSound(decodeSoundJob(first,edited(change(3,"drive",5),{1,3,2})));
    INFO(a.message);
    REQUIRE(a.plan.devices.size()==3);
    CHECK(a.plan.devices[1].id=="t2");
    CHECK(r.e.device("t2")->get("drive")==8);
    a.prompt="Now lower the first oscillator";
    s.run(A::AgentRequest);
    const auto second=a.job();
    REQUIRE(second.base[1].params.at("drive")==5);
    CHECK(second.text.find("Soften the second")!=std::string::npos);
    s.receiveSound(decodeSoundJob(second,edited(change(1,"osc1level",.35f))));
    REQUIRE_FALSE(a.busy);
    CHECK(a.message.empty());
    REQUIRE(a.plan.edits.size()==3);
    CHECK_FALSE(a.plan.edits[0].empty());CHECK_FALSE(a.plan.edits[1].empty());
    s.run(A::AgentApply);
    REQUIRE(s.view==View::Device);
    CHECK(s.past.size()==1);
    auto& t=*s.track(0);
    CHECK(t.devices[1].id=="t2");CHECK(t.devices[2].id=="t1");
    CHECK(t.devices[2].bypass);CHECK(t.devices[2].inputTrim==-3);CHECK(t.devices[2].outputTrim==-1);
    CHECK(t.clips[0].automation[0].id=="device:t2:drive");
    CHECK(s.p.automation[0].id=="device:t1:drive");
    CHECK(r.e.device("t2")->get("drive")==5);
    CHECK(r.e.device("arc0")->get("osc1level")==.35f);
    s.run(A::Undo);
    CHECK(s.track(0)->devices[1].id=="t1");CHECK(r.e.device("t2")->get("drive")==8);
}
TEST_CASE("Discarded, invalid or stale edits cannot overwrite a changed rack","[assistant21]") {
    Rack r; Studio s(r.e);s.select(0);s.navigate(View::Assistant);
    s.run(A::AgentMode,EditRack);s.run(A::AgentScope,1);
    s.sound.configured=true;s.sound.prompt="Edit the patch";s.run(A::AgentRequest);
    auto old=s.sound.job();
    REQUIRE(old.base.size()==1);
    s.run(A::AgentDismiss);
    s.receiveSound(decodeSoundJob(old,edited(change(1,"ampA",55))));
    CHECK_FALSE(s.sound.hasPreview());
    s.run(A::AgentDemo);REQUIRE(s.sound.hasPreview());
    s.sound.prompt="bad request";s.run(A::AgentRequest);
    s.receiveSound(decodeSoundJob(s.sound.job(),"{}"));
    CHECK(s.sound.hasPreview());CHECK_FALSE(s.sound.message.empty());
    s.e.setDeviceParam("arc0","ampA",123);
    s.run(A::AgentApply);
    CHECK(s.view==View::Assistant);CHECK(s.past.empty());
    CHECK(s.e.device("arc0")->get("ampA")==123);
}
TEST_CASE("Generated MIDI can be monitored, inserted with Halpern mapping and undone","[assistant21]") {
    Rack r;Studio s(r.e);s.select(0);s.navigate(View::Assistant);
    s.run(A::AgentMode,WriteMidi);s.run(A::AgentPart);s.run(A::AgentDemo);
    auto& a=s.sound;
    REQUIRE(a.spec.drums);REQUIRE(a.hasPreview());REQUIRE(a.midi.notes.size()>1);
    CHECK(s.past.empty());
    const auto n=a.midi.notes.size();
    s.run(A::AgentListen);CHECK(a.previewPending);
    const auto ticket=a.listenTicket;
    s.run(A::AgentListen);CHECK(ticket!=a.listenTicket);
    s.run(A::AgentApply);
    REQUIRE(s.p.tracks.size()==2);
    CHECK(s.view==View::Piano);REQUIRE(s.selected());
    CHECK(s.selected()->notes.size()==n);
    REQUIRE(s.track(s.row)->devices[0].type=="beatbox");
    CHECK(s.track(s.row)->devices[0].params.at("note0")==halpernMap[0]);
    for(auto& note:s.selected()->notes) CHECK(std::find(halpernMap.begin(),halpernMap.end(),note.pitch)!=halpernMap.end());
    CHECK(s.past.size()==1);s.run(A::Undo);CHECK(s.p.tracks.size()==1);
}
TEST_CASE("An occupied target is not overwritten and generated variations use the previous MIDI","[assistant21]") {
    Rack r;Studio s(r.e);s.select(0);s.navigate(View::Assistant);
    s.run(A::AgentMode,WriteMidi);s.run(A::AgentDestination);
    s.run(A::AgentDemo);REQUIRE(s.sound.hasPreview());
    auto n=s.sound.midi.notes.size();
    s.run(A::AgentApply);
    CHECK(s.past.empty());CHECK(s.sound.hasPreview());CHECK_FALSE(s.sound.message.empty());
    s.sound.configured=true;s.sound.prompt="Add a pickup";
    s.run(A::AgentRequest);CHECK(s.sound.job().seed.notes.size()==n);
    s.run(A::AgentDismiss);s.run(A::AgentDismiss);
    s.run(A::AgentBars);s.run(A::AgentBars);
    REQUIRE(s.sound.spec.bars==1);
    s.run(A::AgentDemo);s.run(A::AgentApply);
    CHECK(s.p.tracks.size()==1);CHECK(s.track(0)->clips.size()==2);
    CHECK(s.track(0)->devices.size()==3);CHECK(s.track(0)->clips[0].id=="c");
}
TEST_CASE("Monitor preview does not start transport and ends without real-time allocation","[assistant21]") {
    Engine e;e.prepare(48000,64);e.setProject(std::make_shared<Project>(Project::makeEmpty()));
    auto sound=std::make_shared<Media>();sound->sampleRate=48000;sound->channels=2;
    sound->interleaved.assign(2*90,.2f);
    CHECK(e.playPreview(sound));float buffer[128]{};
    const int hits=rtGuardHits();
    e.process(buffer,nullptr,64);
    CHECK(rtGuardHits()==hits);CHECK(buffer[0]==.2f);CHECK_FALSE(e.playing());
    CHECK(e.previewProgress()>0);
    e.process(buffer,nullptr,64);
    CHECK(buffer[51]==.2f);CHECK(buffer[52]==0);CHECK(e.previewProgress()<0);
    CHECK(e.playPreview(sound));e.stop();CHECK(e.previewProgress()<0);
    e.prepare(44100,64);CHECK_FALSE(e.playPreview(sound));
}

#include "io/WavFile.h"
#include "model/MidiFile.h"
#include <fstream>
#include <filesystem>
#include <cstdlib>
TEST_CASE("Revising a new instrument and returning after Apply keeps one instance","[assistant21]") {
    Rack r;Studio s(r.e);s.select(0);s.navigate(View::Assistant);
    s.run(A::AgentMode,NewPatch);s.run(A::AgentDemo);
    const auto first=s.sound.plan.devices[0].params;
    s.sound.configured=true;
    s.sound.prompt="Speed up the attack";s.run(A::AgentRequest);
    auto job=s.sound.job();REQUIRE(job.base.size()==1);
    s.receiveSound(decodeSoundJob(job,edited(change(1,"ampA",78))));
    REQUIRE(s.sound.plan.devices[0].params.at("ampA")==78);
    s.run(A::AgentRevert);CHECK(s.sound.plan.devices[0].params==first);
    s.run(A::AgentApply);REQUIRE(s.track(s.row)->devices.size()==1);
    auto id=s.track(s.row)->devices[0].id;
    s.navigate(View::Assistant);
    REQUIRE(s.sound.mode==EditRack);CHECK(s.soundSlots().size()==1);
    s.sound.prompt="Longer tail";s.run(A::AgentRequest);
    auto second=s.sound.job();REQUIRE(second.base.size()==1);
    CHECK(second.base.front().id==id);
    s.receiveSound(decodeSoundJob(second,edited(change(1,"ampR",1355))));
    s.run(A::AgentApply);CHECK(s.p.tracks.size()==2);
    REQUIRE(s.track(s.row)->devices.size()==1);
    CHECK(s.e.device(id)->get("ampR")==1355);
    s.run(A::Undo);REQUIRE(s.e.device(id));CHECK(s.e.device(id)->get("ampR")!=1355);
}

TEST_CASE("MIDI preview file carries meter, kit mapping and duration without editing","[assistant21]") {
    Rack r;Studio s(r.e);s.select(0);s.navigate(View::Assistant);s.p.numerator=6;s.p.denominator=8;
    s.run(A::AgentMode,WriteMidi);s.run(A::AgentPart);s.run(A::AgentDemo);
    REQUIRE(s.sound.hasPreview());
    auto path=std::filesystem::temp_directory_path()/("ghovlz-midi-21-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".mid");
    s.run(A::AgentSave);CHECK(s.request==A::AgentSave);
    auto u=path.u8string();std::string filename(u.begin(),u.end());
    REQUIRE(s.file(A::AgentSave,filename));
    std::ifstream f(path,std::ios::binary);
    std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(f),std::istreambuf_iterator<char>()};
    f.close();std::filesystem::remove(path);
    auto has=[&](const std::vector<unsigned char>& match) {
        return std::search(bytes.begin(),bytes.end(),match.begin(),match.end())!=bytes.end();
    };
    CHECK(has({0xff,0x58,4,6,3,24,8}));
    CHECK(has({0x99,24}));
    CHECK(has({0xda,0,0xff,0x2f,0})); // Four 6/8 bars, 11520 ticks.
    CHECK(s.past.empty());
}

TEST_CASE("Assistant preview controls fit compact and normal displays","[assistant21]") {
    for(int w:{960,1440}) {
        Rack r;Studio s(r.e);s.select(0);s.navigate(View::Assistant);
        auto c=makeSoftwareCanvas(w,w==960?620:900);
        auto click=[&](A a,int i=-1000) {
            paintFrame(*c,Frame{&s});
            auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& t){return t.action==a && (i==-1000 || t.row==i);});
            CAPTURE(w,int(a),i);
            REQUIRE(it!=s.targets.end());
            auto b=it->box;
            REQUIRE((b.x>=0 && b.y>=0 && b.x+b.w<=w && b.y+b.h<=c->height()));
            const float x=b.x+b.w/2,y=b.y+b.h/2;
            REQUIRE(s.hit(x,y).action==a);
            s.press(x,y);s.release();
        };
        click(A::AgentMode,EditRack);click(A::AgentScope,1);click(A::AgentDemo);
        click(A::AgentInspect,0);click(A::AgentInspect,-1);click(A::AgentDemo);click(A::AgentRevert);
        click(A::AgentDismiss);click(A::AgentMode,WriteMidi);click(A::AgentPart);click(A::AgentBars);
        click(A::AgentDemo);click(A::AgentListen);CHECK(s.sound.previewPending);
        click(A::AgentListen);click(A::AgentMap,-1);click(A::AgentMap,1);
        click(A::AgentDestination);click(A::AgentDestination);click(A::AgentSave);
        CHECK(s.request==A::AgentSave);click(A::AgentApply);CHECK(s.view==View::Piano);
    }
}
TEST_CASE("Optional local MIDI and Assistant listening examples","[.demos21]") {
    auto* path=std::getenv("GHOVLZ_DEMOS21");if(!path) SKIP("Set GHOVLZ_DEMOS21 to a local directory");
    Rack r;Studio s(r.e);s.select(0);s.navigate(View::Assistant);s.p.bpm=128;
    const std::string folder=std::string(path)+"/";
    s.track(0)->name="Keys";
    auto c=makeSoftwareCanvas(960,620);
    s.run(A::AgentMode,EditRack);s.run(A::AgentDemo);s.run(A::AgentInspect,0);
    paintFrame(*c,Frame{&s});REQUIRE(c->savePng(folder+"tweak-compact.png"));
    s.run(A::AgentMode,WriteMidi);
    for(auto stem:{"melody","drums"}) {
        s.run(A::AgentDemo);REQUIRE(s.sound.hasPreview());
        auto media=renderMidiPreview(s.sound.midi,s.sound.spec,48000);REQUIRE(media);
        const auto file=folder+stem;
        REQUIRE(writeWav24(file+".wav",media->interleaved.data(),2,int(media->interleaved.size()/2),48000));
        REQUIRE(s.file(A::AgentSave,file+".mid"));
        paintFrame(*c,Frame{&s});REQUIRE(c->savePng(file+"-compact.png"));
        s.run(A::AgentDismiss);s.run(A::AgentPart);
    }
}
