#include "model/Recovery.h"
#include "ui/Studio.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <chrono>
#include <thread>
#include <fstream>
using namespace ghovlz;
namespace {
using A=Action;
using R=Recovery::Result;
namespace fs=std::filesystem;
struct DraftTest {
    fs::path dir=fs::temp_directory_path()/("ghovlz-recovery-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Project p=Project::makeEmpty();
    DraftTest() {
        REQUIRE(fs::create_directory(dir));
        p.name="Uncommitted";
        auto m=std::make_shared<Media>();
        m->id="take";m->interleaved.assign(1024,.25f);
        p.media[m->id]=m;
    }
    ~DraftTest() {
        std::error_code ec;
        for(auto& d:fs::directory_iterator(dir,ec)) {
            for(auto file:{"audio/take.wav","audio","project.json","project.previous.json","active.lock","resolved"})
                fs::remove(d.path()/file,ec);
            fs::remove(d.path(),ec);
        }
        fs::remove(dir,ec);
    }
    R finish(Recovery& r,uint64_t rev=1,uint64_t now=5010) {
        auto start=std::chrono::steady_clock::now();
        while(std::chrono::steady_clock::now()-start<std::chrono::seconds(10)) {
            auto result=r.tick(p,1,rev,true,true,now);
            if(result!=R::None) return result;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return R::None;
    }
};
}
TEST_CASE("Only an interrupted instance exposes a draft and its previous good snapshot survives an error","[recovery]") {
    DraftTest f;
    Recovery inspector(f.dir);
    {
        Recovery app(f.dir);
        CHECK(app.tick(f.p,1,1,true,true,0)==R::None);
        CHECK(app.tick(f.p,1,1,true,true,4999)==R::None);
        CHECK(app.tick(f.p,1,1,true,false,5000)==R::None);
        REQUIRE(app.tick(f.p,1,1,true,true,5001)==R::Writing);
        f.p.name="Later";
        REQUIRE(f.finish(app)==R::Ready);
        CHECK(inspector.interrupted().empty());
        CHECK(app.tick(f.p,1,1,true,true,80000)==R::None);
        f.p.media["invalid/id"]=f.p.media.at("take");
        REQUIRE(app.tick(f.p,1,2,true,true,81000)==R::Writing);
        REQUIRE(f.finish(app,2,81500)==R::Failed);
        CHECK(inspector.interrupted().empty());
    }
    auto prior=inspector.interrupted();
    REQUIRE_FALSE(prior.empty());
    Project read;
    REQUIRE(read.loadFromFolder(prior));
    CHECK(read.name=="Uncommitted");
    CHECK(read.media.at("take")->interleaved.at(0)==.25f);
    inspector.resolved(prior);
    CHECK(inspector.interrupted().empty());
}
TEST_CASE("Autosave follows edit revisions, skips recording, and retires only this document on save","[recovery]") {
    DraftTest f;
    Recovery app(f.dir);
    CHECK(app.tick(f.p,1,1,true,false,5,true)==R::None);
    REQUIRE(app.tick(f.p,1,1,true,true,6,true)==R::Writing);
    REQUIRE(f.finish(app)==R::Ready);
    f.p.name="New revision";
    CHECK(app.tick(f.p,1,2,true,true,65009)==R::None);
    REQUIRE(app.tick(f.p,1,2,true,true,65010)==R::Writing);
    REQUIRE(f.finish(app,2,65500)==R::Ready);
    CHECK(app.tick(f.p,2,2,false,true,66100)==R::Cleared);
    CHECK(fs::is_empty(f.dir));
    REQUIRE(app.tick(f.p,3,3,true,true,68000,true)==R::Writing);
    app.discard();
    CHECK(fs::is_empty(f.dir));
}
TEST_CASE("Screen keys join MIDI recording, keep physical keys independent and queue a take backup","[recovery]") {
    auto p=std::make_shared<Project>(Project::makeEmpty());
    Engine e;e.setProject(p);e.prepare(48000,256);
    Studio s(e);s.run(A::MidiTrack);s.run(A::Arm,0);
    s.run(A::Record);REQUIRE(e.recording());
    float out[512]{};
    s.run(A::Key,0,0,60);REQUIRE(s.screenKeyHeld);
    e.pushMidi(45,0x90,60,70);
    e.process(out,nullptr,256);
    s.release();e.process(out,nullptr,256);
    e.pushMidi(10,0x80,60,0);e.process(out,nullptr,256);
    s.run(A::Stop);
    REQUIRE(s.selected());
    REQUIRE(s.selected()->notes.size()==2);
    auto& notes=s.selected()->notes;
    const auto spq=48000.*60./p->bpm;
    CHECK(notes[0].lengthQ==Catch::Approx(256/spq));
    CHECK(notes[1].lengthQ==Catch::Approx(477/spq));
    CHECK(s.draftNow);
    CHECK_FALSE(s.screenKeyHeld);
    s.run(A::Key,0,0,63);CHECK_FALSE(s.screenKeyHeld);s.release();
    s.run(A::Undo);CHECK(s.track(0)->clips.size()==1);
}

TEST_CASE("ARC patch commands use file dialogs and edits invalidate the recovery indicator","[recovery][audio-panel]") {
    Engine e;
    e.setProject(std::make_shared<Project>(Project::makeEmpty()));
    e.prepare(48000,256);
    Studio s(e);
    s.run(A::MidiTrack);
    for(auto cmd : {A::SavePatch,A::LoadPatch}) {
        s.run(cmd);
        CHECK(s.request==cmd);
        CHECK_FALSE(s.retryAudio);
        CHECK_FALSE(s.audioPanel.open);
        s.request=A::None;
    }
    s.markClean();
    s.checkpoint();
    CHECK(s.recoveryInfo=="Autosave pending");
    s.recoveryInfo="Recovery copy saved";
    s.markEdited();
    CHECK(s.recoveryInfo=="Autosave pending");
}
