#include "audio/AudioSettings.h"
#include "core/Types.h"
#include "ui/Direct2DCanvas.h"
#include "ui/Paint.h"
#include "ui/ArcEditor.h"
#include "dsp/Devices.h"
#include "dsp/Presets.h"
#include "dsp/PresetFile.h"
#include "engine/Engine.h"
#include "host/PluginHost.h"
#include "io/WavFile.h"
#include "model/Project.h"
#include "core/RtGuard.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <new>
#include <set>
#include <string>
#include <thread>
#include <vector>

#if !defined(GHOVLZ_SANITIZER)
void* operator new(std::size_t n) {
    if (ghovlz::rtGuardActive())
        ghovlz::rtGuardHit("new");
    if (void* p = std::malloc(n ? n : 1))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void* operator new(std::size_t n, std::align_val_t) { return operator new(n); }
void* operator new[](std::size_t n, std::align_val_t a) { return operator new(n, a); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { std::free(p); }
#endif
namespace fs = std::filesystem;
using namespace ghovlz;
static float rmsRange(const AudioBuffer& a, int from, int to) {
    double s = 0; int n = 0;
    for (int i = from; i < to && i < a.frames; ++i) { s += double(a.ch(0)[i]) * a.ch(0)[i]; ++n; }
    return n ? float(std::sqrt(s / n)) : 0.f;
}
TEST_CASE("bell at 1 kHz boosts about 12 dB") {
    auto eq = createDevice("eq");
    for (int i = 1; i <= 8; ++i) eq->set("on" + std::to_string(i), 0.f);
    eq->set("on1", 1.f); eq->set("type1", 0.f); eq->set("freq1", 1000.f); eq->set("gain1", 12.f); eq->set("q1", 0.707f);
    eq->prepare(48000, 4096);
    AudioBuffer wet(2, 4096), dry(2, 4096);
    for (int i = 0; i < 4096; ++i) {
        float s = 0.2f * std::sin(2.f * 3.14159265f * 1000.f * i / 48000.f);
        wet.ch(0)[i] = wet.ch(1)[i] = dry.ch(0)[i] = dry.ch(1)[i] = s;
    }
    MidiBuffer midi; eq->process(wet, midi);
    float ratio = rmsRange(wet, 2000, 4000) / rmsRange(dry, 2000, 4000);
    REQUIRE(ratio > 3.2f);
    REQUIRE(ratio < 4.6f);
}
TEST_CASE("linear phase eq delays an impulse by about 512 samples") {
    auto eq = createDevice("eq");
    for (int i = 1; i <= 8; ++i) eq->set("on" + std::to_string(i), 0.f);
    eq->set("phase", 1.f);
    eq->prepare(48000, 2048);
    REQUIRE(eq->latency() == 512);
    AudioBuffer a(2, 2048); a.clear(); a.ch(0)[0] = a.ch(1)[0] = 1.f;
    MidiBuffer midi; eq->process(a, midi);
    int peak = 0; float best = 0;
    for (int i = 0; i < a.frames; ++i) if (std::abs(a.ch(0)[i]) > best) { best = std::abs(a.ch(0)[i]); peak = i; }
    REQUIRE(std::isfinite(best));
    REQUIRE(std::abs(peak - 512) < 8);
}
TEST_CASE("compressor pulls a hot sine down") {
    auto d = createDevice("compressor"); d->prepare(48000, 8000);
    AudioBuffer a(2, 8000);
    for (int i = 0; i < 8000; ++i) a.ch(0)[i] = a.ch(1)[i] = 0.8f * std::sin(2.f * 3.14159265f * 200.f * i / 48000.f);
    MidiBuffer midi; d->process(a, midi);
    REQUIRE(rmsRange(a, 4000, 8000) < 0.35f);
}
TEST_CASE("gate silences a whisper") {
    auto d = createDevice("gate"); d->prepare(48000, 8000);
    AudioBuffer a(2, 8000);
    for (int i = 0; i < 8000; ++i) a.ch(0)[i] = a.ch(1)[i] = 0.0001f;
    MidiBuffer midi; d->process(a, midi);
    REQUIRE(rmsRange(a, 4000, 8000) < 0.001f);
}
TEST_CASE("saturator stays finite") {
    auto d = createDevice("saturator"); d->set("drive", 24.f); d->prepare(48000, 2048);
    AudioBuffer a(2, 2048);
    for (int i = 0; i < 2048; ++i) a.ch(0)[i] = a.ch(1)[i] = std::sin(2.f * 3.14159265f * 220.f * i / 48000.f);
    MidiBuffer midi; d->process(a, midi);
    REQUIRE(a.peak() <= 1.05f);
}
TEST_CASE("instruments make sound") {
    for (const char* type : {"wavetable", "sampler", "drumrack"}) {
        auto d = createDevice(type); d->prepare(48000, 8000);
        AudioBuffer a(2, 8000); a.clear();
        MidiBuffer midi; midi.add(0, 0x90, std::string(type)=="drumrack"?36:60, 100);
        d->process(a, midi);
        REQUIRE(a.peak() > 0.02f);
    }
}
TEST_CASE("transport and metronome") {
    auto project = std::make_shared<Project>(Project::makeEmpty());
    project->bpm = 120; project->metronome = true; project->loop = true; project->loopStart = 0; project->loopEnd = 8;
    Engine engine; engine.setProject(project); engine.prepare(48000, 512); engine.seek(0); engine.play();
    std::vector<float> out(48000 * 2);
    engine.process(out.data(), nullptr, 48000);
    REQUIRE(engine.playhead() == Catch::Approx(2.0).margin(0.05));
    float start = 0, beat = 0;
    for (int i = 0; i < 200; ++i) start = std::max(start, std::abs(out[i*2]));
    for (int i = 23900; i < 24200; ++i) beat = std::max(beat, std::abs(out[i*2]));
    REQUIRE(start > 0.1f); REQUIRE(beat > 0.1f);
}
TEST_CASE("arrangement audio plays") {
    auto project = std::make_shared<Project>(Project::makeEmpty());
    project->bpm = 120; project->metronome = false;
    auto m = std::make_shared<Media>(); m->id="tone"; m->sampleRate=48000; m->channels=2; m->interleaved.resize(48000);
    for (int i = 0; i < 24000; ++i) { float s = 0.6f * std::sin(2.f*3.14159265f*220.f*i/48000.f); m->interleaved[i*2]=m->interleaved[i*2+1]=s; }
    project->media[m->id]=m;
    Track t; t.id="a"; t.type=TrackType::Audio; t.output="master";
    Clip c; c.lengthQ=8; c.mediaId="tone"; t.clips.push_back(c); project->tracks.push_back(t);
    Engine engine; engine.setProject(project); engine.prepare(48000,512); engine.play();
    std::vector<float> out(1024); engine.process(out.data(), nullptr, 512);
    float peak=0; for (float s: out) peak=std::max(peak, std::abs(s));
    REQUIRE(peak > 0.4f);
}
TEST_CASE("pre-fader send versus post-fader send") {
    auto run = [](bool pre) {
        auto project = std::make_shared<Project>(Project::makeEmpty());
        project->bpm=120; project->metronome=false;
        auto m = std::make_shared<Media>(); m->id="tone"; m->sampleRate=48000; m->channels=2; m->interleaved.assign(96000, 0.5f);
        project->media[m->id]=m;
        Track src; src.id="src"; src.type=TrackType::Audio; src.volumeDb=-100.f; src.output="master";
        Clip c; c.lengthQ=8; c.mediaId="tone"; src.clips.push_back(c); src.sends.push_back(SendState{"ret", 0.f, pre});
        Track ret; ret.id="ret"; ret.type=TrackType::Return; ret.output="master";
        project->tracks={src, ret};
        Engine engine; engine.setProject(project); engine.prepare(48000,1024); engine.play();
        std::vector<float> out(2048); engine.process(out.data(), nullptr, 1024);
        float peak=0; for (float s: out) peak=std::max(peak, std::abs(s));
        return peak;
    };
    REQUIRE(run(true) > 0.2f);
    REQUIRE(run(false) < 0.01f);
}
TEST_CASE("delay compensation aligns limiter lookahead") {
    auto project = std::make_shared<Project>(Project::makeEmpty());
    project->bpm=120; project->metronome=false; project->loop=false;
    auto m = std::make_shared<Media>(); m->id="imp"; m->sampleRate=48000; m->channels=2; m->interleaved.assign(96000, 0.f); m->interleaved[0]=m->interleaved[1]=0.5f;
    project->media[m->id]=m;
    Track dry; dry.id="dry"; dry.type=TrackType::Audio; dry.pan=-1.f; dry.output="master";
    Clip c; c.lengthQ=4; c.mediaId="imp"; dry.clips.push_back(c);
    Track wet=dry; wet.id="wet"; wet.pan=1.f;
    DeviceState lim; lim.id="lim"; lim.type="limiter"; lim.name="Limiter"; lim.params["lookahead"]=10.f; lim.params["ceiling"]=0.f;
    wet.devices.push_back(lim);
    project->tracks={dry, wet};
    Engine engine; engine.setProject(project); engine.prepare(48000,2048); engine.seek(0); engine.play();
    std::vector<float> out(4096); engine.process(out.data(), nullptr, 2048);
    int peakL=0, peakR=0; float bL=0, bR=0;
    for (int i=0;i<2048;++i){ if(std::abs(out[i*2])>bL){bL=std::abs(out[i*2]); peakL=i;} if(std::abs(out[i*2+1])>bR){bR=std::abs(out[i*2+1]); peakR=i;} }
    REQUIRE(bL>0.2f); REQUIRE(bR>0.2f); REQUIRE(peakL==480); REQUIRE(peakR==480);
}
TEST_CASE("project round trip") {
    auto project = std::make_shared<Project>(Project::makeEmpty());
    project->name="Round"; project->tracks.resize(1); project->tracks[0].id="t"; project->tracks[0].volumeDb=-6.f;
    DeviceState d; d.id="eq1"; d.type="eq"; d.name="EQ Eight"; d.params["gain3"]=4.5f; project->tracks[0].devices.push_back(d);
    auto dir = fs::temp_directory_path()/"ghovlz-round"; fs::remove_all(dir);
    REQUIRE(project->saveToFolder(dir.string()));
    Project loaded; REQUIRE(loaded.loadFromFolder(dir.string()));
    REQUIRE(loaded.name=="Round");
    REQUIRE(loaded.tracks.at(0).volumeDb == Catch::Approx(-6.f));
    REQUIRE(loaded.tracks.at(0).devices.at(0).params.at("gain3") == Catch::Approx(4.5f));
    fs::remove_all(dir);
}
TEST_CASE("offline wav render") {
    auto project = std::make_shared<Project>(Project::makeShowcase());
    project->loopEnd = 4;
    Engine engine; engine.setProject(project); engine.prepare(48000, 256);
    auto wav = fs::temp_directory_path()/"ghovlz-render.wav";
    REQUIRE(engine.renderToWav(wav.string()));
    WavData data; REQUIRE(readWav(wav.string(), data));
    REQUIRE(data.sampleRate==48000);
    double s=0; for (float v: data.interleaved) s += double(v)*v;
    REQUIRE(std::sqrt(s/data.interleaved.size())>0.001);
    fs::remove(wav);
}
TEST_CASE("vst3 scan blacklist and gain") {
    const fs::path gain = GHOVLZ_TEST_GAIN;
    const fs::path crash = GHOVLZ_TEST_CRASH;
    const fs::path scan = GHOVLZ_TEST_SCANNER;
    REQUIRE(fs::is_directory(gain));
    REQUIRE(fs::is_directory(crash));
    REQUIRE(fs::is_regular_file(scan));
    PluginHost host; host.setScannerExecutable(scan.string());
    auto black = fs::temp_directory_path()/"ghovlz-black.txt"; fs::remove(black);
    host.setBlacklistFile(black.string());
    std::string err;
    REQUIRE(host.scan(gain.string(), err));
    INFO(host.lastName());
    REQUIRE(host.lastName().find("Gain") != std::string::npos);
    REQUIRE_FALSE(host.scan(crash.string(), err));
    REQUIRE(host.isBlacklisted(crash.string()));
    auto dev = host.instantiate(gain.string(), err);
    REQUIRE(dev);
    dev->set("Gain", 0.25f);
    dev->prepare(48000, 512);
    AudioBuffer a(2, 512);
    for (int i=0;i<512;++i) a.ch(0)[i]=a.ch(1)[i]=0.5f*std::sin(2.f*3.14159265f*440.f*i/48000.f);
    MidiBuffer midi; dev->process(a, midi);
    REQUIRE(a.peak() == Catch::Approx(0.25f).margin(0.03f));
    REQUIRE_FALSE(dev->pluginState().empty());
}
TEST_CASE("stress many tracks and devices") {
    auto project = std::make_shared<Project>(Project::makeEmpty());
    project->bpm = 128;
    project->loop = true;
    project->loopEnd = 16;
    auto media = std::make_shared<Media>();
    media->id = "m";
    media->sampleRate = 48000;
    media->channels = 2;
    media->interleaved.assign(48000, 0.15f);
    project->media["m"] = media;
    for (int i = 0; i < 48; ++i) {
        Track t;
        t.id = "t" + std::to_string(i);
        t.name = t.id;
        t.type = TrackType::Audio;
        t.volumeDb = -18.f;
        for (const char* kind : {"filter", "saturator", "utility", "compressor"}) {
            DeviceState d;
            d.type = kind;
            d.name = kind;
            d.id = t.id + kind;
            t.devices.push_back(d);
        }
        Clip clip;
        clip.name = t.name;
        clip.mediaId = "m";
        clip.startQ = 0;
        clip.lengthQ = 16;
        t.clips.push_back(clip);
        project->tracks.push_back(std::move(t));
    }
    Engine engine;
    engine.setProject(project);
    engine.prepare(48000, 256);
    engine.play();
    std::vector<float> out(512, 0.f);
    for (int b = 0; b < 80; ++b) {
        engine.process(out.data(), nullptr, 256);
        for (float v : out)
            REQUIRE(std::isfinite(v));
    }
    REQUIRE(std::abs(out[0]) < 8.f);
}
TEST_CASE("realtime guard is quiet on the showcase") {
    auto project = std::make_shared<Project>(Project::makeShowcase());
    Engine engine;
    engine.setProject(project);
    engine.prepare(48000, 256);
    engine.seek(0);
    engine.play();
    rtGuardHits().store(0);
    std::vector<float> out(512);
    const int blocks = 48000 / 256 * 60 * 10;
    for (int i = 0; i < blocks; ++i)
        engine.process(out.data(), nullptr, 256);
    REQUIRE(rtGuardHits().load() == 0);
    REQUIRE(std::isfinite(out[0]));
}
TEST_CASE("graph republish during playback") {
    auto project = std::make_shared<Project>(Project::makeShowcase());
    Engine engine;
    engine.setProject(project);
    engine.prepare(48000, 256);
    engine.play();
    std::atomic<bool> run {true};
    std::thread audio([&] {
        std::vector<float> out(512);
        while (run.load())
            engine.process(out.data(), nullptr, 256);
    });
    for (int i = 0; i < 10000; ++i) {
        project->tracks[0].volumeDb = -6.f + 0.0001f * static_cast<float>(i % 10);
        engine.setProject(project);
    }
    run.store(false);
    audio.join();
    REQUIRE(std::isfinite(engine.playhead()));
}
TEST_CASE("dyn and sidecheck null at unity") {
    auto dyn = createDevice("dyn");
    dyn->set("ratio", 1.f);
    dyn->set("mix", 1.f);
    dyn->set("makeup", 0.f);
    dyn->set("bands", 4.f);
    dyn->prepare(48000, 256);
    AudioBuffer dry(2, 256);
    for (int i = 0; i < 256; ++i) {
        dry.ch(0)[i] = 0.2f * std::sin(2.f * 3.14159265f * 440.f * i / 48000.f);
        dry.ch(1)[i] = 0.15f * std::sin(2.f * 3.14159265f * 880.f * i / 48000.f);
    }
    AudioBuffer wet = dry;
    MidiBuffer midi;
    for (int b = 0; b < 8; ++b)
        dyn->process(wet, midi);
    float err = 0.f;
    for (int i = 0; i < 256; ++i)
        err = std::max(err, std::abs(wet.ch(0)[i] - dry.ch(0)[i]));
    REQUIRE(err < 1.0e-5f);

    auto eq = createDevice("eq");
    eq->prepare(48000, 256);
    for (int i = 1; i <= 8; ++i)
        eq->set(("on" + std::to_string(i)).c_str(), 0.f);
    eq->set("side", 1.f);
    eq->set("sideAmt", 0.f);
    AudioBuffer side = dry;
    for (int b = 0; b < 4; ++b)
        eq->process(side, midi);
    err = 0.f;
    for (int i = 0; i < 256; ++i) {
        err = std::max(err, std::abs(side.ch(0)[i] - dry.ch(0)[i]));
        err = std::max(err, std::abs(side.ch(1)[i] - dry.ch(1)[i]));
    }
    REQUIRE(err < 1.0e-5f);
}
TEST_CASE("midi instrument keeps sounding after the clip") {
    auto project = std::make_shared<Project>(Project::makeEmpty());
    project->bpm = 120;
    Track t;
    t.id = "lead";
    t.type = TrackType::Midi;
    t.volumeDb = 0;
    DeviceState d;
    d.type = "wavetable";
    d.name = "Wavetable";
    d.id = "wt";
    t.devices.push_back(d);
    Clip clip;
    clip.startQ = 0;
    clip.lengthQ = 0.05;
    clip.notes.push_back(Note{0, 0.02, 60, 0.9f});
    t.clips.push_back(clip);
    project->tracks.push_back(t);
    Engine engine;
    engine.setProject(project);
    engine.prepare(48000, 256);
    engine.play();
    std::vector<float> out(512);
    engine.process(out.data(), nullptr, 256);
    float during = 0;
    for (float v : out)
        during = std::max(during, std::abs(v));
    for (int i = 0; i < 30; ++i)
        engine.process(out.data(), nullptr, 256);
    float after = 0;
    for (float v : out)
        after = std::max(after, std::abs(v));
    REQUIRE(during > 0.01f);
    REQUIRE(after > 0.001f);
}
TEST_CASE("project json round trip is identical") {
    auto dir1 = fs::temp_directory_path() / "ghovlz-rt-a";
    auto dir2 = fs::temp_directory_path() / "ghovlz-rt-b";
    fs::remove_all(dir1);
    fs::remove_all(dir2);
    auto project = std::make_shared<Project>(Project::makeShowcase());
    REQUIRE(project->saveToFolder(dir1.string()));
    Project loaded;
    REQUIRE(loaded.loadFromFolder(dir1.string()));
    REQUIRE(loaded.saveToFolder(dir2.string()));
    auto read = [](const fs::path& p) {
        std::ifstream in(p);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    };
    REQUIRE(read(dir1 / "project.json") == read(dir2 / "project.json"));
    fs::remove_all(dir1);
    fs::remove_all(dir2);
}
TEST_CASE("fake device runs the engine") {
    auto project = std::make_shared<Project>(Project::makeShowcase());
    Engine engine;
    engine.setProject(project);
    FakeBackend device;
    AudioSettings settings;
    settings.backend = "fake";
    settings.sampleRate = 44100;
    settings.frames = 128;
    settings.exclusive = true;
    REQUIRE(device.open(&engine, settings));
    REQUIRE(device.sampleRate() == 44100);
    REQUIRE(device.frames() == 128);
    device.pump(nullptr);
    REQUIRE(std::isfinite(engine.playhead()));
    device.noteStopped();
    REQUIRE(device.needsReopen());
    REQUIRE(device.recover());
    REQUIRE_FALSE(device.needsReopen());
}
TEST_CASE("live midi reaches the armed instrument") {
    auto project = std::make_shared<Project>(Project::makeEmpty());
    Track t;
    t.id = "keys";
    t.type = TrackType::Midi;
    t.arm = true;
    t.volumeDb = 0;
    DeviceState d;
    d.type = "wavetable";
    d.id = "wt";
    t.devices.push_back(d);
    project->tracks.push_back(t);
    Engine engine;
    engine.setProject(project);
    engine.prepare(48000, 256);
    engine.play();
    engine.pushMidi(0, 0x90, 60, 110);
    std::vector<float> out(512);
    float peak = 0;
    for (int i = 0; i < 8; ++i) {
        engine.process(out.data(), nullptr, 256);
        for (float v : out)
            peak = std::max(peak, std::abs(v));
    }
    REQUIRE(peak > 0.01f);
}
TEST_CASE("recorded take starts at the playhead") {
    auto project = std::make_shared<Project>(Project::makeEmpty());
    Track t;
    t.id = "audio";
    t.type = TrackType::Audio;
    t.arm = true;
    project->tracks.push_back(t);
    Engine engine;
    engine.setProject(project);
    engine.prepare(48000, 256);
    engine.seek(16);
    engine.play();
    engine.setRecording(true);
    std::vector<float> in(512, 0.2f);
    std::vector<float> out(512);
    engine.process(out.data(), in.data(), 256);
    engine.stop();
    REQUIRE(project->tracks[0].clips.size() == 1);
    REQUIRE(project->tracks[0].clips[0].startQ == Catch::Approx(16.0));
}
TEST_CASE("dip extent at 100 150 and 200 percent") {
    REQUIRE(dipExtent(1680, 96) == 1680);
    REQUIRE(dipExtent(1680, 144) == 1120);
    REQUIRE(dipExtent(1680, 192) == 840);
}

TEST_CASE("studio canvas and arrangement gestures share the same targets") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    Engine engine; engine.setProject(p); engine.prepare(48000,256);
    Studio s(engine);
    Frame f{&s};
    for(auto w:{960,1366,1680}) {
        auto canvas=makeSoftwareCanvas(w,w==960?620:w==1366?768:980);
        for(int i=0;i<14;++i) {
            s.navigate(i<8 ? static_cast<View>(i) : View::Arrangement);
            bool editor=i>=8 && i<12;
            s.panel=i==12?2:1;
            if (editor) {
                s.run(Action::EditDevice,4,0);
                s.arcPage=i-8;
                paintArcWindow(*canvas,s);
            } else {
                if(i==13) s.run(Action::BrowseInsert,0);
                paintFrame(*canvas,f);
            }
            auto& hits=editor?s.editorTargets:s.targets;
            REQUIRE_FALSE(hits.empty());
            if (editor) {
                std::set<int> controls;
                for(auto& target:hits) if(target.action==Action::Parameter) controls.insert(target.sub);
                REQUIRE(controls.size()>=(i==8 ? 60 : i==9 ? 27 : i==10 ? 23 : 7));
            }
            for(auto& target:hits) {
                INFO(i << " " << target.hint);
                REQUIRE(target.box.x>=-1.f);
                REQUIRE(target.box.y>=-1.f);
                REQUIRE(target.box.x+target.box.w<=canvas->width()+1.f);
                REQUIRE(target.box.y+target.box.h<=canvas->height()+1.f);
            }
        }
    }
    auto canvas=makeSoftwareCanvas(1366,768);
    auto control=[&](Action a){
        paintFrame(*canvas,f);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[a](auto& h){return h.action==a;});
        REQUIRE(it!=s.targets.end());
        return *it;
    };
    s.navigate(View::Arrangement);
    auto h=control(Action::MoveClip);
    const float x=h.box.x+10,y=h.box.y+13;
    s.press(x,y);s.move(x+s.timeline.w/32,y);s.release();
    REQUIRE(s.selected()->startQ==4);
    s.run(Action::Undo);
    REQUIRE(s.selected()->startQ==0);
    s.run(Action::Redo);
    REQUIRE(s.selected()->startQ==4);
    engine.seek(12);
    s.run(Action::Split);
    REQUIRE(s.selected()->startQ==12);
    REQUIRE(s.selected()->offsetQ==8);
    REQUIRE(engine.playhead()==12);
    s.run(Action::Duplicate);
    REQUIRE(s.selected()->startQ==36);
    s.run(Action::Delete);
    REQUIRE(!s.selected());
    s.navigate(View::Mixer);
    auto gain=control(Action::Fader);
    s.press(gain.box.x+15,gain.box.y+gain.box.h/2);
    s.release();
    REQUIRE(s.track(gain.row)->volumeDb==Catch::Approx(-27.f));
    s.run(Action::Mute,gain.row);
    REQUIRE(s.track(gain.row)->mute);
    s.run(Action::Solo,gain.row);
    REQUIRE(s.track(gain.row)->solo);
}

