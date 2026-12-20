#include "host/PluginCatalog.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace ghovlz;
namespace {
namespace fs=std::filesystem;
std::string pathText(const fs::path& p) {
    const auto text=p.u8string();
    return {text.begin(),text.end()};
}

// These tests never enumerate the host machine's plug-in folders. The only
// modules exposed to the scanner are private copies of our own fixtures.
struct CatalogFiles {
    fs::path root=fs::temp_directory_path()/("ghovlz-catalog-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path folder=root/fs::u8path("Test Synths \xc3\xa9"), config=root/"prefs", blocked=root/"blocked.txt";
    CatalogFiles() {fs::create_directories(folder);}
    ~CatalogFiles() {std::error_code ec;fs::remove_all(root,ec);}
    fs::path copy(fs::path source) {
        auto dest=folder/source.filename();
        fs::copy(source,dest,fs::copy_options::recursive);
        return dest;
    }
    PluginCatalog catalog() const {
        return PluginCatalog(pathText(config),GHOVLZ_TEST_SCANNER,pathText(blocked),false);
    }
};
std::shared_ptr<const PluginCatalogState> done(PluginCatalog& catalog) {
    const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(35);
    auto view=catalog.snapshot();
    while(view->scanning && std::chrono::steady_clock::now()<limit) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        view=catalog.snapshot();
    }
    INFO(view->status<<" "<<view->current);
    REQUIRE_FALSE(view->scanning);
    return view;
}
}

TEST_CASE("Plug-in folders require first-launch consent and persist independently of scanning","[catalog]") {
    CatalogFiles f;
    f.copy(GHOVLZ_TEST_GAIN);
    {
        auto catalog=f.catalog();
        REQUIRE_FALSE(catalog.snapshot()->configured);
        REQUIRE(catalog.snapshot()->defaults.empty());
        catalog.addFolder(pathText(f.folder));
        catalog.addFolder(pathText(f.folder/""));
        catalog.setIncludeDefaults(false);
        CHECK(catalog.snapshot()->folders.size()==1);
        CHECK_FALSE(catalog.snapshot()->scanning);
        catalog.scan(true);
        CHECK_FALSE(catalog.snapshot()->scanning);
        CHECK(catalog.snapshot()->entries.empty());
        catalog.configure(false);
        REQUIRE(catalog.snapshot()->configured);
        CHECK_FALSE(catalog.snapshot()->autoScan);
        CHECK(catalog.snapshot()->entries.empty());
    }
    {
        auto catalog=f.catalog();
        auto s=catalog.snapshot();
        REQUIRE(s->configured);
        REQUIRE_FALSE(s->includeDefaults);
        CHECK_FALSE(s->autoScan);
        REQUIRE(s->folders.size()==1);
        REQUIRE(s->entries.empty());
        catalog.scan();
        auto result=done(catalog);
        REQUIRE(result->entries.size()==1);
        REQUIRE_FALSE(result->entries.front().blocked);
        CHECK(result->entries.front().name.find("Gain")!=std::string::npos);
        catalog.favorite(result->entries.front().path);
        CHECK_FALSE(result->entries.front().favorite);
        CHECK(catalog.snapshot()->entries.front().favorite);
    }
    {
        auto catalog=f.catalog();
        REQUIRE(catalog.snapshot()->entries.size()==1);
        REQUIRE(catalog.snapshot()->entries.front().favorite);
        catalog.scan();
        CHECK(done(catalog)->status.find("0 probed")!=std::string::npos);
        catalog.removeFolder(pathText(f.folder));
        CHECK(done(catalog)->entries.empty());
        catalog.addFolder(pathText(f.folder));
        auto result=done(catalog);
        REQUIRE(result->entries.size()==1);
        CHECK(result->entries.front().favorite);
    }
}

