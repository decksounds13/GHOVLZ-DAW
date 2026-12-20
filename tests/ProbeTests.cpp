#include "host/PluginHost.h"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <thread>

using namespace ghovlz;
namespace {
namespace fs=std::filesystem;

std::string bytes(const fs::path& file) {
    auto u8=file.u8string();
    return {u8.begin(),u8.end()};
}

struct ProbeFiles {
    fs::path root=fs::temp_directory_path()/("gh-probe-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()))/u8"Cr\u00e8me \u97f3";
    ProbeFiles() { fs::create_directories(root); }
    ~ProbeFiles() {
        std::error_code ec;
        fs::remove_all(root.parent_path(),ec);
    }
    void configure(PluginHost& host) const {
        host.setScannerExecutable(GHOVLZ_TEST_SCANNER);
        host.setBlacklistFile(bytes(root/"blocked.txt"));
    }
    std::string copyBundle(const char* source) const {
        const auto original=fs::u8path(source);
        const auto package=root/original.filename();
        fs::copy(original,package,fs::copy_options::recursive|fs::copy_options::copy_symlinks);
        return bytes(package);
    }
};
}

TEST_CASE("VST3 probe returns first-loadable class metadata through a Unicode path","[vst3][probe]") {
    ProbeFiles files;
    PluginHost host;
    files.configure(host);
    const auto path=files.copyBundle(GHOVLZ_TEST_GAIN);
    PluginInfo info;
    std::string error;
    const bool success=host.probe(path,info,error);
    INFO(error);
    REQUIRE(success);
    REQUIRE(error.empty());
    REQUIRE(info.name=="GHOVLZ Test Gain");
    REQUIRE(info.vendor=="Decksounds");
    REQUIRE(info.category=="Fx");
    REQUIRE(host.lastName().empty());
    REQUIRE(host.scan(path,error));
    REQUIRE(host.lastName()==info.name);
    auto plugin=host.instantiate(path,error);
    INFO(error);
    REQUIRE(plugin);
    REQUIRE(plugin->name==info.name);
    REQUIRE(host.blockedPaths().empty());
}

TEST_CASE("Concurrent crash probes share and release an existing block list","[vst3][probe]") {
    ProbeFiles files;
    PluginHost foreground,background;
    files.configure(foreground);
    files.configure(background);
    const auto crash=files.copyBundle(GHOVLZ_TEST_CRASH);
    std::string error;
    REQUIRE(foreground.scan(GHOVLZ_TEST_GAIN,error));
    const auto last=foreground.lastName();
    bool result=true;
    std::thread worker([&] {
        PluginInfo info;
        std::string reason;
        result=background.probe(crash,info,reason);
    });
    PluginInfo failed{"old","old","old"};
    const bool ok=foreground.probe(crash,failed,error);
    worker.join();
    REQUIRE_FALSE(ok);
    REQUIRE_FALSE(result);
    REQUIRE(failed.name.empty());
    REQUIRE(failed.vendor.empty());
    REQUIRE(failed.category.empty());
    REQUIRE(foreground.lastName()==last);
    REQUIRE(foreground.blockedPaths()==std::vector<std::string>{crash});
    REQUIRE(background.isBlacklisted(crash));
    REQUIRE_FALSE(foreground.probe(crash,failed,error));
    REQUIRE(error=="blacklisted");
    REQUIRE(background.unblock(crash));
    REQUIRE(foreground.blockedPaths().empty());
}

TEST_CASE("A cancelled probe or missing helper never blocks a plug-in, a timeout can be retried","[vst3][probe]") {
    ProbeFiles files;
    PluginHost host;
    files.configure(host);
    std::string error;
    PluginInfo info;
    std::atomic<bool> cancel{true};
    REQUIRE_FALSE(host.probe(GHOVLZ_TEST_GAIN,info,error,cancel));
    REQUIRE(error=="cancelled");
    REQUIRE(host.blockedPaths().empty());
    host.setScannerExecutable(bytes(files.root/"missing-scanner"));
    REQUIRE_FALSE(host.probe(GHOVLZ_TEST_GAIN,info,error));
    REQUIRE(host.blockedPaths().empty());
    files.configure(host);
    cancel.store(false);
    // Force expiration on launch without introducing a slow/hanging plug-in.
    REQUIRE_FALSE(host.probe(GHOVLZ_TEST_GAIN,info,error,cancel,0));
    REQUIRE(error=="scanner timed out");
    REQUIRE(host.isBlacklisted(GHOVLZ_TEST_GAIN));
    REQUIRE(host.unblock(GHOVLZ_TEST_GAIN));
    REQUIRE(host.probe(GHOVLZ_TEST_GAIN,info,error,cancel));
    REQUIRE(error.empty());
}
