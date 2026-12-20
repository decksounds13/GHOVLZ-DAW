#include "model/MidiFile.h"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>

using namespace ghovlz;
namespace {
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
struct MidiTestFile {
    fs::path dir = fs::temp_directory_path() /
        ("ghovlz-midi-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path path = dir / u8"mix-\u00e9.mid";
    std::string filename, error;
    MidiTestFile() {
        REQUIRE(fs::create_directory(dir));
        const auto name = path.u8string();
        filename.assign(name.begin(), name.end());
    }
    ~MidiTestFile() {
        std::error_code ec;
        fs::remove(path, ec);
        fs::remove(dir, ec);
    }
    Bytes read() const {
        std::ifstream in(path, std::ios::binary);
        return Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
};
} // namespace

TEST_CASE("SMF type 1 carries tempo, kit pitches, channels and track-relative timing", "[midi-file][transcribe]") {
    MidiTestFile f;
    const std::vector<MidiPart> parts{
        {"Kit", 9, {{1,.25,26,.5f}, {0,.5,24,1.f}}},
        {"Bass", 0, {{1,.25,40,.25f}}}
    };
    f.error = "stale message";
    REQUIRE(writeMidiFile(f.filename, 120., parts, f.error));
    CHECK(f.error.empty());
    const Bytes expected{
        'M','T','h','d', 0,0,0,6, 0,1, 0,3, 3,0xc0,
        'M','T','r','k', 0,0,0,11,
        0,0xff,0x51,3, 7,0xa1,0x20, 0,0xff,0x2f,0,
        'M','T','r','k', 0,0,0,30,
        0,0xff,3,3, 'K','i','t',
        0,0x99,24,127, 0x83,0x60,0x89,24,0,
        0x83,0x60,0x99,26,64, 0x81,0x70,0x89,26,0,
        0,0xff,0x2f,0,
        'M','T','r','k', 0,0,0,22,
        0,0xff,3,4, 'B','a','s','s',
        0x87,0x40,0x90,40,32, 0x81,0x70,0x80,40,0,
        0,0xff,0x2f,0
    };
    CHECK(f.read() == expected);
}

TEST_CASE("MIDI retriggers release first and short hits keep a playable gate", "[midi-file][transcribe]") {
    MidiTestFile f;
    const MidiPart kit{"D", 9, {{20,1,24,1.f}, {20,.1,24,.5f}, {20.5,.00001,24,.001f}}};
    REQUIRE(writeMidiFile(f.filename, 150., {kit}, f.error));
    const auto file = f.read();
    const Bytes tail{
        0x81,0x96,0,0x99,24,127, 0x83,0x60,0x89,24,0,
        0,0x99,24,1, 1,0x89,24,0, 0,0xff,0x2f,0
    };
    REQUIRE(file.size() >= tail.size());
    CHECK(Bytes(file.end() - tail.size(), file.end()) == tail);
}

TEST_CASE("MIDI export refuses invalid data and preserves the previous file", "[midi-file][transcribe]") {
    MidiTestFile f;
    MidiPart part{"Lead", 1, {{0,1,72,.8f}}};
    REQUIRE(writeMidiFile(f.filename, 120., {part}, f.error));
    const auto saved = f.read();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (double bpm : {0., nan, 1.}) CHECK_FALSE(writeMidiFile(f.filename, bpm, {part}, f.error));
    for (Note bad : std::vector<Note>{{nan,1}, {2,nan}, {-1,1}, {0,0}, {0,1,128}, {1e10,1}}) {
        auto invalid = part;
        invalid.notes.push_back(bad);
        CHECK_FALSE(writeMidiFile(f.filename, 120., {part,invalid}, f.error));
        CHECK_FALSE(f.error.empty());
    }
    part.channel = 16;
    CHECK_FALSE(writeMidiFile(f.filename, 120., {part}, f.error));
    CHECK(f.read() == saved);
    part.channel = 2;
    REQUIRE(writeMidiFile(f.filename, 140., {part}, f.error));
    CHECK(f.read() != saved);
    CHECK(std::distance(fs::directory_iterator(f.dir), fs::directory_iterator{}) == 1);
}
