#include "ui/Paint.h"
#include "host/PluginCatalog.h"
#include "host/PluginHost.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace ghovlz;
namespace {
namespace fs=std::filesystem;
using A=Action;
using Json=nlohmann::json;

std::string utf8Path(const fs::path& p) {
    const auto u=p.u8string();
    return {u.begin(),u.end()};
}

// The filter tests use a private synthetic cache. The insert test scans only
// copies of this build's own gain fixtures in a separate directory.
struct BrowserFiles {
    fs::path root=fs::temp_directory_path()/("ghovlz-browser-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    BrowserFiles() {fs::create_directories(root);}
    ~BrowserFiles() {std::error_code ec;fs::remove_all(root,ec);}
    void populate() const {
        auto entries=Json::array();
        for(int i=0;i<26;++i) {
            const auto name="Unit "+std::to_string(100+i);
            entries.push_back({{"name",name},{"path",utf8Path(root/(name+(i%2?".DLL":".vst3")))},
                {"vendor",i%2?"Amber":"Slate"},{"category",i%3?"Effect":"Instrument"},
                {"error",i==25?"Probe failed":""},{"stamp","test"}});
        }
        std::ofstream(root/"plugin-catalog.json")<<Json{{"version",1},{"entries",entries}}.dump();
        std::ofstream(root/"plugin-folders.json")<<Json{{"version",1},{"configured",true},{"autoScan",false}}.dump();
    }
};

struct BrowserDesk {
    BrowserFiles files;
    Engine engine;
    std::unique_ptr<Canvas> canvas;
    Studio s;
    explicit BrowserDesk(int w=960,bool populated=false)
        :canvas(makeSoftwareCanvas(w,w==960?620:900)),s(prepare()) {
        if(populated) files.populate();
        s.pluginCatalog=std::make_shared<PluginCatalog>(utf8Path(files.root),GHOVLZ_TEST_SCANNER,
            utf8Path(files.root/"blocked.txt"),false);
        s.updatePlugins();
    }
    Engine& prepare() {
        auto p=std::make_shared<Project>(Project::makeEmpty());
        Track track;
        track.name="Keys";track.id="keys";track.output="master";track.type=TrackType::Midi;
        p->tracks.push_back(track);
        track.name="Drums";track.id="drums";track.type=TrackType::Audio;
        p->tracks.push_back(track);
        engine.setProject(p);
        engine.prepare(48000,128);
        return engine;
    }
    void paint() {
        paintFrame(*canvas,Frame{&s});
        REQUIRE_FALSE(s.targets.empty());
        if (!s.pluginBrowserOpen) return;
        for(const auto& t:s.targets) {
            INFO("Browser target "<<int(t.action)<<" argument "<<t.row<<" "<<t.hint);
            const auto b=t.box;
            REQUIRE((b.x>=0 && b.y>=0 && b.w>0 && b.h>0 &&
                     b.x+b.w<=canvas->width()+.01f && b.y+b.h<=canvas->height()+.01f));
            const auto actual=s.hit(b.x+b.w*.5f,b.y+b.h*.5f);
            REQUIRE(actual.action==t.action);
            REQUIRE(actual.row==t.row);
        }
    }
    auto find(A action,int row=-99) {
        return std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& t){
            return t.action==action && (row==-99 || row==t.row);
        });
    }
    bool has(A action,int row=-99) {return find(action,row)!=s.targets.end();}
    void click(A action,int row=-99,bool right=false) {
        paint();
        INFO("Click "<<int(action)<<" argument "<<row);
        const auto it=find(action,row);
        REQUIRE(it!=s.targets.end());
        const Rect b=it->box;
        const float x=b.x+b.w*.5f,y=b.y+b.h*.5f;
        REQUIRE(s.hit(x,y).action==action);
        s.press(x,y,false,right);
        s.release();
        s.updatePlugins();
    }
    void setup() {
        s.pluginSetup=true;
        s.run(A::PluginBrowser,s.row);
        REQUIRE(s.pluginBrowserOpen);
        REQUIRE(s.pluginTab==3);
        paint();
    }
    void waitForScan() {
        const auto timeout=std::chrono::steady_clock::now()+std::chrono::seconds(35);
        while (s.plugins->scanning && std::chrono::steady_clock::now()<timeout) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            s.updatePlugins();
        }
        INFO(s.plugins->status);
        REQUIRE_FALSE(s.plugins->scanning);
    }
};
} // namespace

