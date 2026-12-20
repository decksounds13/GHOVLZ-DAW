#include "audio/AsioBackend.h"
#include "audio/AsioFormat.h"
#include "engine/Engine.h"
#include <catch2/catch_test_macros.hpp>
#include <atomic>
#include <future>
#include <thread>
#include <windows.h>
#include <objbase.h>
#include "iasiodrv.h"

using namespace ghovlz;
namespace {
struct Interface final : IASIO {
    unsigned refs=1;
    bool stopped=false,disposed=false,noStart=false,noLatency=false,unsupported=false,fixed=false;
    long in=4,out=2,delay=96,ready=0,firstIn=-1,firstOut=-1,block=0;
    ASIOSampleRate hz=44100;
    ASIOCallbacks* cb=nullptr;
    char data[4][2][2048]{};
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID,void**) override {return E_NOINTERFACE;}
    ULONG STDMETHODCALLTYPE AddRef() override {return ++refs;}
    ULONG STDMETHODCALLTYPE Release() override {return --refs;}
    ASIOBool init(void*) override {return ASIOTrue;}
    void getDriverName(char*) override {}
    long getDriverVersion() override {return 1;}
    void getErrorMessage(char*) override {}
    ASIOError start() override {
        if(noStart) return ASE_HWMalfunction;
        cb->bufferSwitch(0,ASIOTrue);
        return ASE_OK;
    }
    ASIOError stop() override {stopped=true;return ASE_OK;}
    ASIOError getChannels(long* i,long* o) override {*i=in;*o=out;return ASE_OK;}
    ASIOError getLatencies(long* i,long* o) override {*i=delay;*o=64;return noLatency?ASE_NotPresent:ASE_OK;}
    ASIOError getBufferSize(long* a,long* b,long* c,long* g) override {
        *a=64;*b=256;*c=128;*g=-1;return ASE_OK;
    }
    ASIOError canSampleRate(ASIOSampleRate) override {return ASE_OK;}
    ASIOError getSampleRate(ASIOSampleRate* r) override {*r=hz;return ASE_OK;}
    ASIOError setSampleRate(ASIOSampleRate r) override {hz=r;return ASE_OK;}
    ASIOError getClockSources(ASIOClockSource*,long*) override {return ASE_NotPresent;}
    ASIOError setClockSource(long) override {return ASE_NotPresent;}
    ASIOError getSamplePosition(ASIOSamples*,ASIOTimeStamp*) override {return ASE_NotPresent;}
    ASIOError getChannelInfo(ASIOChannelInfo* c) override {
        c->type=unsupported?ASIOSTDSDInt8LSB1:c->isInput?ASIOSTInt24LSB:ASIOSTFloat32LSB;
        return ASE_OK;
    }
    ASIOError createBuffers(ASIOBufferInfo* info,long channels,long frames,ASIOCallbacks* callbacks) override {
        if(channels>4 || frames>256 || (fixed && frames!=128)) return ASE_InvalidParameter;
        block=frames;
        cb=callbacks;
        for(int i=0;i<channels;++i) {
            if(info[i].isInput && firstIn<0) firstIn=info[i].channelNum;
            if(!info[i].isInput && firstOut<0) firstOut=info[i].channelNum;
            for(int j=0;j<2;++j) info[i].buffers[j]=data[i][j];
        }
        return ASE_OK;
    }
    ASIOError disposeBuffers() override {disposed=true;return ASE_OK;}
    ASIOError controlPanel() override {return ASE_OK;}
    ASIOError future(long,void*) override {return ASE_NotPresent;}
    std::atomic<bool> holdOutput{false},pending{false};
    ASIOError outputReady() override {
        if(holdOutput.load()){
            pending=true;
            while(holdOutput.load())std::this_thread::yield();
        }
        ++ready;
        return ASE_OK;
    }
};
}

TEST_CASE("ASIO negotiates a duplex interface, tracks reported delays and services callbacks","[asio]") {
    Interface device;
    Engine engine;
    auto project=std::make_shared<Project>(Project::makeEmpty());
    Track t;t.id="di";t.monitoring=Monitoring::In;t.arm=true;
    project->tracks.push_back(t);
    engine.setProject(project);
    AsioBackend host;
    AudioSettings s;
    s.backend="asio";s.frames=64;s.asioInput=1;
    REQUIRE(host.testDriver(&device,&engine,s).empty());
    CHECK(host.hasInput());
    CHECK(device.firstIn==2);
    CHECK(device.firstOut==0);
    CHECK(device.hz==48000);
    CHECK(device.block==64);
    CHECK(engine.renderBlockSize()==64);
    CHECK(host.state().roundTrip()==160);
    CHECK(device.ready==2);
    for(int i=0;i<64;++i) {
        asio::write(device.data[0][1],ASIOSTInt24LSB,i,.25f);
        asio::write(device.data[1][1],ASIOSTInt24LSB,i,.125f);
    }
    device.cb->bufferSwitchTimeInfo(nullptr,1,ASIOTrue);
    CHECK(device.ready==3);
    CHECK(asio::read(device.data[2][1],ASIOSTFloat32LSB,31)>0);
    CHECK(asio::read(device.data[3][1],ASIOSTFloat32LSB,31)>0);
    CHECK_FALSE(host.needsReopen());
    device.delay=192;
    CHECK(device.cb->asioMessage(kAsioLatenciesChanged,0,nullptr,nullptr)==1);
    CHECK(host.refreshLatency());
    CHECK(host.state().roundTrip()==256);
    CHECK_FALSE(host.refreshLatency());
    device.noLatency=true;
    CHECK(host.showPanel());
    CHECK(host.refreshLatency());
    CHECK(host.state().roundTrip()==-1);
    device.cb->sampleRateDidChange(48000);
    CHECK_FALSE(host.needsReopen());
    device.cb->asioMessage(kAsioResetRequest,0,nullptr,nullptr);
    CHECK(host.needsReopen());
    host.close();
    CHECK(device.stopped);
    CHECK(device.disposed);
    CHECK(device.refs==1);
    CHECK_FALSE(host.hasInput());
    CHECK_FALSE(host.needsReopen());
}