TEST_CASE("new ARC track to piano roll, patch, FX, export, reload and WAV import") {
    auto p=std::make_shared<Project>(Project::makeEmpty());
    p->metronome=false;
    Engine engine; engine.setProject(p); engine.prepare(48000,256);
    Studio s(engine); Frame f{&s};
    auto canvas=makeSoftwareCanvas(1190,720);
    s.run(Action::MidiTrack);
    REQUIRE(s.view==View::Piano);
    REQUIRE(s.selected());
    paintFrame(*canvas,f);
    s.press(s.keys.x+2,s.keys.y+9,true);s.release();
    REQUIRE(s.selected()->notes.size()==1);
    REQUIRE(s.selected()->notes.front().startQ==0);
    s.run(Action::EditDevice,0,0);
    s.run(Action::Arc,1,2,0);
    auto id=p->tracks[0].devices[0].id;
    auto order=engine.device(id)->find("order")->target.load();
    s.run(Action::Arc,3,0,1);
    auto next=engine.device(id)->find("order")->target.load();
    REQUIRE(order!=next);
    s.run(Action::Undo);
    REQUIRE(engine.device(id)->find("order")->target.load()==order);
    s.run(Action::Redo);
    s.run(Action::Insert,6);
    s.run(Action::Insert,9);
    s.run(Action::ShiftDevice,0,2,-1);
    REQUIRE(p->tracks[0].devices[1].type=="reverb");
    s.run(Action::Bypass,0,1);
    REQUIRE(p->tracks[0].devices[1].bypass);
    s.run(Action::RemoveDevice,0,1);
    REQUIRE(p->tracks[0].devices.size()==2);
    auto tmp=fs::temp_directory_path()/("ghovlz-studio-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(tmp);
    auto patch=(tmp/"My patch.arc.json").string();
    REQUIRE(s.file(Action::SavePatch,patch));
    auto stored=p->tracks[0].devices[0].params;
    s.run(Action::Arc,1,5,0);
    auto other=p->tracks[0].devices[0].params;
    REQUIRE(other!=stored);
    REQUIRE(s.file(Action::LoadPatch,patch));
    REQUIRE(p->tracks[0].devices[0].params==stored);
    s.run(Action::Undo);
    REQUIRE(p->tracks[0].devices[0].params==other);
    s.run(Action::Redo);
    REQUIRE(p->tracks[0].devices[0].params==stored);
    auto malformed=tmp/"bad.arc.json";
    std::ofstream(malformed) << "{}";
    REQUIRE_FALSE(s.file(Action::LoadPatch,malformed.string()));
    REQUIRE(p->tracks[0].devices[0].params==stored);
    s.navigate(View::Device);
    paintFrame(*canvas,f);
    auto trim=std::find_if(s.targets.begin(),s.targets.end(),[](auto& h){
        return h.action==Action::GainTrim && h.index==0 && h.sub==1;
    });
    REQUIRE(trim!=s.targets.end());
    auto box=trim->box;
    s.press(box.x+5,box.y+5);
    s.move(box.x+5,box.y+35);
    s.release();
    REQUIRE(engine.device(id)->outputTrim.load()==Catch::Approx(-3.f));
    REQUIRE(s.file(Action::SaveAs,tmp.string()));
    s.reset(Project::makeEmpty());
    REQUIRE(s.file(Action::Open,tmp.string()));
    REQUIRE(engine.device(id)->outputTrim.load()==Catch::Approx(-3.f));
    REQUIRE(engine.device(id)->find("order")->target.load()==next);
    REQUIRE(s.selected()->notes.size()==1);
    auto path=tmp/"mix.wav";
    REQUIRE(s.file(Action::Export,path.string()));
    WavData data; REQUIRE(readWav(path.string(),data));
    REQUIRE(data.interleaved.size()==size_t(48000*2*8.25));
    REQUIRE(*std::max_element(data.interleaved.begin(),data.interleaved.end())>.001f);
    REQUIRE(s.file(Action::Import,path.string()));
    REQUIRE(s.track(s.row)->type==TrackType::Audio);
    REQUIRE(p->media.size()==1);
    REQUIRE(s.file(Action::Save,tmp.string()));
    REQUIRE(s.file(Action::Open,tmp.string()));
    REQUIRE(p->media.size()==1);
    fs::remove_all(tmp);
}

TEST_CASE("Stereo insert peaks follow trims, hold until reset and respect bypass") {
    auto d=createDevice("utility");
    d->prepare(48000,256);
    d->inputTrim=6.0206f;
    d->outputTrim=-6.0206f;
    AudioBuffer a(2,256); a.clear();
    a.ch(0)[0]=.25f; a.ch(1)[50]=-.5f;
    MidiBuffer midi;
    d->processMetered(a,midi,48000);
    REQUIRE(d->inputMeter.peak[0].load()==Catch::Approx(.5f));
    REQUIRE(d->inputMeter.held[1].load()==Catch::Approx(1.f));
    REQUIRE(d->outputMeter.held[0].load()==Catch::Approx(.25f));
    REQUIRE(d->outputMeter.held[1].load()==Catch::Approx(.5f));
    a.clear();
    d->processMetered(a,midi,48000);
    REQUIRE(d->inputMeter.peak[1].load()<1.f);
    REQUIRE(d->inputMeter.held[1].load()==Catch::Approx(1.f));
    d->inputMeter.reset(); d->outputMeter.reset();
    REQUIRE(d->inputMeter.held[1].load()==0);
    d->bypass=true;
    a.ch(0)[7]=.7f;
    d->processMetered(a,midi,48000);
    REQUIRE(d->inputMeter.held[0].load()==.7f);
    REQUIRE(d->outputMeter.held[0].load()==.7f);

    auto arc=createDevice("arc");
    arc->prepare(48000,256);
    midi.add(0,0x90,64,100);
    a.clear();
    arc->processMetered(a,midi,48000);
    for(int i=0;i<4;++i) {
        auto* fx=arc->internalFx(i);
        REQUIRE(fx);
        REQUIRE(fx->inputMeter.held[0].load()>0);
        REQUIRE(fx->outputMeter.held[0].load()>0);
    }
}

TEST_CASE("insert picker keeps the mixer open and ARC edits follow slot identity") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    p->tracks[0].type=TrackType::Midi;p->tracks[0].clips.clear();
    Engine engine; engine.setProject(p); engine.prepare(48000,256);
    Studio s(engine); Frame frame{&s};
    auto canvas=makeSoftwareCanvas(1200,740);
    s.navigate(View::Mixer);
    auto click=[&](Action action,int row) {
        paintFrame(*canvas,frame);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const Target& h){
            return h.action==action && h.row==row;
        });
        REQUIRE(it!=s.targets.end());
        Rect box=it->box;
        s.press(box.x+box.w/2,box.y+box.h/2);
        s.release();
    };
    click(Action::BrowseInsert,0);
    REQUIRE(s.picking);
    click(Action::LibraryItem,20);
    REQUIRE_FALSE(s.picking);
    REQUIRE(s.view==View::Mixer);
    REQUIRE(p->tracks[0].devices[0].type=="arc");
    auto first=p->tracks[0].devices[0].params;
    s.run(Action::Insert,20);
    s.run(Action::EditDevice,0,1);
    REQUIRE(s.view==View::Mixer);
    REQUIRE(s.editorRow()==0);
    REQUIRE(s.editorSlot()==1);
    auto identity=s.arcId;
    s.run(Action::Track,1);
    s.run(Action::Arc,1,2,0);
    REQUIRE(p->tracks[0].devices[0].params==first);
    REQUIRE(p->tracks[0].devices[1].params!=first);
    s.run(Action::ShiftDevice,0,1,-1);
    REQUIRE(s.editorSlot()==0);
    REQUIRE(s.arcId==identity);
    s.run(Action::RemoveDevice,0,0);
    REQUIRE(s.arcId.empty());
    REQUIRE(s.editorSlot()==-1);
    REQUIRE(p->tracks[0].devices.size()==1);
    click(Action::AddSend,0);
    REQUIRE(p->tracks[0].sends.size()==1);
    click(Action::TapSend,0);
    REQUIRE(p->tracks[0].sends[0].pre);
    // The separate audio channel keeps its recording while the MIDI strip
    // opens a new note clip. A synth can no longer turn audio into a note lane.
    s.select(1,0);
    REQUIRE(s.selected());
    auto media=s.selected()->mediaId;
    REQUIRE_FALSE(media.empty());
    CHECK_FALSE(s.noteLane(*s.track(1)));
    s.select(0);
    s.run(Action::NewClip);
    REQUIRE(s.view==View::Piano);
    REQUIRE(s.selected());
    REQUIRE(s.selected()->mediaId.empty());
    REQUIRE(p->tracks[1].clips[0].mediaId==media);
    s.navigate(View::Arrangement);
    s.run(Action::Panel,2);
    click(Action::BrowseInsert,int(p->tracks.size()));
    click(Action::LibraryItem,20);
    REQUIRE(p->master.devices.back().type=="arc");
    REQUIRE(s.view==View::Arrangement);
    REQUIRE(s.panel==2);
    s.run(Action::RackFocus,int(p->tracks.size()),0);
    REQUIRE(s.panel==1);
    s.run(Action::Insert,14);
    REQUIRE(p->master.devices[p->master.devices.size()-2].type=="arc");
}

