#include "FixtureHost.h"
#include "host/PluginHost.h"
#include "ui/Studio.h"
#include "ui/Automation.h"
#include "ui/Paint.h"
#include <chrono>
#include <filesystem>

#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace ghovlz;

namespace {
// Only the test VST3 checks this flag. Its controller sends genuine
// IComponentHandler calls when the host requests a view.
struct EditFixture {
    std::string previous;
    static void set(const char* value) {
#if defined(_WIN32)
        _putenv_s("GHOVLZ_TEST_EDIT",value);
#else
        if (*value) setenv("GHOVLZ_TEST_EDIT",value,1);
        else unsetenv("GHOVLZ_TEST_EDIT");
#endif
    }
    explicit EditFixture(const char* mode="1") {
        if (auto* old=std::getenv("GHOVLZ_TEST_EDIT")) previous=old;
        set(mode);
    }
    ~EditFixture() { set(previous.c_str()); }
};

void setup(Engine& e) {
    auto p=std::make_shared<Project>(Project::makeEmpty());
    p->loop=false;
    p->metronome=false;
    Track t;
    t.id="source"; t.pan=-1; t.arm=true;
    DeviceState d;
    d.id="insert"; d.type="vst3"; d.pluginPath=GHOVLZ_TEST_GAIN;
    d.params={{"Gain",.25f}};
    t.devices.push_back(d);
    Clip c; c.id="phrase"; c.startQ=2; c.lengthQ=4;
    t.clips.push_back(c);
    p->tracks.push_back(t);
    e.setPluginHost(fixtureHost());
    e.prepare(48000,64);
    e.setProject(p);
    REQUIRE(e.device("insert"));
    REQUIRE(e.device("insert")->find("Gain"));
}

void sendGesture(Engine& e) {
    EditFixture edits;
    std::string error;
    auto& d=*e.device("insert");
    REQUIRE_FALSE(PluginHost::openEditor(d,error));
    REQUIRE_FALSE(error.empty());
    REQUIRE_FALSE(PluginHost::editorOpen(d));
}
} // namespace

TEST_CASE("Untouched VST3 controller defaults never mute a loaded instrument","[vst3][cc-recall]") {
    EditFixture fixture("cc");
    PluginHost host;
    std::string error;
    auto device=host.instantiate(GHOVLZ_TEST_GAIN,error);
    REQUIRE(device);
    const auto saved=device->pluginState();
    REQUIRE_FALSE(saved.empty());
    bool automated=false, explicitValue=false;
    SECTION("loading a fresh instance") {}
    SECTION("loading the snapshot and opening the editor") {
        device->setPluginState(saved);
        for(auto& control:device->params) device->set(control.id,control.target.load());
    }
    SECTION("a deliberate saved change before prepare is applied") {
        device->setPluginState(saved);
        device->set("Expression CC",.5f);explicitValue=true;
    }
    SECTION("explicit automation at the nominal zero still issues an event") {automated=true;}
    device->prepare(48000,128);
    auto* expression=device->find("Expression CC");REQUIRE(expression);
    AudioBuffer buf(2,128);MidiBuffer midi;
    auto check=[&](float l,float r) {
        for(auto& f:buf.data) f=1.f;
        device->process(buf,midi);
        CHECK(buf.ch(0)[0]==l);CHECK(buf.ch(1)[127]==r);
    };
    const float start=explicitValue?.5f:1.f;
    check(start,start);
    CHECK_FALSE(PluginHost::openEditor(*device,error)); // test plug-in intentionally has no view
    check(start,start);
    if(automated) {
        expression->playback.write(0.f);check(0,0);
        expression->playback.write(.5f);check(.5f,.5f);
        expression->playback.write(PlaybackValue::inactive);check(0,0);
    }
    device->set("Expression CC",.25f);check(.25f,.25f);
    device->set("Pan CC",1.f);check(0,.25f);
    device->set("Volume CC",.5f);check(0,.125f);
}

