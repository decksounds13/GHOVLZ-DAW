#include "ui/MidiLibrary.h"
#include <nlohmann/json.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>

using namespace ghovlz;
namespace {
namespace fs=std::filesystem;
using Json=nlohmann::json;
std::string u8(const fs::path& path) {
    auto bytes=path.u8string();
    return {reinterpret_cast<const char*>(bytes.data()),bytes.size()};
}

struct LibraryTree {
    fs::path root=fs::temp_directory_path()/("ghovlz-midi-index-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    LibraryTree() {
        if(!fs::create_directory(root)) throw std::runtime_error("Cannot create MIDI test folder");
    }
    ~LibraryTree() {
        std::error_code ec;fs::remove_all(root,ec);
    }
    fs::path write(const fs::path& name) {
        auto path=root/name;
        fs::create_directories(path.parent_path());
        std::ofstream(path)<<"fixture";
        return path;
    }
};
}

TEST_CASE("MIDI saves and drops remain searchable, ordered and starred on restart","[mididrop21]") {
    LibraryTree files;
    MidiLibrary library;
    auto bass=files.write(u8"Player One/東京 Bass.MiDi");
    auto drums=files.write("Kit/kick.MID");
    library.remember(u8(bass));
    REQUIRE(library.files.size()==1);
    library.files[0].favorite=true;
    library.remember(u8(drums));
    library.remember(u8(files.write("Kit/ignore.mid.wav")));
    REQUIRE(library.files.size()==2);
    CHECK(library.files[0].name=="kick");
    CHECK(library.search("  bAsS   PLAYER\t",false)==std::vector<int>{1});
    CHECK(library.search(u8(fs::path(u8"東京")),true)==std::vector<int>{1});
    CHECK(library.search("player kick",false).empty());
    library.remember(u8(bass.parent_path()/"."/bass.filename()));
    REQUIRE(library.files.size()==2);
    CHECK(library.files[0].favorite);
    auto saved=Json::parse(library.save().dump());
    fs::remove(bass);
    MidiLibrary next;
    next.load(saved);
    REQUIRE(next.files.size()==2); // Startup never probes files.
    CHECK(next.search("",true)==std::vector<int>{0});
    next.refresh();
    REQUIRE(next.files.size()==1);
    CHECK(next.files.front().name=="kick");
}

TEST_CASE("Folder refresh deduplicates nested roots and skips links, deep trees and non-MIDI files","[mididrop21]") {
    LibraryTree files;
    auto root=files.root/"patterns";
    auto snare=files.write("patterns/rock/Snare.mid");
    files.write("patterns/rock/room.wav");
    files.write("patterns/one/two/three/four/five/six/seven/eight/deep.mid");
    auto other=files.write("outside/bass.mid");
    std::error_code ec;
    fs::create_directory_symlink(other.parent_path(),root/"skip",ec);
    fs::create_symlink(other,root/"skip.mid",ec);
    MidiLibrary library;
    library.addFolder(u8(root));
    library.addFolder(u8(root/"rock"));
    library.addFolder(u8(root/"."));
    REQUIRE(library.files.size()==1);
    CHECK(library.files[0].name=="Snare");
    library.files[0].favorite=true;
    auto cached=library.save();
    CHECK(cached["folders"].size()==2);
    files.write("patterns/rock/beat.Midi");
    MidiLibrary next;next.load(cached);
    CHECK(next.files.size()==1);
    next.refresh();
    REQUIRE(next.files.size()==2);
    CHECK(next.search("rock snare",true)==std::vector<int>{0});
    next.remember(u8(snare));
    next.refresh();
    REQUIRE(next.files.size()==2);
    CHECK(next.files[0].favorite);
    fs::remove(snare);
    next.refresh();
    REQUIRE(next.files.size()==1);
    CHECK(next.files[0].name=="beat");
}

TEST_CASE("Library ignores malformed local preferences without walking user folders","[mididrop21]") {
    MidiLibrary library;
    LibraryTree files;
    auto path=u8(files.root/"restore.mid");
    Json row={{"path",path},{"manual",true},{"favorite",true}};
    Json bad={{"version",1},{"folders",Json::array({nullptr,4,"relative"})},
              {"files",Json::array({nullptr,4,Json{{"path",false}},Json{{"path","a.mid"}},row,row})}};
    library.load(bad);
    REQUIRE(library.files.size()==1);
    CHECK(library.search("restore",true)==std::vector<int>{0});
    library.load(nullptr);
    CHECK(library.files.empty());
    bad["version"]=2;library.load(bad);
    CHECK(library.files.empty());
}
