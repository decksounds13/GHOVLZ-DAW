#include "FixtureHost.h"
#ifdef _WIN32
#include "host/PluginHost.h"
#include "host/LegacyPlugin.h"
#include "io/WavFile.h"
#include "ui/Studio.h"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>

using namespace ghovlz;

namespace {
struct StateSession {
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    Engine engine;
    std::filesystem::path folder=std::filesystem::temp_directory_path()/("ghovlz-state-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    explicit StateSession(bool legacy) {
        p->loop=false; p->metronome=false;
        auto media=std::make_shared<Media>();
        media->id="tone"; media->interleaved.assign(2048,.25f);
        p->media[media->id]=media;
        Track t; t.id="source"; t.pan=-1;
        Clip c; c.id="clip"; c.mediaId=media->id; c.lengthQ=.02;
        t.clips.push_back(c);
        p->tracks.push_back(t);
        DeviceState d;
        d.id="test"; d.type=legacy?"vst2":"vst3";
        d.pluginPath=legacy?GHOVLZ_TEST_VST2:GHOVLZ_TEST_GAIN;
        p->master.devices.push_back(d);
        engine.setPluginHost(fixtureHost());
        engine.prepare(48000,128);
        engine.setProject(p);
        std::filesystem::create_directories(folder);
    }
    ~StateSession() {
        std::error_code ec;
        std::filesystem::remove_all(folder,ec);
    }
    float play() {
        float out[256]{};
        engine.seek(0); engine.play();
        engine.process(out,nullptr,128);
        return out[0];
    }
};
}

TEST_CASE("Copy and move a live VST2 preset between Master and a channel","[transfer][vst2]") {
    StateSession s(true);
    auto& e=s.engine;
    auto* original=e.device("test");
    REQUIRE(original);
    const auto state=original->pluginState();
    const float values[]={.125f,.5f};
    const auto preset=state.substr(0,state.rfind(':')+1)
        +encodePluginState(reinterpret_cast<const char*>(values),sizeof(values));
    original->setPluginState(preset);
    e.setDeviceParam("test","p0",.125f);
    Studio desk(e);
    desk.transferDevice(1,0,0,0,true);
    REQUIRE(s.p->tracks[0].devices.size()==1);
    const auto copy=s.p->tracks[0].devices[0].id;
    REQUIRE(copy!="test");
    REQUIRE(e.device(copy));
    CHECK(e.device(copy)->pluginState()==preset);
    e.setDeviceParam("test","p0",.75f);
    desk.transferDevice(0,0,1,0,false);
    REQUIRE(s.p->tracks[0].devices.empty());
    REQUIRE(s.p->master.devices.size()==2);
    CHECK(s.p->master.devices.front().id==copy);
    REQUIRE(e.device(copy));
    CHECK(e.device(copy)->pluginState()==preset);
    CHECK(e.device("test")->find("p0")->target.load()==.75f);
}

TEST_CASE("VST2 private preset survives export before save, reload and undo of a host control","[vst2][state]") {
    StateSession s(true);
    auto& e=s.engine;
    auto* live=e.device("test");
    REQUIRE(live);
    const auto original=live->pluginState();
    REQUIRE(original.starts_with("V2:"));
    const auto prefix=original.substr(0,original.rfind(':')+1);
    const float preset[]={.125f,.5f};
    live->setPluginState(prefix+encodePluginState(reinterpret_cast<const char*>(preset),sizeof(preset)));
    e.setDeviceParam("test","p0",.75f);
    {
        Studio rack(e);
        rack.run(Action::BrowseInsert,1,0);
        rack.run(Action::Insert,0);
        REQUIRE(e.device("test")==live);
        rack.run(Action::ShiftDevice,1,1,-1);
        REQUIRE(e.device("test")==live);
        rack.run(Action::RemoveDevice,1,1);
        REQUIRE(e.device("test")==live);
        REQUIRE(s.p->master.devices.size()==1);
    }
    REQUIRE(s.p->findDevice("test")->state.empty());
    auto file=(s.folder/"offline.wav").string();
    REQUIRE(e.renderToWav(file));
    WavData wav;
    REQUIRE(readWav(file,wav));
    REQUIRE_FALSE(wav.interleaved.empty());
    CHECK(std::abs(wav.interleaved.front()-.1875f)<.00001f);
    CHECK(s.p->findDevice("test")->state.empty());
    REQUIRE(e.saveProject(s.folder.string()));
    REQUIRE_FALSE(s.p->findDevice("test")->state.empty());
    REQUIRE(e.loadProject(s.folder.string()));
    REQUIRE(e.device("test")->find("p0")->target.load()==.75f);
    CHECK(std::abs(s.play()-.1875f)<.00001f);
    Studio desk(e);
    desk.checkpoint();
    e.setDeviceParam("test","p0",.25f);
    CHECK(std::abs(s.play()-.0625f)<.00001f);
    desk.run(Action::Undo);
    CHECK(std::abs(s.play()-.1875f)<.00001f);
    desk.run(Action::Redo);
    CHECK(std::abs(s.play()-.0625f)<.00001f);
}