TEST_CASE("VST3 controller sends an ordered edit through the SDK without touching manual targets","[vst3]") {
    Engine e;
    setup(e);
    sendGesture(e);
    auto& device=*e.device("insert");
    PluginEdit edit;
    for (auto phase:{PluginEdit::Phase::Begin,PluginEdit::Phase::Perform,PluginEdit::Phase::End}) {
        REQUIRE(PluginHost::pollEdit(device,edit));
        REQUIRE(edit.phase==phase);
        REQUIRE(edit.deviceId=="insert");
        REQUIRE(edit.paramId=="Gain");
        REQUIRE(edit.value==(phase==PluginEdit::Phase::Begin?.25f:.7f));
    }
    REQUIRE_FALSE(PluginHost::pollEdit(device,edit));
    REQUIRE(device.find("Gain")->target.load()==.25f);
    PluginHost::closeEditor(device);
}

TEST_CASE("Studio applies a manual VST3 gesture while bypassed and sends it to the live processor on enable","[vst3]") {
    Engine e;
    setup(e);
    Studio s(e);
    s.run(Action::Bypass,0,0);
    auto* device=e.device("insert");
    REQUIRE(device->effectivelyBypassed());
    const auto undo=s.past.size();
    sendGesture(e);
    s.pollPlugins();
    REQUIRE(s.past.size()==undo+1);
    REQUIRE(s.p.automation.empty());
    REQUIRE_FALSE(s.recordingControls());
    REQUIRE(device->effectivelyBypassed());
    REQUIRE(device->find("Gain")->target.load()==.7f);
    REQUIRE(s.p.findDevice("insert")->params.at("Gain")==.7f);
    float in[128], out[128]{};
    std::fill_n(in,128,.25f);
    e.process(out,in,64);
    REQUIRE(std::abs(out[0]-.25f)<1e-5f);
    s.run(Action::Bypass,0,0);
    e.process(out,in,64);
    REQUIRE(std::abs(out[0]-.35f)<1e-5f);
}

TEST_CASE("Studio records VST3 editor gestures to the chosen timeline and keeps the patch intact","[vst3][recording]") {
    Engine e;
    setup(e);
    Studio s(e);
    s.automationArm=true;
    SECTION("Track") { s.clipAutomation=false; }
    SECTION("Clip") { s.clipAutomation=true; }
    e.seek(3); e.play();
    auto* device=e.device("insert");
    sendGesture(e);
    s.pollPlugins();
    REQUIRE_FALSE(s.recordingControls());
    REQUIRE(e.device("insert")==device);
    REQUIRE(device->find("Gain")->target.load()==.25f);
    REQUIRE(s.p.findDevice("insert")->params.at("Gain")==.25f);
    const bool local=s.clipAutomation;
    const auto& lanes=local?s.selected()->automation:s.p.automation;
    REQUIRE(lanes.size()==1);
    REQUIRE(lanes[0].id=="device:insert:Gain");
    REQUIRE(std::any_of(lanes[0].points.begin(),lanes[0].points.end(),[&](const AutoPoint& pt) {
        return pt.quarter==(local?1.:3.) && pt.value==.7f;
    }));
    REQUIRE(s.past.size()==1);
    float in[128]{}, out[128]{};
    e.seek(3.01);
    e.process(out,in,64);
    REQUIRE(device->find("Gain")->effectiveTarget()==.7f);
    e.seek(3.2);
    e.process(out,in,64);
    REQUIRE(device->find("Gain")->effectiveTarget()==.25f);
    s.run(Action::Undo);
    REQUIRE(s.p.automation.empty());
    REQUIRE(s.p.tracks[0].clips[0].automation.empty());
}

TEST_CASE("Graph replacement discards pending VST3 edits from a previous instance","[vst3]") {
    Engine e;
    setup(e);
    Studio s(e);
    sendGesture(e);
    s.refresh();
    s.pollPlugins();
    REQUIRE(s.past.empty());
    REQUIRE(e.device("insert")->find("Gain")->target.load()==.25f);
    REQUIRE_FALSE(PluginHost::editorOpen(*e.device("insert")));
}