TEST_CASE("Arrangement splitters resize safely and leave the project untouched") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    Engine engine; engine.setProject(p); engine.prepare(48000,256);
    Studio s(engine); Frame frame{&s};
    for (int width : {960,1366,1920}) {
        int height=width==960?620:width==1366?768:1080;
        auto canvas=makeSoftwareCanvas(width,height);
        auto paint=[&] {
            paintFrame(*canvas,frame);
            for(const auto& h:s.targets) {
                INFO(width<<" "<<s.panel<<" "<<h.hint);
                REQUIRE((h.box.x>=0 && h.box.y>=0 && h.box.x+h.box.w<=width+1 && h.box.y+h.box.h<=height+1));
            }
        };
        auto drag=[&](Action action,float dx,float dy,bool reset=false) {
            paint();
            auto it=std::find_if(s.targets.begin(),s.targets.end(),[=](auto& h){return h.action==action;});
            REQUIRE(it!=s.targets.end());
            auto r=it->box;
            float x=r.x+r.w*.5f,y=r.y+r.h*.5f;
            REQUIRE(s.hit(x,y).action==action);
            s.press(x,y,reset); s.move(x+dx,y+dy); s.release();
        };
        s.navigate(View::Arrangement);
        drag(Action::BrowserResize,2000,0);
        REQUIRE(s.browserWidth==s.maxBrowser);
        drag(Action::HeaderResize,2000,0);
        REQUIRE(s.headerWidth==s.maxHeader);
        drag(Action::TrackHeight,0,24);
        REQUIRE(s.trackHeight>53);
        for (int panel:{1,2,3}) {
            if (panel!=s.panel) s.run(Action::Panel,panel);
            drag(Action::PanelResize,0,-2000);
            REQUIRE(s.panelHeights[panel]==s.maxPanel);
            paint();
            REQUIRE(s.timeline.h>=106);
            if(panel==3) {
                REQUIRE(s.keys.h>80);
                REQUIRE(s.keys.y>=s.timeline.y+s.timeline.h);
                REQUIRE(s.keys.x>=s.library.w);
                float previous=s.keys.h;
                drag(Action::VelocityResize,0,-20);
                paint();
                REQUIRE(s.keys.h<previous);
                drag(Action::VelocityResize,0,0,true);
                REQUIRE(s.velocityHeight==0);
            }
            drag(Action::PanelResize,0,2000);
            REQUIRE(s.panelHeights[panel]==s.minPanel);
            drag(Action::PanelResize,0,0,true);
            REQUIRE(s.panelHeights[panel]==0);
        }
        drag(Action::TrackHeight,0,0,true);
        drag(Action::OptimizeHeight,0,0,true);
        REQUIRE(s.p.laneWeights.empty());
        REQUIRE(s.dirty); // Per-track sizing now belongs to the saved project.
        s.markClean();
        drag(Action::BrowserResize,0,0,true);
        drag(Action::HeaderResize,0,0,true);
        REQUIRE(s.trackHeight==0);
        REQUIRE(s.headerWidth==0);
        REQUIRE(s.browserWidth==210);
        s.run(Action::Panel,3);
        paint();
        REQUIRE(s.panel==0);
        REQUIRE(s.keys.h==0);
        REQUIRE(s.past.empty());
        REQUIRE_FALSE(s.dirty);
    }
}