TEST_CASE("First scan setup can change roots and skip without starting a scan","[plugins][ui]") {
    BrowserDesk ui;
    auto& s=ui.s;
    ui.setup();
    REQUIRE_FALSE(s.plugins->configured);
    REQUIRE_FALSE(ui.has(A::PluginScan));
    REQUIRE_FALSE(ui.has(A::PluginClose));
    REQUIRE_FALSE(ui.has(A::PluginTab));
    s.run(A::PluginScan,1);
    REQUIRE_FALSE(s.plugins->configured);
    REQUIRE_FALSE(s.pluginCatalog->snapshot()->scanning);
    REQUIRE(ui.has(A::PluginAddFolder));
    ui.click(A::PluginAddFolder);
    REQUIRE(s.request==A::PluginAddFolder);
    s.request=A::None;
    REQUIRE_FALSE(s.plugins->scanning);
    REQUIRE(s.plugins->includeDefaults);
    ui.click(A::PluginDefaults);
    REQUIRE_FALSE(s.plugins->includeDefaults);
    REQUIRE_FALSE(s.plugins->scanning);
    ui.paint();
    REQUIRE_FALSE(ui.has(A::PluginStart));
    for (int i=0;i<9;++i) {
        const auto dir=ui.files.root/("Custom "+std::to_string(i));
        fs::create_directory(dir);
        s.pluginCatalog->addFolder(utf8Path(dir));
    }
    s.updatePlugins();
    ui.paint();
    REQUIRE(ui.has(A::PluginStart));
    REQUIRE(ui.has(A::PluginScroll));
    REQUIRE(s.plugins->folders.size()==9);
    REQUIRE_FALSE(s.plugins->configured);
    REQUIRE_FALSE(s.plugins->scanning);
    ui.click(A::PluginScroll);
    REQUIRE(s.pluginScroll>0);
    ui.click(A::PluginRemoveFolder,8);
    REQUIRE(s.plugins->folders.size()==8);
    REQUIRE_FALSE(s.plugins->scanning);
    ui.click(A::PluginSkip);
    REQUIRE_FALSE(s.pluginSetup);
    REQUIRE_FALSE(s.pluginBrowserOpen);
    REQUIRE(s.plugins->configured);
    REQUIRE_FALSE(s.plugins->autoScan);
    REQUIRE_FALSE(s.plugins->scanning);
    REQUIRE_FALSE(s.dirty);
    REQUIRE(s.past.empty());
}

TEST_CASE("Start scan is explicit and Settings opens the folder manager","[plugins][ui]") {
    BrowserDesk ui(1440);
    auto& s=ui.s;
    const auto dir=ui.files.root/"Instruments";
    fs::create_directory(dir);
    s.pluginCatalog->addFolder(utf8Path(dir));
    s.updatePlugins();
    ui.setup();
    REQUIRE_FALSE(s.plugins->scanning);
    ui.click(A::PluginStart);
    REQUIRE_FALSE(s.pluginSetup);
    REQUIRE(s.plugins->configured);
    REQUIRE(s.plugins->autoScan);
    ui.waitForScan();
    if (s.pluginBrowserOpen) ui.click(A::PluginClose);
    ui.click(A::Settings);
    ui.click(A::PluginBrowser);
    REQUIRE(s.pluginBrowserOpen);
    REQUIRE(s.pluginTab==3);
    ui.click(A::PluginAuto);
    REQUIRE_FALSE(s.plugins->autoScan);
    ui.paint();
    REQUIRE(ui.has(A::PluginDefaults));
    REQUIRE(s.past.empty());
}