TEST_CASE("ASIO handles preferred buffers, playback-only interfaces and failed opens","[asio]") {
    Interface d;
    Engine e;
    AsioBackend a;
    AudioSettings s;
    s.backend="asio";s.frames=64;
    SECTION("Fallback to the preferred buffer") {
        d.in=0;d.out=1;d.fixed=true;
        REQUIRE(a.testDriver(&d,&e,s).empty());
        CHECK(a.state().frames==128);
        CHECK_FALSE(a.hasInput());
        CHECK(a.state().roundTrip()==-1);
        d.cb->sampleRateDidChange(44100);
        CHECK(a.needsReopen());
    }
    SECTION("Disable input") {
        s.asioInput=-1;
        REQUIRE(a.testDriver(&d,&e,s).empty());
        CHECK_FALSE(a.hasInput());
        CHECK(d.firstIn==-1);
    }
    SECTION("Bad pair") {
        s.asioOutput=1;
        CHECK_FALSE(a.testDriver(&d,&e,s).empty());
        CHECK(d.refs==1);
    }
    SECTION("No DSD") {
        d.unsupported=true;
        CHECK_FALSE(a.testDriver(&d,&e,s).empty());
        CHECK(d.refs==1);
    }
    SECTION("Clean up and retry") {
        d.noStart=true;
        CHECK_FALSE(a.testDriver(&d,&e,s).empty());
        CHECK(d.disposed);
        CHECK(d.refs==1);
        d.noStart=false;
        CHECK(a.testDriver(&d,&e,s).empty());
    }
}

TEST_CASE("Driver buffers place a recorded impulse at the playhead without changing the DI","[asio]") {
    Interface d;
    Engine e;
    e.prepare(48000,64);
    auto p=std::make_shared<Project>(Project::makeEmpty());
    p->loop=p->metronome=false;
    p->bpm=120;
    Track di;
    di.id="guitar";
    di.arm=true;
    p->tracks.push_back(di);
    e.setProject(p);
    AudioSettings s;
    s.backend="asio";
    s.frames=64;
    int shift=160;
    SECTION("Reported input plus output") {}
    SECTION("Alignment disabled") {s.alignTakes=false;shift=0;}
    SECTION("Unknown latency") {d.noLatency=true;shift=0;}
    AsioBackend a;
    REQUIRE(a.testDriver(&d,&e,s).empty());
    e.setRecording(true);
    e.play();
    for(int block=0;block<5;++block) {
        const int side=block%2;
        asio::write(d.data[0][side],ASIOSTInt24LSB,32,block==2?.5f:0.f);
        d.cb->bufferSwitch(side,ASIOTrue);
    }
    e.stop();
    REQUIRE(p->tracks.front().clips.size()==1);
    const auto& clip=p->tracks.front().clips.front();
    CHECK(clip.startQ==0.);
    CHECK(std::abs(clip.offsetQ*24000-shift)<.001);
    auto& raw=p->media.at(clip.mediaId)->interleaved;
    REQUIRE(raw.size()==640);
    CHECK(raw[320]==.5f);
}

TEST_CASE("ASIO reset and late callbacks cannot enter the engine after detach","[usb52]"){
    Interface device;
    Engine engine;engine.setProject(std::make_shared<Project>(Project::makeEmpty()));
    AudioSettings s;s.backend="asio";s.frames=64;
    AsioBackend host;
    for(int i=0;i<50;++i){
        REQUIRE(host.testDriver(&device,&engine,s).empty());
        auto* cb=device.cb;
        const auto ready=device.ready;
        CHECK(cb->asioMessage(kAsioResetRequest,0,nullptr,nullptr)==1);
        cb->bufferSwitch(0,ASIOTrue);
        CHECK(device.ready==ready);
        host.close();host.close();
        cb->bufferSwitch(0,ASIOTrue);
        cb->sampleRateDidChange(96000);
        CHECK(cb->asioMessage(kAsioLatenciesChanged,0,nullptr,nullptr)==0);
        CHECK(device.ready==ready);
        CHECK(device.refs==1);
    }
}
TEST_CASE("ASIO close waits for an in-flight output callback before freeing buffers","[usb52]"){
    using namespace std::chrono_literals;
    Interface device;
    Engine e;e.setProject(std::make_shared<Project>(Project::makeEmpty()));
    AudioSettings config;config.backend="asio";config.frames=64;
    AsioBackend host;
    REQUIRE(host.testDriver(&device,&e,config).empty());
    device.holdOutput=true;
    auto* cb=device.cb;
    std::thread worker([&]{cb->bufferSwitch(1,ASIOTrue);});
    const auto deadline=std::chrono::steady_clock::now()+2s;
    while(!device.pending.load() && std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
    auto close=std::async(std::launch::async,[&]{host.close();});
    const bool drained=close.wait_for(8ms)==std::future_status::timeout;
    device.holdOutput=false;worker.join();close.get();
    CHECK(drained);CHECK(device.pending.load());CHECK(device.stopped);CHECK(device.disposed);
}