TEST_CASE("Docked notes stay distinct from arrangement clip edits") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    Engine engine; engine.setProject(p); engine.prepare(48000,256);
    Studio s(engine); Frame frame{&s};
    auto canvas=makeSoftwareCanvas(1440,900);
    auto rect=[&](Action a,int row=4) {
        paintFrame(*canvas,frame);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& h){
            return h.action==a && h.row==row;
        });
        REQUIRE(it!=s.targets.end());
        return it->box;
    };
    auto r=rect(Action::MoveClip);
    s.press(r.x+12,r.y+10,true); s.release();
    REQUIRE(s.view==View::Arrangement);
    REQUIRE(s.panel==3);
    const auto clipId=s.selected()->id;
    const auto count=s.selected()->notes.size();
    auto ruler=rect(Action::PianoSeek);
    s.press(ruler.x+ruler.w/2,ruler.y+5); s.release();
    REQUIRE(engine.playhead()==Catch::Approx(s.selected()->startQ+s.selected()->lengthQ/2));
    r=rect(Action::MoveNote);
    s.press(r.x+2,r.y+2); s.release();
    s.run(Action::Duplicate);
    REQUIRE(s.selected()->notes.size()==count+1);
    s.run(Action::Delete);
    s.run(Action::Delete);
    REQUIRE(s.selected()->notes.size()==count);
    r=rect(Action::MoveNote);
    s.press(r.x+2,r.y+2,false,true); s.release();
    REQUIRE(s.selected()->notes.size()==count);
    s.press(r.x+2,r.y+2,true);s.release();
    REQUIRE(s.selected()->id==clipId);
    REQUIRE(s.selected()->notes.size()==count-1);
    s.run(Action::Undo);
    REQUIRE(s.selected()->notes.size()==count);
    paintFrame(*canvas,frame);
    r=rect(Action::MoveNote);
    s.press(r.x+2,r.y+2,false,false,true);
    s.move(r.x+2+s.keys.w*2/s.selected()->lengthQ,r.y+2-s.keys.h/s.pianoRows);
    s.release();
    REQUIRE(s.selected()->notes.size()==count+1);
    REQUIRE(s.selected()->notes.back().startQ==Catch::Approx(2.));
    REQUIRE(s.selected()->notes.back().pitch==65);
    s.run(Action::Undo);
    REQUIRE(s.selected()->notes.size()==count);
    paintFrame(*canvas,frame);
    int before=s.first, pitch=s.high;
    s.move(s.keys.x+5,s.keys.y+5); s.wheel(1,false,false);
    REQUIRE(s.high==pitch+3);
    REQUIRE(s.first==before);
    s.navigate(View::Piano);
    s.run(Action::DockPiano);
    REQUIRE(s.selected()->id==clipId);
    r=rect(Action::MoveClip);
    s.press(r.x+12,r.y+10); s.release();
    s.run(Action::Duplicate);
    REQUIRE(s.selected()->id!=clipId);
    REQUIRE(s.selected()->notes.size()==count);
    s.run(Action::Undo);
    r=rect(Action::MoveClip);
    s.press(r.x+12,r.y+10,false,false,true);
    s.move(r.x+12+s.timeline.w/4,r.y+10); s.release();
    REQUIRE(s.track(4)->clips.front().id==clipId);
    REQUIRE(s.selected()->id!=clipId);
    REQUIRE(s.selected()->startQ==96);
    REQUIRE(s.track(4)->clips.front().startQ==64);
    s.run(Action::Undo);
    REQUIRE(s.track(4)->clips.size()==1);
}

