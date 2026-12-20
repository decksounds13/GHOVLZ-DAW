#include "ui/Paint.h"
#include "io/WavFile.h"
#include "dsp/Presets.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <thread>
using namespace ghovlz;
namespace {
using A=Action;
namespace fs=std::filesystem;
struct RemixDesk {
    Engine e;
    Engine& init() {
        e.setProject(std::make_shared<Project>(Project::makeEmpty()));
        e.prepare(48000,256);
        return e;
    }
    Studio s{init()};
    std::unique_ptr<Canvas> canvas=makeSoftwareCanvas(960,620);
    fs::path dir=fs::temp_directory_path()/("ghovlz17-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    RemixDesk(){fs::create_directory(dir);}
    ~RemixDesk(){std::error_code ec;fs::remove_all(dir,ec);}
    void paint(){paintFrame(*canvas,Frame{&s});}
    void run(const std::string& path) {
        s.run(A::MixMidi);
        REQUIRE(s.file(A::MixFile,path));
        s.run(A::MixStart);
        auto& m=s.analysis;
        REQUIRE(m.job);
        for(int i=0;i<60000 && m.job;++i) {
            s.pollMix();
            if(m.job) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        INFO(m.message);
        REQUIRE_FALSE(m.job);
        REQUIRE(m.hasStems());
        REQUIRE(m.canAdd());
    }
    void input() {
        std::vector<float> pcm(96000);
        for(int i=0;i<int(pcm.size());++i) {
            double t=i/48000., k=std::fmod(t,.5);
            pcm[i]=float(.16*std::sin(6.2831853*440*t)+.2*std::sin(6.2831853*110*t)+
                .6*std::sin(6.2831853*(52*k+1.2*(1-std::exp(-57*k))))*std::exp(-21*k));
        }
        auto path=(dir/"song.wav").string();
        REQUIRE(writeWav24(path,pcm.data(),1,int(pcm.size()),48000));
        run(path);
    }
    void create() {
        s.markEdited();
        s.run(A::MixNew);
        REQUIRE(s.request==A::MixNew);
        s.request=A::None;
        s.addMixTracks(true);
        REQUIRE_FALSE(s.analysis.open);
        REQUIRE(s.dirty);CHECK(s.folder.empty());CHECK(s.p.tracks[0].mute);
        CHECK(s.p.tracks[0].type==TrackType::Audio);
    }
    float peak(int frames) {
        e.play();
        float block[512]{},result=0;
        for(int i=0;i<frames;i+=256) {
            e.process(block,nullptr,256);
            for(auto v:block) {
                if(!std::isfinite(v)) FAIL("Non-finite stock playback");
                result=std::max(result,std::abs(v));
            }
        }
        s.stop();return result;
    }
};
}
TEST_CASE("New transcription project is playable, carries mapped pads through kit changes and survives reload","[remix]") {
    RemixDesk d;auto& s=d.s;
    d.input();
    REQUIRE(s.analysis.any());
    s.run(A::MixKey,0,-1);
    d.create();
    REQUIRE(s.p.tracks.size()==4);
    CHECK(s.p.media.size()==1);
    REQUIRE(s.p.tracks[1].devices.at(0).type=="beatbox");
    CHECK(s.p.tracks[2].devices.at(0).type=="arc");
    CHECK(s.p.tracks[3].devices.at(0).type=="arc");
    auto id=s.p.tracks[1].devices[0].id;
    CHECK(s.p.tracks[1].devices[0].params.at("note0")==23);
    CHECK(d.peak(48000)>.001f);
    s.run(A::BrowsePresets,1,0);
    s.run(A::ApplyPreset,1,0,1);
    CHECK(d.e.device(id)->get("kit")==0);
    CHECK(d.e.device(id)->get("note0")==23);
    CHECK(s.p.tracks[1].devices[0].params.at("note0")==23);
    s.navigate(View::Device);d.paint();
    CHECK(std::count_if(s.targets.begin(),s.targets.end(),[](auto& h){return h.action==A::Key;})==8);
    s.navigate(View::Piano);d.paint();
    REQUIRE(s.drumRows);CHECK(s.pianoRows==8);
    const auto x=s.keys.x+s.keys.w*.61f, y=s.keys.y+.5f*s.keys.h/8;
    s.press(x,y,true);s.release();REQUIRE(s.selected()->notes.back().pitch==72);
    d.paint();auto n=s.selected()->notes.back();
    auto rect=s.pianoRect(n,n.lengthQ);
    s.press(rect.x+2,rect.y+2);s.move(rect.x+2,rect.y+2+s.keys.h/8);s.release();
    CHECK(s.selected()->notes.back().pitch==62);
    s.run(A::DrumFold);d.paint();CHECK_FALSE(s.drumRows);
    auto save=(d.dir/"project").string();
    REQUIRE(s.file(A::SaveAs,save));
    REQUIRE(s.file(A::Open,save));
    CHECK(s.p.tracks[0].mute);
    CHECK(d.e.device(id)->get("note0")==23);
    CHECK(s.p.tracks[1].clips[0].notes.back().pitch==62);
}
TEST_CASE("Stems preview, new WAV directory, selective export and MIDI plus muted stems","[remix]") {
    RemixDesk d;auto& s=d.s;
    d.input();
    s.run(A::MixOutput,1);d.paint();
    REQUIRE(std::count_if(s.targets.begin(),s.targets.end(),[](auto& h){return h.action==A::MixStem;})==3);
    REQUIRE(s.file(A::SaveStems,d.dir.string()));
    s.run(A::MixStem,0);REQUIRE(s.file(A::SaveStems,d.dir.string()));
    CHECK_FALSE(fs::exists(d.dir/"GHOVLZ Stems 2"/"01 Drums.wav"));
    CHECK(fs::exists(d.dir/"GHOVLZ Stems 2"/"03 Music.wav"));
    WavData wav;std::vector<float> sum(96000);
    for(auto file:{"01 Drums.wav","02 Bass.wav","03 Music.wav"}) {
        REQUIRE(readWav((d.dir/"GHOVLZ Stems 1"/file).string(),wav));
        REQUIRE(wav.interleaved.size()==sum.size());
        for(size_t i=0;i<sum.size();++i) sum[i]+=wav.interleaved[i];
    }
    float error=0;
    for(size_t i=0;i<sum.size();++i) error=std::max(error,std::abs(sum[i]-s.analysis.result.original->interleaved[i]));
    CHECK(error<1.e-5f);
    s.run(A::MixOutput,2);d.create();
    REQUIRE(s.p.tracks.size()==6);
    CHECK(s.p.tracks[4].mute);CHECK(s.p.tracks[5].mute);
    CHECK(s.p.tracks[4].type==TrackType::Audio);
    CHECK_FALSE(s.p.tracks[1].mute);
}
TEST_CASE("Stems only plays audio and direct mode avoids separation","[remix]") {
    RemixDesk d;auto& s=d.s;
    d.input();
    s.run(A::MixOutput,1);d.create();
    REQUIRE(s.p.tracks.size()==4);
    for(int i=1;i<4;++i) {CHECK_FALSE(s.track(i)->mute);CHECK(s.track(i)->type==TrackType::Audio);}
    CHECK(d.peak(48000)>.01f);
    s.run(A::MixMidi);s.run(A::MixAssist,0);s.run(A::MixStart);
    for(int i=0;i<2000 && s.analysis.job;++i) {
        s.pollMix();std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE_FALSE(s.analysis.job);
    CHECK_FALSE(s.analysis.hasStems());CHECK(s.analysis.any());
}
TEST_CASE("Optional local evaluation of a complete recording","[.song17]") {
    auto* path=std::getenv("GHOVLZ_EVAL_WAV");
    if(!path) SKIP("Set GHOVLZ_EVAL_WAV to evaluate a licensed mix");
    RemixDesk d;
    const auto start=std::chrono::steady_clock::now();
    d.run(path);
    auto& s=d.s;
    std::cout<<"Analyzed "<<s.analysis.result.lengthQ*60/s.p.bpm<<" seconds of music in "
             <<std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()<<" s\n";
    for(auto& p:s.analysis.parts()) std::cout<<p.name<<" "<<p.notes.size()<<" notes\n";
    REQUIRE(s.file(A::MixSave,(d.dir/"check.mid").string()));
    REQUIRE(s.file(A::SaveStems,d.dir.string()));
    d.create();
    REQUIRE(s.p.tracks.size()==4);
    std::cout<<"Stock playback peak first 30s "<<d.peak(48000*30)<<"\n";
}
TEST_CASE("Drum track shortcut creates a single instrument with playable pads and undo","[remix]") {
    RemixDesk d;auto& s=d.s;d.paint();
    auto it=std::find_if(s.targets.begin(),s.targets.end(),[](auto& h){return h.action==A::DrumTrack;});
    REQUIRE(it!=s.targets.end());
    const auto key=it->box;s.press(key.x+4,key.y+5);s.release();
    REQUIRE(s.p.tracks.size()==1);
    CHECK(s.view==View::Device);CHECK(s.track(0)->type==TrackType::Midi);
    REQUIRE(s.track(0)->devices.size()==1);
    CHECK(s.track(0)->devices[0].type=="beatbox");
    d.paint();
    auto pad=std::find_if(s.targets.begin(),s.targets.end(),[](auto& h){return h.action==A::Key && h.sub==36;});
    REQUIRE(pad!=s.targets.end());
    auto r=pad->box;s.press(r.x+7,r.y+8);s.release();
    float signal[512]{};d.e.process(signal,nullptr,256);
    CHECK(std::any_of(std::begin(signal),std::end(signal),[](float v){return std::abs(v)>.0001f;}));
    s.run(A::Undo);CHECK(s.p.tracks.empty());
}
