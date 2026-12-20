#include "ui/Paint.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>

using namespace ghovlz;

TEST_CASE("Audio setup stages independent endpoints and engine settings outside project history","[audio-panel]") {
    using A=Action;
    Engine engine;
    engine.prepare(48000,256);
    engine.setProject(std::make_shared<Project>(Project::makeEmpty()));
    Studio s(engine);
    for(int width:{960,1440}) {
        auto canvas=makeSoftwareCanvas(width,width==960?620:900);
        auto click=[&](A action,int row=-1) {
            paintFrame(*canvas,Frame{&s});
            CAPTURE(width,int(action),row);
            auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& hit){
                return hit.action==action && hit.row==row;
            });
            REQUIRE(it!=s.targets.end());
            const auto box=it->box;
            const float x=box.x+box.w/2,y=box.y+box.h/2;
            CHECK(s.hit(x,y).action==action);
            s.press(x,y);s.release();
        };
        auto& state=s.audioPanel;
        state.devices=AudioDevices{};
        state.devices.outputs.push_back({"101","Speakers"});
        state.devices.inputs.push_back({"307","Microphone"});
        click(A::Settings);
        click(A::AudioSetup);
        REQUIRE(state.open);
        REQUIRE(state.refresh);
        state.refresh=false;
        click(A::AudioOutputStep,1);
        click(A::AudioInputStep,1);
        CHECK(state.draft.outputId=="101");
        CHECK(state.draft.inputId=="off");
        click(A::AudioInputStep,1);
        CHECK(state.draft.inputId=="307");
        click(A::AudioBuffer,128);
        click(A::AudioRate,44100);
        CHECK(state.draft.frames==128);
        CHECK(state.draft.sampleRate==44100);
        CHECK(state.active==AudioSettings{});
        CHECK_FALSE(state.apply);
        click(A::AudioSetup);
        CHECK_FALSE(state.open);
        CHECK(state.draft==state.active);
        click(A::AudioSetup);
        click(A::AudioRefresh);
        CHECK(state.refresh);
        click(A::AudioBuffer,1024);
        click(A::AudioDefaults);
        CHECK(state.draft.frames==256);
        click(A::AudioApply);
        CHECK(state.apply);
        state.apply=false;
        click(A::AudioSetup);
        click(A::Settings);
        CHECK(s.past.empty());
        CHECK_FALSE(s.dirty);
    }
}

TEST_CASE("Audio setup rejects malformed preferences and honors named or disabled input","[audio-panel]") {
    AudioSettings choice;
    choice.outputId="987654321001";
    choice.inputId="off";
    choice.sampleRate=96000;
    choice.frames=64;
    AudioSettings parsed;
    REQUIRE(readAudioChoice(audioChoiceText(choice),parsed));
    CHECK(parsed==choice);
    CHECK_FALSE(readAudioChoice("GHOVLZ_AUDIO 1 48000 -1 default off",parsed));
    CHECK_FALSE(readAudioChoice("GHOVLZ_AUDIO 1 12345 128 1 2",parsed));
    CHECK_FALSE(readAudioChoice("GHOVLZ_AUDIO 1 44100 256 off default",parsed));
    CHECK_FALSE(readAudioChoice("GHOVLZ_AUDIO 1 44100 256 default default bad",parsed));
    CHECK(parsed==choice);
    REQUIRE(readAudioChoice(audioChoiceText(AudioSettings{}),parsed));
    CHECK(parsed==AudioSettings{});
}

TEST_CASE("Failure to open an audio device rolls back before reporting offline","[audio-panel]") {
    AudioSettings previous,choice;
    previous.backend=choice.backend="fake";
    previous.frames=128;
    choice.outputId="21";
    choice.sampleRate=96000;
    Engine engine;
    FakeBackend fake;
    int calls=0;
    auto open=[&](const AudioSettings& setting){
        ++calls;
        fake.close();
        return setting.outputId.empty() && fake.open(&engine,setting);
    };
    CHECK(applyAudioChoice(previous,choice,open)==AudioChange::Restored);
    CHECK(fake.frames()==128);
    CHECK(calls==2);
    choice.frames=13;
    CHECK(applyAudioChoice(previous,choice,open)==AudioChange::Invalid);
    CHECK(calls==2);
    choice.frames=512;
    CHECK(applyAudioChoice(previous,choice,[](const AudioSettings&){return false;})==AudioChange::Offline);
    choice.outputId.clear();
    CHECK(applyAudioChoice(previous,choice,open)==AudioChange::Applied);
    CHECK(fake.frames()==512);
    CHECK(fake.sampleRate()==96000);
}