TEST_CASE("Audio fade handles drag, reset and split without creating an interior fade") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    Engine engine; engine.setProject(p); engine.prepare(48000,256);
    Studio s(engine); Frame frame{&s};
    auto canvas=makeSoftwareCanvas(1366,768);
    s.select(0,0);
    auto drag=[&](Action a,double q,bool twice=false) {
        paintFrame(*canvas,frame);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& h){
            return h.action==a && h.row==0 && h.index==0;
        });
        REQUIRE(it!=s.targets.end());
        auto r=it->box;
        s.press(r.x+6,r.y+6,twice); s.move(r.x+6+q*s.timeline.w/s.span,r.y+6); s.release();
    };
    drag(Action::FadeIn,2);
    drag(Action::FadeOut,-3);
    REQUIRE(s.selected()->fadeInQ==Catch::Approx(2).margin(.001));
    REQUIRE(s.selected()->fadeOutQ==Catch::Approx(3).margin(.001));
    drag(Action::FadeIn,0,true);
    REQUIRE(s.selected()->fadeInQ==0);
    s.run(Action::Undo);
    engine.seek(12);
    s.run(Action::Split);
    REQUIRE(s.selected()->fadeInQ==0);
    REQUIRE(s.selected()->fadeOutQ==Catch::Approx(3).margin(.001));
    REQUIRE(p->tracks[0].clips[0].fadeInQ==Catch::Approx(2).margin(.001));
    REQUIRE(p->tracks[0].clips[0].fadeOutQ==0);
}

