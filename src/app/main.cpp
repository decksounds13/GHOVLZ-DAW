#include "app/Platform.h"
#include "app/Loading.h"
#include "model/LoadProgress.h"
#include "app/AgentClient.h"
#include "engine/Engine.h"
#include "host/PluginHost.h"
#include "model/Project.h"
#include "ui/Canvas.h"
#include "ui/Paint.h"
#include "ui/ArcEditor.h"
#include "dsp/Arc.h"

#include <SDL3/SDL_filesystem.h>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace fs = std::filesystem;

int main(int argc, char** argv) {
    std::string shotDir, openProject;
    int width = 1680, height = 980;
    bool smokeTest = false;
    bool localControl = false;
    bool registerOnly = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--studio-check" && ghovlz::agentStudio()) {
            const bool ok=ghovlz::checkStudioSignIn();
            std::cout<<(ok?"Codex sign-in ready":"Sign in with ChatGPT in Codex")<<std::endl;
            return ok?0:1;
        }
        if (arg == "--register-project" && i + 1 < argc) {
            registerOnly=true;
            openProject=argv[++i];
        } else if (arg == "--open" && i + 1 < argc) {
            openProject=argv[++i];
        } else if (arg == "--screenshot" && i + 1 < argc) {
            shotDir = argv[++i];
        } else if (arg == "--size" && i + 1 < argc) {
            if (std::sscanf(argv[++i], "%dx%d", &width, &height) != 2 ||
                width < 960 || height < 620 || width > 4096 || height > 2160) {
                std::cerr << "Choose a screenshot size between 960x620 and 4096x2160\n";
                return 2;
            }
        } else if (arg == "--control") {
#ifdef _WIN32
            localControl=true;
#else
            std::cerr<<"--control requires Windows local named pipes\n";
            return 2;
#endif
        } else if (arg == "--window-smoke") {
            smokeTest = true;
        } else if (arg == "--help") {
            std::cout << "GHOVLZ DAW\n  --open <folder>   open a GHOVLZ project\n  --screenshot <dir> [--size 1680x980]   render all views\n"
                         "  --register-project <folder>   validate project media and add to Recent Projects without running plug-ins\n"
                         "  --control   enable local same-user control for this launch (Windows)\n"
                         "  --window-smoke   test the renderer without opening audio or MIDI\n";
            return 0;
        }
    }

    auto hostPlugins = std::make_shared<ghovlz::PluginHost>();
    std::string scanner,config,blacklist;
    if (const char* base = SDL_GetBasePath()) {
        const auto assets = fs::path(base) / "assets";
        if (fs::is_directory(assets)) {
            ghovlz::setAssetDirectory(assets.string());
        }
#ifdef _WIN32
        scanner=std::string(base)+"GhovlzPluginScan.exe";
#else
        scanner=std::string(base)+"GhovlzPluginScan";
#endif
        config=base;
        hostPlugins->setScannerExecutable(scanner);
    }
    if(!smokeTest && shotDir.empty()) {
        if(auto* path=SDL_GetPrefPath("Decksounds","GHOVLZ DAW")) {
            config=path;
            SDL_free(path);
        }
        blacklist=config+"plugin-blacklist.txt";
        std::error_code ec;
        if(const auto* base=SDL_GetBasePath())
            fs::copy_file(fs::u8path(base)/"plugin-blacklist.txt",fs::u8path(blacklist),fs::copy_options::skip_existing,ec);
        hostPlugins->setBlacklistFile(blacklist);
    }
    if(!smokeTest && shotDir.empty() && !registerOnly)ghovlz::beginLoading();
    auto project = std::make_shared<ghovlz::Project>(ghovlz::Project::makeShowcase());
    ghovlz::Engine engine;
    engine.setPluginHost(hostPlugins);
    engine.setProject(project);
    engine.prepare(48000, 256);
    ghovlz::Studio studio(engine);
    studio.requestedProject=openProject;
    if(registerOnly) {
        ghovlz::Project check;
        if(config.empty() || !check.loadFromFolder(openProject) || check.format!=1 ||
           check.master.id!="master" || !(check.bpm>0) || check.numerator<1 || check.denominator<1) return 2;
        studio.loadRecents(config+"layout-v1.conf.recent.json");
        if(!studio.rememberProject(openProject)) return 3;
        std::cout<<"Verified "<<check.name<<", "<<check.tracks.size()<<" tracks, "<<check.media.size()<<" media files\n";
        return 0;
    }
    ghovlz::LoadProgress::report("Preparing the library");
    studio.bank.scanner=scanner;
    if (!smokeTest && shotDir.empty()) {
        studio.pluginCatalog=std::make_shared<ghovlz::PluginCatalog>(config,scanner,blacklist);
        studio.updatePlugins();
        if(!studio.plugins->configured) {
            studio.pluginSetup=true;
            studio.run(ghovlz::Action::PluginBrowser,studio.row,3);
        } else if(studio.plugins->autoScan) studio.pluginCatalog->scan();
    }
    ghovlz::Frame frame;
    frame.studio = &studio;

    if (!shotDir.empty()) {
        std::error_code ec;
        fs::create_directories(shotDir, ec);
        if (ec) return 1;
        // Exercise the real meters for captures only. Interactive launches stay paused.
        std::vector<float> block(256 * 2);
        engine.play();
        for (int i = 0; i < 48; ++i) engine.process(block.data(), nullptr, 256);
        engine.seek(project->playhead);
        auto canvas = ghovlz::makeSoftwareCanvas(width, height);
        using ghovlz::View;
        using ghovlz::ArcBank;
        struct Shot { View view; const char* file; int page = -1; ArcBank bank=ArcBank::Core; };
        const Shot views[] = {
            {View::Arrangement, "arrangement.png"}, {View::Session, "session.png"},
            {View::Perform, "perform.png"}, {View::Mixer, "mixer.png"},
            {View::Device, "device-chain.png"}, {View::Piano, "piano-roll.png"},
            {View::Browser, "browser.png"}, {View::Assistant, "assistant.png"},
            {View::Arrangement, "arrange-mixer.png", -2}, {View::Arrangement,"arrange-piano.png",-4},
            {View::Arrangement,"automation.png",-5}, {View::Mixer,"insert.png",-3},
            {View::Device, "arc.png",0}, {View::Device, "arc-filters.png",1},
            {View::Device, "arc-fx.png",2}, {View::Device, "arc-presets.png",3},
            {View::Device,"arc-cinema.png",3,ArcBank::Cinema}, {View::Device,"arc-juno.png",3,ArcBank::Juno},
            {View::Device,"arc-808.png",3,ArcBank::EightOhEight}, {View::Device,"arc-rave.png",3,ArcBank::Rave},
            {View::Arrangement,"crossfade.png",-6},
            {View::Device,"mb-dynamics.png",-7}, {View::Device,"mb-presets.png",-8},
            {View::Arrangement,"chains.png",-9}, {View::Arrangement,"clip-envelope.png",-10},
            {View::Arrangement,"automation-targets.png",-11}
        };
        for (const auto& shot : views) {
            studio.navigate(shot.view);
            if (shot.page>=0) {
                studio.run(ghovlz::Action::EditDevice,4,0);
                studio.arcPage=shot.page;
                studio.arcBank=int(shot.bank);
                ghovlz::paintArcWindow(*canvas,studio);
            } else {
                studio.panel=shot.page==-2?2:1;
                if (shot.page==-4) studio.run(ghovlz::Action::DockPiano);
                if (shot.page==-5) {
                    studio.run(ghovlz::Action::DockPiano);
                    studio.run(ghovlz::Action::ToggleAutomation);
                    studio.automationParam=1;
                    project->automation.push_back({"track:"+studio.track(studio.row)->id+":pan",
                        {{0,0},{48,0},{64,-.42f},{72,.6f},{80,-.55f},{88,.68f},{96,0},{128,0}}});
                    studio.noteSelection={2,3,4,5};
                    studio.note=2;
                }
                if (shot.page==-3) studio.run(ghovlz::Action::BrowseInsert,0);
                if (shot.page==-9) studio.run(ghovlz::Action::BrowseChains);
                if (shot.page==-10 || shot.page==-11) {
                    studio.select(4,0);
                    auto& lead=*studio.selected();
                    auto* d=engine.device(studio.track(4)->devices.at(0).id);
                    studio.chooseAutomation(4,0,int(d->find("cut1")-d->params.data()));
                    studio.clipAutomation=true;
                    studio.automationDraw=true;
                    studio.left=56;studio.span=48;
                    studio.run(ghovlz::Action::DockPiano);
                    lead.automation={{"device:"+d->id+":cut1",{{0,140,.65f},{4,8400,-.3f},{8,460,.7f},
                        {12,3500,-.6f},{15,830,.4f},{18,12800,.5f},{23,260,-.3f},{28,7600,.6f},{32,900}}}};
                    if(shot.page==-11) studio.run(ghovlz::Action::BrowseAutomation,4);
                }
                if (shot.page==-7 || shot.page==-8) {
                    studio.select(int(project->tracks.size()));
                    studio.run(ghovlz::Action::BrowsePresets,studio.row,1);
                    if (shot.page==-7) studio.run(ghovlz::Action::ApplyPreset,-1,-1,1);
                }
                if (shot.page==-6) {
                    studio.panel=0;
                    studio.select(1,0);
                    studio.clipSelection.emplace(1,1);
                    studio.trackHeight=100;
                    studio.left=0;
                    studio.span=40;
                    auto& drums=project->tracks[1].clips;
                    const auto first=drums[0],second=drums[1];
                    drums[1].startQ=12;
                    ghovlz::crossfadeClips(drums[0],drums[1]);
                    ghovlz::paintFrame(*canvas, frame);
                    drums[0]=first;
                    drums[1]=second;
                    studio.trackHeight=0;
                    studio.fit();
                    studio.select(4,0);
                } else ghovlz::paintFrame(*canvas, frame);
                if (shot.page<=-9) {
                    studio.run(ghovlz::Action::BrowseInsert,-1);
                    if(shot.page<=-10) studio.selected()->automation.clear();
                    studio.automationDraw=studio.automationOpen=studio.clipAutomation=false;
                    studio.fit();
                }
                if (shot.page==-8) {
                    studio.run(ghovlz::Action::BrowseInsert,-1);
                    studio.run(ghovlz::Action::Undo);
                    studio.select(4,0);
                }
                if (shot.page==-5) {
                    project->automation.pop_back();
                    studio.automationOpen=false;
                    studio.noteSelection.clear();
                    studio.note=-1;
                }
            }
            const fs::path out = fs::path(shotDir) / shot.file;
            if (!canvas->savePng(out.string())) {
                std::cerr << "failed to write " << out << "\n";
                return 1;
            }
            std::cout << "wrote " << out << "\n";
        }
        studio.closeEditor();
        studio.navigate(ghovlz::View::Arrangement);
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 30; ++i)
            ghovlz::paintFrame(*canvas, frame);
        const auto t1 = std::chrono::steady_clock::now();
        const double cold = std::chrono::duration<double, std::milli>(t1 - t0).count() / 30.0;
        const auto t2 = std::chrono::steady_clock::now();
        for (int i = 0; i < 200; ++i)
            ghovlz::paintFrame(*canvas, frame);
        const auto t3 = std::chrono::steady_clock::now();
        const double warm = std::chrono::duration<double, std::milli>(t3 - t2).count() / 200.0;
        std::ofstream bench(fs::path(shotDir) / "frame-times.txt");
        bench << "software canvas arrangement frames\n";
        bench << "first 30 ms " << cold << "\n";
        bench << "next 200 ms " << warm << "\n";
        std::cout << "frame ms cold " << cold << " warm " << warm << "\n";
        return 0;
    }

    return ghovlz::runWindow(frame, smokeTest, localControl && !smokeTest);
}