TEST_CASE("Copy a VST3 to a track under automation and restore its manual gain","[transfer][vst3]") {
    StateSession s(false);
    auto& e=s.engine;
    s.p->automation={{"device:test:Gain",{{0,.875f}}}};
    e.publishAutomation();
    REQUIRE(std::abs(s.play()-.4375f)<.00001f);
    Studio desk(e);
    desk.transferDevice(1,0,0,0,true);
    REQUIRE(s.p->tracks.front().devices.size()==1);
    const auto& copy=s.p->tracks.front().devices.front();
    REQUIRE(copy.id!="test");
    REQUIRE_FALSE(copy.state.empty());
    REQUIRE(copy.params.at("Gain")==.5f);
    REQUIRE(s.p->automation.size()==2);
    REQUIRE(s.p->automation.back().id=="device:"+copy.id+":Gain");
    // The fixture maps normalized gain to a linear multiplier of 2 * value.
    // Both the track and Master process the 0.25 input, in series.
    const auto automated=.875f*2.f;
    CHECK(std::abs(s.play()-.25f*automated*automated)<.00001f);
    s.p->automation.clear();
    e.publishAutomation();
    CHECK(std::abs(s.play()-.25f)<.00001f);
}

TEST_CASE("Private processor state never promotes automated values to saved manual controls","[vst2][vst3][state]") {
    for (bool legacy:{true,false}) {
        CAPTURE(legacy);
        StateSession s(legacy);
        const std::string key=legacy?"p0":"Gain";
        auto& e=s.engine;
        auto* live=e.device("test");
        REQUIRE(live);
        REQUIRE(live->find(key));
        s.p->automation={{"device:test:"+key,{{0,.875f}}}};
        e.publishAutomation();
        REQUIRE(std::abs(s.play()-.4375f)<.00001f);
        REQUIRE(e.saveProject(s.folder.string()));
        REQUIRE_FALSE(s.p->findDevice("test")->state.empty());
        REQUIRE(s.p->findDevice("test")->params.at(key)==.5f);
        REQUIRE(e.loadProject(s.folder.string()));
        e.project()->automation.clear();
        e.publishAutomation();
        REQUIRE(std::abs(s.play()-.25f)<.00001f);
    }
}

TEST_CASE("Windows VST2 discovery and insert report the same effect and normalized controls","[vst2][probe]") {
    PluginHost host;
    host.setScannerExecutable(GHOVLZ_TEST_SCANNER);
    PluginInfo info;
    std::string error;
    const bool detected=host.probe(GHOVLZ_TEST_VST2,info,error);
    INFO(error);
    REQUIRE(detected);
    CHECK(info.name=="GHOVLZ Legacy Gain");
    CHECK(info.vendor=="Decksounds");
    CHECK(info.category=="Fx");
    CHECK(host.lastName().empty());
    REQUIRE(host.scan(GHOVLZ_TEST_VST2,error));
    REQUIRE(host.lastName()==info.name);
    auto plugin=host.instantiate(GHOVLZ_TEST_VST2,error);
    INFO(error);
    REQUIRE(plugin);
    REQUIRE(plugin->type=="vst2");
    REQUIRE(plugin->name==info.name);
    REQUIRE(plugin->params.size()==1);
    const auto* gain=plugin->find("p0");
    REQUIRE(gain);
    CHECK(gain->name=="Gain");
    CHECK(gain->minV==0);
    CHECK(gain->maxV==1);
    CHECK(gain->target.load()==.5f);
    CHECK_FALSE(PluginHost::openEditor(*plugin,error));
    CHECK_FALSE(PluginHost::editorOpen(*plugin));
    PluginHost::closeEditor(*plugin);
}

TEST_CASE("Windows VST2 processing honors stereo audio, automation, bypass and manual restoration","[vst2]") {
    PluginHost host;
    std::string error;
    auto plugin=host.instantiate(GHOVLZ_TEST_VST2,error);
    INFO(error);
    REQUIRE(plugin);
    plugin->prepare(48000,128);
    auto* gain=plugin->find("p0");
    REQUIRE(gain);
    AudioBuffer audio(2,97);
    MidiBuffer midi;
    auto render=[&](float ratio) {
        std::fill_n(audio.ch(0),audio.frames,.25f);
        std::fill_n(audio.ch(1),audio.frames,-.125f);
        plugin->processMetered(audio,midi,48000);
        CHECK(audio.ch(0)[0]==.25f*ratio);
        CHECK(audio.ch(1)[0]==-.125f*ratio);
        CHECK(audio.ch(0)[96]==.25f*ratio);
        CHECK(audio.ch(1)[96]==-.125f*ratio);
    };
    render(1);
    plugin->set("p0",.25f);
    render(.5f);
    gain->playback.write(.75f);
    render(1.5f);
    CHECK(gain->target.load()==.25f);
    plugin->bypass.store(true);
    render(1);
    plugin->bypass.store(false);
    gain->playback.write(PlaybackValue::inactive);
    render(.5f);
}

TEST_CASE("A non-plugin DLL is skipped and remains eligible for future scans","[vst2][probe]") {
    namespace fs=std::filesystem;
    auto path=fs::temp_directory_path()/("ghovlz-probe-invalid-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count())+".dll");
    std::ofstream(path,std::ios::binary)<<"not a PE file";
    const auto utf=path.u8string();
    const std::string file(utf.begin(),utf.end());
    PluginHost host;
    host.setScannerExecutable(GHOVLZ_TEST_SCANNER);
    PluginInfo info;
    std::string error;
    const bool detected=host.probe(file,info,error);
    fs::remove(path);
    CHECK_FALSE(detected);
    CHECK(error=="not a plugin");
    CHECK_FALSE(host.isBlacklisted(file));
}
#endif