TEST_CASE("Independent Arrange heights survive switching and automatic reset") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    Engine e; e.setProject(p); e.prepare(48000,256);
    Studio s(e); Frame f{&s}; auto cv=makeSoftwareCanvas(1440,900);
    for(int pass=0;pass<2;++pass) for(int i=1;i<=3;++i) {
        if(s.panel!=i) s.run(Action::Panel,i);
        paintFrame(*cv,f);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[](auto& h){return h.action==Action::PanelResize;});
        REQUIRE(it!=s.targets.end());
        auto r=it->box;
        float desired=170.f+60*i;
        if(pass==0) {
            s.press(r.x+40,r.y+4);
            s.move(r.x+40,r.y+4+s.dock.h-desired);
            s.release();
        } else {
            REQUIRE(s.dock.h==Catch::Approx(desired));
            s.press(r.x+40,r.y+4,true);s.release();
            REQUIRE(s.panelHeights[i]==0);
        }
    }
    REQUIRE_FALSE(s.dirty);
}

TEST_CASE("Shift selection moves, duplicates and deletes groups without changing offsets") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    Engine e; e.setProject(p); e.prepare(48000,256);
    Studio s(e); Frame f{&s}; auto cv=makeSoftwareCanvas(1500,990);
    auto press=[&](Action action,int row,int index,bool shift=false,bool copy=false) {
        paintFrame(*cv,f);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& h){
            return h.action==action && h.row==row && h.index==index;
        });
        REQUIRE(it!=s.targets.end());
        auto r=it->box;
        float x=r.x+r.w*.3f, y=r.y+std::min(8.f,r.h*.5f);
        REQUIRE(s.hit(x,y).action==action);
        s.press(x,y,false,false,copy,shift);
    };
    press(Action::MoveClip,0,0); s.release();
    press(Action::MoveClip,1,1,true); s.release();
    REQUIRE(s.clipSelection.size()==2);
    press(Action::MoveClip,0,0);
    s.move(s.mx+s.timeline.w/32,s.my); s.release();
    REQUIRE(p->tracks[0].clips[0].startQ==4);
    REQUIRE(p->tracks[1].clips[1].startQ==20);
    s.run(Action::Duplicate);
    REQUIRE(s.clipSelection.size()==2);
    REQUIRE(p->tracks[0].clips.back().startQ==36);
    REQUIRE(p->tracks[1].clips.back().startQ==52);
    s.run(Action::Delete);
    // Duplicate replaces intersections. Removing the copies leaves the punched spaces.
    for(int i:{0,1})for(const auto& c:p->tracks[i].clips) {
        double at=i?52:36;
        CHECK((c.startQ+c.lengthQ<=at || c.startQ>=at+16));
    }
    s.run(Action::Undo);
    REQUIRE(p->tracks[0].clips.back().startQ==36);
    REQUIRE(p->tracks[1].clips.back().startQ==52);
    s.select(4,0); s.run(Action::DockPiano);
    press(Action::MoveNote,4,0);s.release();
    press(Action::MoveNote,4,1,true);s.release();
    REQUIRE(s.noteSelection.size()==2);
    press(Action::MoveNote,4,1,false,true);
    s.move(s.mx+s.keys.w/8,s.my-s.keys.h/s.pianoRows); s.release();
    REQUIRE(s.selected()->notes.size()==18);
    REQUIRE(s.selected()->notes[16].startQ==4.);
    REQUIRE(s.selected()->notes[17].startQ==6.);
    REQUIRE(s.selected()->notes[16].pitch==65);
    REQUIRE(s.selected()->notes[17].pitch==68);
    s.run(Action::Delete);
    REQUIRE(s.selected()->notes.size()==16);
    s.run(Action::SelectAll);
    REQUIRE(s.noteSelection.size()==16);
    s.run(Action::Delete);
    REQUIRE(s.selected()->notes.empty());
    s.run(Action::Undo);
    REQUIRE(s.selected()->notes.size()==16);
}

