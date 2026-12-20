#include "ui/Paint.h"
#include "ui/FilePreview.h"
#include "io/WavFile.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <thread>
using namespace ghovlz;

#include <fstream>
#include <cmath>

namespace {
namespace fs=std::filesystem;
using A=Action;
struct Workflow {
    fs::path root=fs::temp_directory_path()/("gh-workflow-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::shared_ptr<Project> song=std::make_shared<Project>(Project::makeEmpty());
    Engine engine;
    std::unique_ptr<Canvas> canvas;
    Studio s;
    std::string path(const char* suffix="") const {
        const auto p=(root/suffix).u8string();
        return {p.begin(),p.end()};
    }
    Engine& prepare() {
        fs::create_directories(root);
        song->bpm=120;
        for(int i=0;i<4;++i) {
            Track t;
            t.id=song->newId("track");t.type=i<2?TrackType::Audio:TrackType::Midi;
            t.output="master";t.name="Track "+std::to_string(i+1);
            song->tracks.push_back(t);
        }
        engine.setProject(song);engine.prepare(48000,256);return engine;
    }
    explicit Workflow(int width=960):canvas(makeSoftwareCanvas(width,width==960?620:900)),s(prepare()) {
        s.panel=0;s.left=0;s.span=16;s.browserWidth=width==960?178:285;
        s.scope.visible=true;s.select(0);
    }
    ~Workflow() {
        if(s.waveDrop.task.valid()) s.waveDrop.task.wait();
        if(s.audition.worker.valid()) s.audition.worker.wait();
        std::error_code ec;
        fs::remove_all(root,ec);
    }
    void wav(const char* name="Beat.wav",int frames=22050) {
        std::vector<float> buffer(frames);
        for(int i=0;i<frames;++i) buffer[i]=.45f*std::sin(float(i)*.1f);
        REQUIRE(writeWav24(path(name),buffer.data(),1,frames,22050));
    }
    void wait() {
        for(int i=0;i<5000 && (s.audition.pending || s.waveDrop.task.valid());++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            s.pollLibraryAudition();
        }
        INFO(s.status);
        REQUIRE_FALSE(s.audition.pending);
        REQUIRE_FALSE(s.waveDrop.task.valid());
    }
    void paint() {paintFrame(*canvas,Frame{&s});}
    Rect button(A a,int r=-100) {
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& t){return t.action==a && (r==-100 || t.row==r);});
        INFO("Action "<<int(a)<<" row "<<r<<" status "<<s.status);
        REQUIRE(it!=s.targets.end());
        auto b=it->box;
        REQUIRE(s.hit(b.x+b.w*.5f,b.y+b.h*.5f).action==a);
        return b;
    }
    void click(A a,int r=-100,bool twice=false) {
        paint();
        auto b=button(a,r);
        s.press(b.x+b.w*.5f,b.y+b.h*.5f,twice);s.release();wait();
    }
};

TEST_CASE("Samples share the preview player and drag into a snapped audio lane as one edit","[workflow30]") {
    for(int width:{960,1440}) {
        Workflow d(width);
        auto& s=d.s;
        d.wav();d.wav("Kit.WAV");
        d.click(A::WaveFiles);
        REQUIRE(s.waveFilesOpen);
        s.addWaveFolder(d.path());
        REQUIRE(s.waveFiles.files.size()==2);
        s.nativeQuery="Beat";
        d.click(A::MidiFileDrag);
        INFO(s.status);
        CAPTURE(s.audition.id,s.fileBrowser(),s.audition.automatic,s.waveFiles.files.size());
        REQUIRE(s.audition.playing);
        auto& sound=*s.audition.cache.front().audio;
        REQUIRE(sound.sampleRate==48000);
        CHECK(sound.interleaved.size()==96000);
        CHECK(sound.interleaved[432]==sound.interleaved[433]);
        CHECK(s.past.empty());CHECK(s.p.media.empty());
        d.paint();
        const auto sample=d.button(A::MidiFileDrag);
        const auto dest=d.button(A::Lane,1);
        s.press(sample.x+6,sample.y+10);
        s.move(s.timeline.x+s.timeline.w*.25f,dest.y+13);
        REQUIRE(s.midiTransfer.active);
        CHECK_FALSE(s.audition.active());
        d.paint();s.release();d.wait();
        REQUIRE(s.past.size()==1);
        REQUIRE(s.row==1);REQUIRE(s.selected());
        CHECK(s.selected()->startQ==4);CHECK(s.selected()->lengthQ==2);
        CHECK(s.p.media.at(s.selected()->mediaId)->sampleRate==22050);
        CHECK(s.p.tracks.size()==4);
        d.paint();
        const auto lane=d.button(A::Lane,0);
        const float at=s.timeline.x+s.timeline.w*.25f;
        CHECK_FALSE(s.importWavePath(d.path("Beat.wav"),at,dest.y+13));
        CHECK(s.past.size()==1);
        REQUIRE(s.importWavePath(d.path("Kit.WAV"),at,lane.y+13));
        s.waveDrop.cancel=true;d.wait();
        CHECK(s.past.size()==1);
        s.run(A::Undo);
        CHECK(s.p.media.empty());CHECK(s.track(1)->clips.empty());
    }
}