#include "audio/InterfaceDetection.h"
namespace {
const std::string driverA="{12345678-1234-1234-1234-123456789ABC}";
const std::string driverB="{12345678-1234-1234-1234-123456789ABD}";
}
TEST_CASE("Interface discovery ranks active duplex matches and leaves ambiguous choices alone","[audio-panel]") {
    AudioDevices devices;
    devices.asioAvailable=true;
    CHECK(detectInterface(devices)==AudioSettings{});
    devices.drivers={{driverA,"North USB ASIO"},{driverB,"West ASIO"}};
    CHECK(detectInterface(devices)==AudioSettings{});
    devices.inputs.push_back({"123","Input 1 (West Interface USB)"});
    devices.outputs.push_back({"456","Speakers (West Interface USB)"});
    auto choice=detectInterface(devices);
    CHECK(choice.device==driverB);
    CHECK(choice.frames==128);
    CHECK(choice.alignTakes);
    CHECK(choice.fastMonitor);
    devices.drivers={{driverA,"ASIO4ALL v2"}};
    choice=detectInterface(devices);
    CHECK(choice.backend=="wasapi");
    CHECK(choice.inputId=="123");
    CHECK(choice.outputId=="456");
    devices.inputs.push_back({"987","Input 2 (West Interface USB)"});
    CHECK(detectInterface(devices)==AudioSettings{});
    devices.drivers.push_back({driverB,"USB ASIO"});
    CHECK(detectInterface(devices).device==driverB);
}

TEST_CASE("ASIO audio setup works at minimum size, persists pairs and restores automatic mode","[audio-panel]") {
    Engine engine;
    engine.prepare(48000,128);
    engine.setProject(std::make_shared<Project>(Project::makeEmpty()));
    Studio s(engine);
    using A=Action;
    auto canvas=makeSoftwareCanvas(960,620);
    auto& p=s.audioPanel;
    p.devices.asioAvailable=true;
    auto click=[&](A action,int row=-1) {
        paintFrame(*canvas,Frame{&s});
        CAPTURE(int(action),row);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& hit){
            return hit.action==action && hit.row==row;
        });
        REQUIRE(it!=s.targets.end());
        const auto box=it->box;
        const float x=box.x+box.w/2,y=box.y+box.h/2;
        REQUIRE(s.hit(x,y).action==action);
        s.press(x,y);s.release();
    };
    click(A::Settings);
    click(A::AudioSetup);
    click(A::AudioBackend,1);
    s.run(A::AudioApply);
    CHECK_FALSE(p.apply);
    CHECK(p.error);
    p.devices.drivers={{driverA,"Test driver"},{driverB,"Spare"}};
    click(A::AudioDriverStep,1);
    CHECK(p.draft.device==driverA);
    click(A::AudioDriverStep,1);
    CHECK(p.draft.device==driverB);
    p.active=p.draft;
    p.asio={128,4,6,128,140};
    click(A::AudioControl);
    CHECK(p.control);
    click(A::AudioPairIn,1);
    click(A::AudioPairOut,-1);
    click(A::AudioAlign);
    click(A::AudioMonitorFast);
    click(A::AudioBuffer,64);
    CHECK(p.draft.asioInput==1);
    CHECK(p.draft.asioOutput==2);
    CHECK_FALSE(p.draft.alignTakes);
    CHECK_FALSE(p.draft.fastMonitor);
    CHECK_FALSE(p.autoDraft);
    AudioSettings result;
    REQUIRE(readAudioChoice(audioChoiceText(p.draft),result));
    CHECK(result==p.draft);
    auto bad=result;
    bad.asioOutput=64;
    CHECK_FALSE(readAudioChoice(audioChoiceText(bad),result));
    bad=p.draft;bad.device="not-a-guid";
    CHECK_FALSE(readAudioChoice(audioChoiceText(bad),result));
    CHECK(result==p.draft);
    click(A::AudioBackend,0);
    CHECK(p.draft.backend=="wasapi");
    p.devices.drivers.pop_back();
    click(A::AudioDetect);
    CHECK(p.autoDraft);
    CHECK(p.draft.device==driverA);
    click(A::AudioApply);
    CHECK(p.apply);
    CHECK_FALSE(s.dirty);
}

