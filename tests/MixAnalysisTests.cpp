#include "ui/Paint.h"
#include "io/WavFile.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <thread>
#include <filesystem>
using namespace ghovlz;
namespace {
using A=Action;
struct MixTest {
    Engine e;
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    Engine& prepare() {
        auto m=std::make_shared<Media>();m->id="song";m->channels=1;
        for(int i=0;i<96000;++i) {
            double t=double(i)/48000, k=std::fmod(t,.5);
            m->interleaved.push_back(float(.2*std::sin(6.2831853*440*t)+.7*std::sin(6.2831853*(52*k+1.2*(1-std::exp(-57*k))))*std::exp(-21*k)));
        }
        p->media[m->id]=m;
        Track t;t.id="audio";t.output="master";
        Clip c;c.id="clip";c.mediaId=m->id;c.lengthQ=4;c.startQ=1;
        t.clips.push_back(c);p->tracks.push_back(t);
        p->bpm=120;p->loopEnd=2;p->metronome=true;
        e.setProject(p);e.prepare(48000,256);return e;
    }
    Studio s{prepare()};
    void finish() {
        REQUIRE(s.analysis.job);
        for(int i=0;i<2000 && s.analysis.job;++i) {
            s.pollMix();
            if(s.analysis.job) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        REQUIRE_FALSE(s.analysis.job);
    }
};
}
TEST_CASE("Full mix ignores the loop, inserts editable mapped notes once, preserves media and undoes together","[mix-midi]") {
    MixTest d;auto& s=d.s;auto& m=s.analysis;
    auto media=d.p->media.at("song");
    s.run(A::MixMidi);
    s.run(A::MixStart);d.finish();
    INFO(m.message);
    REQUIRE(m.result.lengthQ==Catch::Approx(5));
    REQUIRE_FALSE(m.result.notes[0].empty());
    REQUIRE_FALSE(m.result.notes[2].empty());
    CHECK(m.result.notes[0].front().startQ==Catch::Approx(1).margin(.05));
    CHECK(s.past.empty());
    CHECK_FALSE(s.dirty);
    s.run(A::MixMap,1);
    auto parts=m.parts();REQUIRE(parts.size()>=2);
    CHECK(parts[0].channel==9);
    CHECK(std::any_of(parts[0].notes.begin(),parts[0].notes.end(),[](auto& n){return n.pitch==36;}));
    s.run(A::MixMap,0);
    s.run(A::MixKey,0,2);
    CHECK_FALSE(m.validMap());
    s.run(A::MixInsert);CHECK(s.past.empty());
    s.run(A::MixKey,0,-2);
    s.run(A::MixInsert);
    REQUIRE_FALSE(m.open);
    REQUIRE(s.p.tracks.size()==1+parts.size());
    CHECK(s.p.tracks[0].clips[0].mediaId=="song");
    CHECK(d.p->media.at("song")==media);
    auto& drums=s.p.tracks[1];
    CHECK(drums.type==TrackType::Midi);
    CHECK(drums.clips[0].startQ==0);
    CHECK(std::any_of(drums.clips[0].notes.begin(),drums.clips[0].notes.end(),[](auto& n){return n.pitch==24;}));
    REQUIRE(s.past.size()==1);
    s.run(A::Undo);CHECK(s.p.tracks.size()==1);
    s.run(A::Redo);CHECK(s.p.tracks.size()==parts.size()+1);
}
TEST_CASE("Dry clip analysis respects placement and a silent master mix, cancellation and no changes on failure","[mix-midi]") {
    MixTest d;auto& s=d.s;auto& m=s.analysis;
    s.p.tracks[0].mute=true;s.select(0,0);
    s.run(A::MixMidi);s.run(A::MixStart);d.finish();
    CHECK_FALSE(m.any());CHECK_FALSE(m.message.empty());
    s.run(A::MixSource,1);s.run(A::MixStart);s.run(A::MixClose);d.finish();
    CHECK_FALSE(m.any());CHECK(s.past.empty());
    s.run(A::MixStart);d.finish();
    REQUIRE(m.any());CHECK(m.result.lengthQ==Catch::Approx(4));
    s.run(A::MixPart,1);s.run(A::MixPart,2);s.run(A::MixInsert);
    REQUIRE(s.p.tracks.size()==2);
    CHECK(s.p.tracks[1].clips[0].startQ==1);
}
TEST_CASE("Mix to MIDI panel is reachable and exports selected parts from WAV without changing the project","[mix-midi]") {
    MixTest d;auto& s=d.s;auto& m=s.analysis;
    auto canvas=makeSoftwareCanvas(960,620);
    auto click=[&](A action,int id=-1,bool right=false) {
        paintFrame(*canvas,Frame{&s});
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& h){return h.action==action && (id<0 || id==h.row);});
        CAPTURE(int(action));REQUIRE(it!=s.targets.end());
        auto b=it->box;
        s.press(b.x+b.w/2,b.y+b.h/2,false,right);s.release();
    };
    namespace fs=std::filesystem;
    auto dir=fs::temp_directory_path()/("ghovlz-mix-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(fs::create_directory(dir));
    auto wav=(dir/"input.wav").string(),midi=(dir/"result.mid").string();
    REQUIRE(writeWav24(wav,s.p.media.at("song")->interleaved.data(),1,96000,48000));
    click(A::MixMidi);REQUIRE(m.open);click(A::MixFile);
    REQUIRE(s.request==A::MixFile);s.request=A::None;
    REQUIRE(s.file(A::MixFile,wav));
    click(A::MixStart);d.finish();
    REQUIRE(m.any());CHECK(m.startQ==0);
    click(A::MixKey,0,true);CHECK(m.map[0]==23);
    click(A::MixMap,0);CHECK(m.map==halpernMap);
    click(A::MixSave);REQUIRE(s.request==A::MixSave);
    REQUIRE(s.file(A::MixSave,midi));CHECK(fs::file_size(midi)>60);
    click(A::MixClose);CHECK_FALSE(m.open);
    CHECK(s.past.empty());CHECK_FALSE(s.dirty);
    fs::remove(wav);fs::remove(midi);fs::remove(dir);
}

