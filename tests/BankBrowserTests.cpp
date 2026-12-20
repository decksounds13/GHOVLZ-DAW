#include "ui/Paint.h"
#include "host/PluginHost.h"
#include "dsp/Chains.h"
#include "dsp/Devices.h"
#include "dsp/PresetFile.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <thread>
using namespace ghovlz;

#include "ui/PluginPatch.h"
#include <filesystem>

namespace {
using A=Action;
using Bank=PreviewBank;
namespace fs=std::filesystem;
std::string pathString(const fs::path& f) {
    auto u=f.u8string();
    return {u.begin(),u.end()};
}
struct BankDesk {
    Engine engine;
    std::shared_ptr<PluginHost> host=std::make_shared<PluginHost>();
    std::unique_ptr<Canvas> canvas;
    Studio s;
    fs::path root;
    Engine& setup() {
        auto project=std::make_shared<Project>(Project::makeEmpty());
        Track t;t.id="original";t.name="Original";t.type=TrackType::Midi;t.output="master";
        project->tracks.push_back(t);
        t.id="second";t.name="Second";project->tracks.push_back(t);
        host->setScannerExecutable(GHOVLZ_TEST_SCANNER);
        engine.setPluginHost(host);
        engine.setProject(project);engine.prepare(48000,256);
        return engine;
    }
    explicit BankDesk(int width=1440):canvas(makeSoftwareCanvas(width,width==960?620:900)),s(setup()) {
        s.select(0);
        s.browserWidth=width==960?178:275;
        s.scope.visible=width==960;
        root=fs::temp_directory_path()/("ghovlz-bank-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(root);
        s.bank.scanner=GHOVLZ_TEST_SCANNER;
        s.bank.read(pathString(root/"library.json"));
        auto plugins=std::make_shared<PluginCatalogState>();
        plugins->entries.push_back({GHOVLZ_TEST_GAIN,"Test Gain","GHOVLZ","Fx"});
        plugins->entries.push_back({GHOVLZ_TEST_CRASH,"Blocked","GHOVLZ","Fx","",false,true});
        s.plugins=plugins;
        s.run(A::LibraryFilter,3);
    }
    ~BankDesk() {
        std::error_code ec;
        fs::remove_all(root,ec);
    }
    void wait() {
        for(int i=0;i<10000 && (s.bank.pending || s.audition.pending || s.bank.insertion.valid());++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            s.pollLibraryAudition();
        }
        INFO(s.status);
        REQUIRE_FALSE(s.bank.pending);
        REQUIRE_FALSE(s.audition.pending);
        REQUIRE_FALSE(s.bank.insertion.valid());
    }
    void paint(){paintFrame(*canvas,Frame{&s});}
    Rect cell(A action,int r=-99) {
        const auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& t){
            return t.action==action && (r==-99 || t.row==r);
        });
        INFO("Missing action "<<int(action)<<" row "<<r<<" status "<<s.status);
        REQUIRE(it!=s.targets.end());
        const auto b=it->box;
        const auto hit=s.hit(b.x+b.w*.5f,b.y+b.h*.5f);
        REQUIRE(hit.action==action);REQUIRE(hit.row==it->row);
        return b;
    }
    void click(A action,int r=-99,bool twice=false) {
        paint();
        const auto b=cell(action,r);
        s.press(b.x+b.w*.5f,b.y+b.h*.5f,twice);
        s.release();
        wait();
    }
    void playing() {
        INFO(s.status);
        REQUIRE(s.audition.playing);
        REQUIRE(s.e.previewProgress()>=0);
        CHECK(s.past.empty());
        CHECK(s.track(0)->devices.empty());
    }
};

TEST_CASE("User presets, ARC patches and saved chains share folders and keep tags across restarts","[bank29]") {
    BankDesk d(960);
    auto& s=d.s;
    std::string error;
    auto device=createDevice("utility");
    REQUIRE(savePresetFile(d.root/"Glass.ghpreset.json",*device,error));
    auto arc=createDevice("arc");
    REQUIRE(savePresetFile(d.root/"ARC.ghpreset.json",*arc,error));
    std::ifstream in(d.root/"ARC.ghpreset.json");
    std::string text((std::istreambuf_iterator<char>(in)),{});
    const auto where=text.find("\"type\": \"arc\"");
    REQUIRE(where!=std::string::npos);
    text.replace(where,13,"\"name\": \"Rain\"");
    std::ofstream(d.root/"Rain.arc.json")<<text;
    std::ofstream(d.root/"bad.ghpreset.json")<<"{broken}";
    REQUIRE(saveChainFile(d.root/"Tower.ghchain.json",factoryChains().front(),error));
    d.click(A::BankSource,Bank::User);
    REQUIRE(s.addBankPath(pathString(d.root),true));
    d.wait();
    INFO(s.status);
    REQUIRE(s.libraryResults().size()==3);
    s.nativeQuery="Rain";
    REQUIRE(s.libraryResults().size()==1);
    const int id=s.libraryResults().front();
    d.click(A::LibraryItem,id);
    d.playing();
    CHECK(s.audition.cache.front().wetStart==0);
    d.click(A::NativeFavorite,id);
    auto key=s.browserItem(id).key;
    REQUIRE(s.deviceSearch.toggleTag(key,"vapor"));
    auto tags=pathString(d.root/"tags.json");
    REQUIRE(s.deviceSearch.save(tags));
    DeviceSearch restored;
    REQUIRE(restored.load(tags));
    CHECK(restored.favorites.contains(key));
    CHECK(restored.tags(key)==std::vector<std::string>{"vapor"});
    Bank bank;bank.read(pathString(d.root/"library.json"));
    CHECK(bank.locations==s.bank.locations);
    d.click(A::LibraryItem,id,true);
    REQUIRE(s.track(0)->devices.size()==1);
    CHECK(s.track(0)->devices.front().type=="arc");
    s.run(A::Undo);
    d.click(A::BankSource,Bank::Chains);
    REQUIRE(s.libraryResults().size()==factoryChains().size()+1);
    s.nativeQuery="Tower";
    d.click(A::LibraryItem);
    d.playing();
    CHECK(s.audition.cache.front().wetStart>0);
    d.paint();
    auto body=d.cell(A::LibraryItem),lane=d.cell(A::Lane,1);
    s.press(body.x+5,body.y+15);
    s.move(lane.x+20,lane.y+10);
    s.release();
    CHECK_FALSE(s.audition.active());
    REQUIRE(s.track(1)->devices.size()==factoryChains().front().devices.size());
    CHECK(s.past.size()==1);
    s.run(A::Undo);
    CHECK(s.track(1)->devices.empty());
}