TEST_CASE("Mixer scrollbar follows channel overflow, leaves master pinned and preserves edit state","[audio-panel][mixer-scroll]") {
    Engine e;e.prepare(48000,128);
    auto p=std::make_shared<Project>(Project::makeEmpty());
    for(int i=0;i<40;++i) {Track t;t.id=t.name="ch"+std::to_string(i);p->tracks.push_back(t);}
    e.setProject(p); Studio s(e);
    using A=Action;
    for(int width:{960,1540}) for(int mode:{0,1,2}) {
        CAPTURE(width,mode);
        auto c=makeSoftwareCanvas(width,width==960?620:910);
        s.navigate(mode==2?View::Arrangement:View::Mixer);
        s.mixRack=mode==1;s.panel=2;s.mixerTop=0;
        auto getBar=[&](){
            paintFrame(*c,Frame{&s});
            for(auto& t:s.targets) if(t.action==A::ChannelScrollbar) return t;
            return Target{};
        };
        auto bar=getBar();
        REQUIRE(bar.action==A::ChannelScrollbar);
        const float y=bar.box.y+bar.box.h*.5f, x=bar.plot.x+4;
        REQUIRE(s.hit(x,y).action==A::ChannelScrollbar);
        const int selected=s.row,last=40-s.channelsVisible;
        s.press(x,y);CHECK(s.mixerTop==0);
        s.move(bar.box.x+bar.box.w+20,y-50);s.release();
        CHECK(s.mixerTop==last);
        bar=getBar();
        CHECK(std::abs(bar.plot.x+bar.plot.w-bar.box.x-bar.box.w)<.1f);
        if(mode!=2) {
            bool master=false;
            for(auto& t:s.targets) if(t.action==A::Fader && t.row==40) master=true;
            CHECK(master);
        }
        s.press(bar.box.x+bar.box.w*.5f,y);s.release();
        CHECK(std::abs(2*s.mixerTop-last)<=1);
        bar=getBar();
        s.press(bar.plot.x+4,y);s.move(bar.box.x-10,y+14);s.release();
        CHECK(s.mixerTop==0);CHECK(s.row==selected);
        CHECK_FALSE(s.dirty);CHECK(s.past.empty());
    }
    auto c=makeSoftwareCanvas(1180,790);
    s.navigate(View::Mixer);
    s.p.tracks.resize(2);paintFrame(*c,Frame{&s});
    for(auto& t:s.targets) CHECK(t.action!=A::ChannelScrollbar);
}

#include "app/AudioSession.h"