TEST_CASE("Plug-in browser inserts real gain modules on the requested channel and restores them through history","[plugins][ui]") {
    BrowserDesk ui;
    auto& s=ui.s;
    const auto folder=ui.files.root/"Modules";
    fs::create_directory(folder);
    struct Fixture {const char* source;const char* type;const char* control;};
    const Fixture modules[]={
        {GHOVLZ_TEST_GAIN,"vst3","Gain"},
#if defined(GHOVLZ_TEST_VST2) && defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__))
        {GHOVLZ_TEST_VST2,"vst2","p0"},
#endif
    };
    for (const auto& m:modules) {
        const auto src=fs::u8path(m.source);
        fs::copy(src,folder/src.filename(),fs::copy_options::recursive|fs::copy_options::copy_symlinks);
    }
    auto host=std::make_shared<PluginHost>();
    host->setScannerExecutable(GHOVLZ_TEST_SCANNER);
    host->setBlacklistFile(utf8Path(ui.files.root/"blocked.txt"));
    ui.engine.setPluginHost(host);
    s.pluginCatalog->addFolder(utf8Path(folder));
    s.updatePlugins();
    ui.setup();
    ui.click(A::PluginStart);
    ui.waitForScan();
    REQUIRE(s.plugins->entries.size()==std::size(modules));
    if (s.pluginBrowserOpen) ui.click(A::PluginClose);
    for (const auto& m:modules) {
        INFO(m.type);
        const auto file=fs::u8path(m.source).filename();
        const auto& entries=s.plugins->entries;
        const auto it=std::find_if(entries.begin(),entries.end(),[&](const auto& entry) {
            return fs::u8path(entry.path).filename()==file;
        });
        REQUIRE(it!=entries.end());
        REQUIRE_FALSE(it->blocked);
        const int index=int(it-entries.begin());
        const auto before=s.track(1)->devices.size();
        const auto history=s.past.size();
        s.select(0);
        REQUIRE(s.row==0);
        s.run(A::PluginBrowser,1);
        REQUIRE(s.pluginRow==1);
        ui.click(A::PluginInsert,index);
        INFO(s.status);
        REQUIRE_FALSE(s.pluginBrowserOpen);
        REQUIRE(s.track(0)->devices.empty());
        REQUIRE(s.track(1)->devices.size()==before+1);
        REQUIRE(s.past.size()==history+1);
        const auto device=s.track(1)->devices.back();
        REQUIRE(device.type==m.type);
        REQUIRE(fs::equivalent(fs::u8path(device.pluginPath),folder/file));
        auto* live=ui.engine.device(device.id);
        REQUIRE(live);
        REQUIRE(live->type==m.type);
        REQUIRE(live->find(m.control));
        ui.engine.setDeviceParam(device.id,m.control,.375f);
        s.run(A::Undo);
        REQUIRE(s.track(1)->devices.size()==before);
        REQUIRE_FALSE(ui.engine.device(device.id));
        s.run(A::Redo);
        REQUIRE(s.track(1)->devices.size()==before+1);
        const auto& restored=s.track(1)->devices.back();
        REQUIRE(restored.id==device.id);
        REQUIRE(restored.pluginPath==device.pluginPath);
        REQUIRE(restored.type==m.type);
        REQUIRE(restored.params.at(m.control)==.375f);
        live=ui.engine.device(device.id);
        REQUIRE(live);
        REQUIRE(live->find(m.control));
        REQUIRE(live->find(m.control)->target.load()==.375f);
    }
    const auto path=utf8Path(ui.files.root/"Saved project");
    REQUIRE(ui.engine.saveProject(path));
    Project reopened;
    REQUIRE(reopened.loadFromFolder(path));
    REQUIRE(reopened.tracks.at(0).devices.empty());
    REQUIRE(reopened.tracks.at(1).devices.size()==std::size(modules));
    for (size_t n=0;n<std::size(modules);++n) {
        const auto& d=reopened.tracks.at(1).devices[n];
        REQUIRE(d.type==modules[n].type);
        REQUIRE(d.pluginPath==s.track(1)->devices[n].pluginPath);
        REQUIRE(d.params.at(modules[n].control)==.375f);
    }
    const auto original=s.track(1)->devices.front().id;
    s.select(1);
    s.run(A::BrowseInsert,1,0);
    ui.click(A::PluginBrowser);
    REQUIRE(s.insertBefore==0);
    ui.click(A::PluginSelect,0);
    REQUIRE(s.pluginCursor==0);
    s.run(A::PluginAccept);
    INFO(s.status);
    REQUIRE_FALSE(s.pluginBrowserOpen);
    REQUIRE(s.insertBefore==-1);
    REQUIRE(s.rack==0);
    REQUIRE(s.track(1)->devices.size()==std::size(modules)+1);
    REQUIRE(s.track(1)->devices[1].id==original);
    s.run(A::Undo);
    CHECK(s.track(1)->devices.front().id==original);
}