TEST_CASE("Modern and Massive maps change the same hits without reanalysis and omitted voices stay out","[mix-midi]") {
    MixTest d;auto& s=d.s;auto& m=s.analysis;
    s.run(A::MixMidi);
    int k=0;
    for(int pitch:halpernMap) m.result.notes[0].push_back({.125*k++,.05,pitch,.7f});
    m.result.lengthQ=1;
    const DrumMap expected[]={
        {24,26,47,53,33,37,62,72},{36,38,51,53,42,45,58,68},{36,38,42,46,48,41,49,51},
        {36,37,49,52,42,43,58,73},{36,38,54,46,50,43,49,51}};
    for(int i=0;i<5;++i) {
        s.run(A::MixMap,i);
        auto parts=m.parts();
        REQUIRE(parts.size()==1);
        REQUIRE(parts[0].notes.size()==8);
        for(int j=0;j<8;++j) CHECK(parts[0].notes[j].pitch==expected[i][j]);
    }
    s.run(A::MixMap,0);
    for(int i=2;i<8;++i) s.run(A::MixVoice,i);
    auto filtered=m.parts();
    REQUIRE(filtered[0].notes.size()==2);
    CHECK(filtered[0].notes[0].pitch==24);
    CHECK(filtered[0].notes[1].pitch==26);
    s.run(A::MixVoice,0);s.run(A::MixVoice,1);
    CHECK_FALSE(m.any());CHECK(m.parts().empty());
    s.run(A::MixInsert);CHECK(s.past.empty());
}

TEST_CASE("Drum velocity floors are reversible and apply before remapping, preview and project creation","[mix-midi]") {
    MixTest d;
    auto& s=d.s;
    auto& m=s.analysis;
    s.run(A::MixMidi);
    m.result.lengthQ=2;
    m.result.original=std::make_shared<Media>(*d.p->media.at("song"));
    m.result.notes[0]={{.1,.1,33,.3f},{.4,.1,33,64.f/127},{.7,.1,62,.2f}};
    auto canvas=makeSoftwareCanvas(960,620);
    auto bar=[&](int voice,bool reset=false) {
        paintFrame(*canvas,Frame{&s});
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& h){
            return h.action==A::MixMinVelocity && h.row==voice;
        });
        REQUIRE(it!=s.targets.end());
        const auto box=it->box;
        s.press(box.x+box.w/2,box.y+box.h/2,false,reset);
        s.release();
    };
    bar(4);
    CHECK(m.minVelocity[4]==64);
    paintFrame(*canvas,Frame{&s});
    s.wheel(1,false,false);
    CHECK(m.minVelocity[4]==65);
    const auto x=s.mx,y=s.my;
    paintFrame(*canvas,Frame{&s});
    s.press(x,y);
    s.move(x+70,y);
    CHECK(m.minVelocity[4]==127);
    s.move(x,y);
    s.release();
    CHECK(m.minVelocity[4]==64);
    CHECK_FALSE(s.dirty);
    s.run(A::MixMap,2);
    auto tracks=m.parts();
    REQUIRE(tracks.size()==1);
    REQUIRE(tracks[0].notes.size()==2);
    CHECK(tracks[0].notes[0].pitch==48);
    CHECK(tracks[0].notes[1].pitch==49);
    CHECK(m.result.notes[0].size()==3);
    bar(6);
    s.run(A::MixMinVelocity,4,127);
    CHECK_FALSE(m.any());
    CHECK_FALSE(m.canAdd());
    CHECK(m.parts().empty());
    bar(6,true);
    CHECK(m.minVelocity[6]==0);
    REQUIRE(m.canAdd());
    s.run(A::MixInsert);
    REQUIRE(s.p.tracks.size()==2);
    const auto& notes=s.p.tracks[1].clips[0].notes;
    REQUIRE(notes.size()==1);
    CHECK(notes[0].pitch==49);
    s.run(A::MixMidi);
    CHECK(m.minVelocity[4]==0);
}

