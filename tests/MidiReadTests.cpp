#include "model/MidiRead.h"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>

using namespace ghovlz;

namespace {
using Bytes=std::vector<uint8_t>;
struct TempMidi {
    std::filesystem::path path=std::filesystem::temp_directory_path()/
        ("ghovlz-midi-drop-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".mid");
    std::string name() const {
        auto s=path.u8string();return {s.begin(),s.end()};
    }
    bool read(const Bytes& bytes,MidiFileData& out,std::string& error) {
        std::ofstream file(path,std::ios::binary|std::ios::trunc);
        file.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
        file.close();
        REQUIRE(file.good());
        return readMidiFile(name(),out,error);
    }
    ~TempMidi() {std::error_code ec;std::filesystem::remove(path,ec);}
};
Bytes smf(Bytes track) {
    REQUIRE(track.size()<=255);
    Bytes bytes{'M','T','h','d',0,0,0,6,0,0,0,1,0,96,'M','T','r','k',0,0,0,uint8_t(track.size())};
    bytes.insert(bytes.end(),track.begin(),track.end());
    return bytes;
}
}

TEST_CASE("MIDI import round-trips channel parts, rests, tail, dynamics and names","[mididrop21]") {
    TempMidi temp;
    const std::vector<MidiPart> parts{
        {"Keys",0,{{1.25,.5,67,89/127.f},{1.25,.5,60,1}}},
        {"Kit",9,{{0,.25,36,1},{3,.25,38,73/127.f}}},
        {"Counter",0,{{1,2,72,.5f}}}
    };
    std::string error;
    REQUIRE(writeMidiFile(temp.name(),133,parts,error,12,3,4));
    MidiFileData out;
    REQUIRE(readMidiFile(temp.name(),out,error));
    CHECK(error.empty());
    CHECK(out.lengthQ==12);
    REQUIRE(out.parts.size()==3);
    CHECK(out.parts[0].name=="Keys");
    CHECK(out.parts[2].name=="Counter");
    CHECK(out.parts[1].channel==9);
    CHECK(out.parts[2].channel==0);
    REQUIRE(out.parts[0].notes.size()==2);
    CHECK(out.parts[0].notes[1].startQ==1.25);
    CHECK(out.parts[0].notes[1].lengthQ==.5);
    CHECK(out.parts[0].notes[1].velocity==89/127.f);
    CHECK(out.parts[1].notes.at(1).pitch==38);
}

TEST_CASE("Type zero strips unrelated events, splits channels and honors running status","[mididrop21]") {
    TempMidi temp;
    MidiFileData out;std::string error;
    auto file=smf({0,255,3,3,'T',0xc3,0xa9,
                   0,0xc2,42,0,43,0,0xd2,61,0,0xb2,7,100,
                   0,0xf0,3,1,2,0xf7,0,0xf7,1,0x01,
                   0x81,0x40,0x92,60,100,0,64,92,48,60,0,48,64,0,
                   0,0x99,36,127,24,0x89,36,60,72,255,47,0});
    REQUIRE(temp.read(file,out,error));
    REQUIRE(out.parts.size()==2);
    CHECK(out.lengthQ==4);
    CHECK(out.parts[0].channel==2);
    CHECK(out.parts[1].channel==9);
    CHECK(out.parts[1].name=="T\xc3\xa9");
    REQUIRE(out.parts[0].notes.size()==2);
    CHECK(out.parts[0].notes[0].startQ==2);
    CHECK(out.parts[0].notes[0].lengthQ==.5);
    CHECK(out.parts[0].notes[1].lengthQ==1);
    CHECK(out.parts[1].notes.at(0).lengthQ==.25);
}

TEST_CASE("The next same-key onset and EOT close held notes","[mididrop21]") {
    TempMidi temp;MidiFileData out;std::string error;
    REQUIRE(temp.read(smf({0,255,3,1,0xff, 0,0x9f,64,80, 0,64,105, 24,64,95, 72,255,47,0}),out,error));
    REQUIRE(out.parts.size()==1);
    CHECK(out.parts[0].channel==15);
    CHECK(out.parts[0].name=="?");
    REQUIRE(out.parts[0].notes.size()==2);
    CHECK(out.parts[0].notes[0].velocity==105/127.f);
    CHECK(out.parts[0].notes[0].lengthQ==.25);
    CHECK(out.parts[0].notes[1].lengthQ==.75);
}

TEST_CASE("Malformed MIDI input never replaces an existing import result","[mididrop21]") {
    TempMidi temp;
    MidiFileData out{{{"Before",3,{}}},8};std::string error;
    auto reject=[&](const Bytes& file) {
        CHECK_FALSE(temp.read(file,out,error));
        CHECK_FALSE(error.empty());
        REQUIRE(out.parts.size()==1);
        CHECK(out.parts.front().name=="Before");
        CHECK(out.lengthQ==8);
    };
    auto valid=smf({0,0x90,64,110,96,0x80,64,0,0,255,47,0});
    auto bad=valid;
    bad[9]=2;reject(bad);
    bad=valid;bad[11]=2;reject(bad);
    bad=valid;bad[12]=0x80;reject(bad);
    bad=valid;bad[13]=0;reject(bad);
    bad=valid;bad[18]=0xff;reject(bad);
    bad=valid;bad.pop_back();reject(bad);
    reject(smf({0,255,47,0}));
    reject(smf({0,0x90,64,110,96,0x80,64,0}));
    reject(smf({0,64,110,96,64,0,0,255,47,0}));
    reject(smf({0,0x90,128,1,96,255,47,0}));
    reject(smf({0,0x90,64,110,0,255,3,0,96,64,0,0,255,47,0}));
    reject(smf({0,0x90,64,110,0,255,3,120,96,255,47,0}));
    reject(smf({0,0x90,64,110,96,255,47,1,0}));
    reject(smf({0,0x90,64,110,96,255,47,0,0}));
    reject(smf({0xff,0xff,0xff,0xff,0,0x90,64,110,96,255,47,0}));
    reject(smf({0xff,0xff,0xff,0x7f,0x90,64,110,96,255,47,0}));
}