TEST_CASE("Crossfade command validates selection and undoes both edges together") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    Engine e; e.setProject(p); e.prepare(48000,256);
    Studio s(e);
    s.select(0,0); s.clipSelection.emplace(0,1);
    s.run(Action::Crossfade);
    REQUIRE(s.past.empty());
    p->tracks[0].clips[1].startQ=28;
    s.run(Action::Crossfade);
    REQUIRE(p->tracks[0].clips[0].powerOut);
    REQUIRE(p->tracks[0].clips[1].powerIn);
    REQUIRE(p->tracks[0].clips[0].fadeOutQ==4.);
    REQUIRE(s.past.size()==1);
    s.run(Action::Undo);
    REQUIRE_FALSE(p->tracks[0].clips[1].powerIn);
    REQUIRE_FALSE(p->tracks[0].clips[0].powerOut);
}

TEST_CASE("Automation gestures add, edit, reset and restore the static channel") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    Engine e; e.setProject(p); e.prepare(48000,256);
    Studio s(e); Frame f{&s}; auto cv=makeSoftwareCanvas(960,620);
    s.run(Action::DockPiano);
    s.run(Action::ToggleAutomation);
    s.panelHeights[3]=720;
    auto target=[&](Action a,int sub,int index=-1) {
        paintFrame(*cv,f);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const Target& h){
            return h.action==a && h.sub==sub && h.index==index;
        });
        REQUIRE(it!=s.targets.end());
        auto r=it->box;
        REQUIRE(r.y+r.h<=s.dock.y);
        return r;
    };
    const float base=p->tracks[4].volumeDb;
    auto lane=target(Action::AutomationLane,0);
    auto x=lane.x+lane.w*.25f, y=lane.y+lane.h*.5f;
    s.press(x,y);
    s.move(x+lane.w*.25f,y+6);
    s.release();
    REQUIRE(s.past.size()==1);
    REQUIRE(p->automation.size()==1);
    REQUIRE(p->automation[0].points[0].quarter==64);
    auto point=target(Action::AutomationPoint,0,0);
    s.press(point.x+7,point.y+7,true);s.release();
    REQUIRE(p->automation[0].points[0].value==0.f);
    point=target(Action::AutomationPoint,0,0);
    s.press(point.x+7,point.y+7,false,true);s.release();
    REQUIRE(p->automation.empty());
    REQUIRE(p->tracks[4].volumeDb==base);
    s.run(Action::Undo);
    REQUIRE(p->automation.size()==1);
    auto pan=target(Action::AutomationParam,1);
    s.press(pan.x+6,pan.y+6);s.release();
    lane=target(Action::AutomationLane,1);
    s.press(lane.x+50,lane.y+10);s.release();
    REQUIRE(p->automation.size()==2);
    REQUIRE(p->automation[1].id.ends_with(":pan"));
    const auto count=p->tracks[4].clips.size();
    s.run(Action::Delete);
    REQUIRE(p->automation.size()==1);
    s.run(Action::Delete);
    REQUIRE(p->tracks[4].clips.size()==count);
    s.run(Action::Undo);
    REQUIRE(p->automation.size()==2);
}