TEST_CASE("Scanning shows a cancel control, preserves browser priority and protects folder edits","[plugins][ui]") {
    BrowserDesk ui(960,true);
    auto& s=ui.s;
    ui.click(A::PluginBrowser);
    // Keep the presentation stable while checking the in-progress layout.
    auto view=std::make_shared<PluginCatalogState>(*s.plugins);
    view->scanning=true;
    view->completed=8;
    view->total=32;
    view->current=std::string(165,'a')+".vst3";
    view->folders={utf8Path(ui.files.root)};
    s.plugins=view;
    s.midiBindingsOpen=true;
    ui.paint();
    REQUIRE(ui.has(A::PluginCancel));
    REQUIRE_FALSE(ui.has(A::PluginScan));
    REQUIRE_FALSE(ui.has(A::MidiBindings));
    s.pluginTab=3;
    ui.paint();
    REQUIRE(ui.has(A::PluginCancel));
    REQUIRE_FALSE(ui.has(A::PluginAddFolder));
    REQUIRE_FALSE(ui.has(A::PluginRemoveFolder));
    REQUIRE_FALSE(ui.has(A::PluginDefaults));
}

TEST_CASE("Plug-in browser filters and favorites retain catalog indices across pages","[plugins][ui]") {
    for(int width:{960,1440}) {
        INFO("Width "<<width);
        BrowserDesk ui(width,true);
        auto& s=ui.s;
        ui.click(A::PluginBrowser);
        REQUIRE(s.pluginBrowserOpen);
        REQUIRE(s.pluginResults().size()==25);
        ui.paint();
        REQUIRE(ui.has(A::PluginScan,-1));
        REQUIRE(ui.has(A::PluginScan,1));
        REQUIRE(ui.has(A::PluginInsert,0));
        REQUIRE(ui.has(A::PluginFavorite,1));
        ui.click(A::PluginScroll);
        REQUIRE(s.pluginScroll>0);
        const int index=s.pluginScroll;
        ui.click(A::PluginFavorite,index);
        REQUIRE(s.plugins->entries.at(index).favorite);
        ui.click(A::PluginTab,1);
        REQUIRE(s.pluginResults().size()==1);
        REQUIRE(s.pluginResults().front()==index);
        ui.paint();
        REQUIRE(ui.has(A::PluginInsert,index));
        ui.click(A::PluginTab,0);
        ui.click(A::PluginVendor,-1,true);
        REQUIRE(s.pluginVendor=="Slate");
        ui.click(A::PluginClear);
        ui.click(A::PluginVendor);
        REQUIRE(s.pluginMenu==1);
        REQUIRE(s.pluginVendor.empty());
        ui.click(A::PluginOption,1);
        REQUIRE_FALSE(s.pluginVendor.empty());
        ui.click(A::PluginCategory);
        REQUIRE(s.pluginMenu==2);
        ui.click(A::PluginOption,1);
        REQUIRE_FALSE(s.pluginCategory.empty());
        const auto matches=s.pluginResults();
        REQUIRE_FALSE(matches.empty());
        for (int i:matches) {
            const auto& entry=s.plugins->entries.at(i);
            REQUIRE(entry.vendor==s.pluginVendor);
            REQUIRE(entry.category==s.pluginCategory);
        }
        ui.click(A::PluginClear);
        REQUIRE(s.pluginVendor.empty());
        REQUIRE(s.pluginCategory.empty());
        ui.click(A::PluginSearch);
        REQUIRE(s.pluginSearchFocus);
        s.pluginQuery="vSt2";
        REQUIRE(s.pluginResults().size()==12);
        // A numeric term alone could also occur in the random temporary path.
        s.pluginQuery="uNiT 119.DLL";
        REQUIRE(s.pluginResults().size()==1);
        ui.paint();
        REQUIRE(ui.has(A::PluginInsert,19));
        ui.click(A::PluginInsert,19);
        REQUIRE(s.pluginBrowserOpen);
        REQUIRE_FALSE(s.status.empty());
        REQUIRE(s.track(0)->devices.empty());
        ui.paint();
        ui.click(A::PluginClear);
        REQUIRE(s.pluginQuery.empty());
        ui.click(A::PluginTab,2);
        ui.paint();
        REQUIRE(ui.has(A::PluginRetry,25));
        REQUIRE_FALSE(ui.has(A::PluginInsert));
        ui.click(A::PluginClose);
        REQUIRE_FALSE(s.pluginBrowserOpen);
        ui.click(A::BrowseInsert,0);
        ui.click(A::PluginBrowser);
        REQUIRE(s.pluginBrowserOpen);
        REQUIRE(s.pluginRow==0);
        REQUIRE_FALSE(s.dirty);
    }
}

