#include "engine/Engine.h"
#include <catch2/catch_test_macros.hpp>
#include <array>
#include <cmath>
#include <thread>

using namespace ghovlz;

namespace {
std::shared_ptr<Project> performanceSession() {
    auto p=std::make_shared<Project>(Project::makeEmpty());
    p->metronome=false;
    p->loop=true;
    p->loopEnd=83./24000; // Force wraps inside a processing block.
    auto add=[&](const char* id,TrackType type,const char* output) {
        Track t;t.id=id;t.type=type;t.output=output;
        p->tracks.push_back(std::move(t));
    };
    add("input",TrackType::Audio,"sub");
    add("sub",TrackType::Group,"band");
    add("band",TrackType::Group,"master");
    add("aux",TrackType::Return,"master");
    add("keys",TrackType::Midi,"master");
    p->tracks[0].monitoring=Monitoring::In;
    p->tracks[0].sends.push_back({"aux",-12,false});
    DeviceState eq;eq.type="eq";eq.id="eq";
    p->tracks[0].devices.push_back(eq);
    return p;
}
}

TEST_CASE("Performance uses the full callback budget and exclusive nested strip time","[performance21]") {
    Engine engine;
    engine.prepare(48000,64);
    auto project=performanceSession();
    engine.setProject(project);
    CHECK(engine.performance().callbacks==0);
    CHECK(engine.performance("unknown").bufferBytes==0);
    CHECK(engine.performance("input").bufferBytes>=2*2*48000*sizeof(float));
    CHECK(engine.performance("aux").bufferBytes>=2*2*48000*sizeof(float));
    CHECK(engine.performance("sub").bufferBytes==4*64*sizeof(float));
    const auto measured=engine.performance().bufferBytes;
    engine.play();
    constexpr int frames=539;
    std::array<float,frames*2> input{},output{};
    input.fill(.1f);
    const int hits=rtGuardHits();
    engine.process(output.data(),input.data(),frames);
    CHECK(rtGuardHits()==hits);
    const auto global=engine.performance();
    CHECK(global.callbacks==1);
    CHECK(global.lastMs>0);
    CHECK(std::abs(global.budgetMs-frames/48.f)<1.e-4f);
    CHECK(global.peak==global.load);
    CHECK(std::abs(engine.cpuLoad()-.01f*global.load)<1.e-6f);
    float cost=0;
    uint64_t memory=0;
    for(auto id:{"input","sub","band","aux","keys","master"}) {
        CAPTURE(id);
        auto stat=engine.performance(id);
        CHECK(stat.callbacks==1);
        CHECK(stat.lastMs>0);
        CHECK(stat.budgetMs==global.budgetMs);
        CHECK(stat.load==stat.peak);
        CHECK(stat.late==uint64_t(stat.lastMs>stat.budgetMs));
        cost+=stat.lastMs;
        memory+=stat.bufferBytes;
    }
    CHECK(cost<=global.lastMs+1.e-5f);
    CHECK(measured==memory+2*64*sizeof(float));
    CHECK(engine.performance().bufferBytes==measured);
    CHECK(engine.meter("master")>0);
}

TEST_CASE("Performance rolling history survives rack edits and resets only held data","[performance21]") {
    Engine engine;
    engine.prepare(48000,64);
    auto project=performanceSession();
    engine.setProject(project);
    engine.process(nullptr,nullptr,1);
    const auto first=engine.performance();
    CHECK(first.late==uint64_t(first.lastMs>first.budgetMs));
    engine.process(nullptr,nullptr,480);
    const auto second=engine.performance();
    const float raw=second.lastMs*100/second.budgetMs;
    const float expected=first.load+(raw-first.load)*(-std::expm1(-10.f/350.f));
    CHECK(std::abs(second.load-expected)<1.e-4f);
    CHECK(second.peak==std::max(first.load,raw));
    CHECK(second.late==first.late+uint64_t(second.lastMs>second.budgetMs));
    DeviceState delay;delay.type="delay";delay.id="echo";
    project->tracks[0].devices.push_back(delay);
    engine.publishRack();
    REQUIRE(engine.device("echo"));
    CHECK(engine.performance().bufferBytes==second.bufferBytes+engine.device("echo")->workingBytes());
    CHECK(engine.performance("input").callbacks==2);
    CHECK(engine.performance().peak==second.peak);
    engine.resetPerformance();
    CHECK(engine.performance().load==second.load);
    for(auto id:{"","input","band","aux","master"}) {
        auto stat=engine.performance(id);
        CHECK(stat.peak==0);
        CHECK(stat.late==0);
        CHECK(stat.callbacks==2);
    }
    engine.process(nullptr,nullptr,0);
    CHECK(engine.performance().callbacks==2);
    engine.process(nullptr,nullptr,300);
    auto fresh=engine.performance();
    CHECK(fresh.callbacks==3);
    CHECK(fresh.peak==fresh.lastMs*100/fresh.budgetMs);
    engine.prepare(48000,512);
    CHECK(engine.performance().bufferBytes>fresh.bufferBytes);
    engine.setProject(std::make_shared<Project>(Project::makeEmpty()));
    CHECK(engine.performance().callbacks==0);
    CHECK(engine.cpuLoad()==0);
}

TEST_CASE("Offline analysis is excluded from the callback monitor","[performance21]") {
    Engine engine;engine.prepare(48000,128);engine.setProject(performanceSession());
    engine.process(nullptr,nullptr,128);
    auto ghost=engine.analysisRenderer(nullptr);
    REQUIRE(ghost);
    ghost->process(nullptr,nullptr,512);
    CHECK(ghost->performance().callbacks==0);
    CHECK(ghost->performance("input").callbacks==0);
    CHECK(ghost->performance().bufferBytes==0);
    CHECK(ghost->cpuLoad()==0);
    CHECK(engine.performance().callbacks==1);
}

TEST_CASE("Reading and resetting performance during playback keeps coherent snapshots","[performance21]") {
    Engine engine;engine.prepare(48000,64);engine.setProject(performanceSession());
    std::atomic<bool> done=false;
    std::thread audio([&]{
        for(int i=0;i<300;++i) engine.process(nullptr,nullptr,i%2?64:32);
        done.store(true);
    });
    bool consistent=true;
    uint64_t prior=0;
    do {
        const auto stats=engine.performance();
        consistent&=stats.callbacks>=prior && stats.late<=stats.callbacks && std::isfinite(stats.load);
        if(stats.callbacks) {
            const auto frames=(stats.callbacks%2)?32:64;
            consistent&=std::abs(stats.budgetMs-frames/48.f)<1.e-5f;
        }
        prior=stats.callbacks;
        engine.resetPerformance();
    } while(!done.load());
    audio.join();
    CHECK(consistent);
    CHECK(engine.performance().callbacks==300);
}