TEST_CASE("Gain and pan automation interpolate within a block and survive reopen") {
    auto p=std::make_shared<Project>(Project::makeEmpty());
    p->bpm=120; p->loop=false; p->metronome=false;
    auto m=std::make_shared<Media>();
    m->id="tone"; m->sampleRate=48000; m->channels=2; m->interleaved.assign(48000,.25f);
    p->media[m->id]=m;
    Track track; track.id="test";track.type=TrackType::Audio;track.output="master";
    Clip cl;cl.id="c";cl.mediaId=m->id;track.clips.push_back(cl);
    p->tracks.push_back(track);
    p->automation={{"track:test:gain",{{0,-12},{.01,0}}},{"track:test:pan",{{0,-1},{.01,1}}}};
    auto tmp=fs::temp_directory_path()/("ghovlz-lanes-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(p->saveToFolder(tmp.string()));
    auto reopened=std::make_shared<Project>();
    REQUIRE(reopened->loadFromFolder(tmp.string()));
    fs::remove_all(tmp);
    REQUIRE(reopened->automation.size()==2);
    Engine e;e.setProject(reopened);e.prepare(48000,256);e.play();
    float output[512]{};
    e.process(output,nullptr,256);
    REQUIRE(output[0]==Catch::Approx(.25*dbToGain(-12)).margin(.0001));
    REQUIRE(output[240]==Catch::Approx(.25*dbToGain(-6)*.70710678).margin(.0001));
    REQUIRE(output[241]==Catch::Approx(output[240]).margin(.0001));
    REQUIRE(output[481]==Catch::Approx(.25).margin(.0001));
    REQUIRE(reopened->tracks[0].pan==0.f);
}

TEST_CASE("Factory presets cover every native device and round trip without parameter drift") {
    auto path=fs::temp_directory_path()/("ghovlz-bank-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".ghpreset.json");
    std::string error;
    int count=0;
    for (const auto& type:nativeDeviceTypes()) {
        CAPTURE(type);
        auto device=createDevice(type);
        // Racks have variable control sets and use the dedicated .ghrack format.
        if (type=="effectrack" || type=="instrumentrack") continue;
        const auto& bank=factoryPresets(type);
        REQUIRE(bank.size()>=3);
        for (int i=0;i<int(bank.size());++i) {
            const auto& preset=bank[i];
            CAPTURE(preset.name);
            ++count;
            REQUIRE(preset.params.size()==device->params.size());
            for (const auto& control:device->params) {
                CAPTURE(control.id);
                auto v=preset.params.at(control.id);
                REQUIRE(std::isfinite(v));
                REQUIRE(v>=control.minV);
                REQUIRE(v<=control.maxV);
                device->set(control.id,v);
            }
            REQUIRE(matchingPreset(*device)==i);
            auto saved=savePresetFile(path,*device,error);
            INFO(error);
            REQUIRE(saved);
            std::map<std::string,float> values;
            auto loaded=loadPresetFile(path,*device,values,error);
            INFO(error);
            REQUIRE(loaded);
            REQUIRE(values==preset.params);
        }
    }
    REQUIRE(count>=90);
    auto wrong=createDevice("utility");
    std::map<std::string,float> untouched={{"gain",3}};
    REQUIRE_FALSE(loadPresetFile(path,*wrong,untouched,error));
    std::ofstream(path)<<R"({"version":1,"type":"utility","params":{"gain":999,"width":1,"mono":0}})";
    REQUIRE_FALSE(loadPresetFile(path,*wrong,untouched,error));
    REQUIRE(untouched.size()==1);
    REQUIRE(untouched.at("gain")==3);
    fs::remove(path);
}

TEST_CASE("Preset menu applies OTT as one undoable change while preserving the gain stage") {
    auto p=std::make_shared<Project>(Project::makeShowcase());
    p->master.devices.at(1).inputTrim=-4;
    p->master.devices.at(1).outputTrim=-1;
    Engine e; e.setProject(p); e.prepare(48000,256);
    Studio s(e); Frame f{&s}; auto cv=makeSoftwareCanvas(960,620);
    s.select(int(p->tracks.size()));s.navigate(View::Device);
    auto click=[&](Action a,int j,int k) {
        paintFrame(*cv,f);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const Target& h){
            return h.action==a && h.index==j && h.sub==k;
        });
        CAPTURE(int(a),j,k);
        REQUIRE(it!=s.targets.end());
        auto r=it->box;
        s.press(r.x+r.w/2,r.y+r.h/2);
        s.release();
    };
    const auto& bank=factoryPresets("dyn");
    REQUIRE(bank.at(1).name=="OTT");
    REQUIRE(bank.at(2).name=="OTT+");
    click(Action::BrowsePresets,1,-1);
    REQUIRE(s.picking);
    click(Action::ApplyPreset,-1,1);
    REQUIRE_FALSE(s.picking);
    REQUIRE(p->master.devices.at(1).params==bank[1].params);
    REQUIRE(p->master.devices.at(1).inputTrim==-4);
    REQUIRE(p->master.devices.at(1).outputTrim==-1);
    REQUIRE(s.past.size()==1);
    click(Action::BrowsePresets,1,-1);
    click(Action::ApplyPreset,-1,2);
    REQUIRE(matchingPreset(*e.device("d-mdyn"))==2);
    s.run(Action::Undo);
    REQUIRE(matchingPreset(*e.device("d-mdyn"))==1);
    s.run(Action::Undo);
    REQUIRE(matchingPreset(*e.device("d-mdyn"))==0);
}
