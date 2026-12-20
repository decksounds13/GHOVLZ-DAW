#include "ui/Paint.h"
#include "dsp/Arc.h"
#include "io/WavFile.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>

using namespace ghovlz;
namespace {
using A=Action;
namespace fs=std::filesystem;
struct Bounce {
    fs::path path=fs::temp_directory_path()/("ghovlz-bounce-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count())+".wav");
    Engine engine;
    Studio s;
    Bounce():s(setup()) {}
    ~Bounce() {std::error_code ec;fs::remove(path,ec);}
    Engine& setup() {
        auto p=std::make_shared<Project>(Project::makeEmpty());
        p->bpm=120;
        p->metronome=true;
        p->loop=true;
        p->loopStart=.25;
        p->loopEnd=.5;
        for(int i=0;i<3;++i) {
            Track t;
            t.id=t.name="Track"+std::to_string(i);
            t.pan=i==1?1.f:-1.f;
            t.solo=i==0;
            t.mute=i==2;
            auto m=std::make_shared<Media>();
            m->id=t.id+"-audio";
            m->channels=1;
            m->sampleRate=48000;
            m->interleaved.assign(24000,i==0?.125f:i==1?.5f:.875f);
            if(!i) std::fill_n(m->interleaved.begin(),6000,.0625f);
            p->media[m->id]=m;
            Clip clip;
            clip.id=t.id+"-clip";
            clip.mediaId=m->id;
            clip.lengthQ=1;
            t.clips.push_back(clip);
            p->tracks.push_back(t);
        }
        engine.prepare(48000,256);
        engine.setProject(p);
        return engine;
    }
    WavData read() {
        WavData wav;
        REQUIRE(readWav(path.string(),wav));
        REQUIRE(wav.channels==2);
        REQUIRE(wav.sampleRate==48000);
        return wav;
    }
};
}

TEST_CASE("Full WAV ignores solo, audition honors it, both keep mutes and exclude the click","[export]") {
    Bounce b;
    auto& s=b.s;
    b.engine.play();
    REQUIRE(b.engine.renderToWav(b.path.string()));
    CHECK(b.engine.playing());
    auto wav=b.read();
    REQUIRE(wav.interleaved.size()==2*36000);
    CHECK(std::abs(wav.interleaved[24]-.0625f)<.00001f);
    CHECK(std::abs(wav.interleaved[25]-.5f)<.00001f);
    CHECK(s.p.tracks[0].solo);
    CHECK(s.p.tracks[2].mute);
    CHECK(s.p.loop);
    CHECK(s.p.metronome);
    ExportReport report;
    REQUIRE(b.engine.renderToWav(b.path.string(),{true,false,0},report));
    CHECK(report.frames==24000);
    CHECK(std::abs(report.peak-.125f)<.00001f);
    wav=b.read();
    REQUIRE(wav.interleaved.size()==2*24000);
    CHECK(std::abs(wav.interleaved[24]-.0625f)<.00001f);
    CHECK(std::abs(wav.interleaved[25])<.00001f);
}

TEST_CASE("Loop WAV renders a single range and excludes continuing source audio from its tail","[export]") {
    Bounce b;
    ExportReport report;
    REQUIRE(b.engine.renderToWav(b.path.string(),{false,true,.1},report));
    CHECK(report.frames==6000+4800);
    auto wav=b.read();
    REQUIRE(wav.interleaved.size()==2*10800);
    CHECK(std::abs(wav.interleaved[0]-.125f)<.00001f);
    CHECK(std::abs(wav.interleaved[11999]-.5f)<.00001f);
    CHECK(std::all_of(wav.interleaved.begin()+12000,wav.interleaved.end(),[](float x){return x==0.f;}));
    b.s.p.loopStart=b.s.p.loopEnd;
    CHECK_FALSE(b.engine.renderToWav(b.path.string(),{false,true,1},report));
    CHECK_FALSE(b.engine.renderToWav(b.path.string(),{false,false,-1},report));
    CHECK(b.read().interleaved==wav.interleaved);
}

TEST_CASE("Export reports silence and overload before PCM clipping","[export]") {
    Bounce b;
    b.engine.setMute("master",true);
    REQUIRE(b.s.file(A::Export,b.path.string()));
    CHECK(b.s.exportReport.silent());
    CHECK(b.s.status.find("Silent")!=std::string::npos);
    b.engine.setMute("master",false);
    b.engine.setVolumeDb("master",12);
    REQUIRE(b.s.file(A::Export,b.path.string()));
    CHECK(b.s.exportReport.peak>1.f);
    CHECK(b.s.status.find("Clipped")!=std::string::npos);
    CHECK_FALSE(b.s.dirty);
    CHECK(b.s.past.empty());
}

TEST_CASE("Loop bounce carries notes into the range and releases them at its end","[export]") {
    Bounce b;
    auto& tracks=b.s.p.tracks;
    tracks.resize(1);
    auto& lead=tracks.front();
    lead.type=TrackType::Midi;
    auto& clip=lead.clips.front();
    clip.mediaId.clear();
    clip.notes={{0,1,60,.8f},{.6,.25,72,.9f}};
    DeviceState arc;
    arc.id="test-arc";
    arc.type="arc";
    arc.params=arcPresets().back().params;
    arc.params["ampR"]=35;
    lead.devices.push_back(arc);
    b.s.refresh();
    ExportReport report;
    REQUIRE(b.engine.renderToWav(b.path.string(),{false,true,.25},report));
    auto samples=b.read().interleaved;
    REQUIRE(samples.size()==2*(6000+12000));
    auto audible=[](float v){return std::abs(v)>.001f;};
    CHECK(std::any_of(samples.begin(),samples.begin()+512,audible));
    CHECK(std::any_of(samples.begin()+12000,samples.begin()+12512,audible));
    CHECK(std::none_of(samples.end()-2048,samples.end(),audible));
    CHECK(clip.notes.front().lengthQ==1);
    CHECK(clip.notes.size()==2);
}

TEST_CASE("Export modal requires confirmation and never edits project settings","[export][ui]") {
    Bounce b;
    auto& s=b.s;
    auto canvas=makeSoftwareCanvas(960,620);
    auto click=[&](A action,int arg=-1) {
        paintFrame(*canvas,Frame{&s});
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& t) {
            return t.action==action && t.row==arg;
        });
        REQUIRE(it!=s.targets.end());
        const auto r=it->box;
        const float x=r.x+r.w/2,y=r.y+r.h/2;
        REQUIRE(s.hit(x,y).action==action);
        s.press(x,y);
        s.release();
    };
    s.run(A::Export);
    REQUIRE(s.exportOpen);
    REQUIRE(s.request==A::None);
    click(A::ExportMix,1);
    click(A::ExportRange,1);
    click(A::ExportTail,2000);
    CHECK(s.exportOptions.audition);
    CHECK(s.exportOptions.loopRange);
    CHECK(s.exportOptions.tailSeconds==2);
    click(A::ExportConfirm);
    CHECK_FALSE(s.exportOpen);
    CHECK(s.request==A::Export);
    s.request=A::None;
    s.run(A::Export);
    CHECK_FALSE(s.exportOptions.audition);
    CHECK_FALSE(s.exportOptions.loopRange);
    click(A::ExportCancel);
    CHECK_FALSE(s.exportOpen);
    CHECK(s.request==A::None);
    CHECK(s.p.tracks[0].solo);
    CHECK(s.p.tracks[2].mute);
    CHECK_FALSE(s.dirty);
}
