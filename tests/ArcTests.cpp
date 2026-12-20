#include "FixtureHost.h"
#include "core/RtGuard.h"
#include "dsp/Arc.h"
#include "engine/Engine.h"
#include "host/PluginHost.h"
#include "io/WavFile.h"
#include "dsp/Devices.h"
#include "model/Project.h"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <set>
#include <thread>

using namespace ghovlz;

namespace {
std::shared_ptr<Project> automationFixture() {
    auto p=std::make_shared<Project>(Project::makeEmpty());
    p->bpm=120; p->loop=false; p->metronome=false;
    auto m=std::make_shared<Media>();
    m->id="constant"; m->sampleRate=48000; m->channels=2;
    m->interleaved.assign(48000,.25f);
    p->media[m->id]=m;
    Track track; track.id="strip"; track.pan=-1;
    Clip c; c.id="bed"; c.mediaId=m->id; c.lengthQ=1;
    track.clips.push_back(c);
    DeviceState d; d.id="fx"; d.type="utility"; d.params["gain"]=-3.f;
    track.devices.push_back(d);
    p->tracks.push_back(track);
    return p;
}

AudioBuffer renderArc(const std::map<std::string,float>& edits, int frames=4096) {
    auto arc=createDevice("arc");
    for (const auto& [id,value]:arcPresets().back().params) arc->set(id,value);
    for (const auto& [id,value]:edits) arc->set(id,value);
    arc->prepare(48000,frames);
    MidiBuffer midi;
    midi.add(0,0x90,69,108);
    AudioBuffer buf(2,frames);
    arc->process(buf,midi);
    return buf;
}
float difference(const AudioBuffer& a,const AudioBuffer& b) {
    float sum=0;
    for(int i=0;i<a.frames;++i) sum+=std::abs(a.ch(0)[i]-b.ch(0)[i]);
    return sum/a.frames;
}
int periods(const AudioBuffer& a) {
    int n=0;
    for(int i=1;i<a.frames;++i) n+=a.ch(0)[i]>0 && a.ch(0)[i-1]<=0;
    return n;
}
} // namespace

TEST_CASE("Live automation updates retain running voices, delay tails and transport") {
    auto p=automationFixture();
    auto& track=p->tracks[0];
    track.clips[0].mediaId.clear();
    track.clips[0].notes={{0,.5,64,.9f}};
    track.type=TrackType::Midi;
    DeviceState synth; synth.id="arc"; synth.type="arc"; synth.params=arcPresets().back().params;
    DeviceState delay; delay.id="echo"; delay.type="delay";
    delay.params={{"timeMs",5},{"mix",.6f},{"feedback",.55f}};
    track.devices={synth,delay};
    Engine e,reference;
    for (auto* engine:{&e,&reference}) {
        engine->prepare(48000,128);
        engine->setProject(p);
        engine->play();
    }
    auto* arc=e.device("arc");
    auto* echo=e.device("echo");
    float a[256]{},b[256]{};
    float peak=0;
    for (int i=0;i<10;++i) {
        if (i>0) {
            p->automation={{"track:strip:gain",{{0,0}}}};
            const double pos=e.playhead();
            e.publishAutomation();
            REQUIRE(e.playing());
            REQUIRE(e.playhead()==pos);
            REQUIRE(e.device("arc")==arc);
            REQUIRE(e.device("echo")==echo);
        }
        e.process(a,nullptr,128); reference.process(b,nullptr,128);
        float error=0;
        for (int j=0;j<256;++j) {
            error=std::max(error,std::abs(a[j]-b[j]));
            if (i>2) peak=std::max(peak,std::abs(a[j]));
        }
        REQUIRE(error<.00001f);
    }
    REQUIRE(peak>.001f);
}

TEST_CASE("Hot lane replacement clears stale overrides and refreshes arrangement and launched clips") {
    auto p=automationFixture();
    auto& track=p->tracks.front();
    Clip slot=track.clips[0]; slot.id="slot"; slot.lengthQ=.005;
    track.slots.push_back(slot);
    Engine e; e.prepare(48000,256); e.setProject(p); e.play();
    auto* fx=e.device("fx");
    float audio[512]{};
    e.process(audio,nullptr,256);
    auto db=[&](float gain) { return .25f*dbToGain(gain); };
    REQUIRE(std::abs(audio[0]-db(-3))<.00001f);
    p->automation={{"device:fx:gain",{{0,-15}}}};
    e.publishAutomation();
    p->automation[0].points[0].value=-9;
    e.publishAutomation();
    e.process(audio,nullptr,256);
    REQUIRE(std::abs(audio[0]-db(-9))<.00001f);
    track.clips[0].automation={{"device:fx:gain",{{0,-6}}}};
    e.publishAutomation();
    e.process(audio,nullptr,256);
    REQUIRE(std::abs(audio[0]-db(-6))<.00001f);
    track.clips[0].automation.clear();
    p->automation[0].enabled=false;
    e.publishAutomation();
    e.process(audio,nullptr,256);
    REQUIRE(e.device("fx")==fx);
    REQUIRE_FALSE(fx->find("gain")->automated());
    REQUIRE(std::abs(audio[0]-db(-3))<.00001f);
    e.launchSlot("strip",0);
    e.process(audio,nullptr,60);
    track.slots[0]->automation={{"track:strip:gain",{{0,-12},{.005,0}}}};
    e.publishAutomation();
    e.process(audio,nullptr,256);
    REQUIRE(std::abs(audio[0]-db(-9))<.00001f);
    REQUIRE(std::abs(audio[120]-db(-15))<.00001f);
}

