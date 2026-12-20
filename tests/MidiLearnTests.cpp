#include "midi/MidiCCQueue.h"
#include "model/Project.h"
#include "core/RtGuard.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace ghovlz;

TEST_CASE("MIDI CC queue preserves taps and rejects non-assignable input", "[midi]") {
    MidiCCQueue q;
    MidiCC m{};
    for (int status : {0x80, 0x90, 0xa0, 0xc0, 0xe0, 0xf0}) CHECK_FALSE(q.push(status,7,96));
    CHECK_FALSE(q.push(0xb0,120,0));
    CHECK_FALSE(q.push(0xbf,127,0));
    CHECK_FALSE(q.push(0xb0,7,128));
    REQUIRE_FALSE(q.pop(m));
    q.push(0xbf,119,127);
    q.push(0xbf,119,0);
    REQUIRE(q.pop(m));
    CHECK(m.channel == 15);
    CHECK(m.cc == 119);
    CHECK(m.value == 127);
    REQUIRE(q.pop(m));
    CHECK(m.value == 0);
    CHECK_FALSE(q.pop(m));
}

TEST_CASE("A stalled UI gets every controller's last position without callback allocations", "[midi]") {
    MidiCCQueue q;
    auto before = rtGuardHits().load();
    {
        RtScope scope;
        for (int n=0; n<100; ++n)
            for (int ch=0; ch<16; ++ch)
                for (int cc=0; cc<120; ++cc) q.push(0xb0+ch,cc,n);
    }
    CHECK(rtGuardHits().load() == before);
    std::array<int,16*120> result{};
    MidiCC m{};
    int count = 0;
    while (q.pop(m)) {
        result.at(m.channel*120+m.cc) = m.value;
        ++count;
    }
    CHECK(count <= 512 + 16*120);
    for (auto v : result) REQUIRE(v == 99);
    q.push(0xb1,0,1);
    q.reset();
    CHECK_FALSE(q.pop(m));
}

TEST_CASE("MIDI CC survives concurrent reads and repeated ring wrap", "[midi]") {
    MidiCCQueue q;
    std::atomic<bool> done{false};
    std::thread writer([&] {
        for (int i=0; i<100000; ++i) q.push(0xb6,91,i%128);
        done.store(true);
    });
    MidiCC m{};
    int last = -1;
    bool valid = true;
    auto read = [&] {
        if (!q.pop(m)) return false;
        valid &= m.channel==6 && m.cc==91 && m.value>=0 && m.value<128;
        last = m.value;
        return true;
    };
    while (!done.load()) read();
    writer.join();
    while (read()) {}
    REQUIRE(valid);
    REQUIRE(last == 99999%128);
}

TEST_CASE("MIDI project bindings are unique, validated and optional", "[midi]") {
    namespace fs = std::filesystem;
    using Json = nlohmann::json;
    const auto folder = fs::temp_directory_path()/("ghovlz-midi-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto file = folder/"project.json";
    auto p = Project::makeEmpty();
    DeviceState d;
    d.id="amp"; d.type="utility";
    p.master.devices.push_back(d);
    REQUIRE(p.bindMidi(2,7,"track:master:gain"));
    REQUIRE_FALSE(p.bindMidi(2,7,"track:master:gain"));
    REQUIRE(p.bindMidi(2,7,"track:master:pan"));
    REQUIRE(p.bindMidi(3,7,"track:master:pan"));
    REQUIRE(p.bindMidi(2,7,"device:amp:width"));
    CHECK_FALSE(p.bindMidi(16,7,"track:master:gain"));
    CHECK_FALSE(p.bindMidi(2,120,"track:master:gain"));
    CHECK_FALSE(p.bindMidi(2,7,"device:amp:invalid"));
    CHECK_FALSE(p.bindMidi(2,7,"track:absent:gain"));
    REQUIRE(p.midiBindings.size()==2);
    REQUIRE(p.saveToFolder(folder.string()));
    Json data;
    { std::ifstream in(file); in >> data; }
    auto& list=data.at("midiBindings");
    list.push_back({{"channel",3},{"cc",7},{"id","track:master:gain"}});
    list.push_back({{"channel",4},{"cc",8},{"id","device:amp:width"}});
    list.push_back({{"channel",5.0},{"cc",9},{"id","device:amp:@input"}});
    list.push_back({{"channel",4294967296ULL},{"cc",9},{"id","device:amp:@output"}});
    list.push_back({{"channel",1},{"cc",10},{"id",false}});
    list.push_back(nullptr);
    { std::ofstream out(file); out << data; }
    Project restored;
    REQUIRE(restored.loadFromFolder(folder.string()));
    REQUIRE(restored.midiBindings == p.midiBindings);
    CHECK(restored.unbindMidi(restored.midiBindings[0].id));
    CHECK(restored.midiBindings.size()==1);
    data.erase("midiBindings");
    { std::ofstream out(file); out << data; }
    REQUIRE(restored.loadFromFolder(folder.string()));
    REQUIRE(restored.midiBindings.empty());
    fs::remove_all(folder);
}
