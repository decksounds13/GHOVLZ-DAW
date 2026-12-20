#include "dsp/LayerRack.h"
#include "ui/Paint.h"
#include "ui/PresetAudition.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <thread>

using namespace ghovlz;
namespace {
using A=Action;
using Bank=PreviewBank;
namespace fs=std::filesystem;
std::string textPath(const fs::path& file) {
    auto bytes=file.u8string();
    return {bytes.begin(),bytes.end()};
}

struct RackDesk {
    Engine engine;
    std::unique_ptr<Canvas> canvas;
    Studio s;
    Engine& setup() {
        auto p=std::make_shared<Project>(Project::makeEmpty());
        for(auto id:{"keys","synth"}) {
            Track t;
            t.name=t.id=id;t.type=TrackType::Midi;t.output="master";
            p->tracks.push_back(t);
        }
        engine.setProject(p);engine.prepare(48000,256);
        return engine;
    }
    explicit RackDesk(int width):canvas(makeSoftwareCanvas(width,width==960?620:900)),s(setup()) {
        s.select(0);
        s.browserWidth=width==960?178:210;
        s.scope.visible=width==960;
        s.run(A::LibraryFilter,3);
    }
    void wait() {
        for(int i=0;i<5000 && (s.bank.pending || s.audition.pending);++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            s.pollLibraryAudition();
        }
        INFO(s.status);
        REQUIRE_FALSE(s.bank.pending);
        REQUIRE_FALSE(s.audition.pending);
    }
    void paint() {paintFrame(*canvas,Frame{&s});}
    Rect button(A action,int row=-99) {
        const auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& t) {
            return t.action==action && (row==-99 || row==t.row);
        });
        INFO("Control "<<int(action)<<" row "<<row);
        REQUIRE(it!=s.targets.end());
        const auto b=it->box;
        const auto hit=s.hit(b.x+b.w*.5f,b.y+b.h*.5f);
        REQUIRE(hit.action==action);
        REQUIRE(hit.row==it->row);
        return b;
    }
    void click(A a,int row=-99) {
        paint();
        const auto b=button(a,row);
        s.press(b.x+b.w*.5f,b.y+b.h*.5f);
        s.release();
        wait();
    }
};
struct RackFolder {
    fs::path dir=fs::temp_directory_path()/("gh-rack-browser-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    RackFolder() {fs::create_directories(dir);}
    ~RackFolder() {std::error_code ec;fs::remove_all(dir,ec);}
};
}

TEST_CASE("Factory racks are searchable and preview as single routed devices","[rackbrowser31]") {
    auto entries=Bank::collect(Bank::Racks,{},{},{},{});
    REQUIRE(entries.rows.size()==factoryRacks().size());
    DeviceSearch search;
    std::set<std::string> keys;
    int instruments=0,effects=0;
    for(const auto& row:entries.rows) {
        CAPTURE(row.item.name);
        REQUIRE(keys.insert(row.item.key).second);
        REQUIRE(row.devices.size()==1);
        const auto& rack=row.devices.front();
        REQUIRE(isLayerRack(rack.type));
        CHECK(search.matches(row.item,"#factory #rack #native"));
        const bool instrument=rack.type=="instrumentrack";
        CHECK(row.instrument==instrument);
        CHECK(search.matches(row.item,instrument?"#instrument":"#fx"));
        CHECK(bankAuditionCompare(row.devices)==!instrument);
        if(instrument) ++instruments;else ++effects;
        const auto audio=renderBankAudition(row.devices,24000,120);
        REQUIRE(audio);
        REQUIRE(audio->channels==2);
        const auto& data=audio->interleaved;
        REQUIRE(data.size()>=96000);
        CHECK(std::all_of(data.begin(),data.end(),[](float x){return std::isfinite(x) && std::abs(x)<=.431f;}));
        const auto first=instrument?0:48000;
        CHECK(std::any_of(data.begin()+first,data.end(),[](float x){return std::abs(x)>.001f;}));
    }
    CHECK(instruments>0);
    CHECK(effects>0);
    CHECK(search.matches(nativeSearchItem(30),"#rack effect parallel"));
    CHECK(search.matches(nativeSearchItem(31),"#rack instrument velocity"));
}