TEST_CASE("Two touch monitors take priority over lanes, preserve manual values and release together") {
    auto p=automationFixture();
    p->automation={{"track:strip:gain",{{0,-9}}},{"device:fx:gain",{{0,-6}}}};
    Engine e; e.prepare(48000,128); e.setProject(p);
    auto* fx=e.device("fx");
    float audio[256]{};
    e.touchAutomation("device:fx:@input",30);
    e.touchAutomation("device:fx:@output",-8);
    e.process(audio,nullptr,128);
    REQUIRE(fx->effectiveInputTrim()==18);
    REQUIRE(fx->effectiveOutputTrim()==-8);
    REQUIRE(fx->inputTrim.load()==0);
    REQUIRE(fx->outputTrim.load()==0);
    e.endAutomationTouch();
    e.play(); e.process(audio,nullptr,128);
    e.touchAutomation("track:strip:gain",-3);
    e.touchAutomation("track:strip:pan",1);
    e.touchAutomation("track:strip:gain",0);
    e.process(audio,nullptr,128);
    REQUIRE(std::abs(audio[0])<.00001f);
    REQUIRE(std::abs(audio[1]-.25f*dbToGain(-6))<.00001f);
    REQUIRE(p->tracks[0].volumeDb==0);
    REQUIRE(p->tracks[0].pan==-1);
    e.endAutomationTouch();
    e.touchAutomation("device:fx:gain",-12);
    e.touchAutomation("device:fx:@bypass",.9f);
    e.process(audio,nullptr,128);
    REQUIRE(fx->effectivelyBypassed());
    REQUIRE_FALSE(fx->bypass.load());
    REQUIRE(std::abs(audio[0]-.25f*dbToGain(-9))<.00001f);
    e.touchAutomation("device:fx:@bypass",0);
    e.process(audio,nullptr,128);
    REQUIRE(std::abs(audio[0]-.25f*dbToGain(-21))<.00001f);
    REQUIRE(fx->find("gain")->target.load()==-3);
    REQUIRE(p->tracks[0].devices[0].params.at("gain")==-3);
    e.publishAutomation();
    e.process(audio,nullptr,128);
    REQUIRE(std::abs(audio[0]-.25f*dbToGain(-15))<.00001f);
}

TEST_CASE("Concurrent automation edits exchange entire snapshots without callback allocations") {
    auto p=automationFixture();
    p->loop=true; p->loopEnd=1;
    p->automation={{"track:strip:gain",{{0,-6}}},{"device:fx:gain",{{0,0}}}};
    Engine e; e.prepare(48000,64); e.setProject(p); e.play();
    const int hits=rtGuardHits().load();
    std::atomic<bool> active=false,done=false;
    float error=0;
    std::thread audio([&] {
        float out[128]{};
        active.store(true);
        do {
            e.process(out,nullptr,64);
            error=std::max(error,std::abs(out[0]-.25f*dbToGain(-6)));
        } while (!done.load());
    });
    while (!active.load()) std::this_thread::yield();
    for (int i=0;i<300;++i) {
        p->automation[0].points[0].value=i%2?0.f:-6.f;
        p->automation[1].points[0].value=i%2?-6.f:0.f;
        e.publishAutomation();
    }
    done.store(true);
    audio.join();
    REQUIRE(error<.00001f);
    REQUIRE(rtGuardHits().load()==hits);
}