TEST_CASE("Browser tag search preserves scope, catalog indices and keyboard selection","[plugins][ui]") {
    for(int width:{960,1440}) {
        INFO("Width "<<width);
        BrowserDesk ui(width);
        auto& s=ui.s;
        s.pluginCatalog.reset();
        auto list=std::make_shared<PluginCatalogState>();
        for(int n=0;n<12;++n) {
            const auto name="Unit "+std::to_string(100+n);
            list->entries.push_back({name+(n%2?".DLL":".vst3"),name,n%2?"Amber":"Slate",n%3?"Effect":"Instrument"});
            auto& p=list->entries.back();
            p.favorite=n==7;
            p.blocked=n==11;
            s.deviceSearch.toggleTag(pluginSearchItem(p).key,"mytone"+std::to_string(n));
        }
        s.plugins=list;
        s.run(A::PluginBrowser,1);
        ui.click(A::PluginSearch);
        s.pluginQuery="#myto";
        ui.paint();
        REQUIRE(s.pluginSuggestions().size()==4);
        REQUIRE(ui.has(A::PluginComplete,3));
        CHECK_FALSE(ui.has(A::PluginComplete,4));
        const auto pick=s.pluginSuggestions()[2];
        ui.click(A::PluginComplete,2);
        CHECK(s.pluginSearchFocus);
        CHECK(s.pluginQuery==pick);
        CHECK(s.pluginCursor==-1);
        CHECK(s.pluginScroll==0);

        ui.click(A::PluginTab,1);
        ui.click(A::PluginSearch);
        s.pluginQuery="eFfeCt VST2 #myto";
        const auto words=s.pluginSuggestions();
        REQUIRE(words.size()==1);
        REQUIRE(words.front()=="#mytone7");
        s.run(A::PluginComplete,0);
        CHECK(s.pluginQuery=="eFfeCt VST2 #mytone7");
        CHECK(s.pluginSearchFocus);
        REQUIRE(s.pluginResults()==std::vector<int>{7});
        s.run(A::PluginMove,1);
        ui.paint();
        CHECK(s.pluginCursor==0);
        CHECK(ui.has(A::PluginInsert,7));
        ui.click(A::PluginTags,7);
        REQUIRE(s.tagOpen);
        const auto key=pluginSearchItem(list->entries[7]).key;
        CHECK(s.tagItem.key==key);
        s.tagQuery="afterglow";
        s.run(A::TagAdd);
        s.run(A::TagClose);
        REQUIRE_FALSE(s.tagOpen);
        REQUIRE(s.pluginBrowserOpen);
        CHECK(s.pluginRow==1);
        ui.click(A::PluginTab,0);
        ui.click(A::PluginSearch);
        s.pluginQuery="#afterglow  AMBER  #mytone7 vst2";
        REQUIRE(s.pluginResults()==std::vector<int>{7});
        ui.paint();
        CHECK(ui.has(A::PluginTags,7));
        CHECK(ui.has(A::PluginSelect,0));
        CHECK(ui.has(A::PluginFavorite,7));
        CHECK_FALSE(ui.has(A::PluginInsert,0));
        ui.click(A::PluginVendor);
        ui.paint();
        CHECK_FALSE(ui.has(A::PluginTags));
        CHECK_FALSE(ui.has(A::PluginComplete));
        ui.click(A::PluginOption,2); // Slate, outside the matching tag's scope.
        CHECK(s.pluginResults().empty());
        ui.click(A::PluginSearch);
        s.pluginQuery="#afterg";
        CHECK(s.pluginSuggestions().empty());

        ui.click(A::PluginTab,2);
        ui.click(A::PluginSearch);
        s.pluginQuery="Unit";
        ui.paint();
        CHECK(ui.has(A::PluginRetry,11));
        CHECK_FALSE(ui.has(A::PluginTags));
        CHECK_FALSE(ui.has(A::PluginComplete));
        CHECK(s.pluginSuggestions().empty());
        CHECK_FALSE(s.dirty);
        CHECK(s.past.empty());
    }
}