TEST_CASE("Audio shelves, favorites, MIDI previews and refresh are independent of the project","[workflow30]") {
    Workflow d;
    auto& s=d.s;
    d.wav("Loop.wav",22050*14);
    const auto path=d.path("Loop.wav");
    d.paint();
    REQUIRE(s.importWavePath(path,s.library.x+6,s.library.y+6));
    d.click(A::MidiStar,0);
    CHECK(s.waveFiles.files[0].favorite);
    s.run(A::NativeMove,1);d.wait();
    INFO(s.status);
    REQUIRE(s.audition.playing);
    CHECK(s.audition.cache.front().audio->interleaved.size()==48000*12*2);
    std::string error;
    MidiPart part{"Keys",0,{{0,1,60,.7f},{1,1,66,.7f}}};
    REQUIRE(writeMidiFile(d.path("Keys.mid"),90,{part},error,2,4,4));
    s.addMidiFolder(d.path());
    CHECK(s.midiFilesOpen);CHECK_FALSE(s.waveFilesOpen);
    CHECK(s.midiFiles.files.size()==1);
    CHECK_FALSE(s.audition.active());
    d.click(A::MidiFileDrag);
    INFO(s.status);
    REQUIRE(s.audition.playing);
    CHECK(s.audition.cache.front().audio->interleaved.size()==2*int(48000*1.35));
    CHECK(s.past.empty());
    REQUIRE(s.writeMidiLibrary(d.path("prefs.json")));
    s.waveFiles.files.clear();s.midiFiles.files.clear();
    s.readMidiLibrary(d.path("prefs.json"));
    REQUIRE(s.waveFiles.files.size()==1);CHECK(s.waveFiles.files.front().favorite);
    REQUIRE(s.midiFiles.files.size()==1);CHECK_FALSE(s.midiFiles.files.front().favorite);
    s.run(A::NativeAccept);d.wait();
    CHECK_FALSE(s.audition.active());REQUIRE(s.past.size()==1);
    REQUIRE(s.selected());CHECK(s.selected()->notes.size()==2);
}

TEST_CASE("Clipboard pastes across tracks, keeps timing and automation, rejects partial overlaps","[workflow30]") {
    Workflow d;
    auto& s=d.s;
    for(int i=2;i<=3;++i) {
        Clip c;c.id=s.p.newId("clip");c.startQ=i-2;c.lengthQ=2;
        c.notes.push_back({0,1,60,.9f});
        c.automation.push_back({"track:"+s.track(i)->id+":gain",{{0,.3f,0}}});
        s.track(i)->clips.push_back(c);
    }
    s.select(2,0);s.clipSelection.emplace(3,0);
    s.run(A::Copy);
    CHECK(s.past.empty());
    s.e.seek(0);s.run(A::Paste);
    CHECK(s.past.empty());
    s.e.seek(4);s.run(A::Paste);
    REQUIRE(s.past.size()==1);
    REQUIRE(s.track(2)->clips.size()==2);
    CHECK(s.track(2)->clips.back().startQ==4);
    CHECK(s.track(3)->clips.back().startQ==5);
    CHECK(s.track(3)->clips.back().id!=s.track(3)->clips.front().id);
    CHECK(s.clipSelection.size()==2);
    s.run(A::Undo);
    REQUIRE(s.track(2)->clips.size()==1);
    s.select(2,0);s.run(A::Cut);
    CHECK(s.track(2)->clips.empty());
    s.select(3);s.e.seek(8);s.run(A::Paste);
    REQUIRE(s.track(3)->clips.size()==2);
    CHECK(s.track(3)->clips.back().automation.front().id=="track:"+s.track(3)->id+":gain");
    s.run(A::DockPiano);
    s.noteSelection={0};s.note=0;
    s.run(A::Copy);s.e.seek(9);s.run(A::Paste);
    REQUIRE(s.selected()->notes.size()==2);
    CHECK(s.selected()->notes[1].startQ==1);
    s.run(A::Paste);
    CHECK(s.selected()->notes.size()==2);
    s.run(A::Undo);
    CHECK(s.track(3)->clips.back().notes.size()==1);
    s.reset(Project::makeEmpty());
    CHECK(s.clipboard.notes.empty());CHECK(s.clipboard.clips.empty());
}

TEST_CASE("Relink only accepts matching WAVs, preserves the previous session and opens an unsaved copy","[workflow30]") {
    Workflow d;
    auto& s=d.s;
    d.wav();REQUIRE(s.file(A::Import,d.path("Beat.wav")));
    REQUIRE(s.file(A::SaveAs,d.path("project")));
    auto audio=d.root/"project"/"audio";
    auto from=fs::directory_iterator(audio)->path();
    fs::create_directory(d.root/"relocated");fs::create_directory(d.root/"bad");
    fs::rename(from,d.root/"relocated"/from.filename());
    auto u=(d.root/"bad"/from.filename()).u8string();std::string wrong(u.begin(),u.end());
    std::vector<float> silent(100);
    REQUIRE(writeWav24(wrong,silent.data(),1,100,22050));
    s.reset(Project::makeEmpty());s.p.name="Still here";
    CHECK_FALSE(s.file(A::Open,d.path("project")));
    REQUIRE(s.missingWavs.size()==1);
    CHECK_FALSE(s.file(A::Open,d.path("project"),d.path("bad")));
    CHECK(s.p.name=="Still here");
    REQUIRE(s.file(A::Open,d.path("project"),d.path("relocated")));
    CHECK(s.folder.empty());CHECK(s.dirty);
    CHECK(s.p.media.size()==1);
    CHECK_FALSE(fs::exists(from));
    REQUIRE(s.file(A::SaveAs,d.path("recovered")));
    Project restored;CHECK(restored.loadFromFolder(d.path("recovered")));
}
}