TEST_CASE("Device automation bends, overrides bypass and trims, then restores manual values") {
    auto p=automationFixture();
    auto& state=p->tracks.front().devices.front();
    state.bypass=true;
    p->automation={
        {"device:fx:gain",{{1,0},{0,-18,1}}},
        {"device:fx:@input",{{0,3}}},
        {"device:fx:@output",{{0,-6}}},
        {"device:fx:@bypass",{{0,0},{1,1}}}
    };
    Engine e; e.prepare(48000,256); e.setProject(p);
    e.play(); e.seek(.75);
    float audio[512]{};
    const int hits=rtGuardHits().load();
    e.process(audio,nullptr,256);
    REQUIRE(rtGuardHits().load()==hits);
    auto* live=e.device("fx");
    REQUIRE(live);
    REQUIRE_FALSE(live->effectivelyBypassed());
    REQUIRE(live->bypass.load());
    const float gain=-18.f+18.f*automationShape(.75f,1.f);
    REQUIRE(std::abs(audio[0]-.25f*dbToGain(gain-3))<.00001f);
    REQUIRE(live->inputTrim.load()==0);
    REQUIRE(live->outputTrim.load()==0);
    e.setDeviceParam("fx","gain",-9);
    e.process(audio,nullptr,256);
    REQUIRE(live->find("gain")->target.load()==-9);
    REQUIRE(live->find("gain")->automated());
    e.seek(1); e.process(audio,nullptr,256);
    REQUIRE(live->effectivelyBypassed());
    e.stop();
    REQUIRE_FALSE(e.device("fx")->find("gain")->automated());
    p->automation.clear(); state.bypass=false; e.setProject(p);
    e.seek(0); e.play(); e.process(audio,nullptr,256);
    REQUIRE(std::abs(audio[0]-.25f*dbToGain(-9))<.00001f);
}

TEST_CASE("ARC automation holds discrete values and clamps continuous targets on a master insert") {
    auto p=automationFixture();
    DeviceState d; d.id="synth"; d.type="arc"; d.params["osc1wave"]=1;
    p->master.devices.push_back(d);
    p->automation={{"device:synth:osc1wave",{{0,0},{1,3}}},{"device:synth:cut1",{{0,-30},{1,50000}}}};
    Engine e; e.prepare(48000,256); e.setProject(p); e.play();
    auto* arc=e.device("synth");
    REQUIRE(arc);
    auto* wave=arc->find("osc1wave");
    auto* cut=arc->find("cut1");
    REQUIRE(wave->steps()==4);
    float audio[512]{};
    e.process(audio,nullptr,256);
    REQUIRE(cut->effectiveTarget()==20);
    e.seek(.99); e.process(audio,nullptr,256);
    REQUIRE(cut->effectiveTarget()==20000);
    REQUIRE(wave->effectiveTarget()==0);
    e.seek(1); e.process(audio,nullptr,256);
    REQUIRE(wave->effectiveTarget()==3);
    REQUIRE(wave->target.load()==1);
}