TEST_CASE("Plug-in search invalidates cached metadata and follows tags across a scanner refresh","[plugins][ui]") {
    BrowserDesk ui(960,true);
    auto& s=ui.s;
    s.run(A::PluginBrowser,0);
    // Simulate a prior snapshot of the same size, with a different ordering
    // and vendor. updatePlugins() will pull the current fixture from the cache.
    auto previous=std::make_shared<PluginCatalogState>(*s.plugins);
    std::swap(previous->entries.at(0),previous->entries.at(7));
    previous->entries[0].vendor="OldVendor";
    s.plugins=previous;
    const auto key=pluginSearchItem(previous->entries[0]).key;
    s.pluginQuery="oldvendor #taggedunit";
    REQUIRE(s.pluginResults().empty());
    REQUIRE(s.pluginSuggestions().empty());
    REQUIRE(s.deviceSearch.toggleTag(key,"taggedunit"));
    REQUIRE(s.pluginResults()==std::vector<int>{0});
    s.pluginQuery="#taggedunit";
    s.pluginCursor=0;
    s.updatePlugins();
    REQUIRE(s.pluginCursor==0);
    REQUIRE(s.pluginResults()==std::vector<int>{7});
    s.pluginQuery="oldvendor";
    CHECK(s.pluginResults().empty());
    s.pluginQuery="amber #taggedu";
    CHECK(s.pluginSuggestions()==std::vector<std::string>{"#taggedunit"});
    ui.paint();
    CHECK(ui.has(A::PluginTags,7));
    CHECK(ui.has(A::PluginInsert,7));
}

TEST_CASE("Long plug-in filters page separately and keep All available","[plugins][ui]") {
    for(int width:{960,1440}) {
        INFO("Width "<<width);
        BrowserDesk ui(width);
        auto& s=ui.s;
        s.pluginCatalog.reset();
        auto list=std::make_shared<PluginCatalogState>();
        for(int n=0;n<60;++n) {
            const auto name="Synth "+std::to_string(n+100);
            list->entries.push_back({name+".vst3",name,"Vendor "+std::to_string(n+100),n%2?"Fx":"Instrument"});
        }
        s.plugins=list;
        s.run(A::PluginBrowser,0);
        ui.paint();
        const int rows=s.pluginRows;
        for(int i=0;i<rows+2;++i) s.run(A::PluginMove,1);
        CHECK(s.pluginCursor==rows+1);
        CHECK(s.pluginScroll==2);
        ui.click(A::PluginVendor);
        ui.paint();
        REQUIRE(s.pluginMenuItems.size()==61);
        REQUIRE_FALSE(ui.has(A::PluginInsert));
        REQUIRE_FALSE(ui.has(A::PluginFavorite));
        const int perPage=s.pluginMenuRows;
        ui.click(A::PluginScroll,perPage);
        CHECK(s.pluginMenuTop==perPage);
        CHECK(s.pluginScroll==2);
        s.wheel(-1,false,false);
        CHECK(s.pluginMenuTop==perPage+3);
        ui.paint();
        REQUIRE(ui.has(A::PluginOption,0));
        const int pick=s.pluginMenuTop+2;
        const auto chosen=s.pluginMenuItems.at(pick);
        ui.click(A::PluginOption,pick);
        CHECK(s.pluginVendor==chosen);
        CHECK(s.pluginMenu==0);
        CHECK(s.pluginScroll==0);
        REQUIRE(s.pluginResults().size()==1);
        CHECK(s.pluginResults().front()==pick-1);
        ui.click(A::PluginVendor);
        ui.click(A::PluginOption,0);
        REQUIRE(s.pluginVendor.empty());
        ui.click(A::PluginCategory);
        s.run(A::PluginMove,1);
        s.run(A::PluginAccept);
        CHECK(s.pluginCategory=="Fx");
        ui.click(A::PluginVendor);
        CHECK(s.pluginMenuItems.size()==31);
        ui.click(A::PluginDismiss);
        CHECK(s.pluginMenu==0);
        CHECK(s.pluginCategory=="Fx");
        CHECK(s.pluginBrowserOpen);
        ui.click(A::PluginClose);
        CHECK_FALSE(s.pluginBrowserOpen);
        CHECK_FALSE(s.dirty);
    }
}
