#include "ui/Paint.h"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <cstdlib>

using namespace ghovlz;
namespace {
namespace fs=std::filesystem;
using A=Action;
struct SessionMidi {
    fs::path folder=fs::temp_directory_path()/("ghovlz-drag-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    SessionMidi(){fs::create_directories(folder);}
    ~SessionMidi(){std::error_code ec;fs::remove_all(folder,ec);}
    std::string file(const char* n) const {auto u=(folder/n).u8string();return {u.begin(),u.end()};}
};
std::shared_ptr<Project> dragProject() {
    auto p=std::make_shared<Project>(Project::makeEmpty());
    for(int i=0;i<3;++i) {
        Track t;t.type=i==0?TrackType::Audio:TrackType::Midi;
        t.id=p->newId("track");t.output="master";
        t.name=i==0?"Guitars":i==1?"Verse keys":"Chorus lead";
        p->tracks.push_back(t);
    }
    return p;
}
}

TEST_CASE("Assistant, saved clips and MIDI Library share a snapped undoable drop gesture","[mididrop21]") {
    SessionMidi files;
    for(int width:{960,1440}) {
        CAPTURE(width);
        Engine e;e.prepare(48000,256);e.setProject(dragProject());
        Studio s(e);s.select(1);s.navigate(View::Assistant);
        s.panel=0;s.left=0;s.span=32;s.showLibrary=true;s.browserWidth=width==960?178:252;
        auto canvas=makeSoftwareCanvas(width,width==960?620:900);
        auto paint=[&]{paintFrame(*canvas,Frame{&s});};
        auto target=[&](A a,int r=-9) {
            auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& h){return h.action==a && (r==-9 || h.row==r);});
            CAPTURE(int(a),r);
            REQUIRE(it!=s.targets.end());
            return it->box;
        };
        auto press=[&](A a,int r=-9) {
            paint();
            const auto b=target(a,r);
            float x=b.x+b.w/2,y=b.y+b.h/2;
            REQUIRE(s.hit(x,y).action==a);
            s.press(x,y);
        };
        auto aim=[&](int channel,double q) {
            paint();auto b=target(A::Lane,channel);
            s.move(b.x+b.w*q/s.span,b.y+b.h*.5f);
            paint();
        };
        auto drag=[&](A a) {
            press(a);
            REQUIRE(s.draggingMidi());
            s.move(s.mx+9,s.my);
            INFO(s.status);
            REQUIRE(s.midiTransfer.active);
            REQUIRE(s.view==View::Arrangement);
        };
        auto shot=[&](const char* name) {
            if(width==1440) if(auto* path=std::getenv("GHOVLZ_DEMOS21"))
                REQUIRE(canvas->savePng(std::string(path)+"/"+name));
        };
        s.run(A::AgentMode,WriteMidi);s.run(A::AgentDemo);
        REQUIRE(s.sound.hasPreview());
        REQUIRE(s.saveGeneratedMidi(files.file("Keys phrase.mid")));
        const auto length=s.sound.midi.lengthQ;
        auto noteCount=s.sound.midi.notes.size();
        REQUIRE(s.midiFiles.files.size()==1);
        drag(A::AgentMidiDrag);aim(0,4);
        s.release();CHECK(s.past.empty());CHECK(s.view==View::Assistant);
        REQUIRE(s.sound.hasPreview());
        drag(A::AgentMidiDrag);aim(1,4);
        s.finishMidiDrag(true);CHECK(s.view==View::Assistant);CHECK(s.past.empty());
        drag(A::AgentMidiDrag);aim(1,4);shot("phrase-drag.png");s.release();
        REQUIRE(s.view==View::Arrangement);
        REQUIRE(s.p.tracks[1].clips.size()==1);
        REQUIRE(s.selected());
        CHECK(s.selected()->startQ==4);
        CHECK(s.selected()->notes.size()==noteCount);
        CHECK(s.selected()->lengthQ==length);
        CHECK(s.past.size()==1);
        press(A::MoveClip,1);
        s.move(50,300);paint();
        CHECK(s.canSaveDraggedMidi());
        s.release();
        REQUIRE(s.request==A::MidiClipSave);
        s.request=A::None;
        REQUIRE(s.file(A::MidiClipSave,files.file("Second verse.mid")));
        REQUIRE(s.midiFilesOpen);
        CHECK(s.past.size()==1);
        CHECK(s.midiFiles.files.size()==2);
        press(A::MidiStar,0);s.release();
        REQUIRE(s.midiFiles.files[0].favorite);
        REQUIRE(s.writeMidiLibrary(files.file("saved.json")));
        REQUIRE(s.writeMidiLibrary(files.file("saved.json")));
        s.midiFiles={};s.readMidiLibrary(files.file("saved.json"));
        REQUIRE(s.midiFiles.files.size()==2);
        CHECK(s.midiFiles.files[0].favorite);
        drag(A::MidiFileDrag);aim(1,4);
        CHECK_FALSE(s.midiSite(s.mx,s.my,length).valid());
        s.release();CHECK(s.past.size()==1);
        drag(A::MidiFileDrag);aim(2,8);shot("library-drag.png");s.release();
        REQUIRE(s.p.tracks[2].clips.size()==1);
        REQUIRE(s.selected());CHECK(s.selected()->startQ==8);CHECK(s.selected()->lengthQ==length);
        CHECK(s.selected()->notes.size()==noteCount);
        s.run(A::Undo);CHECK(s.p.tracks[2].clips.empty());CHECK(s.p.tracks[1].clips.size()==1);
        press(A::LibraryFilter,1);s.release();CHECK_FALSE(s.midiFilesOpen);
        press(A::MidiFiles);s.release();CHECK(s.midiFilesOpen);
        drag(A::MidiFileDrag);paint();
        s.move(s.timeline.x+s.timeline.w*.25f,s.timeline.y-18);
        s.release();REQUIRE(s.p.tracks.size()==4);
        CHECK(s.p.tracks.back().devices.front().type=="arc");
        CHECK(s.p.tracks.back().clips.front().startQ==8);
    }
}