TEST_CASE("Catalog ignores links, can cancel, and tolerates damaged cache files","[catalog]") {
    CatalogFiles f;
    auto other=f.root/"separate";
    fs::create_directory(other);
    auto package=fs::path(GHOVLZ_TEST_GAIN);
    fs::copy(package,other/package.filename(),fs::copy_options::recursive);
    std::error_code ec;
    fs::create_directory_symlink(other,f.folder/"linked",ec); // Windows may disallow symlinks.
    fs::create_directories(f.config);
    {std::ofstream out(f.config/"plugin-folders.json");out<<"{";}
    {std::ofstream out(f.config/"plugin-catalog.json");out<<"[]";}
    auto catalog=f.catalog();
    REQUIRE_FALSE(catalog.snapshot()->configured);
    catalog.addFolder(pathText(f.folder));
    catalog.addFolder(pathText(f.root/"absent"));
    catalog.configure(true);
    catalog.cancel();
    CHECK(done(catalog)->entries.empty());
    catalog.scan();
    auto result=done(catalog);
    CHECK(result->total==0);
    CHECK(result->entries.empty());
}

TEST_CASE("Catalog fingerprints nested VST3 binaries and prunes removed bundles","[catalog]") {
    CatalogFiles f;
    const auto bundle=f.copy(GHOVLZ_TEST_GAIN);
    auto catalog=f.catalog();
    catalog.addFolder(pathText(f.folder));
    catalog.addFolder(pathText(bundle));
    catalog.configure(true);
    auto result=done(catalog);
    REQUIRE(result->entries.size()==1);
    REQUIRE(result->total==1);
    CHECK(result->completed==1);
    CHECK(result->status.find("1 probed")!=std::string::npos);
    catalog.scan();
    CHECK(done(catalog)->status.find("0 probed")!=std::string::npos);
    int binaries=0;
    for(const auto& file:fs::recursive_directory_iterator(bundle)) {
        if(!file.is_regular_file()) continue;
        auto ext=file.path().extension();
        if(ext!=".vst3" && ext!=".so" && file.path().parent_path().filename()!="MacOS") continue;
        fs::last_write_time(file.path(),fs::last_write_time(file.path())-std::chrono::seconds(10));
        ++binaries;
    }
    REQUIRE(binaries>0);
    catalog.scan();
    CHECK(done(catalog)->status.find("1 probed")!=std::string::npos);
    catalog.scan(true);
    CHECK(done(catalog)->status.find("1 probed")!=std::string::npos);
    fs::remove_all(bundle);
    catalog.scan();
    CHECK(done(catalog)->entries.empty());
}

TEST_CASE("Catalog isolates crashing probes and supports explicit retry for missing entries","[catalog]") {
    CatalogFiles f;
    const auto bundle=f.copy(GHOVLZ_TEST_CRASH);
    auto catalog=f.catalog();
    catalog.addFolder(pathText(f.folder));
    catalog.configure(true);
    auto failed=done(catalog);
    REQUIRE(failed->entries.size()==1);
    REQUIRE(failed->entries.front().blocked);
    REQUIRE_FALSE(failed->entries.front().error.empty());
    catalog.scan(true);
    CHECK(done(catalog)->status.find("0 probed")!=std::string::npos);
    fs::remove_all(bundle);
    catalog.scan();
    auto missing=done(catalog);
    REQUIRE(missing->entries.size()==1);
    REQUIRE(missing->entries.front().blocked);
    catalog.retry(missing->entries.front().path);
    CHECK(done(catalog)->entries.empty());
}

#if defined(GHOVLZ_TEST_VST2) && defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__))
TEST_CASE("Custom VST2 folders cache unrelated DLLs and do not descend into VST3 bundles","[catalog]") {
    CatalogFiles f;
    f.copy(GHOVLZ_TEST_VST2);
    const auto bundle=f.copy(GHOVLZ_TEST_GAIN);
    fs::copy_file(GHOVLZ_TEST_VST2,bundle/"dependency.dll");
    {std::ofstream out(f.folder/"Unrelated.DLL",std::ios::binary);out<<"not a PE file";}
    auto catalog=f.catalog();
    catalog.addFolder(pathText(f.folder));
    catalog.configure(true);
    auto s=done(catalog);
    REQUIRE(s->total==3);
    REQUIRE(s->entries.size()==2);
    REQUIRE_FALSE(s->entries[0].blocked);
    REQUIRE_FALSE(s->entries[1].blocked);
    catalog.scan();
    CHECK(done(catalog)->status.find("0 probed")!=std::string::npos);
}
#endif
