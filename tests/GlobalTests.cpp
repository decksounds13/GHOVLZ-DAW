#include "ui/Paint.h"
#include "io/WavFile.h"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>

using namespace ghovlz;
namespace {
using A=Action;
namespace fs=std::filesystem;
struct SaveDesk {
    fs::path dir=fs::temp_directory_path()/fs::u8path("ghovlz-音-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::string path() const {auto u=dir.u8string();return {u.begin(),u.end()};}
    Project p=Project::makeEmpty();
    void signal(float value) {
        auto m=std::make_shared<Media>();
        m->id="take";m->interleaved.assign(40000,value);
        p.media["take"]=m;
    }
    ~SaveDesk() {
        std::error_code ec;
        for(auto file:{"project.json","project.previous.json","audio/take.wav","audio/take-2.wav","audio/take-3.wav","audio",""}) fs::remove(dir/file,ec);
    }
};
}
TEST_CASE("A rejected save preserves the last playable project and a prior version opens as a copy","[global]") {
    SaveDesk d;
    d.signal(.25f);
    d.p.name="First";
    REQUIRE(d.p.saveToFolder(d.path()));
    d.signal(.75f);
    d.p.name="Second";
    d.p.media["z/invalid"]=d.p.media.at("take");
    CHECK_FALSE(d.p.saveToFolder(d.path()));
    Project read;
    REQUIRE(read.loadFromFolder(d.path()));
    CHECK(read.name=="First");
    CHECK(read.media.at("take")->interleaved.front()==.25f);
    d.p.media.erase("z/invalid");
    REQUIRE(d.p.saveToFolder(d.path()));
    REQUIRE(read.loadFromFolder(d.path()));
    CHECK(read.name=="Second");
    CHECK(read.media.at("take")->interleaved.front()==.75f);
    auto p=std::make_shared<Project>(Project::makeEmpty());
    Engine e;e.setProject(p);e.prepare(48000,256);Studio s(e);
    REQUIRE(s.file(A::PreviousSave,d.path()));
    CHECK(s.dirty);CHECK(s.folder.empty());
    CHECK(p->name=="First");
    CHECK(p->media.at("take")->interleaved.front()==.25f);
    s.run(A::Save);CHECK(s.request==A::SaveAs);
    REQUIRE(read.saveToFolder(d.path()));
    CHECK_FALSE(fs::exists(d.dir/"audio/take-3.wav"));
    REQUIRE(read.loadFromFolder(d.path(),true));
    CHECK(read.name=="Second");
}
TEST_CASE("A late manifest write failure does not replace active audio or project metadata","[global]") {
    SaveDesk d;d.signal(.5f);REQUIRE(d.p.saveToFolder(d.path()));
    d.signal(.875f);
    // Make JSON serialization fail after the replacement media has been staged.
    d.p.name=std::string(1,char(0xff));
    CHECK_FALSE(d.p.saveToFolder(d.path()));
    Project old;REQUIRE(old.loadFromFolder(d.path()));
    CHECK(old.media.at("take")->interleaved.front()==.5f);
    CHECK(old.name=="Empty");
}
TEST_CASE("Multi-clip loops stay fixed through edits until Loop All","[global]") {
    SaveDesk d;
    auto p=std::make_shared<Project>(Project::makeEmpty());
    Engine e;e.setProject(p);e.prepare(48000,256);Studio s(e);
    s.run(A::MidiTrack);s.run(A::MidiTrack);
    s.navigate(View::Arrangement);
    p->tracks[0].clips[0].startQ=4;
    p->tracks[1].clips[0].startQ=12;
    s.select(0,0);s.clipSelection.emplace(1,0);
    s.run(A::LoopClip);
    CHECK(p->fixedLoop);CHECK(p->loopStart==4);CHECK(p->loopEnd==28);
    s.run(A::Duplicate);
    CHECK(p->loopEnd==28);
    REQUIRE(p->saveToFolder(d.path()));
    Project copy;REQUIRE(copy.loadFromFolder(d.path()));
    CHECK(copy.fixedLoop);CHECK(copy.loopEnd==28);
    s.run(A::LoopAll);
    CHECK_FALSE(p->fixedLoop);CHECK(p->loopStart==0);CHECK(p->loopEnd==52);
}
TEST_CASE("Quantize uses the piano grid, honors selection and preserves hidden notes and lengths","[global]") {
    auto p=std::make_shared<Project>(Project::makeEmpty());
    Engine e;e.setProject(p);e.prepare(48000,256);Studio s(e);
    s.run(A::MidiTrack);s.navigate(View::Piano);
    REQUIRE(s.selected());
    s.selected()->notes={{.14,.55,60,.86f},{.32,.5,64,.7f},{16.31,1,72,.4f}};
    s.noteSelection={0};
    s.run(A::PianoGrid);CHECK(s.pianoStep()==.125);
    const auto edits=s.past.size();
    s.run(A::Quantize);
    CHECK(s.past.size()==edits+1);
    CHECK(s.selected()->notes[0].startQ==.125);
    CHECK(s.selected()->notes[0].lengthQ==.55);
    CHECK(s.selected()->notes[1].startQ==.32);
    s.run(A::Quantize);CHECK(s.past.size()==edits+1);
    s.run(A::Undo);CHECK(s.selected()->notes[0].startQ==.14);
    s.noteSelection.clear();s.run(A::Quantize);
    CHECK(s.selected()->notes[1].startQ==.375);
    CHECK(s.selected()->notes[2].startQ==16.31);
}