TEST_CASE("OS MIDI drops add a library link or import aligned tracks as one edit","[mididrop21]") {
    SessionMidi files;
    std::string error;
    auto path=files.file("Rhythm.midi");
    REQUIRE(writeMidiFile(path,110,{{"Kick",9,{{0,.5,36,.8f}}},{"Keys",0,{{2,.5,64,.7f}}}},error,8,4,4));
    Engine e;e.prepare(48000,256);e.setProject(dragProject());
    Studio s(e);s.panel=0;s.showLibrary=true;s.left=0;s.span=32;
    auto canvas=makeSoftwareCanvas(1100,720);
    auto paint=[&]{paintFrame(*canvas,Frame{&s});};
    paint();REQUIRE(s.importMidiPath(path,48,250));
    CHECK(s.midiFilesOpen);CHECK(s.past.empty());CHECK(s.midiFiles.files.size()==1);
    paint();auto it=std::find_if(s.targets.begin(),s.targets.end(),[](auto& h){return h.action==A::Lane && h.row==1;});
    REQUIRE(it!=s.targets.end());
    auto b=it->box;
    REQUIRE(s.importMidiPath(path,b.x+b.w*.5f,b.y+b.h*.5f));
    REQUIRE(s.p.tracks.size()==4);
    CHECK(s.p.tracks[1].clips.at(0).startQ==16);
    CHECK(s.p.tracks[1].clips.at(0).lengthQ==8);
    CHECK(s.p.tracks[3].clips.at(0).startQ==16);
    CHECK(s.p.tracks[3].clips.at(0).notes.at(0).startQ==2);
    CHECK(s.past.size()==1);
    s.run(A::Undo);CHECK(s.p.tracks.size()==3);CHECK(s.p.tracks[1].clips.empty());
    CHECK_FALSE(s.importMidiPath(files.file("Missing.mid"),10,250));
    CHECK(s.past.empty());
}

TEST_CASE("A mix preview can be dragged with its filtered hits and custom drum map","[mididrop21]") {
    Engine e;e.prepare(48000,256);e.setProject(dragProject());
    Studio s(e);s.panel=0;s.left=0;s.span=32;
    auto canvas=makeSoftwareCanvas(1100,740);
    auto paint=[&]{paintFrame(*canvas,Frame{&s});};
    auto& mix=s.analysis;mix.open=true;mix.result.lengthQ=12;
    mix.map[0]=87;mix.enabled[1]=false;
    mix.result.notes[0]={{1,.5,halpernMap[0],.8f},{2,.5,halpernMap[1],.8f}};
    mix.result.notes[1]={{1,.5,42,.8f}};
    auto begin=[&] {
        paint();
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[](auto& h){return h.action==A::MidiFileDrag && h.index==0;});
        REQUIRE(it!=s.targets.end());
        auto b=it->box;
        s.press(b.x+42,b.y+12);s.move(b.x+60,b.y+23);
        REQUIRE(s.draggingMidi());CHECK_FALSE(mix.open);paint();
    };
    begin();s.finishMidiDrag(true);
    CHECK(mix.open);CHECK(s.past.empty());
    begin();
    s.move(s.timeline.x+s.timeline.w/8,s.timeline.y-10);s.release();
    CHECK_FALSE(mix.open);REQUIRE(s.p.tracks.size()==4);
    auto& track=s.p.tracks.back();
    REQUIRE(track.devices.at(0).type=="beatbox");
    CHECK(track.devices.at(0).params.at("note0")==87);
    const auto& clip=track.clips.at(0);
    CHECK(clip.startQ==4);CHECK(clip.lengthQ==12);
    REQUIRE(clip.notes.size()==1);CHECK(clip.notes.front().pitch==87);
    CHECK(s.past.size()==1);
}