TEST_CASE("Sidebar previews and drops the full rack, keeping one undo step","[rackbrowser31]") {
    RackDesk d(960);
    auto& s=d.s;
    d.paint();
    float right=0;
    for(const int source:{Bank::Stock,Bank::User,Bank::Chains,Bank::Racks,Bank::Vst}) {
        const auto tab=d.button(A::BankSource,source);
        CHECK(tab.x>=right);
        right=tab.x+tab.w;
        CHECK(right<=s.library.w);
    }
    d.click(A::BankSource,Bank::Racks);
    s.nativeQuery="808 rave #instrument #arc #split #delay";
    REQUIRE(s.libraryResults().size()==1);
    const int id=s.libraryResults().front();
    auto original=s.bank.find(id)->devices.front();
    d.click(A::LibraryItem,id);
    REQUIRE(s.audition.playing);
    CHECK(s.audition.cache.front().wetStart==0);
    CHECK(s.past.empty());
    d.click(A::NativeFavorite,id);
    CHECK(s.deviceSearch.favorites.contains(s.browserItem(id).key));
    d.paint();
    auto row=d.button(A::LibraryItem,id);
    const auto lane=d.button(A::Lane,1);
    CHECK(row.y+row.h<d.button(A::AutoListen).y);
    s.press(row.x+5,row.y+15);
    s.move(lane.x+20,lane.y+10);
    s.release();
    CHECK_FALSE(s.audition.active());
    REQUIRE(s.track(0)->devices.empty());
    REQUIRE(s.track(1)->devices.size()==1);
    const auto& inserted=s.track(1)->devices.front();
    CHECK(inserted.state==original.state);
    CHECK(inserted.params==original.params);
    REQUIRE(s.e.device(inserted.id));
    CHECK(s.e.device(inserted.id)->type=="instrumentrack");
    REQUIRE(s.past.size()==1);
    s.run(A::Undo);
    CHECK(s.track(1)->devices.empty());
}

TEST_CASE("Picker auditions a rack dry and wet and inserts at the chosen boundary","[rackbrowser31]") {
    RackDesk d(1440);
    auto& s=d.s;
    s.run(A::Insert,0);
    const auto existing=s.track(0)->devices.front().id;
    s.run(A::BrowseInsert,0,0);
    d.click(A::BankSource,Bank::Racks);
    s.nativeQuery="#effect";
    REQUIRE_FALSE(s.libraryResults().empty());
    const auto id=s.libraryResults().front();
    const auto rack=s.bank.find(id)->devices.front();
    d.click(A::ListenPreset,id);
    REQUIRE(s.audition.playing);
    REQUIRE(s.audition.cache.front().wetStart>0);
    s.run(A::NativeAccept);
    REQUIRE(s.track(0)->devices.size()==2);
    CHECK(s.track(0)->devices.front().state==rack.state);
    CHECK(s.track(0)->devices.front().params==rack.params);
    CHECK(s.track(0)->devices.back().id==existing);
}

TEST_CASE("Rack files keep locations, tags and narrow note zones after reload","[rackbrowser31]") {
    RackFolder files;
    RackDesk d(1440);
    auto& s=d.s;
    std::string error;
    const auto path=files.dir/"Glass.v2.ghrack";
    const auto config=textPath(files.dir/"folders.json");
    DeviceState state;
    state.name="Custom";state.type="instrumentrack";
    RackLayout layout;
    layout.layers={{1,"Narrow Keys",{{2,"arc"}}}};layout.nextUid=3;
    state.state=encodeRack(layout);
    state.params={{layerKey(1,"keyLow"),67},{layerKey(1,"keyHigh"),67},
                  {layerKey(1,"velLow"),63},{layerKey(1,"velHigh"),63}};
    REQUIRE(saveRackFile(path,state,error));
    std::ofstream(files.dir/"Bad.ghrack")<<"{";
    CHECK(Bank::fileKind("Test.GHRACK")==Bank::Racks);
    CHECK(Bank::fileKind("Test.ghrack.json")==-1);
    s.bank.read(config);
    REQUIRE(s.addBankPath(textPath(path),true));
    d.wait();
    REQUIRE(s.bank.source==Bank::Racks);
    REQUIRE(s.addBankPath(textPath(files.dir),true));
    d.wait();
    REQUIRE(s.bank.rows.size()==factoryRacks().size()+1);
    s.nativeQuery="Glass.v2 #user narrow";
    REQUIRE(s.libraryResults().size()==1);
    const auto id=s.libraryResults().front();
    const auto key=s.browserItem(id).key;
    REQUIRE(s.deviceSearch.toggleTag(key,"mykeys"));
    s.nativeQuery="#mykeys";
    d.click(A::LibraryItem,id);
    REQUIRE(s.audition.playing);
    CHECK(s.audition.cache.front().wetStart==0);
    d.click(A::NativeFavorite,id);
    const auto tags=textPath(files.dir/"tags.json");
    REQUIRE(s.deviceSearch.save(tags));
    DeviceSearch restored;
    REQUIRE(restored.load(tags));
    CHECK(restored.favorites.contains(key));
    CHECK(restored.matches(s.browserItem(id),"#mykeys"));
    Bank bank;
    bank.read(config);
    const auto fresh=Bank::collect(Bank::Racks,bank.locations,{},{},{});
    REQUIRE(fresh.skipped==1);
    REQUIRE(fresh.rows.size()==factoryRacks().size()+1);
    CHECK(fresh.rows.back().item.key==key);
    auto invalid=state;
    invalid.state="{}";
    CHECK_FALSE(renderBankAudition({invalid},24000,120));
}