TEST_CASE("Clip automation switches per target within a block, falls back, and exports") {
    auto p=automationFixture();
    p->automation={{"device:fx:gain",{{0,-12}}},{"track:strip:gain",{{0,-3}}}};
    auto& track=p->tracks[0];
    Clip a; a.id="a"; a.startQ=.002; a.lengthQ=.006; a.offsetQ=1;
    a.automation={{"device:fx:gain",{{0,-6}}},{"track:strip:gain",{{0,-4,1},{.004,0}}}};
    Clip b; b.id="b"; b.startQ=.004; b.lengthQ=.002;
    b.automation={{"device:fx:gain",{{0,0}}},{"track:strip:gain",{}}};
    track.clips.push_back(a); track.clips.push_back(b);
    Engine e; e.prepare(48000,256); e.setProject(p); e.play();
    float audio[512]{};
    const int hits=rtGuardHits().load();
    e.process(audio,nullptr,256);
    REQUIRE(rtGuardHits().load()==hits);
    auto check=[](const float* result) {
        auto sample=[&](int i,float db) {
            CAPTURE(i,db);
            REQUIRE(std::abs(result[2*i]-.25f*dbToGain(db))<.00001f);
        };
        sample(0,-15); sample(47,-15); sample(48,-10);
        sample(96,-4+4*automationShape(.5f,1));
        sample(144,-6); sample(191,-6); sample(192,-15);
    };
    check(audio);
    auto path=std::filesystem::temp_directory_path()/("ghovlz-envelope-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count())+".wav");
    REQUIRE(e.renderToWav(path.string()));
    WavData wav;
    REQUIRE(readWav(path.string(),wav));
    std::filesystem::remove(path);
    REQUIRE(wav.interleaved.size()>=512);
    check(wav.interleaved.data());
}

TEST_CASE("Launched clip automation repeats in local time and returns to the arrangement") {
    auto p=automationFixture();
    auto& track=p->tracks[0];
    track.clips.front().automation={{"device:fx:gain",{{0,-18}}}};
    Clip slot=track.clips.front(); slot.id="slot"; slot.startQ=7; slot.lengthQ=.005;
    slot.automation={{"track:strip:gain",{{0,-6},{.005,0}}},{"device:fx:gain",{{0,0}}}};
    track.slots.push_back(slot);
    Engine e; e.prepare(48000,256); e.setProject(p);
    e.seek(.3); e.launchSlot("strip",0);
    float audio[512]{};
    e.process(audio,nullptr,256);
    REQUIRE(std::abs(audio[0]-.25f*dbToGain(-6))<.00001f);
    REQUIRE(std::abs(audio[120]-.25f*dbToGain(-3))<.00001f);
    REQUIRE(std::abs(audio[240]-audio[0])<.00001f);
    REQUIRE(std::abs(audio[480]-audio[0])<.00001f);
    e.returnToArrangement(); e.process(audio,nullptr,256);
    REQUIRE(std::abs(audio[0]-.25f*dbToGain(-18))<.00001f);
}

TEST_CASE("VST3 playback writes the correct parameter queue without changing the patch") {
    auto p=automationFixture();
    auto& d=p->tracks.front().devices.front();
    d.type="vst3"; d.pluginPath=GHOVLZ_TEST_GAIN; d.params={{"Gain",.5f}};
    p->automation={{"device:fx:Gain",{{0,.25f},{1,.75f}}}};
    Engine e; e.setPluginHost(fixtureHost()); e.prepare(48000,256); e.setProject(p);
    auto* fx=e.device("fx");
    REQUIRE(fx);
    REQUIRE(fx->find("Gain"));
    e.play();
    float audio[512]{};
    e.process(audio,nullptr,256);
    REQUIRE(std::abs(audio[0]-.125f)<.00001f);
    e.seek(.75); e.process(audio,nullptr,256);
    REQUIRE(std::abs(audio[0]-.3125f)<.00001f);
    REQUIRE(fx->find("Gain")->target.load()==.5f);
    REQUIRE(d.params.at("Gain")==.5f);
}

TEST_CASE("ARC exposes complete bounded patches and recallable routing") {
    auto arc=createDevice("arc");
    REQUIRE(arc->params.size()==128);
    REQUIRE(arcPresets().size()>=8);
    for(const auto& patch:arcPresets()) {
        CAPTURE(patch.name);
        REQUIRE(patch.params.size()==arc->params.size());
        for (const auto& control:arc->params) {
            const float v=patch.params.at(control.id);
            REQUIRE(v>=control.minV);
            REQUIRE(v<=control.maxV);
        }
        auto a=renderArc(patch.params,8192);
        REQUIRE(a.peak()>.0005f);
        REQUIRE(a.peak()<=1.f);
    }
    auto project=Project::makeEmpty();
    Track track;
    track.id="synth"; track.type=TrackType::Midi;
    DeviceState d; d.id="arc1"; d.name="ARC"; d.type="arc"; d.params=arcPresets()[3].params;
    d.params["order"]=17;
    track.devices.push_back(d);
    project.tracks.push_back(track);
    auto path=std::filesystem::temp_directory_path()/"ghovlz-arc-test-patch";
    REQUIRE(project.saveToFolder(path.string()));
    Project loaded;
    REQUIRE(loaded.loadFromFolder(path.string()));
    REQUIRE(loaded.findDevice("arc1")!=nullptr);
    REQUIRE(loaded.findDevice("arc1")->params==d.params);
    std::filesystem::remove(path/"project.json");
    std::filesystem::remove(path/"audio");
    std::filesystem::remove(path);
}

TEST_CASE("ARC oscillator tuning, independent sub and pre-fader FM") {
    auto dry=renderArc({{"osc1wave",3}},4800);
    REQUIRE(std::abs(periods(dry)-44)<=1);
    auto sub=renderArc({{"osc1level",0},{"sublevel",.9f}},4800);
    auto deep=renderArc({{"osc1level",0},{"sublevel",.9f},{"suboct",1}},4800);
    REQUIRE(std::abs(periods(sub)-22)<=1);
    REQUIRE(std::abs(periods(deep)-11)<=1);
    auto fm=renderArc({{"osc1wave",3},{"fm21",1.3f},{"fm31",.8f},{"fm32",.7f}},4800);
    REQUIRE(difference(dry,fm)>.015f);
    auto b=renderArc({{"osc1level",0},{"osc2level",.8f},{"osc2wave",3},{"osc2fine",0},{"osc2semi",-12}},4800);
    auto c=renderArc({{"osc1level",0},{"osc3level",.8f},{"osc3semi",12}},4800);
    REQUIRE(std::abs(periods(b)-22)<=1);
    REQUIRE(std::abs(periods(c)-88)<=1);
}

TEST_CASE("ARC order changes the signal and every permutation is valid") {
    std::set<std::array<int,4>> seen;
    for(auto order:arcOrders()) {
        seen.insert(order);
        std::sort(order.begin(),order.end());
        const std::array<int,4> expected{0,1,2,3};
        REQUIRE(order==expected);
    }
    REQUIRE(seen.size()==24);
    std::map<std::string,float> patch={{"fx0on",1},{"fx0drive",22},{"fx0mix",1},
        {"fx2on",1},{"fx2time",9},{"fx2mix",.53f}};
    auto first=renderArc(patch);
    patch["order"]=23;
    auto last=renderArc(patch);
    REQUIRE(difference(first,last)>.015f);
}

TEST_CASE("ARC sample offsets, preview release and real-time guard") {
    auto synth=createArc();
    for (const auto& [id,v]:arcPresets().back().params) synth->set(id,v);
    synth->prepare(44100,256);
    AudioBuffer audio(2,256);
    MidiBuffer midi;
    midi.add(70,0x90,60,110);
    synth->process(audio,midi);
    for(int i=0;i<70;++i) REQUIRE(audio.ch(0)[i]==0);
    REQUIRE(audio.peak()>.01f);
    midi.clear();
    synth->allNotesOff();
    for(int b=0;b<3;++b) {audio.clear();synth->process(audio,midi);}
    REQUIRE(audio.peak()==0);
    synth->previewNote(72); audio.clear(); synth->process(audio,midi);
    REQUIRE(audio.peak()>.01f);
    synth->previewNote(-1);
    for(int b=0;b<20;++b) {audio.clear();synth->process(audio,midi);}
    REQUIRE(audio.peak()==0);
    for(const auto& p:synth->params) synth->set(p.id,p.maxV);
    synth->set("mode",0);
    for(int i=0;i<20;++i) midi.add(i,0x90,40+3*i,127);
    auto before=rtGuardHits().load();
    {
        RtScope scope;
        for(int i=0;i<8;++i) {
            audio.clear();
            synth->process(audio,midi);
            midi.clear();
        }
    }
    REQUIRE(rtGuardHits().load()==before);
    REQUIRE(audio.peak()<=1);
    REQUIRE(std::all_of(audio.data.begin(),audio.data.end(),[](float x){return std::isfinite(x);}));
}

namespace {
DeviceState arcInsert(std::string id) {
    DeviceState d;
    d.id = std::move(id);
    d.type = "arc";
    d.params = arcPresets().back().params;
    return d;
}
float blockPeak(const std::array<float,512>& buf) {
    float peak=0;
    for (auto v : buf) peak=std::max(peak,std::abs(v));
    return peak;
}
} // namespace

TEST_CASE("ARC auditions independently while stopped only on permitted strips") {
    for (auto kind : {TrackType::Audio,TrackType::Midi,TrackType::Group,TrackType::Return,TrackType::Master}) {
        CAPTURE(int(kind));
        auto p=std::make_shared<Project>(Project::makeEmpty());
        if (kind!=TrackType::Master) {
            Track t;
            t.id="channel"; t.type=kind; t.output="master";
            p->tracks.push_back(t);
        }
        Track& strip=kind==TrackType::Master?p->master:p->tracks.front();
        DeviceState utility;
        utility.id="pad"; utility.type="utility"; utility.params["gain"]=-12;
        strip.devices={arcInsert("first"),utility,arcInsert("second")};
        Engine e; e.setProject(p); e.prepare(48000,256);
        std::array<float,512> data{};
        auto* first=e.device("first");
        auto* second=e.device("second");
        if(kind==TrackType::Audio) {
            CHECK_FALSE(first);CHECK_FALSE(second);CHECK(e.device("pad"));
            CHECK(e.inactiveCount()==2);
            continue;
        }
        REQUIRE(first!=nullptr);
        REQUIRE(second!=nullptr);
        REQUIRE_FALSE(e.playing());
        first->previewNote(60);
        e.process(data.data(),nullptr,256);
        const float attenuated=blockPeak(data);
        REQUIRE(attenuated>.005f);
        first->previewNote(-1);
        for (int i=0;i<18;++i) e.process(data.data(),nullptr,256);
        REQUIRE(blockPeak(data)==0);
        second->previewNote(60);
        e.process(data.data(),nullptr,256);
        REQUIRE(blockPeak(data)>attenuated*3.9f);
        e.setBypass("second",true);
        e.process(data.data(),nullptr,256);
        REQUIRE(blockPeak(data)==0);
        e.setBypass("second",false);
        for (int i=0;i<3;++i) e.process(data.data(),nullptr,256);
        REQUIRE(blockPeak(data)==0);
    }
}

TEST_CASE("Silent ARC leaves incoming audio untouched even with internal FX on") {
    auto d=createArc();
    d->prepare(48000,128);
    AudioBuffer signal(2,256);
    for(int i=0;i<signal.frames;++i) {
        signal.ch(0)[i]=.75f;
        signal.ch(1)[i]=-.42f;
    }
    MidiBuffer midi;
    const auto original=signal.data;
    d->set("fx0on",1);
    const int before=rtGuardHits().load();
    {
        RtScope rt;
        for(int i=0;i<64;++i) d->process(signal,midi);
    }
    REQUIRE(rtGuardHits().load()==before);
    REQUIRE(signal.data==original);
}

TEST_CASE("Live MIDI reaches two armed ARC MIDI channels together and disarm releases them") {
    auto p=std::make_shared<Project>(Project::makeEmpty());
    for (int i=0;i<2;++i) {
        Track t;
        t.id=i?"right":"left"; t.output="master"; t.arm=true;
        t.pan=i?1.f:-1.f;
        t.type=TrackType::Midi;
        t.devices.push_back(arcInsert("arc-"+t.id));
        p->tracks.push_back(t);
    }
    Engine e; e.setProject(p); e.prepare(48000,256);
    std::array<float,512> data{};
    e.pushMidi(0,0x90,60,112);
    e.process(data.data(),nullptr,256);
    REQUIRE(e.meter("left")>.01f);
    REQUIRE(e.meter("right")>.01f);
    e.setArm("right",false);
    for(int i=0;i<4;++i) e.process(data.data(),nullptr,256);
    float left=0,right=0;
    for(int i=0;i<256;++i) {
        left=std::max(left,std::abs(data[i*2]));
        right=std::max(right,std::abs(data[i*2+1]));
    }
    REQUIRE(left>.01f);
    REQUIRE(right<1.e-6f);
    e.pushMidi(0,0x80,60,0);
    for(int i=0;i<18;++i) e.process(data.data(),nullptr,256);
    REQUIRE(blockPeak(data)==0);
}

TEST_CASE("Clip fade lengths are bounded, optional and persistent in clips and slots") {
    Clip clip;
    clip.lengthQ=4;
    clip.fadeInQ=-2;
    clip.fadeOutQ=11;
    clip.normalizeFades();
    REQUIRE(clip.fadeInQ==0);
    REQUIRE(clip.fadeOutQ==4);
    clip.fadeInQ=3;
    clip.fadeOutQ=3;
    clip.normalizeFades();
    REQUIRE(clip.fadeInQ==2);
    REQUIRE(clip.fadeOutQ==2);
    clip.fadeInQ=.25;
    clip.fadeOutQ=.75;
    clip.powerIn=true;
    clip.powerOut=true;
    auto project=Project::makeEmpty();
    Track t;
    t.id="strip";
    t.clips={clip,Clip{}};
    t.slots.push_back(clip);
    project.tracks.push_back(t);
    const auto path=std::filesystem::temp_directory_path()/("ghovlz-fade-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(project.saveToFolder(path.string()));
    Project copy;
    REQUIRE(copy.loadFromFolder(path.string()));
    REQUIRE(copy.tracks.at(0).clips.at(0).fadeInQ==.25);
    REQUIRE(copy.tracks.at(0).clips.at(0).fadeOutQ==.75);
    REQUIRE(copy.tracks.at(0).slots.at(0).value().fadeInQ==.25);
    REQUIRE(copy.tracks.at(0).slots.at(0).value().fadeOutQ==.75);
    REQUIRE(copy.tracks.at(0).clips.at(0).powerIn);
    REQUIRE(copy.tracks.at(0).clips.at(0).powerOut);
    REQUIRE(copy.tracks.at(0).slots.at(0).value().powerIn);
    REQUIRE(copy.tracks.at(0).slots.at(0).value().powerOut);
    REQUIRE_FALSE(copy.tracks.at(0).clips.at(1).powerIn);
    REQUIRE_FALSE(copy.tracks.at(0).clips.at(1).powerOut);
    REQUIRE(copy.tracks.at(0).clips.at(1).fadeInQ==0);
    REQUIRE(copy.tracks.at(0).clips.at(1).fadeOutQ==0);
    std::filesystem::remove(path/"project.json");
    std::filesystem::remove(path/"audio");
    std::filesystem::remove(path);
}

TEST_CASE("Audio fades follow clip edges through slot and transport wrap without editing the WAV") {
    constexpr double spq=24000;
    auto project=std::make_shared<Project>(Project::makeEmpty());
    project->bpm=120;
    project->metronome=false;
    project->loop=true;
    project->loopEnd=480/spq;
    auto source=std::make_shared<Media>();
    source->id="constant";
    source->channels=1;
    source->sampleRate=48000;
    source->interleaved.assign(1024,.5f);
    const auto untouched=source->interleaved;
    project->media[source->id]=source;
    Track t;
    t.id="strip"; t.type=TrackType::Audio; t.output="master"; t.pan=-1;
    Clip c;
    c.id="sample"; c.mediaId=source->id;
    c.lengthQ=192/spq;
    c.offsetQ=64/spq;
    c.fadeInQ=48/spq;
    c.fadeOutQ=64/spq;
    t.clips.push_back(c);
    t.slots.push_back(c);
    project->tracks.push_back(t);
    Engine engine;
    engine.prepare(48000,127);
    engine.setProject(project);
    std::array<float,1024> out{};
    auto expected=[](int i){
        return .5f*std::min({1.f,i/48.f,(191-i)/64.f});
    };
    engine.play();
    engine.process(out.data(),nullptr,256);
    for (int i=0;i<192;++i)
        REQUIRE(std::abs(out[2*i]-expected(i))<.00001f);
    REQUIRE(out[400]==0);
    // Launch 60 samples before a transport boundary. Neither the transport
    // wrap nor the 127-sample device block coincides with the 192-sample slot.
    engine.seek(420/spq);
    engine.launchSlot("strip",0);
    const auto hits=rtGuardHits().load();
    engine.process(out.data(),nullptr,512);
    REQUIRE(rtGuardHits().load()==hits);
    for (int i=0;i<512;++i)
        REQUIRE(std::abs(out[2*i]-expected(i%192))<.00001f);
    REQUIRE(source->interleaved==untouched);
    engine.returnToArrangement();
    engine.seek(0);
    project->tracks[0].clips[0].fadeInQ=0;
    project->tracks[0].clips[0].fadeOutQ=0;
    engine.setProject(project);
    engine.process(out.data(),nullptr,192);
    REQUIRE(out[0]==.5f);
    REQUIRE(out[382]==.5f);
}

TEST_CASE("Paired fades use only the partial overlap and leave both source clips in place") {
    Clip early, late;
    early.mediaId="a"; early.startQ=2; early.lengthQ=6; early.offsetQ=3;
    late.mediaId="b"; late.startQ=6; late.lengthQ=5; late.offsetQ=1;
    early.fadeInQ=1; early.powerIn=true;
    late.fadeOutQ=4;
    REQUIRE(crossfadeClips(late,early));
    REQUIRE(early.startQ==2);
    REQUIRE(early.lengthQ==6);
    REQUIRE(early.offsetQ==3);
    REQUIRE(early.fadeInQ==1);
    REQUIRE(early.powerIn);
    REQUIRE(early.fadeOutQ==2);
    REQUIRE(early.powerOut);
    REQUIRE(late.startQ==6);
    REQUIRE(late.lengthQ==5);
    REQUIRE(late.offsetQ==1);
    REQUIRE(late.fadeInQ==2);
    REQUIRE(late.powerIn);
    REQUIRE(late.fadeOutQ==3);
    REQUIRE_FALSE(late.powerOut);
    REQUIRE(crossfadeClips(early,late));
    REQUIRE(late.fadeOutQ==3);

    // Refusing an invalid selection must not change either clip.
    for (double start : {2.,3.,8.,10.}) {
        late.startQ=start;
        REQUIRE_FALSE(crossfadeClips(early,late));
        REQUIRE(early.fadeOutQ==2);
        REQUIRE(late.fadeOutQ==3);
    }
    late.startQ=6;
    late.mediaId.clear();
    REQUIRE_FALSE(crossfadeClips(early,late));
    late.mediaId="b";
    late.notes.push_back({});
    REQUIRE_FALSE(crossfadeClips(early,late));
    late.fadeInQ=-1;
    late.normalizeFades();
    REQUIRE_FALSE(late.powerIn);
    early.lengthQ=0;
    early.normalizeFades();
    REQUIRE_FALSE(early.powerOut);
    REQUIRE_FALSE(early.powerIn);
}

TEST_CASE("Equal-power overlap preserves combined power across block edges and silence") {
    // Put the outgoing signal on the left and the incoming signal on the
    // right so both gains can be measured independently from one render.
    auto p=std::make_shared<Project>(Project::makeEmpty());
    p->bpm=120; p->loop=false; p->metronome=false;
    constexpr double spq=24000;
    Track track;
    track.id="pair"; track.type=TrackType::Audio; track.output="master";
    for(int i=0;i<2;++i) {
        auto m=std::make_shared<Media>();
        m->id=i?"incoming":"outgoing";
        m->channels=2; m->sampleRate=48000;
        m->interleaved.resize(1024);
        for(int j=0;j<512;++j) m->interleaved[j*2+i]=.5f;
        p->media[m->id]=m;
        Clip c; c.id=m->id; c.mediaId=m->id;
        c.startQ=i*128/spq; c.lengthQ=192/spq;
        track.clips.push_back(c);
    }
    REQUIRE(crossfadeClips(track.clips[0],track.clips[1]));
    p->tracks.push_back(track);
    Engine engine; engine.prepare(48000,97); engine.setProject(p);
    std::array<float,680> out{};
    engine.play();
    const int hits=rtGuardHits().load();
    engine.process(out.data(),nullptr,340);
    REQUIRE(rtGuardHits().load()==hits);
    for(int i=125;i<197;++i) {
        CAPTURE(i);
        const float l=out[2*i], r=out[2*i+1];
        REQUIRE(std::abs(l*l+r*r-.125f)<.00001f);
        REQUIRE(std::abs(l-out[2*i-2])<.01f);
        REQUIRE(std::abs(r-out[2*i-1])<.01f);
    }
    REQUIRE(std::abs(out[2*160]-.25f)<.00001f);
    REQUIRE(std::abs(out[2*160+1]-.25f)<.00001f);
    REQUIRE(out[2*335]==0.f);
    REQUIRE(out[2*335+1]==0.f);

    auto silence=std::make_shared<Media>();
    silence->interleaved.assign(1024,0.f);
    for (auto& kv:p->media) kv.second=silence;
    engine.seek(0);
    engine.setProject(p);
    engine.process(out.data(),nullptr,340);
    REQUIRE(std::all_of(out.begin(),out.end(),[](float v){return v==0;}));
}

namespace {
float steadyDynamics(float inputDb,const std::map<std::string,float>& params) {
    auto d=createDevice("dyn");
    d->set("bands",1);
    d->set("attack",1);
    for(auto& [id,v]:params) d->set(id,v);
    d->prepare(48000,256);
    MidiBuffer m;
    AudioBuffer a(1,256);
    for(int b=0;b<12;++b) {
        std::fill(a.data.begin(),a.data.end(),dbToGain(inputDb));
        d->process(a,m);
    }
    return gainToDb(a.data.back());
}
} // namespace

TEST_CASE("MB Dynamics steady-state curve, knee, upward gain ceiling and floor") {
    REQUIRE(deviceDisplayName("dyn")=="MB Dynamics");
    REQUIRE(createDevice("dyn")->name=="MB Dynamics");
    // Legacy hard-knee, 4:1 at -18 dB and no default upward action.
    REQUIRE(std::abs(steadyDynamics(-6,{})+15)<.01f);
    REQUIRE(std::abs(steadyDynamics(-52,{})+52)<.01f);
    REQUIRE(std::abs(steadyDynamics(-18,{{"knee",12}})+19.125f)<.01f);
    REQUIRE(std::abs(steadyDynamics(-52,{{"upRatio",3}})+44)<.01f);
    REQUIRE(std::abs(steadyDynamics(-52,{{"upRatio",3},{"maxBoost",3}})+49)<.01f);
    REQUIRE(std::abs(steadyDynamics(-86,{{"upRatio",8},{"floor",-80}})+86)<.01f);
    REQUIRE(std::abs(steadyDynamics(-52,{{"upRatio",3},{"amount",.5f}})+48)<.01f);
    REQUIRE(std::abs(steadyDynamics(-52,{{"upRatio",3},{"lowUp",6}})+40)<.01f);
    REQUIRE(std::abs(steadyDynamics(-6,{{"lowDown",12}})+6)<.01f);
    REQUIRE(std::abs(steadyDynamics(-6,{{"lowDepth",0}})+6)<.01f);
    REQUIRE(std::abs(steadyDynamics(-6,{{"amount",0},{"makeup",8},{"lowGain",8}})+6)<.01f);
}

TEST_CASE("MB Dynamics addresses all three regions independently without allocating in process") {
    const char* trims[]={"lowGain","midGain","highGain"};
    const float tones[]={25,550,15000};
    for(int i=0;i<3;++i) {
        CAPTURE(i);
        auto d=createDevice("dyn");
        d->set("ratio",1);
        d->set(trims[i],6);
        d->prepare(48000,256);
        MidiBuffer m;
        AudioBuffer a(2,256);
        double before=0,after=0;
        const auto hits=rtGuardHits().load();
        for(int b=0;b<48;++b) {
            for(int j=0;j<256;++j) {
                const float sample=.1f*std::sin(6.2831853f*tones[i]*(b*256+j)/48000.f);
                a.ch(0)[j]=sample; a.ch(1)[j]=0;
                if(b>=16) before+=sample*sample;
            }
            { RtScope guard; d->process(a,m); }
            if(b>=16) for(int j=0;j<256;++j) after+=a.ch(0)[j]*a.ch(0)[j];
            REQUIRE(a.ch(1)[255]==0);
        }
        REQUIRE(rtGuardHits().load()==hits);
        REQUIRE(std::sqrt(after/before)>1.7);
    }
}