#if defined(_WIN32)
TEST_CASE("Native VST3 view resizes during attachment and detaches on close and graph replacement","[vst3]") {
    struct HiddenOwner {
        HWND window=CreateWindowExW(0,L"STATIC",L"",WS_OVERLAPPED,0,0,32,32,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        ~HiddenOwner() { if (window) DestroyWindow(window); }
    } owner;
    REQUIRE(owner.window);
    const char* mode="frame";
    SECTION("initial size available") {}
    SECTION("size requested only via attachment callback") { mode="deferred"; }
    SECTION("size available after attach without a callback") { mode="postattach"; }
    SECTION("invalid sizes use bounded defaults") { mode="oversize"; }
    EditFixture edits(mode);
    const bool fallback=std::string(mode)=="oversize";
    Engine e;
    setup(e);
    Studio s(e);
    auto* device=e.device("insert");
    device->name="GHOVLZ test frame "+std::to_string(GetCurrentProcessId());
    const std::wstring title(device->name.begin(),device->name.end());
    std::string error;
    auto open=[&] {
        const bool opened=PluginHost::openEditor(*device,error,owner.window);
        INFO(error);
        REQUIRE(opened);
        REQUIRE(PluginHost::editorOpen(*device));
        HWND hwnd=FindWindowW(L"GHOVLZ.VST3.Editor",title.c_str());
        REQUIRE(hwnd);
        REQUIRE(GetWindow(hwnd,GW_OWNER)==owner.window);
        REQUIRE_FALSE(IsWindowVisible(hwnd));
        RECT rect{};
        REQUIRE(GetClientRect(hwnd,&rect));
        REQUIRE(rect.right==(fallback?960:312));
        REQUIRE(rect.bottom==(fallback?640:140));
        return hwnd;
    };
    auto window=open();
    s.pollPlugins();
    REQUIRE(device->find("Gain")->target.load()==.6f);
    e.play();
    s.stop();
    REQUIRE(e.device("insert")==device);
    REQUIRE(IsWindow(window));
    PluginHost::closeEditor(*device);
    REQUIRE_FALSE(IsWindow(window));
    REQUIRE_FALSE(PluginHost::editorOpen(*device));
    PluginEdit edit;
    REQUIRE(PluginHost::pollEdit(*device,edit));
    REQUIRE(edit.phase==PluginEdit::Phase::End);
    REQUIRE_FALSE(PluginHost::pollEdit(*device,edit));
    s.flushControls();
    window=open();
    s.refresh();
    REQUIRE_FALSE(IsWindow(window));
    REQUIRE_FALSE(PluginHost::editorOpen(*e.device("insert")));
}
#endif

#if defined(_WIN32)
namespace {
struct ListenOwner {
    HWND owner=CreateWindowExW(0,L"STATIC",L"",WS_OVERLAPPED,0,0,32,32,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    ~ListenOwner(){if(owner)DestroyWindow(owner);}
    HWND open(Device& d){
        REQUIRE(owner);
        std::string err;
        const bool ok=PluginHost::openEditor(d,err,owner);
        INFO(err);REQUIRE(ok);
        auto window=GetWindow(owner,GW_HWNDPREV);
        for(;window;window=GetWindow(window,GW_HWNDPREV))
            if(GetWindow(window,GW_OWNER)==owner)break;
        REQUIRE(window);REQUIRE_FALSE(IsWindowVisible(window));
        return window;
    }
};
}
TEST_CASE("Automation Listen handles real VST3 view clicks and edit callbacks without writing","[listen49][vst3]"){
    EditFixture fixture("listen");ListenOwner editor;Engine e;setup(e);Studio s(e);
    auto* device=e.device("insert");REQUIRE(device);
    HWND window=editor.open(*device);
    auto key=[&](char key){SendMessageW(window,WM_KEYDOWN,key,0);s.pollPlugins();};
    auto hit=[&](int x){SendMessageW(window,WM_PARENTNOTIFY,WM_LBUTTONDOWN,MAKELPARAM(x,20));s.pollPlugins();};
    const auto gain="device:insert:Gain",volume="device:insert:Volume CC";
    s.navigate(View::Device);
    key('A');hit(22);CHECK_FALSE(s.automationOpen);
    SendMessageW(window,WM_SYSCOMMAND,0x6170,0);s.pollPlugins();
    REQUIRE(s.automationListen);REQUIRE_FALSE(s.automationArm);
    const HWND focus=GetFocus();
    const auto before=s.past.size();
    key('E');key('F');key('G');key('H');hit(80);hit(170);
    CHECK(s.view==View::Device);CHECK(s.automationPins.empty());
    CHECK_FALSE(PluginHost::canListen(*device,device->find("Not automated")-device->params.data()));
    hit(22);REQUIRE(s.view==View::Arrangement);
    REQUIRE(automationLaneId(s,s.row)==gain);
    CHECK(s.automationOpen);CHECK(s.automationFocus);
    key('A');hit(22);CHECK(automationLaneOrder(s,0).size()==1);
    CHECK(GetFocus()==focus);
    key('B');REQUIRE(automationLaneId(s,0)==volume);
    CHECK(automationLaneOrder(s,0).size()==2);
    e.play();key('A');REQUIRE(automationLaneId(s,0)==gain);
    CHECK(e.playing());CHECK_FALSE(e.recording());
    CHECK(s.past.size()==before);CHECK(s.p.automation.empty());CHECK_FALSE(s.dirty);
    CHECK(device->find("Gain")->target.load()==.25f);
    hit(52);CHECK(automationLaneId(s,0)==volume);
    key('C');CHECK(automationLaneId(s,0)==gain);
    CHECK(device->find("Gain")->target.load()==.67f);
    key('D');CHECK(device->find("Gain")->target.load()==.8f);
    CHECK(automationLaneOrder(s,0).size()==2);
    CHECK(s.p.automation.empty());CHECK(s.selected()->automation.empty());
    CHECK(s.past.size()==before+2);CHECK(PluginHost::editorOpen(*device));CHECK(IsWindow(window));
    e.stop();s.run(Action::AutoRecord);CHECK_FALSE(s.automationListen);CHECK(s.automationArm);
    s.run(Action::AutomationListen);CHECK(s.automationListen);CHECK_FALSE(s.automationArm);
    s.run(Action::MidiLearn);CHECK_FALSE(s.automationListen);CHECK(s.midiLearn);
    s.run(Action::AutomationListen);CHECK(s.automationListen);CHECK_FALSE(s.midiLearn);
    s.reset(Project::makeEmpty());CHECK_FALSE(s.automationListen);CHECK(s.listenDisplays.empty());
    CHECK_FALSE(IsWindow(window));
}
TEST_CASE("Listened clip lane edits survive project recall and host playback sync","[listen49][vst3]"){
    EditFixture fixture("listen");ListenOwner editor;Engine e;setup(e);Studio s(e);
    s.select(0,0);s.left=0;s.span=8;s.panel=0;
    s.run(Action::ToggleClipAutomation);REQUIRE(s.clipAutomation);
    s.run(Action::AutomationListen);
    auto* d=e.device("insert");auto window=editor.open(*d);
    SendMessageW(window,WM_KEYDOWN,'A',0);s.pollPlugins();
    REQUIRE(automationLaneId(s,0)=="device:insert:Gain");
    auto canvas=makeSoftwareCanvas(1480,900);paintFrame(*canvas,Frame{&s});
    Rect box;
    for(auto& t:s.targets)if(t.action==Action::AutomationLane && t.laneId=="device:insert:Gain")box=t.box;
    REQUIRE(box.w>10);
    s.press(box.x+box.w*.5f,box.y+box.h*.25f);s.release();
    REQUIRE(s.selected());REQUIRE(s.selected()->automation.size()==1);
    const auto& lane=s.selected()->automation.front();
    REQUIRE_FALSE(lane.points.empty());CHECK(lane.id=="device:insert:Gain");
    const double when=lane.points.front().quarter;
    const auto value=lane.points.front().value;
    CHECK(when>=0);CHECK(when<4);CHECK(s.p.automation.empty());
    SendMessageW(window,WM_KEYDOWN,'B',0);s.pollPlugins();
    const auto pins=automationLaneOrder(s,0);
    float out[128]{};e.seek(2+when);e.play();e.process(out,nullptr,64);s.pollPlugins();
    CHECK(d->find("Gain")->effectiveTarget()==value);
    CHECK(automationLaneId(s,0)=="device:insert:Volume CC");
    CHECK(pins==automationLaneOrder(s,0));CHECK(d->find("Gain")->target.load()==.25f);
    s.stop();s.closePlugins();
    const auto dir=std::filesystem::temp_directory_path()/("ghovlz-listen-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(e.saveProject(dir.string()));
    REQUIRE(e.loadProject(dir.string()));
    const auto& clip=e.project()->tracks.at(0).clips.at(0);
    REQUIRE(clip.automation.size()==1);CHECK(clip.automation.front().id=="device:insert:Gain");
    CHECK(clip.automation.front().points.front().value==value);CHECK(e.project()->automation.empty());
    std::error_code ec;std::filesystem::remove_all(dir,ec);
}
TEST_CASE("Listener remembers pins by track and instance and respects clip ownership","[listen49][vst3]"){
    EditFixture fixture("listen");ListenOwner ownerA,ownerB,ownerC;Engine e;setup(e);
    auto project=std::make_shared<Project>(*e.project());
    auto copy=project->tracks[0];copy.id="other";copy.clips[0].id="second";copy.devices[0].id="third";
    project->tracks.push_back(copy);
    auto twin=copy.devices[0];twin.id="twin";project->tracks[0].devices.push_back(twin);
    e.setProject(project);Studio s(e);s.select(0,0);
    auto a=ownerA.open(*e.device("insert")),b=ownerB.open(*e.device("twin")),c=ownerC.open(*e.device("third"));
    s.run(Action::AutomationListen);
    auto touch=[&](HWND w){SendMessageW(w,WM_KEYDOWN,'A',0);s.pollPlugins();};
    touch(a);touch(b);CHECK(automationLaneId(s,0)=="device:twin:Gain");
    REQUIRE(automationLaneOrder(s,0).size()==2);
    s.run(Action::ToggleClipAutomation);touch(c);
    CHECK(s.row==0);CHECK(s.clipAutomation);CHECK(automationLaneId(s,0)=="device:twin:Gain");
    s.run(Action::ToggleClipAutomation);touch(c);
    CHECK(s.row==1);CHECK(automationLaneId(s,1)=="device:third:Gain");
    touch(a);CHECK(s.row==0);CHECK(automationLaneOrder(s,0).size()==2);
    CHECK(automationLaneId(s,0)=="device:insert:Gain");CHECK(s.p.automation.empty());
}
#endif

#if defined(_WIN32)
TEST_CASE("Optional offline Neural Amp Modeler editor check","[.nam49]"){
    auto path=std::getenv("GHOVLZ_NAM_TEST");
    if(!path || !*path)SKIP("Set GHOVLZ_NAM_TEST to an isolated NAM VST3");
    ListenOwner editor;Engine e;e.prepare(48000,128);
    auto project=std::make_shared<Project>(Project::makeEmpty());
    Track t;t.id="isolated";t.name="Guitar";
    DeviceState ds{"nam","vst3","NAM"};ds.pluginPath=path;
    t.devices.push_back(ds);project->tracks.push_back(t);
    e.setPluginHost(fixtureHost());e.setProject(project);
    Studio s(e);s.select(0);s.run(Action::AutomationListen);
    auto* d=e.device("nam");REQUIRE(d);REQUIRE(d->type=="vst3");
    auto* bass=d->find("Bass");REQUIRE(bass);
    REQUIRE(PluginHost::canListen(*d,bass-d->params.data()));
    HWND window=editor.open(*d);s.pollPlugins();
    REQUIRE(PluginHost::editorOpen(*d));CHECK(s.automationPins.empty());
    auto base=bass->target.load();
    e.play();float audio[256]{};
    for(int i=0;i<16;i++){e.process(audio,nullptr,128);s.pollPlugins();}
    CHECK(s.automationPins.empty());CHECK(s.p.automation.empty());
    // Click the actual host rack knob while the vendor editor is attached.
    s.navigate(View::Device);
    auto canvas=makeSoftwareCanvas(1680,980);paintFrame(*canvas,Frame{&s});
    Rect knob;
    for(auto& t:s.targets)if(t.action==Action::Parameter && t.index==0 &&
        t.sub==bass-d->params.data())knob=t.box;
    REQUIRE(knob.w>12);
    s.press(knob.x+knob.w/2,knob.y+knob.h/2);s.release();
    CHECK(automationLaneId(s,0)=="device:nam:Bass");CHECK(s.past.empty());
    CHECK(PluginHost::editorOpen(*d));CHECK(IsWindow(window));CHECK(bass->target.load()==base);
    s.stop();s.closePlugins();
}
#endif

TEST_CASE("Listen keeps explicit lanes and supports manual native drags without arming","[listen49]"){
    Engine e;e.prepare(48000,128);auto project=std::make_shared<Project>(Project::makeEmpty());
    Track t;t.name="Channel";t.id="one";t.output="bus";t.devices={{"fx","compressor","Glue"}};
    Track bus;bus.id="bus";bus.type=TrackType::Group;bus.folded=true;
    project->tracks={t,bus};e.setProject(project);
    Studio s(e);s.select(0);s.navigate(View::Device);
    s.automationOpen=true;s.automationParam=1;
    s.run(Action::AutomationListen);
    auto canvas=makeSoftwareCanvas(1600,960);paintFrame(*canvas,Frame{&s});
    auto find=[&](Action a,int k){
        for(const auto& target:s.targets)if(target.action==a && target.row==0 &&
            target.index==0 && target.sub==k)return target.box;
        return Rect{};
    };
    auto d=e.device("fx");REQUIRE(d);
    const float before=d->get("threshold");
    auto knob=find(Action::Parameter,0);REQUIRE(knob.w>0);
    auto x=knob.x+knob.w*.5f,y=knob.y+knob.h*.5f;
    s.press(x,y);s.move(x,y-20);
    CHECK(s.view==View::Device);s.release();
    CHECK(s.view==View::Arrangement);CHECK_FALSE(s.track(1)->folded);
    CHECK(automationLaneId(s,0)=="device:fx:threshold");
    auto lanes=automationLaneOrder(s,0);
    CHECK(lanes.size()==2);CHECK(lanes.front()=="track:one:pan");
    CHECK(s.p.automation.empty());CHECK(s.past.size()==1);CHECK(d->get("threshold")!=before);
    CHECK_FALSE(e.recording());CHECK_FALSE(s.automationArm);
    paintFrame(*canvas,Frame{&s});
    auto bypass=find(Action::Bypass,-1);REQUIRE(bypass.w>0);
    s.press(bypass.x+8,bypass.y+8);s.release();
    CHECK(automationLaneId(s,0)=="device:fx:@bypass");CHECK_FALSE(s.track(0)->devices[0].bypass);
    CHECK(s.past.size()==1);CHECK(s.p.automation.empty());
    s.run(Action::ToggleAutomation);CHECK_FALSE(s.automationListen);
}