namespace {
struct UnplugIO {
    AudioDevices list;
    bool online=true,stopped=false,scanOk=true;
    int closes=0,opens=0;
    AudioSettings last;
    bool running() const {return online;}
    bool hasInput() const {return online;}
    bool needsReopen() const {return stopped;}
    bool enumerate(AudioDevices& d){d=list;return scanOk;}
    bool open(Engine*,const AudioSettings& next){
        ++opens;last=next;
        return online=!AudioSession::missing(next,list);
    }
    void close(){++closes;online=stopped=false;}
    const char* backendName() const {return online?"WASAPI":"Off";}
    std::string playbackName() const {return online?"Headphones":"";}
    std::string captureName() const {return online?"Interface":"";}
    double playbackPeriodMs() const {return 0;}
    AsioRuntime asioState() const {return {};}
    bool refreshLatency(){return false;}
    bool showAsioPanel(){return false;}
    std::string error() const {return {};}
};
struct UnplugDesk {
    Engine e;
    std::shared_ptr<Project> song=std::make_shared<Project>(Project::makeEmpty());
    Engine& init(){
        Track t;t.id="guitar";t.arm=true;t.inputSource=InputSource::Left;t.monitoring=Monitoring::Off;
        song->tracks.push_back(t);song->metronome=false;song->loop=false;
        e.prepare(48000,256);e.setProject(song);return e;
    }
    Studio s{init()};
    Frame frame{&s};
    AudioSession session;
    UnplugIO io;
    int saves=0;
    UnplugDesk(){
        s.select(0);s.countInBars=0;
        io.list.inputs.push_back({"11","Interface"});
        io.list.outputs.push_back({"22","Headphones"});
        auto& a=s.audioPanel;
        a.automatic=a.autoDraft=false;
        a.active.inputId="11";a.active.outputId="22";a.draft=a.active;
    }
    void tick(bool changed=true){
        session.service(s,frame,io,changed,[&](auto&,bool){++saves;return true;});
    }
    void record(){
        s.run(Action::Record);
        REQUIRE(e.recording());
        float in[512],out[512]{};
        std::fill_n(in,512,.25f);
        for(int i=0;i<8;++i)e.process(out,in,256);
        REQUIRE(e.recordingSeconds()>0);
    }
};
}
TEST_CASE("Named interface removed mid-take commits the partial take once and waits for its own endpoints","[usb52]"){
    UnplugDesk d;
    const auto original=d.s.audioPanel.active;
    auto& t=d.song->tracks.front();
    d.record();
    d.io.list.inputs.pop_back();
    d.io.scanOk=false;
    d.tick();REQUIRE(d.e.recording()); // Failed list read cannot prove unplug
    d.io.scanOk=true;
    d.tick();
    CHECK_FALSE(d.e.recording());CHECK_FALSE(d.e.playing());
    CHECK(d.s.dirty);CHECK(d.s.draftNow);
    CHECK_FALSE(d.s.inputAvailable);CHECK_FALSE(d.s.outputAvailable);
    REQUIRE(t.clips.size()==1);
    CHECK(t.clips.front().lengthQ>0);
    CHECK(d.s.past.size()==1);
    CHECK(d.s.status.find("disconnected")!=std::string::npos);
    d.io.list.inputs.push_back({"12","Other microphone"});
    for(int i=0;i<10;++i)d.tick();
    CHECK(d.io.closes==1);CHECK(d.io.opens==0);CHECK(d.s.past.size()==1);
    d.io.list.inputs.push_back({"11","Interface"});
    d.tick();d.tick();
    CHECK(d.io.opens==1);CHECK(d.io.last==original);CHECK(d.s.inputAvailable);
    CHECK_FALSE(d.e.recording());CHECK_FALSE(d.e.playing());
    CHECK(d.saves==0);CHECK(t.clips.size()==1);
    d.s.run(Action::Undo);
    CHECK(d.song->tracks.front().clips.empty());
}
TEST_CASE("Unrelated USB activity leaves transport alone and unplug never picks a new output","[usb52]"){
    UnplugDesk d;
    d.e.play();
    d.io.list.outputs.push_back({"33","Speakers"});
    d.tick();CHECK(d.e.playing());CHECK(d.io.closes==0);
    d.io.list.outputs.erase(d.io.list.outputs.begin()+1);
    d.tick();CHECK_FALSE(d.e.playing());CHECK_FALSE(d.io.running());
    d.tick();CHECK(d.io.opens==0);CHECK(d.s.audioPanel.active.outputId=="22");
    CHECK_FALSE(d.s.dirty);CHECK(d.s.past.empty());
}
TEST_CASE("Reset on a driver or default stream takes it offline until manual restart","[usb52]"){
    for(auto mode:{"asio","wasapi"}){
        UnplugDesk d;
        auto& a=d.s.audioPanel;
        a.active=AudioSettings{};a.active.backend=mode;
        if(a.active.backend=="asio")a.active.device=driverA;
        a.draft=a.active;
        d.record();
        d.io.stopped=true;
        d.tick(false);
        CHECK_FALSE(d.e.recording());CHECK(d.io.closes==1);CHECK(d.io.opens==0);
        CHECK(d.song->tracks[0].clips.size()==1);
        d.tick();CHECK(d.io.opens==0);
        d.s.retryAudio=true;d.tick(false);
        CHECK(d.io.opens==1);CHECK(d.io.online);CHECK_FALSE(d.e.recording());
    }
}