TEST_CASE("A chain inserted at a rack boundary is one edit and preserves existing effects","[bank29]") {
    BankDesk d;
    auto& s=d.s;
    s.run(A::Insert,0);
    const auto previous=s.track(0)->devices.front().id;
    s.run(A::BrowseInsert,0,0);
    d.click(A::BankSource,Bank::Chains);
    REQUIRE(s.libraryResults().size()==factoryChains().size());
    d.click(A::LibraryItem,bankBase);
    CHECK(s.audition.playing);
    CHECK(s.track(0)->devices.size()==1);
    s.run(A::NativeAccept);
    const auto& chain=factoryChains().front();
    const auto& list=s.track(0)->devices;
    REQUIRE(list.size()==chain.devices.size()+1);
    CHECK(list.back().id==previous);
    for(size_t i=0;i<chain.devices.size();++i) {
        CHECK(list[i].type==chain.devices[i].type);
        CHECK(list[i].params==chain.devices[i].params);
        CHECK_FALSE(list[i].id.empty());
    }
    s.run(A::Undo);
    REQUIRE(s.track(0)->devices.size()==1);
    CHECK(s.track(0)->devices.front().id==previous);
}

TEST_CASE("VST browser audition, insert and saved user state agree without touching blocked entries","[bank29]") {
    BankDesk d;
    auto& s=d.s;
    d.click(A::BankSource,Bank::Vst);
    REQUIRE(s.libraryResults()==std::vector<int>{1000});
    d.click(A::LibraryItem,1000);
    INFO(s.status);
    REQUIRE(s.libraryResults().size()==4);
    s.nativeQuery="Half";
    REQUIRE(s.libraryResults().size()==1);
    d.click(A::LibraryItem);
    d.playing();
    const auto expected=s.audition.cache.front().resolved;
    CHECK(expected.params.at("Gain")==.25f);
    d.click(A::LibraryItem,-99,true);
    REQUIRE(s.track(0)->devices.size()==1);
    const auto state=s.track(0)->devices.front();
    CHECK(state.state==expected.state);
    CHECK(state.params==expected.params);
    CHECK(s.past.size()==1);
    std::string error;
    const auto file=d.root/"Mine.ghpreset.json";
    s.navigate(View::Device);
    d.click(A::SavePreset);
    REQUIRE(s.request==A::SavePreset);
    REQUIRE(savePluginPatch(s,file,s.presetDevice,error));
    s.run(A::Undo);
    REQUIRE(s.addBankPath(pathString(file),true));
    d.wait();
    REQUIRE(s.libraryResults().size()==1);
    d.click(A::LibraryItem);
    d.playing();
    CHECK(s.audition.cache.front().resolved.params.at("Gain")==.25f);
    auto blocked=std::make_shared<PluginCatalogState>(*s.plugins);
    blocked->entries.front().blocked=true;s.plugins=blocked;
    s.stopLibraryAudition();
    s.run(A::ListenPreset,bankBase);
    CHECK_FALSE(s.audition.active());
    s.insertLibraryItem(bankBase,0,-1);
    CHECK(s.track(0)->devices.empty());
}

TEST_CASE("Direct program insertion resolves off the UI and rejects a changed project","[bank29]") {
    BankDesk d;
    auto& s=d.s;
    s.chooseBank(Bank::Vst);
    s.openPluginBank(0);d.wait();
    REQUIRE(s.bank.rows.size()>=3);
    s.insertLibraryItem(bankBase+2,1,-1);
    ++s.documentGeneration;
    d.wait();
    REQUIRE(s.track(1)->devices.empty());
    s.insertLibraryItem(bankBase+2,1,-1);
    d.wait();
    REQUIRE(s.track(1)->devices.size()==1);
    CHECK(s.track(1)->devices.front().params.at("Gain")==.25f);
    CHECK(s.track(0)->devices.empty());
    s.run(A::Undo);
    CHECK(s.track(1)->devices.empty());
}
}
