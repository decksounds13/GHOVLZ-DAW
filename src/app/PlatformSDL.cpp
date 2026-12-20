#include "app/Platform.h"
#include "app/Loading.h"
#include "ui/StudioPrompt.h"
#include "model/LoadProgress.h"
#include "app/AgentClient.h"
#include "app/AgentKeys.h"
#include "ui/MidiAudition.h"
#include "ui/ScopeTiles.h"
#include "dsp/Devices.h"
#include "dsp/LayerRack.h"
#include <future>
#include "model/Recovery.h"
#include "audio/AudioIO.h"
#include "audio/AsioBackend.h"
#include "audio/InterfaceDetection.h"
#include "audio/DeviceWatcher.h"
#include "app/AudioSession.h"
#include "dsp/PresetFile.h"
#include "dsp/Chains.h"
#include "ui/PluginPatch.h"
#include "midi/MidiIO.h"
#include "host/PluginHost.h"
#include "host/PluginCatalog.h"
#include "ui/ArcEditor.h"
#include "ui/WaveEdit.h"
#include "app/LocalControl.h"
#ifdef _WIN32
#include "ui/Direct2DCanvas.h"
#endif

#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <locale>
#include <memory>
#include <sstream>
#include <string>
#include <utility>

namespace ghovlz {
namespace {

using Window = std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)>;
using Renderer = std::unique_ptr<SDL_Renderer, decltype(&SDL_DestroyRenderer)>;
using Texture = std::unique_ptr<SDL_Texture, decltype(&SDL_DestroyTexture)>;
using Cursor = std::unique_ptr<SDL_Cursor, decltype(&SDL_DestroyCursor)>;
using A = Action;
namespace fs = std::filesystem;

constexpr int minWidth = 960, minHeight = 620;

// Layout preferences are per user, independent of the project and undo history.
std::string layoutPath() {
    std::unique_ptr<char, decltype(&SDL_free)> directory{
        SDL_GetPrefPath("Decksounds", "GHOVLZ DAW"), SDL_free};
    return directory ? std::string(directory.get()) + "layout-v1.conf" : std::string{};
}

#include "app/AudioPanel.inc"

std::string layoutText(const Studio& s) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "GHOVLZ_LAYOUT 11\n" << s.panel << ' '
        << s.panelHeights[1] << ' ' << s.panelHeights[2] << ' ' << s.panelHeights[3] << ' '
        << s.browserWidth << ' ' << int(s.showLibrary) << ' '
        << s.trackHeight << ' ' << s.headerWidth << ' ' << s.velocityHeight << ' ' << s.uiScale << ' ' << int(s.theme)
        << ' ' << s.mixHeight << ' ' << int(s.mixRack);
    s.scope.write(out);
    out << ' ' << s.countInBars << ' ' << int(s.audition.automatic) << ' ' << s.audition.level
        << ' ' << int(s.showOverview) << ' ' << s.panelHeights[4] << ' ' << s.guitarZoom << ' ' << s.guitarWood << ' ' << s.guitarLegend << ' ' << s.guitarSpan << ' ' << int(s.guitarRealistic);
    out << '\n';
    return out.str();
}

bool applyLayout(Studio& s, const std::string& data) {
    std::istringstream in(data);
    in.imbue(std::locale::classic());
    std::string tag;
    int version, panel, library;
    std::array<float, 5> heights{};
    float width, trackHeight, headerWidth;
    if (!(in >> tag >> version >> panel >> heights[1]) || tag != "GHOVLZ_LAYOUT" ||
        (version < 1 || version > 11) || panel < 0 || panel > (version>=11?4:3)) return false;
    if (version == 1) heights[2] = heights[3] = heights[1];
    else if (!(in >> heights[2] >> heights[3])) return false;
    for (float height : heights)
        if (!(height == 0 || (height >= 158 && height <= 2160))) return false;
    if (!(in >> width >> library >> trackHeight >> headerWidth)) return false;
    in >> std::ws;
    float velocity=0;
    if (version >= 2 || !in.eof()) {
        if (!(in >> velocity) || !(velocity==0 || (velocity>=34 && velocity<=280))) return false;
        in >> std::ws;
    }
    int scale=100;
    if(version>=3) {
        if(!(in>>scale) || scale<75 || scale>150 || scale%5) return false;
        in>>std::ws;
    }
    int theme=int(defaultTheme);
    if(version>=4) {
        if(!(in>>theme) || theme<0 || theme>=int(themeNames.size())) return false;
        in>>std::ws;
    }
    float mixHeight=0;
    int mixRack=0;
    if(version>=5) {
        if(!(in>>mixHeight>>mixRack) || !(mixHeight==0 || (mixHeight>=158 && mixHeight<=2160)) ||
           (mixRack!=0 && mixRack!=1)) return false;
        in>>std::ws;
    }
    ScopeStrip strip;
    strip.visible=s.scope.visible;
    if(version>=6) {
        if(!strip.read(in,version)) return false;
        in>>std::ws;
    }
    int countIn=0;
    if(version>=8) {
        if(!(in>>countIn) || (countIn!=0 && countIn!=1 && countIn!=2 && countIn!=4)) return false;
        in>>std::ws;
    }
    int automatic=1,level=75;
    if(version>=9) {
        if(!(in>>automatic>>level) || (automatic!=0 && automatic!=1) || level<0 || level>100) return false;
        in>>std::ws;
    }
    int overview=1;
    if(version>=10) {
        if(!(in>>overview) || (overview!=0 && overview!=1)) return false;
        in>>std::ws;
    }
    int guitarZoom=1,wood=0,legend=0,frets=3,real=1;
    if(version>=11) {
        if(!(in>>heights[4]>>guitarZoom>>wood>>legend>>frets>>real) || !(heights[4]==0 || (heights[4]>=204 && heights[4]<=2160)) ||
            guitarZoom<0 || guitarZoom>3 || wood<0 || wood>2 || real<0 || real>1 || legend<0 || legend>2 || frets<0 || frets>3)return false;
        in>>std::ws;
    }
    if (!in.eof() || !(width >= 150 && width <= 540) ||
        !(trackHeight == 0 || (trackHeight >= 12 && trackHeight <= 1024)) ||
        !(headerWidth == 0 || (headerWidth >= 180 && headerWidth <= 420)) ||
        (library != 0 && library != 1)) return false;
    s.scope.clear(s.e);s.scope=std::move(strip);
    s.showOverview=overview!=0;
    s.countInBars=countIn;
    s.audition.automatic=automatic!=0;
    s.audition.level=level;
    s.uiScale=scale;
    s.mixHeight=mixHeight;
    s.mixRack=mixRack!=0;
    s.theme=UiTheme(theme);
    s.panel = panel;
    s.noteFocus = panel == 3;
    if (panel == 2) s.mixerTop = std::max(0, s.row - 3);
    s.panelHeights = heights; s.guitarZoom=guitarZoom;s.guitarWood=wood;s.guitarLegend=legend;s.guitarSpan=frets;s.guitarRealistic=real!=0;
    s.browserWidth = width;
    s.showLibrary = library != 0;
    s.trackHeight = s.p.arrangeHeight>0?s.p.arrangeHeight:trackHeight;
    s.velocityHeight = velocity;
    s.headerWidth = headerWidth;
    return true;
}

void loadLayout(Studio& s, const std::string& path) {
    if (path.empty()) return;
    auto* file = SDL_IOFromFile(path.c_str(), "rb");
    if (!file) return;
    // Eleven pane widths and the camera can exceed the old 256-byte limit.
    char bytes[4096];
    const auto size = SDL_GetIOSize(file);
    const bool complete = size > 0 && size <= static_cast<Sint64>(sizeof bytes) &&
                          SDL_ReadIO(file, bytes, size_t(size)) == size_t(size);
    SDL_CloseIO(file);
    if (complete) applyLayout(s, std::string(bytes, size_t(size)));
}

void saveLayout(const Studio& s, const std::string& path) {
    if (path.empty()) return;
    const auto data = layoutText(s);
    const auto tmp = path + "." + std::to_string(SDL_GetTicksNS()) + ".tmp";
    if (!SDL_SaveFile(tmp.c_str(), data.data(), data.size()) || !SDL_RenamePath(tmp.c_str(), path.c_str())) {
        std::cerr << "Could not save the window layout: " << SDL_GetError() << '\n';
        SDL_RemovePath(tmp.c_str());
    }
}

struct Display {
    SDL_Window* window;
    Renderer renderer{nullptr, SDL_DestroyRenderer};
    Texture texture{nullptr, SDL_DestroyTexture};
    std::unique_ptr<Canvas> canvas;

    bool meters=false,meterWindow=false,tileWindow=false;
    int requested=100,fitted=100;
    bool resize(int percent) {return resize(percent,SDL_GetWindowDisplayScale(window));}
    bool resize(int percent,float systemScale) {
        int w, h;
        if (!SDL_GetWindowSizeInPixels(window, &w, &h) || w < 1 || h < 1)
            return false;
        // Keep the entire editor reachable on high-DPI laptops.
        requested=percent;
        const float system=std::max(1.f,systemScale);
        const int requiredW=tileWindow?600:meterWindow?360:minWidth,requiredH=tileWindow?400:meterWindow?170:minHeight+(meters?82:0);
        const float scale=std::max(.75f,std::min({system*percent/100.f,float(w)/requiredW,float(h)/requiredH}));
        fitted=int(std::lround(100*scale/system));
#ifdef _WIN32
        if (!canvas) {
            auto* hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                                SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
            if (hwnd)
                canvas = makeDirect2DCanvas(hwnd, w, h, !meterWindow);
        }
        if (canvas && !renderer) {
            resizeDirect2DCanvas(*canvas, w, h);
            setDirect2DDpi(*canvas, static_cast<int>(std::floor(scale * 96)));
            return true;
        }
#endif
        if (!renderer)
            renderer.reset(SDL_CreateRenderer(window, nullptr));
        if (!renderer)
            return false;
        w = std::max(requiredW, static_cast<int>(w / scale));
        h = std::max(requiredH, static_cast<int>(h / scale));
        if (canvas && canvas->width() == w && canvas->height() == h && texture)
            return true;
        texture.reset(SDL_CreateTexture(renderer.get(), SDL_PIXELFORMAT_RGBA32,
                                        SDL_TEXTUREACCESS_STREAMING, w, h));
        if (!texture)
            return false;
        SDL_SetTextureBlendMode(texture.get(), SDL_BLENDMODE_NONE);
        canvas = makeSoftwareCanvas(w, h);
        return true;
    }

    SDL_FPoint point(float x, float y) const {
        int w, h;
        if (!SDL_GetWindowSize(window, &w, &h) || w <= 0 || h <= 0)
            return {-1, -1};
        return {x * canvas->width() / w, y * canvas->height() / h};
    }

    bool draw(Frame& frame, bool editor = false) {
        auto& s=*frame.studio;
        const bool showMeters=!editor && s.scope.visible;
        const bool change=showMeters!=meters;
        meters=showMeters;
        if (s.drag.action!=A::ScaleSlider && (requested!=s.uiScale || change) && !resize(s.uiScale)) return false;
        if (!editor) s.fittedScale=fitted;
        if (editor)
            paintArcWindow(*canvas, *frame.studio);
        else {
            frame.backend = canvas->backendName();
            paintFrame(*canvas, frame);
        }
        return present();
    }
    bool present() {
        if (!renderer) return true;
        return SDL_UpdateTexture(texture.get(), nullptr, softwarePixels(*canvas), canvas->width() * 4)
            && SDL_RenderTexture(renderer.get(), texture.get(), nullptr, nullptr)
            && SDL_RenderPresent(renderer.get());
    }
};

Cursor makeZoomCursor() {
    auto image=makeSoftwareCanvas(26,26);
    image->begin();image->clear({0,0,0,0});
    drawZoomLens(*image,9.5f,9.5f,7.f,{13,15,18},4.1f);
    drawZoomLens(*image,9.5f,9.5f,7.f,{255,244,222},1.95f);
    image->end();
    auto* surface=SDL_CreateSurfaceFrom(26,26,SDL_PIXELFORMAT_RGBA32,
        const_cast<void*>(static_cast<const void*>(softwarePixels(*image))),26*4);
    Cursor result(surface?SDL_CreateColorCursor(surface,9,9):nullptr,SDL_DestroyCursor);
    if(surface)SDL_DestroySurface(surface);
    return result;
}
struct Pointers {
    Cursor lens=makeZoomCursor();
    Cursor hand{SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER), SDL_DestroyCursor};
    Cursor horizontal{SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_EW_RESIZE), SDL_DestroyCursor};
    Cursor vertical{SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_NS_RESIZE), SDL_DestroyCursor};
    Cursor move{SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_MOVE), SDL_DestroyCursor};
    Cursor draw{SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_CROSSHAIR), SDL_DestroyCursor};

    void update(const Studio& s, bool editor) const {
        auto a = s.drag.action;
        if (a == A::None && editor) {
            for (auto it = s.editorTargets.rbegin(); it != s.editorTargets.rend(); ++it)
                if (it->box.contains(s.editorX, s.editorY)) { a = it->action; break; }
        } else if (a == A::None) a = s.hit(s.mx, s.my).action;
        SDL_Cursor* cursor = hand.get();
        switch (a) {
            case A::None: cursor = SDL_GetDefaultCursor(); break;
            case A::Seek: {
                const bool active=s.drag.action==A::Seek;
                const bool beat=(active?s.drag.sub:s.hit(s.mx,s.my).sub)==1;
                cursor=active && s.rulerMode==Studio::RulerMode::Pan?move.get():
                    active && s.rulerMode==Studio::RulerMode::Loop?horizontal.get():
                    beat && lens?lens.get():vertical.get();
                break;
            }
            case A::FadeIn: case A::FadeOut:
                cursor=(s.drag.action==a?s.drag.sub:s.hit(s.mx,s.my).sub)==2?vertical.get():horizontal.get();break;
            case A::Crossfade: case A::HeaderResize: case A::ChannelScrollbar: case A::VocalBlendDrag: case A::PunchFlag:
            case A::ScopeDivider: case A::BrowserResize: case A::ResizeNote: case A::Trim: case A::TakeTrim: case A::Pan:
                cursor = horizontal.get(); break;
            case A::ScopeSize: case A::PanelResize: case A::TrackHeight: case A::VelocityResize:
            case A::Parameter: case A::GainTrim: case A::Volume: case A::Tempo: case A::Send:
            case A::VocalNoteDrag: case A::TrackOffset: case A::Fader: case A::Velocity: cursor = vertical.get(); break;
            case A::Overview: case A::ScopeOrbit: case A::ScopePane: case A::AgentMidiDrag: case A::MidiFileDrag: case A::AutomationPoint: case A::MoveNote: cursor = move.get(); break;
            case A::MoveClip:
                cursor=(!s.altDown && (s.drag.action==a?s.drag.sub:s.hit(s.mx,s.my).sub)==1)?hand.get():move.get();
                break;
            case A::AutomationLane: case A::AddNote: case A::TakeSwipe: case A::PianoSeek: cursor = draw.get(); break;
            default: break;
        }
        if (cursor && cursor != SDL_GetCursor()) SDL_SetCursor(cursor);
    }
};

#include "app/StudioPrompt.inc"

bool discard(SDL_Window* window,const Studio& s) {
    return !s.dirty || ask(window,{PromptKind::Discard,"Discard unsaved changes?",
        "Changes made since the last save will be lost. Cancel to go back and save your work.","Discard changes",s.p.name});
}

bool hasEnding(const std::string& path, const std::string& ending) {
    return path.size() >= ending.size() &&
           SDL_strcasecmp(path.c_str() + path.size() - ending.size(), ending.c_str()) == 0;
}

// Loading is scoped to file I/O, never the trust, recovery or missing-media prompts.
bool loadWithProgress(SDL_Window* window,Studio& s,A action,const std::string& folder,const std::string& audio={}) {
    void* owner=nullptr;
#ifdef _WIN32
    owner=SDL_GetPointerProperty(SDL_GetWindowProperties(window),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr);
#endif
    auto path=fs::u8path(folder);
    if(path.filename()=="project.json" || path.filename().empty())path=path.parent_path();
    const auto bytes=path.filename().u8string();
    beginLoading(owner,bytes.empty()?"Project":std::string(bytes.begin(),bytes.end()));
    struct Dismiss {~Dismiss(){endLoading();}} dismiss;
    return s.file(action,folder,audio);
}

// SDL may invoke this callback on a worker thread. Only the UI thread owns the Studio.
struct Dialog {
    A action = A::None;
    SDL_Window* owner = nullptr;
    A originalAction=A::None;
    std::string originalFolder;
    std::string path;
    bool failed = false;
    std::atomic<bool> ready{false};

    static void SDLCALL selected(void* data, const char* const* paths, int) {
        std::unique_ptr<std::shared_ptr<Dialog>> owner(static_cast<std::shared_ptr<Dialog>*>(data));
        Dialog& result = **owner;
        result.failed = paths == nullptr;
        if (paths && paths[0]) result.path = paths[0];
        result.ready.store(true, std::memory_order_release);
    }

    static std::shared_ptr<Dialog> show(SDL_Window* window, Studio& s) {
        A a = std::exchange(s.request, A::None);
        if (a == A::None) return {};
        s.release();
        if(a==A::OpenRecent) {
            auto d=std::make_shared<Dialog>();
            d->owner=window;d->action=A::Open;
            d->path=std::exchange(s.requestedProject,{});
            d->ready.store(true);
            return d;
        }
        if(a==A::AgentKey || a==A::AgentForget) {
            if(s.sound.busy || s.sound.studio || s.e.recording()) return {};
            void* hwnd=nullptr;
#ifdef _WIN32
            hwnd=SDL_GetPointerProperty(SDL_GetWindowProperties(window),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr);
#endif
            if(a==A::AgentKey) configureAgentKey(hwnd,s.sound.message);
            else if(ask(window,{PromptKind::Discard,"Forget the Assistant key?","Remove the session key and any GHOVLZ key saved for your Windows user. Environment keys stay in place.","Forget key",{}}))
                forgetAgentKey(s.sound.message);
            s.sound.keySource=agentKeySource();
            s.sound.configured=!s.sound.keySource.empty();
            return {};
        }
        if(a==A::RebuildNew) {
            if(!s.dirty || ask(window,{PromptKind::Discard,"Create the rebuilt project?","This closes the current project and discards unsaved changes.","Discard and create",s.p.name}))
                s.applyRebuild();
            return {};
        }
        if(a==A::MixNew) {
            if(!s.dirty || ask(window,{PromptKind::Discard,"Create a project from this analysis?",
                "This closes the current project and discards unsaved changes.","Discard and create",s.p.name})) s.addMixTracks(true);
            return {};
        }
        if (a == A::NewProject) {
            if (discard(window, s)) {
                auto p = Project::makeEmpty();
                p.name = "Untitled";
                p.metronome = false;
                s.reset(std::move(p));
                s.status = "Add a track or drop a WAV file";
            }
            return {};
        }
        const bool midi=a==A::MixSave || a==A::AgentSave || a==A::MidiClipSave;
        const bool wtSave=a==A::WaveExport || a==A::WaveCycle;
        const bool wav = wtSave || a==A::WaveImport || a == A::Import || a == A::Export || a==A::MixFile;
        const bool patch = a == A::SavePatch || a == A::LoadPatch;
        const bool preset = a == A::SavePreset || a == A::LoadPreset;
        const bool rack=a==A::LayerSave;
        const bool chain = a == A::SaveChain || a == A::LoadChain;
        const char* title = a == A::PortableCopy ? "Save Portable Copy - choose a parent folder for a new project" :
                            a == A::SaveStems ? "Choose a parent folder for new stem WAVs" :
                            a == A::PreviousSave ? "Open the previous save from a project folder" :
                            a == A::Open ? "Open a GHOVLZ project folder" :
                            a == A::BankFolder ? (s.bank.source==PreviewBank::Vst ?
                                "Choose a folder of preset files for this plug-in" : "Choose a folder of patches, presets and chains") :
                            a == A::LocateAudio ? "Locate the folder containing the missing WAV files" :
                            a == A::WaveFolder ? "Add a folder of WAV samples to the Library" :
                            a == A::MidiFolder ? "Add a folder of MIDI files to the Library" :
                            a == A::MidiClipSave ? "Save clip to your MIDI library" :
                            a == A::PluginAddFolder ? "Choose a trusted plug-in folder" :
                            rack ? "Save instrument or effect rack (.ghrack)" :
                            a == A::SaveChain ? "Save effect chain (.ghchain.json)" :
                            a == A::LoadChain ? (s.chainAppend ? "Append effect chain" : "Replace effect chain") :
                            a == A::LoadPreset ? "Load device preset (.ghpreset.json)" :
                            a == A::SavePreset ? "Save device preset (.ghpreset.json)" :
                            a == A::LoadPatch ? "Load an ARC patch (.arc.json)" :
                            a == A::SavePatch ? "Save ARC patch (.arc.json)" :
                            a == A::AgentSave ? "Save generated MIDI clip" :
                            midi ? "Save transcription as a MIDI file" :
                            a==A::WaveImport ? "Import WAV into ARC wavetable" :
                            wtSave ? "Export ARC wavetable WAV" :
                            a == A::MixFile ? "Choose a mixed WAV file" :
                            a == A::Import ? "Import a WAV file" :
                            a == A::Export ? "Export stereo WAV" :
                            "Choose a new folder for the project";
        auto props = SDL_CreateProperties();
        if (!props) { s.status = "Cannot create the file picker"; return {}; }
        SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, window);
        SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, title);
        if (midi || wav || patch || preset || chain || rack) {
            // SDL filters accept a single extension. Check compound suffixes after selection.
            static SDL_DialogFileFilter midiFilter{"MIDI file", "mid"};
            static SDL_DialogFileFilter audioFilter{"WAV audio", "wav"};
            static SDL_DialogFileFilter patchFilter{"ARC patches (.arc.json)", "json"};
            static SDL_DialogFileFilter presetFilter{"Device presets (.ghpreset.json)", "json"};
            static SDL_DialogFileFilter rackFilter{"Instrument and effect racks","ghrack"};
            static SDL_DialogFileFilter chainFilter{"Effect chains (.ghchain.json)", "json"};
            SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER,
                                   rack ? &rackFilter : midi ? &midiFilter : chain ? &chainFilter : preset ? &presetFilter : patch ? &patchFilter : &audioFilter);
            SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, 1);
        }
        if (midi) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, a==A::MidiClipSave?"Clip.mid":a==A::AgentSave?"Phrase.mid":"Transcription.mid");
        if(wtSave) SDL_SetStringProperty(props,SDL_PROP_FILE_DIALOG_LOCATION_STRING,a==A::WaveCycle?"Cycle.wav":"Wavetable.wav");
        if (a == A::Export) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, "Mixdown.wav");
        if (a == A::SavePatch) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, "Patch.arc.json");
        if (a == A::SavePreset) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, "Preset.ghpreset.json");
        if (rack) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, "Rack.ghrack");
        if (a == A::SaveChain) SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, "Chain.ghchain.json");
        auto dialog = std::make_shared<Dialog>();
        dialog->owner = window;
        dialog->action = a;
        const bool open = a==A::WaveImport || a == A::MixFile || a == A::Import || a == A::LoadPatch || a == A::LoadPreset || a == A::LoadChain;
        const bool save = wtSave || rack || midi || a == A::Export || a == A::SavePatch || a == A::SavePreset || a == A::SaveChain;
        const auto kind = open ? SDL_FILEDIALOG_OPENFILE : save ? SDL_FILEDIALOG_SAVEFILE : SDL_FILEDIALOG_OPENFOLDER;
        SDL_ShowFileDialogWithProperties(kind, selected, new std::shared_ptr<Dialog>(dialog), props);
        SDL_DestroyProperties(props);
        return dialog;
    }

    void apply(Studio& s) {
        auto* window = owner;
        if (failed) { s.status = "File picker unavailable"; return; }
        if (path.empty()) return;
        if(action==A::PortableCopy) {
            const bool ok=s.file(action,path);
            ask(window,{ok?PromptKind::Result:PromptKind::Error,
                ok?"Portable copy saved":"Portable copy not saved",s.status,"Done",{}});
            s.status=s.status.substr(0,s.status.find('\n'));
            return;
        }
        if(action==A::BankFolder) {s.addBankPath(path,true);return;}
        if(action==A::MidiFolder || action==A::WaveFolder) {s.file(action,path);return;}
        if (action == A::PluginAddFolder) {
            if (s.pluginCatalog) {
                s.pluginCatalog->addFolder(path);
                s.pluginScroll = 0;
                s.targets.clear();
            } else s.status = "Plug-in catalog unavailable";
            return;
        }
        if(action==A::Open || action==A::PreviousSave || action==A::LocateAudio) {
            const bool locate=action==A::LocateAudio;
            if(!locate && !discard(window,s)) return;
            const auto open=locate?originalAction:action;
            const auto& folder=locate?originalFolder:path;
            const std::string audio=locate?path:"";
            s.missingWavs.clear();
            if(loadWithProgress(window,s,open,folder,audio)) return;
            if(s.request==A::OpenPlugins || s.request==A::PreviousPlugins) {
                const auto approved=std::exchange(s.request,A::None);
                if(ask(window,projectTrust(folder)))
                    loadWithProgress(window,s,approved,folder,audio);
                else s.status="Project open cancelled";
            } else if(!s.missingWavs.empty()) {
                const bool device=std::any_of(s.missingWavs.begin(),s.missingWavs.end(),[](const std::string& f){
                    return f.starts_with("Devices/") || f.starts_with("Samples/") || !f.ends_with(".wav");
                });
                std::string message=std::to_string(s.missingWavs.size())+" missing or incompatible project files";
                for(size_t i=0;i<std::min<size_t>(s.missingWavs.size(),5);++i)
                    message+="\n"+s.missingWavs[i];
                if(s.missingWavs.size()>5) message+="\n...";
                if(device) {
                    message+="\n\nRestore the missing files in the portable project folder and reopen it. The current project is unchanged.";
                    ask(window,{PromptKind::Error,"Portable files unavailable",message,"Close",projectLeaf(folder)});
                    return;
                }
                message+="\n\nChoose a folder with matching filenames to open a recovered copy? Your current session stays open until every file is found.";
                if(ask(window,{PromptKind::Confirm,"Locate missing audio?",message,"Locate audio",projectLeaf(folder)})) s.request=A::LocateAudio;
            }
            return;
        }
        if(action==A::LayerSave) {
            auto* d=s.p.findDevice(s.presetDevice);
            if(!d || !isLayerRack(d->type)) {s.status="The rack is no longer available";return;}
            if(!hasEnding(path,".ghrack")) {
                path+=".ghrack";
                std::error_code ec;
                if(fs::exists(fs::u8path(path),ec) && !replaceFile(window,"Replace the existing rack?",path)) return;
                if(ec) {s.status="Cannot access the destination";return;}
            }
            auto snapshot=*d;
            s.e.snapshotDevice(snapshot);
            const auto name=fs::u8path(path).stem().u8string();
            snapshot.name.assign(name.begin(),name.end());
            std::string error;
            if(!saveRackFile(fs::u8path(path),snapshot,error)) s.status=error;
            else if(s.addBankPath(path,false)) s.status="Saved to Library   /   Presets > Racks";
            return;
        }
        const bool chain = action == A::SaveChain || action == A::LoadChain;
        if (chain || action == A::SavePreset || action == A::LoadPreset) {
            const bool saving = action == A::SavePreset || action == A::SaveChain;
            const std::string extension = chain ? ".ghchain" : ".ghpreset";
            if (!hasEnding(path, extension + ".json")) {
                if (!saving) { s.status = "Choose a " + extension + ".json file"; return; }
                // The picker may add .json. It only confirms the original name.
                if (hasEnding(path, ".json")) path.resize(path.size() - 5);
                if (!hasEnding(path, extension)) path += extension;
                path += ".json";
                std::error_code ec;
                const char* question = chain ? "Replace the existing effect chain?" : "Replace the existing device preset?";
                if (fs::exists(fs::u8path(path), ec) && !replaceFile(window,question,path))
                    return;
                if (ec) { s.status = "Unable to access the destination"; return; }
            }
            const auto file = fs::u8path(path);
            std::string error;
            if (chain) {
                if (saving) {
                    if(saveChainFile(file,s.currentChain(s.chainRow),error)) {
                        if(s.addBankPath(path,false)) s.status="Saved to Library   /   Presets > Chains";
                    } else s.status=error;
                } else {
                    EffectChain loaded;
                    if (loadChainFile(file, loaded, error)) s.applyChain(s.chainRow, loaded);
                    else s.status = error;
                }
                return;
            }
            auto* device = s.e.device(s.presetDevice);
            if (!device) { s.status = "The selected device is unavailable"; return; }
            if (saving) {
                const bool vst=device->type=="vst3" || device->type=="vst2";
                if(vst?savePluginPatch(s,file,s.presetDevice,error):savePresetFile(file,*device,error)) {
                    if(s.addBankPath(path,false)) s.status="Saved to Library   /   Presets > User";
                } else s.status=error;
            } else {
                std::map<std::string, float> values;
                std::string tables;
                if (loadPresetFile(file, *device, values, error,false,&tables))
                    s.applyPresetValues(s.presetDevice, values,tables);
                else
                    s.status = error;
            }
            return;
        }
        const bool patch = action == A::SavePatch;
        const bool midi=action==A::MixSave || action==A::AgentSave || action==A::MidiClipSave;
        const std::string suffix = midi ? ".mid" : patch ? ".arc.json" : ".wav";
        const bool hasSuffix = hasEnding(path, suffix);
        // The native save picker confirms only the exact path the user entered.
        if ((midi || patch || action==A::WaveExport || action==A::WaveCycle || action == A::Export) && !hasSuffix) {
            path += suffix;
            std::error_code ec;
            const char* question = midi ? "Replace the existing MIDI file?" : patch ? "Replace the existing ARC patch?" : "Replace the existing WAV file?";
            if (fs::exists(fs::u8path(path), ec) && !replaceFile(window,question,path)) return;
            if (ec) { s.status = "Unable to access the destination"; return; }
        }
        if(s.file(action,path) && patch) s.addBankPath(path,false);
    }
};

// Only the active surface's hit targets and cursor belong to an input event.
struct EditorInput {
    Studio& s;
    void exchange() {
        std::swap(s.targets, s.editorTargets);
        std::swap(s.mx, s.editorX);
        std::swap(s.my, s.editorY);
    }
    explicit EditorInput(Studio& studio) : s(studio) { exchange(); }
    ~EditorInput() { exchange(); }
};

struct Input {
    SDL_Keycode held = 0;
    bool childDrag = false;
    std::map<SDL_Keycode,int> computerHeld;
    std::string titleId;
    void releaseComputer(Studio& s) {
        for(auto [k,n]:computerHeld)s.e.pushScreenKey(n,false);
        computerHeld.clear();
    }
    bool playKey(Studio& s,SDL_Keycode key) {
        if(key==SDLK_Z || key==SDLK_X) {
            s.computerOctave=std::clamp(s.computerOctave+(key==SDLK_Z?-1:1),-1,8);
            s.status="Keyboard octave   /   "+std::to_string(s.computerOctave);return true;
        }
        if(key==SDLK_C || key==SDLK_V) {
            s.computerVelocity=std::clamp(s.computerVelocity+(key==SDLK_C?-20:20),1,127);
            s.status="Keyboard velocity   /   "+std::to_string(s.computerVelocity);return true;
        }
        constexpr SDL_Keycode keys[]={SDLK_A,SDLK_W,SDLK_S,SDLK_E,SDLK_D,SDLK_F,SDLK_T,SDLK_G,
            SDLK_Y,SDLK_H,SDLK_U,SDLK_J,SDLK_K,SDLK_O,SDLK_L,SDLK_P,SDLK_SEMICOLON};
        for(int i=0;i<int(std::size(keys));++i)if(keys[i]==key) {
            const int note=(s.computerOctave+2)*12+i;
            if(note<128 && computerHeld.emplace(key,note).second)s.e.pushScreenKey(note,true,s.computerVelocity);
            return true;
        }
        return false;
    }
    bool replaceName = false;
    bool searchTyping = false;

    static bool nativePicker(const Studio& s) {
        return s.picking && s.routeRow<0 && !s.settingsOpen && !s.chainPicking && !s.automationPicking && s.presetDevice.empty();
    }
    void syncSearch(Studio& s, SDL_Window* window) {
        if (!s.pluginBrowserOpen || s.pluginSetup || s.pluginTab==3) s.pluginSearchFocus=false;
        if(s.pluginBrowserOpen || s.tagOpen || s.midiBindingsOpen ||
           (s.picking && !nativePicker(s)) || (!s.picking && !s.showLibrary)) s.nativeSearchFocus=false;
        if(s.picking || s.tagOpen || s.pluginBrowserOpen || s.nativeSearchFocus || s.renaming || s.analysis.open || s.exportOpen || s.midiBindingsOpen || s.view!=View::Assistant)
            s.sound.typing=false;
        bool typing=s.pluginSearchFocus || s.nativeSearchFocus || s.tagOpen || s.sound.typing;
        if(searchTyping==typing) return;
        if(!typing) {
            if(!s.renaming) SDL_StopTextInput(window);
            searchTyping=false;
        } else if(SDL_StartTextInput(window)) searchTyping=true;
        else {
            s.pluginSearchFocus=s.nativeSearchFocus=s.sound.typing=false;
            s.status="Text input unavailable";
        }
    }

    static std::string& query(Studio& s) {
        return s.tagOpen?s.tagQuery:s.nativeSearchFocus?s.nativeQuery:s.pluginQuery;
    }
    static void queryChanged(Studio& s) {
        if(s.tagOpen) s.tagError.clear();
        else if(s.nativeSearchFocus) {s.nativeCursor=-1;s.libraryTop=s.pickerTop=0;}
        else {s.pluginCursor=-1;s.pluginScroll=0;}
        s.targets.clear();
    }
    static void searchText(Studio& s, const char* str) {
        if(!str || !(s.pluginSearchFocus || s.nativeSearchFocus || s.tagOpen)) return;
        auto& field=query(s);
        auto length=SDL_utf8strlen(field.c_str());
        while(*str && length<96) {
            const auto code=SDL_StepUTF8(&str,nullptr);
            if(code<32 || code==127) break;
            char utf8[4];
            auto* end=SDL_UCS4ToUTF8(code,utf8);
            field.append(utf8,static_cast<size_t>(end-utf8));
            ++length;
        }
        queryChanged(s);
    }
    static void editQuery(Studio& s,const SDL_KeyboardEvent& event) {
        const bool ctrl=event.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI);
        auto& field=query(s);
        if(event.key==SDLK_V && ctrl && !event.repeat) {
            std::unique_ptr<char,decltype(&SDL_free)> paste{SDL_GetClipboardText(),SDL_free};
            searchText(s,paste.get());
        } else if(event.key==SDLK_BACKSPACE && !field.empty()) {
            const char* end=field.c_str()+field.size();
            SDL_StepBackUTF8(field.c_str(),&end);
            field.resize(ctrl?0:size_t(end-field.c_str()));
            queryChanged(s);
        } else if(event.key==SDLK_TAB && !event.repeat)
            s.run(s.tagOpen?A::TagComplete:s.nativeSearchFocus?A::NativeComplete:A::PluginComplete,0);
    }

    static void focusSearch(Studio& s) {
        if (!s.pluginBrowserOpen || s.pluginSetup) return;
        if (s.pluginTab == 3) s.run(A::PluginTab, 0);
        s.run(A::PluginSearch);
    }

    static void browserKey(Studio& s, const SDL_KeyboardEvent& event) {
        const bool ctrl = event.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI);
        const auto key = event.key;
        if (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) {
            const int page=s.pluginMenu?s.pluginMenuRows:s.pluginRows;
            s.run(A::PluginScroll, key == SDLK_PAGEUP ? -page : page);
        } else if (!s.pluginSetup) {
            if (key == SDLK_ESCAPE && !event.repeat) {
                if (s.pluginMenu) s.run(A::PluginDismiss);
                else if (s.pluginSearchFocus) s.pluginSearchFocus = false;
                else s.run(A::PluginClose);
            } else if (key==SDLK_UP || key==SDLK_DOWN) {
                s.run(A::PluginMove,key==SDLK_UP?-1:1);
            } else if ((key==SDLK_RETURN || key==SDLK_KP_ENTER) && !event.repeat) {
                s.run(A::PluginAccept);
            } else if (key == SDLK_F && ctrl && !event.repeat) {
                focusSearch(s);
            } else if(s.pluginSearchFocus) editQuery(s,event);
        }
    }

    void release(Studio& s) {
        held = 0;
        s.release();
    }

    void finishName(Studio& s, SDL_Window* window, bool commit) {
        if (!s.renaming) return;
        s.renaming = false;
        SDL_StopTextInput(window);
        if(std::exchange(s.editingPan,false)){
            if(commit && !s.setPanText(s.row,s.renameText))s.status="Enter C, L1 to L100 or R1 to R100";
            return;
        }
        const bool renameClip=std::exchange(s.renameClip,false);
        const auto first = s.renameText.find_first_not_of(" \t");
        if (!commit || first == std::string::npos) return;
        const auto last = s.renameText.find_last_not_of(" \t");
        auto name = s.renameText.substr(first, last - first + 1);
        if(renameClip) {
            if(auto* c=s.selected();c && c->name!=name) {
                s.checkpoint();c->name=std::move(name);s.status="Renamed "+c->name;
            }
            return;
        }
        if (auto* t = s.track(s.row); t && t->name != name) {
            s.checkpoint();
            t->name = std::move(name);
            s.status = "Renamed " + t->name;
        }
    }

    bool editName(const SDL_Event& event, Studio& s, SDL_Window* window) {
        if (!s.renaming) {
            if (event.type != SDL_EVENT_KEY_DOWN || (s.picking || s.headerPopup.open() || s.fileMenu || s.timeSelection.menu || s.midiBindingsOpen || s.drag.action!=A::None || !(event.key.key==SDLK_R && (event.key.mod&SDL_KMOD_CTRL) && !(event.key.mod&(SDL_KMOD_SHIFT|SDL_KMOD_ALT)))) || event.key.repeat) return false;
            if (s.e.recording()) { s.status = "Stop recording before renaming"; return true; }
            auto* t = s.track(s.row);
            if (!t) return true;
            release(s);
            if (!SDL_StartTextInput(window)) { s.status = "Text input unavailable"; return true; }
            s.renameClip=s.view==View::Arrangement && s.focus==Studio::Focus::Timeline && s.selected() && !s.pianoFocused() && !s.automationFocus;
            if(s.focus==Studio::Focus::Rack || s.focus==Studio::Focus::Slot || s.pianoFocused() || s.automationFocus){
                SDL_StopTextInput(window);return true;
            }
            s.renameText = s.renameClip?s.selected()->name:t->name;
            replaceName = s.renaming = true;
            s.status.clear();
            return true;
        }
        if (event.type == SDL_EVENT_TEXT_INPUT && event.text.text) {
            if (replaceName) s.renameText.clear();
            replaceName = false;
            if (SDL_utf8strlen(s.renameText.c_str()) + SDL_utf8strlen(event.text.text) <= 48)
                s.renameText += event.text.text;
        } else if (event.type == SDL_EVENT_KEY_DOWN) {
            const auto key = event.key.key;
            if(key==SDLK_TAB && !s.editingPan && !s.renameClip && !event.key.repeat) {
                const int row=s.row+(event.key.mod&SDL_KMOD_SHIFT?-1:1);
                finishName(s,window,true);
                if(auto* t=s.track(row);t && row>=0 && row<int(s.p.tracks.size()) && SDL_StartTextInput(window)){
                    s.select(row);s.focus=Studio::Focus::Track;s.renameText=t->name;
                    s.renaming=replaceName=true;s.revealTrack=true;titleId=t->id;
                }
            } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_ESCAPE) {
                finishName(s, window, key != SDLK_ESCAPE);
            } else if (key == SDLK_BACKSPACE || key == SDLK_DELETE) {
                if (replaceName) s.renameText.clear();
                else if (!s.renameText.empty()) {
                    const char* end = s.renameText.c_str() + s.renameText.size();
                    SDL_StepBackUTF8(s.renameText.c_str(), &end);
                    s.renameText.resize(end - s.renameText.c_str());
                }
                replaceName = false;
            } else if (key == SDLK_A && (event.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI))) {
                replaceName = true;
            } else if (key == SDLK_END || key == SDLK_RIGHT) {
                replaceName = false;
            }
        } else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_DROP_FILE) {
            finishName(s, window, true);
            return false;
        } else if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
            finishName(s, window, false);
        }
        return true;
    }

    void editorKey(Studio& s, const SDL_KeyboardEvent& event) {
        if (event.repeat) return;
        const auto key = event.key;
        if (event.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) {
            if (key == SDLK_Z) s.run(event.mod & SDL_KMOD_SHIFT ? A::Redo : A::Undo);
            if (key == SDLK_Y) s.run(A::Redo);
            if (key == SDLK_S) s.run(A::SavePatch);
            if (key == SDLK_O) s.run(A::LoadPatch);
            if (key == SDLK_M) s.run(A::MidiLearn);
            if (key == SDLK_A && (event.mod & SDL_KMOD_SHIFT)) s.run(A::AutoRecord);
            return;
        }
        if (key == SDLK_SPACE) { s.run(A::Play); return; }
        if(s.arcPage==4 && (!s.wt || !s.wt->menu) && (key==SDLK_LEFT || key==SDLK_RIGHT || key==SDLK_DELETE)) {
            auto command=key==SDLK_LEFT?WT::Prev:key==SDLK_RIGHT?WT::Next:WT::Remove;
            wavePress(s,{{},A::WaveEdit,int(command)},false,false);return;
        }
        static constexpr SDL_Keycode keys[] = {
            SDLK_A, SDLK_W, SDLK_S, SDLK_E, SDLK_D, SDLK_F, SDLK_T, SDLK_G, SDLK_Y,
            SDLK_H, SDLK_U, SDLK_J, SDLK_K, SDLK_O, SDLK_L, SDLK_P, SDLK_SEMICOLON
        };
        for (int j = 0; j < int(std::size(keys)); ++j) {
            if (keys[j] != key) continue;
            held = key;
            childDrag = true;
            s.run(A::Key, s.editorRow(), s.editorSlot(), std::clamp(12 * (s.arcOctave + 1) + j, 0, 127));
            return;
        }
    }

    void shortcut(Studio& s, const SDL_KeyboardEvent& event) {
        if (event.repeat && event.key!=SDLK_LEFT && event.key!=SDLK_RIGHT && event.key!=SDLK_UP && event.key!=SDLK_DOWN) return;
        const SDL_Keycode key = event.key;
        if(s.headerPopup.open()){
            s.headerPopup={};s.targets.clear();return;
        }
        if(s.timeSelection.menu) {
            if(key==SDLK_ESCAPE){s.timeSelection.menu=false;s.targets.clear();return;}
            if(key==SDLK_RETURN){s.run(A::LoopClip);return;}
            return;
        }
        if(key==SDLK_ESCAPE && s.view==View::Arrangement && s.timeSelection.active() && !s.picking && !s.renaming) {
            s.select(s.row);return;
        }
        if(s.fileMenu) {
            if(key==SDLK_ESCAPE) {s.run(A::FileMenu);return;}
            if(key>=SDLK_1 && key<=SDLK_8 && !(event.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT))) {
                s.run(A::OpenRecent,int(key-SDLK_1));return;
            }
            return;
        }
        if(s.midiBindingsOpen) {
            if(key==SDLK_ESCAPE || key==SDLK_RETURN) s.run(A::MidiBindings);
            if(key==SDLK_RIGHT || key==SDLK_PAGEDOWN) s.run(A::MidiBindingPage,1);
            if(key==SDLK_LEFT || key==SDLK_PAGEUP) s.run(A::MidiBindingPage,-1);
            if(key==SDLK_M && (event.mod & (SDL_KMOD_CTRL|SDL_KMOD_GUI))) s.run(A::MidiLearn);
            return;
        }
        if(s.midiLearn && key==SDLK_ESCAPE && !s.picking) {s.run(A::MidiLearn);return;}
        if (s.picking) {
            if (s.settingsOpen) {
                if(s.scope.settings) {
                    if(key==SDLK_ESCAPE) s.run(A::ScopeSettings,0);
                    else if(key==SDLK_RETURN || (key==SDLK_COMMA && (event.mod & (SDL_KMOD_CTRL|SDL_KMOD_GUI)))) s.run(A::Settings);
                    return;
                }
                if(s.audioPanel.open) {
                    if(s.audioPanel.menu) {
                        if(key==SDLK_ESCAPE)s.run(A::AudioList,0);
                        if(key==SDLK_UP||key==SDLK_DOWN)s.run(A::AudioCursor,key==SDLK_UP?-1:1);
                        if(key==SDLK_PAGEUP||key==SDLK_PAGEDOWN)s.run(A::AudioCursor,key==SDLK_PAGEUP?-8:8);
                        if((key==SDLK_RETURN||key==SDLK_KP_ENTER)&&!event.repeat)s.run(A::AudioChoose,-1);
                        return;
                    }
                    if(key==SDLK_ESCAPE) s.run(A::AudioSetup);
                    if((key==SDLK_RETURN || key==SDLK_KP_ENTER) && !event.repeat) s.run(A::AudioApply);
                    return;
                }
                if (key==SDLK_ESCAPE || key==SDLK_RETURN || (key==SDLK_COMMA && (event.mod & (SDL_KMOD_CTRL|SDL_KMOD_GUI)))) s.run(A::Settings);
                if (key==SDLK_LEFT || key==SDLK_MINUS) s.run(A::UiScale,s.uiScale-5);
                if (key==SDLK_RIGHT || key==SDLK_EQUALS) s.run(A::UiScale,s.uiScale+5);
                if (key==SDLK_0) s.run(A::UiScale,100);
            } else if (key == SDLK_ESCAPE) s.run(A::BrowseInsert, -1);
            else if(s.routeRow>=0) {
                if(key==SDLK_PAGEUP || key==SDLK_PAGEDOWN) s.run(A::RoutePage,key==SDLK_PAGEUP?-1:1);
            }
            else if (s.automationPicking) {
                if (key == SDLK_RIGHT || key == SDLK_PAGEDOWN) s.run(A::AutomationPage, 1);
                if (key == SDLK_LEFT || key == SDLK_PAGEUP) s.run(A::AutomationPage, -1);
            }
            return;
        }
        bool shift = event.mod & SDL_KMOD_SHIFT;
        const bool alt=event.mod&SDL_KMOD_ALT;
        const bool ctrl=event.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI);
        const bool arrange=s.view==View::Arrangement;
        const bool piano=s.pianoFocused();
        using Focus=Studio::Focus;
        const bool timeline=arrange && s.focus==Focus::Timeline && !piano && !s.automationFocus;
        const bool edit=timeline || piano;
        const int dx=(key==SDLK_RIGHT)-(key==SDLK_LEFT);
        const int dy=(key==SDLK_DOWN)-(key==SDLK_UP);
        if(s.drag.action!=A::None) {
            if(key==SDLK_SPACE && !ctrl && !alt)s.run(A::Play);
            return;
        }
        if(!ctrl && !alt && s.computerKeys) {
            if(!shift && playKey(s,key))return;
            if(shift && key>=SDLK_A && key<=SDLK_Z)shift=false;
        }
        if(shift && (alt!=ctrl) && key==SDLK_F && (arrange || piano)) {
            s.followPlayhead=!s.followPlayhead;s.status=s.followPlayhead?"Follow playback":"Follow off";return;
        }
        const int zoom=(key==SDLK_EQUALS || key==SDLK_PLUS || key==SDLK_KP_PLUS)-(key==SDLK_MINUS || key==SDLK_KP_MINUS);
        if(alt && ctrl) {
            if(key==SDLK_BACKSPACE && timeline && !shift)s.clearSelectionFades();
            else if(key==SDLK_T)s.run(A::NewReturn,s.row,1);
            else if(key==SDLK_F && timeline)s.fadeRange();
            else if(key==SDLK_B || key==SDLK_5)s.run(A::ToggleLibrary);
            else if(key==SDLK_O && s.overviewView())s.run(A::ToggleOverview);
            else if(key==SDLK_U && arrange)s.run(A::ToggleTakes,s.row);
            else if(key==SDLK_D || key==SDLK_4) {
                if(arrange)s.run(A::Panel,1);
                else if(s.view==View::Mixer)s.run(A::MixRack);
                else s.navigate(s.view==View::Device?s.deviceReturn:View::Device);
            } else if(key==SDLK_M) {
                if(arrange)s.run(A::Panel,2);
                else if(s.view==View::Perform)s.run(A::MixRack);
                else s.navigate(s.view==View::Mixer?View::Arrangement:View::Mixer);
            } else if(key==SDLK_3) {
                if(arrange)s.run(A::Panel,3);else s.navigate(s.view==View::Piano?View::Arrangement:View::Piano);
            }
            return;
        }
        if(alt) {
            if(shift && key==SDLK_M)s.navigate(View::Mixer);
            else if(shift)return;
            else if(key==SDLK_G){
                if(!arrange){s.navigate(View::Arrangement);s.panel=0;}
                s.run(A::Panel,4);
            } else if(key==SDLK_U && arrange && !s.e.recording()){
                for(auto& t:s.p.tracks)if(t.folded){t.folded=false;s.markEdited();}
                s.targets.clear();
            } else if(zoom && arrange && !piano)s.adjustHeight(zoom);
            else if(key==SDLK_1)s.navigate(View::Session);
            else if(key==SDLK_2)s.navigate(View::Arrangement);
            else if(key==SDLK_3 || key==SDLK_4) {
                const int dock=key==SDLK_3?3:1;
                if(arrange) {
                    if(s.panel!=dock)s.run(A::Panel,dock);
                    s.noteFocus=dock==3;s.automationFocus=false;
                    s.focus=dock==1?Focus::Rack:Focus::Timeline;
                } else s.navigate(dock==3?View::Piano:View::Device);
            } else if(key==SDLK_5)s.run(A::NativeSearch);
            return;
        }
        if(!ctrl && !shift && key>=SDLK_F1 && key<=SDLK_F8) {
            int n=int(key-SDLK_F1);if(n<int(s.p.tracks.size()))s.run(A::Mute,n);return;
        }
        if(key==SDLK_PAGEUP || key==SDLK_PAGEDOWN) {
            int dir=key==SDLK_PAGEUP?1:-1;
            if(piano){
                if(!ctrl)s.run(A::PitchScroll,dir*(shift?1:s.pianoRows));
                else if(auto* c=s.selected())s.pianoLeft=std::clamp(s.pianoLeft-dir*s.pianoSpan,0.,std::max(0.,c->lengthQ-s.pianoSpan));
            } else if(!ctrl && s.view==View::Session)s.sessionKey(0,-8*dir,false,false);
            else if(!ctrl && arrange)s.run(A::TrackScroll,-dir*std::max(1,s.rowsVisible-1));
            return;
        }
        if(!ctrl && !shift && (key==SDLK_HOME || key==SDLK_END)){
            if(piano){
                if(auto* c=s.selected()){
                    s.pianoLeft=key==SDLK_HOME?0:std::max(0.,c->lengthQ-s.pianoSpan);
                    if(!s.e.recording()){s.playAnchor=c->startQ+(key==SDLK_END?c->lengthQ:0);s.e.seek(s.playAnchor);}
                }
                return;
            }
            if(s.view==View::Session){s.sessionKey(key==SDLK_HOME?-99999:99999,0,false,false);return;}
            if(arrange && key==SDLK_END && !s.e.recording()){
                s.playAnchor=s.end();s.e.seek(s.playAnchor);s.left=std::max(0.,s.playAnchor-s.span*.95);return;
            }
        }
        if(!ctrl && arrange && !piano && s.focus==Focus::Track && (dx || zoom || key==SDLK_U)){
            auto* t=s.track(s.row);
            if(t && t->type==TrackType::Group){
                if(key==SDLK_U || t->folded==(dx+zoom>0))s.run(A::FoldGroup,s.row);
                return;
            }
        }
        if((dx||dy) && (!ctrl || (piano && dy))) {s.nudge(dx,dy,shift,ctrl);return;}
        if(ctrl) {
            if(zoom){s.run(A::UiScale,s.uiScale+zoom*5);return;}
            if(!shift && (key==SDLK_0 || (key>=SDLK_6 && key<=SDLK_9))){
                s.run(A::LaunchGrid,key==SDLK_0?0:key==SDLK_6?4:key==SDLK_7?3:key==SDLK_8?1:2);return;
            }
            if(key>=SDLK_1 && key<=SDLK_5 && !shift){s.gridCommand(int(key-SDLK_1)+1);return;}
            switch(key) {
                case SDLK_F8: if(shift)s.run(A::Scope);break;
                case SDLK_F10: if(shift)s.run(A::Performance);break;
                case SDLK_G:
                    if(s.focus==Focus::Rack && !piano && !s.e.recording()) {
                        auto* t=s.track(s.row);
                        if(t)for(int j=0;j<int(t->devices.size());++j)if(t->devices[j].id==s.focusDeviceId){
                            if(shift)s.run(A::LayerExtract,j);
                            else {s.keyboardGroup=true;s.run(A::LayerGroup);s.keyboardGroup=false;}
                            break;
                        }
                    } else if(!piano && (arrange || s.view==View::Mixer))s.run(shift?A::UngroupTracks:A::GroupTracks,s.row);
                    break;
                case SDLK_P: if(shift)s.run(A::PluginBrowser,s.row);break;
                case SDLK_Q: if(!shift && !s.e.recording()){SDL_Event quit{};quit.type=SDL_EVENT_QUIT;SDL_PushEvent(&quit);}break;
                case SDLK_DELETE:if(!shift && arrange && s.automationFocus && s.automationOpen && !piano)s.run(A::ClearAutomation);break;
                case SDLK_SPACE:
                    if(s.e.recording())break;
                    if(shift){s.playAnchor=s.e.playhead();s.status="Insert marker at playhead";break;}
                    if(s.e.playing()){s.run(A::Play);break;}
                    if(timeline && s.timeSelection.active())s.e.playSelection(s.timeSelection.first,s.timeSelection.end);
                    else if(auto* c=s.selected();edit && c){
                        double a=c->startQ,b=a+c->lengthQ;
                        for(auto [r,j]:s.clipSelection){
                            auto& v=s.track(r)->clips[j];a=std::min(a,v.startQ);b=std::max(b,v.startQ+v.lengthQ);
                        }
                        s.e.playSelection(a,b);
                    }
                    break;
                case SDLK_COMMA:s.run(A::Settings);break;
                case SDLK_M: if(!shift)s.run(A::MidiLearn);else if(timeline)s.run(A::NewClip,3);break;
                case SDLK_A: if(shift && piano)s.keyNotes(A::SelectAll);else if(shift)s.run(A::AutoRecord);else if(edit)s.run(A::SelectAll);break;
                case SDLK_C: if(!shift && !s.rackCommand(A::Copy) && edit)s.run(A::Copy);break;
                case SDLK_V: if(!shift && !s.rackCommand(A::Paste) && edit)s.run(A::Paste);break;
                case SDLK_X: if(!shift && edit)s.run(A::Cut);break;
                case SDLK_N:s.run(A::NewProject);break;
                case SDLK_O:s.run(A::Open);break;
                case SDLK_S:s.run(shift?A::SaveAs:A::Save);break;
                case SDLK_E:
                    if(shift){if(auto* c=s.selected();edit && c && c->mediaId.empty() && !s.e.recording())s.request=A::MidiClipSave;}
                    else if(piano)s.keyNotes(A::Split);
                    else if(timeline)s.run(A::Split);
                    break;
                case SDLK_J:if(piano && !shift)s.keyNotes(A::JoinNotes);break;
                case SDLK_U: if(piano && !shift)s.run(A::Quantize);break;
                case SDLK_R: if(shift)s.run(A::Export);break;
                case SDLK_Z:s.run(shift?A::Redo:A::Undo);break;
                case SDLK_Y:s.run(A::Redo);break;
                case SDLK_D:if(!shift && !s.rackCommand(A::Duplicate) && edit)s.run(A::Duplicate);break;
                case SDLK_L:
                    if(shift && arrange)s.selectLoop();
                    else if(!shift) {
                        bool useTime=timeline && s.timeSelection.active();
                        double a=useTime?s.timeSelection.first:1e20,b=useTime?s.timeSelection.end:-1;
                        if(edit && !useTime)for(auto [r,j]:s.clipSelection){
                            auto& v=s.track(r)->clips[j];a=std::min(a,v.startQ);b=std::max(b,v.startQ+v.lengthQ);
                        }
                        s.run(b>a && (a!=s.p.loopStart || b!=s.p.loopEnd)?A::LoopClip:A::Loop);
                    }
                    break;
                case SDLK_T:
                    if(arrange)s.run(A::HeaderInsert,s.row,shift?1:0);
                    else s.run(shift?A::MidiTrack:A::AudioTrack);
                    break;
                case SDLK_RETURN:case SDLK_KP_ENTER:s.sessionKey(0,0,false,true);break;
                default:break;
            }
            return;
        }
        if(key==SDLK_TAB || key==SDLK_F12) {
            if(shift || key==SDLK_F12) {
                if(arrange)s.run(A::Panel,s.panel==1?3:1);
                else if(s.view==View::Device) {
                    if(auto* t=s.track(s.row);t && s.noteLane(*t))s.navigate(View::Piano);
                    else s.navigate(View::Arrangement);
                } else s.navigate(View::Device);
            } else s.navigate(arrange?View::Session:View::Arrangement);
            return;
        }
        if(key==SDLK_7){s.run(A::ToggleLibrary);return;}
        if(key>=SDLK_1 && key<=SDLK_6){s.navigate(static_cast<View>(key-SDLK_1));return;}
        switch(key) {
            case SDLK_0:case SDLK_KP_0:if(!shift)s.toggleActive();break;
            case SDLK_8:s.navigate(View::Device);break;
            case SDLK_9:s.navigate(View::Assistant);break;
            case SDLK_ESCAPE:
                if(arrange || s.view==View::Session) {
                    s.select(s.focus==Focus::Slot?s.slotRow:s.row);s.focus=Focus::Track;s.noteFocus=s.automationFocus=false;
                    titleId=s.track(s.row)?s.track(s.row)->id:"";
                } else if(s.view==View::Mixer && s.mixRack)s.run(A::MixRack);
                else s.navigate(View::Arrangement);
                break;
            case SDLK_HOME:s.playAnchor=0;s.run(A::Home);break;
            case SDLK_SPACE:
                if(!s.e.playing() && !s.e.recording()) {
                    if(!shift && s.playAnchor>=0)s.e.seek(s.playAnchor);
                    if(s.playAnchor<0)s.playAnchor=s.e.playhead();
                }
                s.run(A::Play);break;
            case SDLK_RETURN:case SDLK_KP_ENTER:
                if(s.view==View::Session && !s.e.recording())s.sessionKey(0,0,true,false);
                else s.run(A::Stop);
                break;
            case SDLK_O:if(!shift)s.run(A::Metro);break;
            case SDLK_F10:if(!shift)s.run(A::Back);break;
            case SDLK_W:if(!shift){if(piano)s.run(A::PianoZoom,0);else if(arrange)s.run(A::OptimizeWidth);}break;
            case SDLK_H:if(!shift){if(piano)s.centerNotes();else if(arrange)s.run(A::OptimizeHeight);}break;
            case SDLK_F:if(arrange && !piano)s.fadeReveal=true;break;
            case SDLK_F9:if(!shift)s.run(A::Record);break;
            case SDLK_L:s.run(A::Loop);break;
            case SDLK_M:
                if(shift)s.run(A::CountIn);
                else {releaseComputer(s);s.computerKeys=!s.computerKeys;s.status=s.computerKeys?"Computer MIDI on   /   Z X octave   C V velocity":"Computer MIDI off";}
                break;
            case SDLK_Z:case SDLK_X:if(piano && !shift)s.frameNotes(key==SDLK_X);else if(arrange && !shift)s.run(key==SDLK_Z?A::FocusClips:A::ZoomBack);break;
            case SDLK_B:if((arrange || piano) && !shift)s.run(A::ToggleDraw);break;
            case SDLK_A:if(arrange && !shift && !piano)s.run(A::ToggleAutomation);break;
            case SDLK_S:case SDLK_C:
                if(!piano && !shift && (arrange || s.view==View::Mixer || s.view==View::Session))
                    s.run(key==SDLK_S?A::Solo:A::Arm,s.view==View::Session && s.focus==Focus::Slot?s.slotRow:s.row);
                break;
            case SDLK_DELETE:case SDLK_BACKSPACE:
                if(shift || s.e.recording())break;
                if(s.view==View::Session && s.focus==Focus::Slot)s.run(A::ClearSlot,s.slotRow,s.slotScene);
                else if(s.focus==Focus::Track && !piano && !s.automationFocus && s.trackSelection.size()<=1 && s.row>=0 &&
                        s.row<int(s.p.tracks.size()) && s.track(s.row)->id==titleId && !titleId.empty()){
                    titleId.clear();s.run(A::RemoveTrack);
                } else if(timeline && s.fadeFocus!=A::None)s.clearFade();
                else if(!s.rackCommand(A::Delete) && (edit || (arrange && s.automationFocus)))s.run(A::Delete);
                break;
            case SDLK_G:s.run(piano?A::PianoGrid:A::Grid);break;
            case SDLK_EQUALS:case SDLK_PLUS:case SDLK_KP_PLUS:s.run(piano?A::PianoZoom:A::Zoom,1);break;
            case SDLK_MINUS:case SDLK_KP_MINUS:s.run(piano?A::PianoZoom:A::Zoom,-1);break;
            default:break;
        }
    }

    void dispatch(const SDL_Event& event, Studio& s, Display& display, bool editor = false) {
        if(!editor && event.type==SDL_EVENT_KEY_UP) {
            auto it=computerHeld.find(event.key.key);
            if(it!=computerHeld.end()){s.e.pushScreenKey(it->second,false);computerHeld.erase(it);}
        }
        if(!editor && (event.type==SDL_EVENT_WINDOW_FOCUS_LOST || event.type==SDL_EVENT_MOUSE_BUTTON_DOWN ||
            (event.type==SDL_EVENT_KEY_DOWN && (event.key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI)))))releaseComputer(s);
        if(editor && s.wt && s.wt->typing) {
            auto& edit=*s.wt;
            if(event.type==SDL_EVENT_TEXT_INPUT) {waveText(s,event.text.text);return;}
            if(event.type==SDL_EVENT_KEY_DOWN) {
                auto k=event.key.key;
                if(k==SDLK_RETURN || k==SDLK_KP_ENTER || k==SDLK_ESCAPE) {
                    edit.typing=edit.replace=false;
                    SDL_StopTextInput(display.window);
                    if(k!=SDLK_ESCAPE) wavePress(s,{{},A::WaveEdit,int(WT::Generate)},false,false);
                } else if(k==SDLK_BACKSPACE || k==SDLK_DELETE) {
                    if(edit.replace || k==SDLK_DELETE) edit.formula.clear();
                    else if(!edit.formula.empty()) edit.formula.pop_back();
                    edit.replace=false;
                } else if(event.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) {
                    if(k==SDLK_A) edit.replace=true;
                    if(k==SDLK_C) SDL_SetClipboardText(edit.formula.c_str());
                    if(k==SDLK_V) if(char* data=SDL_GetClipboardText()) {waveText(s,data);SDL_free(data);}
                }
                return;
            }
            if(event.type==SDL_EVENT_WINDOW_FOCUS_LOST || event.type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
                edit.typing=edit.replace=false;SDL_StopTextInput(display.window);
            }
        }
        if(!editor && (s.drag.action==A::Overview || s.drag.action==A::ScopeOrbit || s.drag.action==A::ScopePane || s.drag.action==A::ScopeDivider || s.drag.action==A::ScopeSize)) {
            if(event.type==SDL_EVENT_WINDOW_FOCUS_LOST ||
               (event.type==SDL_EVENT_KEY_DOWN && event.key.key==SDLK_ESCAPE)) s.drag={};
            if(event.type==SDL_EVENT_KEY_DOWN) return;
        }
        if(!editor && s.monitor.open) {
            if(event.type==SDL_EVENT_KEY_DOWN) {
                auto key=event.key.key;
                if(key==SDLK_PAGEDOWN || key==SDLK_PAGEUP)
                    s.run(A::PerfScroll,key==SDLK_PAGEUP?-s.monitor.visible:s.monitor.visible);
                else if(key==SDLK_HOME || key==SDLK_END)
                    s.run(A::PerfScroll,key==SDLK_HOME?-s.monitor.limit():s.monitor.limit());
                else if(!event.key.repeat) {
                    if(key==SDLK_ESCAPE || (key==SDLK_F10 && (event.key.mod&SDL_KMOD_CTRL) && (event.key.mod&SDL_KMOD_SHIFT))) s.run(A::Performance);
                    if(key==SDLK_SPACE) s.run(A::Play);
                    if(key==SDLK_RETURN || key==SDLK_KP_ENTER) s.run(A::Stop);
                }
                return;
            }
            if(event.type==SDL_EVENT_DROP_FILE || event.type==SDL_EVENT_TEXT_INPUT) return;
        }
        if(s.analysis.open) {
            if(event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat) {
                if(event.key.key==SDLK_ESCAPE) s.run(A::MixClose);
                else if(event.key.key==SDLK_RETURN || event.key.key==SDLK_KP_ENTER)
                    s.run(s.analysis.canAdd()?A::MixNew:A::MixStart);
            }
            if(event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_TEXT_INPUT ||
               event.type==SDL_EVENT_DROP_FILE || event.type==SDL_EVENT_MOUSE_WHEEL || editor) return;
        }
        if(s.exportOpen) {
            if(event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat) {
                if(event.key.key==SDLK_ESCAPE) s.run(A::ExportCancel);
                else if(event.key.key==SDLK_RETURN || event.key.key==SDLK_KP_ENTER) s.run(A::ExportConfirm);
            }
            if(event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_TEXT_INPUT ||
               event.type==SDL_EVENT_DROP_FILE || event.type==SDL_EVENT_MOUSE_WHEEL || editor) return;
        }
        if(!editor && s.sound.typing && s.view==View::Assistant) {
            auto& draft=s.sound;
            auto insert=[&](const char* value) {
                if(!value || !*value) return;
                draft.message.clear();
                if(draft.replace) draft.prompt.clear();
                draft.replace=false;
                auto len=SDL_utf8strlen(draft.prompt.c_str());
                while(*value && len<500) {
                    const auto cp=SDL_StepUTF8(&value,nullptr);
                    char bytes[4];
                    char* end=SDL_UCS4ToUTF8(cp<32 || cp==127?' ':cp,bytes);
                    draft.prompt.append(bytes,end);
                    ++len;
                }
            };
            if(event.type==SDL_EVENT_TEXT_INPUT) {insert(event.text.text);return;}
            if(event.type==SDL_EVENT_KEY_DOWN) {
                auto key=event.key.key;
                bool ctrl=event.key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI);
                if(key==SDLK_RETURN || key==SDLK_KP_ENTER || key==SDLK_ESCAPE || key==SDLK_TAB)
                    draft.typing=false;
                else if(ctrl && key==SDLK_A) draft.replace=true;
                else if(ctrl && key==SDLK_V && !event.key.repeat) {
                    std::unique_ptr<char,decltype(&SDL_free)> text{SDL_GetClipboardText(),&SDL_free};
                    insert(text.get());
                } else if((key==SDLK_BACKSPACE || key==SDLK_DELETE) && !draft.prompt.empty()) {
                    draft.message.clear();
                    if(draft.replace || ctrl) draft.prompt.clear();
                    else {
                        const char* end=draft.prompt.c_str()+draft.prompt.size();
                        SDL_StepBackUTF8(draft.prompt.c_str(),&end);
                        draft.prompt.resize(size_t(end-draft.prompt.c_str()));
                    }
                    draft.replace=false;
                }
                syncSearch(s,display.window);
                return;
            }
            if(event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_WINDOW_FOCUS_LOST) draft.typing=false;
        }
        if(!editor && s.drag.action!=A::None && event.type==SDL_EVENT_KEY_DOWN &&
           event.key.key==SDLK_SPACE && !event.key.repeat && !s.renaming && !s.picking && !s.e.recording() &&
           (s.drag.action==A::MoveClip || s.drag.action==A::Lane || s.drag.action==A::AddNote ||
            s.drag.action==A::FadeIn || s.drag.action==A::FadeOut)) {
            s.run(A::Play);return;
        }
        if(!editor && s.drag.action==A::AddNote) {
            if(event.type==SDL_EVENT_WINDOW_FOCUS_LOST || event.type==SDL_EVENT_DROP_FILE ||
               (event.type==SDL_EVENT_KEY_DOWN && event.key.key==SDLK_ESCAPE)) s.cancelNoteMarquee();
            if(event.type==SDL_EVENT_KEY_DOWN) return;
        }
        if(!editor && s.draggingMidi()) {
            if(event.type==SDL_EVENT_WINDOW_FOCUS_LOST || event.type==SDL_EVENT_DROP_FILE ||
               (event.type==SDL_EVENT_KEY_DOWN && event.key.key==SDLK_ESCAPE) ||
               (event.type==SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button==SDL_BUTTON_RIGHT))
                s.finishMidiDrag(true);
            if(event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_DOWN) return;
        }
        if(!editor && (s.drag.action==A::Seek || s.drag.action==A::TakeSwipe || s.drag.action==A::TakeListen)) {
            if(event.type==SDL_EVENT_WINDOW_FOCUS_LOST || event.type==SDL_EVENT_DROP_FILE ||
               (event.type==SDL_EVENT_KEY_DOWN && event.key.key==SDLK_ESCAPE) ||
               (event.type==SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button==SDL_BUTTON_RIGHT))
                s.cancelTakeGesture();
            if(event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_DOWN) return;
        }
        if(!editor && (s.drag.action==A::FadeIn || s.drag.action==A::FadeOut)) {
            if(event.type==SDL_EVENT_WINDOW_FOCUS_LOST || event.type==SDL_EVENT_DROP_FILE ||
               (event.type==SDL_EVENT_KEY_DOWN && event.key.key==SDLK_ESCAPE) ||
               event.type==SDL_EVENT_MOUSE_BUTTON_DOWN)s.finishFade(false);
            if(event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_DOWN)return;
        }
        if(!editor && (s.drag.action==A::MoveClip || s.drag.action==A::Lane)) {
            if(event.type==SDL_EVENT_WINDOW_FOCUS_LOST || event.type==SDL_EVENT_DROP_FILE)
                s.cancelArrangementDrag();
            if(s.drag.action==A::MoveClip && (event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_KEY_UP) &&
               (event.key.key==SDLK_LCTRL || event.key.key==SDLK_RCTRL ||
                event.key.key==SDLK_LGUI || event.key.key==SDLK_RGUI))
                s.preview.copy=event.type==SDL_EVENT_KEY_DOWN || (event.key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI));
            if(event.type==SDL_EVENT_KEY_DOWN) {
                if(event.key.key==SDLK_ESCAPE) s.cancelArrangementDrag();
                return;
            }
        }
        if(!editor && s.drag.action==A::RackDrag) {
            if(event.type==SDL_EVENT_WINDOW_FOCUS_LOST || event.type==SDL_EVENT_DROP_FILE) s.cancelRackDrag();
            if(!s.libraryDrag && (event.type==SDL_EVENT_KEY_DOWN || event.type==SDL_EVENT_KEY_UP) &&
               (event.key.key==SDLK_LCTRL || event.key.key==SDLK_RCTRL ||
                event.key.key==SDLK_LGUI || event.key.key==SDLK_RGUI))
                s.deviceCopy=event.type==SDL_EVENT_KEY_DOWN || (event.key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI));
            if(event.type==SDL_EVENT_KEY_DOWN) {
                if(event.key.key==SDLK_ESCAPE) s.cancelRackDrag();
                return;
            }
        }
        if(!editor && !s.tagOpen && !s.pluginBrowserOpen && !s.renaming && !s.midiBindingsOpen &&
           (!s.picking || nativePicker(s)) && event.type==SDL_EVENT_KEY_DOWN &&
           event.key.key==SDLK_F && !s.sound.typing && !s.fileMenu && !s.headerPopup.open() && !s.timeSelection.menu && !(event.key.mod&(SDL_KMOD_ALT|SDL_KMOD_SHIFT)) && (event.key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI))) {
            if(!s.picking && !s.showLibrary) s.run(A::ToggleLibrary);
            s.run(A::NativeSearch);
            syncSearch(s,display.window);
            return;
        }
        if(!editor && event.type==SDL_EVENT_WINDOW_FOCUS_LOST){s.stopLibraryAudition(true);s.fadeReveal=false;}
        if(!editor && event.type==SDL_EVENT_KEY_UP && event.key.key==SDLK_F)s.fadeReveal=false;
        if(!editor && event.type==SDL_EVENT_KEY_DOWN && event.key.key==SDLK_ESCAPE &&
           s.waveDrop.task.valid() && !s.waveDrop.cancel) {
            s.waveDrop.cancel=true;s.status="WAV drop cancelled";return;
        }
        if(!editor && event.type==SDL_EVENT_KEY_DOWN && !s.tagOpen && !s.pluginBrowserOpen &&
           !s.renaming && !s.midiBindingsOpen && !s.sound.typing && (s.libraryFilter==3 || s.fileBrowser()) &&
           (nativePicker(s) || (!s.picking && s.showLibrary))) {
            const auto key=event.key.key;
            if(key==SDLK_ESCAPE && s.bank.insertion.valid()) {
                s.bank.cancelInsert.request_stop();
                s.status="Preset insert cancelled";
                return;
            }
            if(key==SDLK_ESCAPE && s.audition.active()) {
                s.stopLibraryAudition();
                s.status="Preview stopped";
                return;
            }
            if(s.nativeSearchFocus || s.audition.focused) {
                if(key==SDLK_RETURN || key==SDLK_KP_ENTER) {
                    if(!event.key.repeat)
                        s.run((event.key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_SHIFT))?A::ListenPreset:A::NativeAccept);
                    syncSearch(s,display.window);
                    return;
                }
                if(key==SDLK_UP || key==SDLK_DOWN) {
                    s.run(A::NativeMove,key==SDLK_UP?-1:1);
                    return;
                }
            }
            if(key==SDLK_ESCAPE) s.audition.focused=false;
        }
        if(s.tagOpen || s.nativeSearchFocus) {
            if(event.type==SDL_EVENT_DROP_FILE && s.tagOpen) return;
            if(event.type==SDL_EVENT_TEXT_INPUT) {
                if(!editor) searchText(s,event.text.text);
                return;
            }
            if(event.type==SDL_EVENT_KEY_DOWN) {
                if(editor) return;
                const auto key=event.key.key;
                if(key==SDLK_ESCAPE && !event.key.repeat) {
                    if(s.tagOpen) s.run(A::TagClose);
                    else s.nativeSearchFocus=false;
                } else if((key==SDLK_RETURN || key==SDLK_KP_ENTER) && !event.key.repeat) {
                    s.run(s.tagOpen?A::TagAdd:A::NativeAccept);
                } else if(!s.tagOpen && (key==SDLK_PAGEUP || key==SDLK_PAGEDOWN)) {
                    const int rows=s.picking?s.pickerRows:std::max(1,int(s.fileBrowser()?s.activeFiles().search(s.nativeQuery,s.nativeFavoritesOnly).size():s.libraryResults().size())-s.libraryCount);
                    s.run(s.picking?A::PickerScroll:A::LibraryScroll,key==SDLK_PAGEUP?-rows:rows);
                    s.nativeCursor=-1;
                } else if(!s.tagOpen && (key==SDLK_UP || key==SDLK_DOWN))
                    s.run(A::NativeMove,key==SDLK_UP?-1:1);
                else editQuery(s,event.key);
                syncSearch(s,display.window);
                return;
            }
            if(!editor && event.type==SDL_EVENT_WINDOW_FOCUS_LOST) s.nativeSearchFocus=false;
        } else if (s.pluginBrowserOpen) {
            if (event.type == SDL_EVENT_DROP_FILE) return;
            if (event.type == SDL_EVENT_KEY_DOWN) {
                if (!editor) {
                    browserKey(s, event.key);
                    syncSearch(s, display.window);
                }
                return;
            }
            if (event.type == SDL_EVENT_TEXT_INPUT) {
                if (!editor) searchText(s, event.text.text);
                return;
            }
            if (!editor && event.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
                s.pluginSearchFocus = false;
                syncSearch(s, display.window);
            }
        } else if (!editor && editName(event, s, display.window)) return;
        if (s.drag.action != A::None && childDrag != editor) {
            if (event.type == SDL_EVENT_MOUSE_MOTION || event.type == SDL_EVENT_MOUSE_BUTTON_UP ||
                event.type == SDL_EVENT_WINDOW_FOCUS_LOST) return;
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_KEY_DOWN) release(s);
        }
        switch (event.type) {
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                s.fileMenu=false;
                release(s);
                break;
            case SDL_EVENT_WINDOW_MOUSE_LEAVE:
                if (s.drag.action == A::None) s.mx = s.my = -1;
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN: {
                const auto& b = event.button;
                if (b.button != SDL_BUTTON_LEFT && b.button != SDL_BUTTON_RIGHT) break;
                const auto pos = display.point(b.x, b.y);
                const auto hit = s.hit(pos.x, pos.y);
                if(!editor)titleId=b.button==SDL_BUTTON_LEFT && hit.action==A::Track && s.track(hit.row)?s.track(hit.row)->id:"";
                const bool arrangeClick=!editor && (s.canArrangeClick(pos.x,pos.y) || s.headerPopup.open() ||
                    (b.button==SDL_BUTTON_RIGHT && s.contextClick(hit,pos.x,pos.y)) ||
                    s.timeSelection.menu || hit.action==A::VocalNoteDrag || hit.action==A::VocalBlendDrag);
                if (b.button == SDL_BUTTON_RIGHT && !arrangeClick && hit.action!=A::WaveEdit && hit.action!=A::ScopeOrbit && hit.action!=A::ScopePane && hit.action!=A::ScopeOption && hit.action != A::Parameter && hit.action != A::MoveNote && hit.action != A::Send &&
                    hit.action != A::PluginVendor && hit.action != A::PluginCategory &&
                    hit.action != A::EnvelopeNode && hit.action != A::EnvelopeBend &&
                    hit.action != A::GainTrim && hit.action != A::Bypass &&
                    hit.action != A::ResizeNote && hit.action != A::Velocity && hit.action != A::AutomationPoint) break;
                held = 0;
                childDrag = editor;
                const auto mods = SDL_GetModState();
                s.altDown = (mods & SDL_KMOD_ALT) != 0;
                if(!editor && b.button==SDL_BUTTON_LEFT && hit.action==A::Pan &&
                   s.headers.contains(pos.x,pos.y) && s.view==View::Arrangement && !s.e.recording() &&
                   (mods&(SDL_KMOD_CTRL|SDL_KMOD_GUI)) && SDL_StartTextInput(display.window)){
                    s.select(hit.row);
                    s.renameText=std::to_string(int(std::lround(s.track(hit.row)->pan*100)));
                    replaceName=s.renaming=s.editingPan=true;
                    break;
                }
                if (!editor && s.pluginBrowserOpen && hit.action != A::PluginSearch) s.pluginSearchFocus = false;
                s.press(pos.x, pos.y, b.clicks == 2, b.button == SDL_BUTTON_RIGHT,
                        (mods & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0,
                        ((!editor && (!s.picking || hit.action==A::Send)) || hit.action==A::WaveEdit) && (mods & SDL_KMOD_SHIFT) != 0);
                if(!editor && hit.action==A::HeaderRename && s.renaming) {
                    replaceName=true;
                    if(!SDL_StartTextInput(display.window))s.renaming=false;
                }
                if(editor && s.wt && s.wt->typing) SDL_StartTextInput(display.window);
                if (!editor) syncSearch(s, display.window);
                break;
            }
            case SDL_EVENT_MOUSE_BUTTON_UP:
                if(!editor) s.altDown=(SDL_GetModState()&SDL_KMOD_ALT)!=0;
                if((s.drag.action==A::MoveNote || s.drag.action==A::ResizeNote || s.drag.action==A::AddNote || s.drag.action==A::FadeIn || s.drag.action==A::FadeOut || s.drag.action==A::Trim || s.drag.action==A::TakeTrim || s.drag.action==A::Overview || s.drag.action==A::ScopeOrbit || s.drag.action==A::ScopePane || s.drag.action==A::ScopeDivider || s.drag.action==A::ScopeSize || s.draggingMidi() || s.drag.action==A::RackDrag || s.drag.action==A::TakeSwipe || s.drag.action==A::Seek || s.drag.action==A::MoveClip || s.drag.action==A::Lane) &&
                   event.button.button==SDL_BUTTON_LEFT) {
                    const auto pos=display.point(event.button.x,event.button.y);
                    s.move(pos.x,pos.y);
                }
                if (!held && (event.button.button == SDL_BUTTON_LEFT || event.button.button == SDL_BUTTON_RIGHT))
                    s.release();
                break;
            case SDL_EVENT_MOUSE_MOTION: {
                auto pos = display.point(event.motion.x, event.motion.y);
                if(!editor) s.altDown=(SDL_GetModState()&SDL_KMOD_ALT)!=0;
                if(s.drag.action==A::Trim || s.drag.action==A::TakeTrim)
                    s.edgeFree=(SDL_GetModState()&(SDL_KMOD_SHIFT|SDL_KMOD_ALT))!=0;
                if (held && s.drag.action == A::Key) { s.mx = pos.x; s.my = pos.y; }
                else s.move(pos.x, pos.y);
                break;
            }
            case SDL_EVENT_MOUSE_WHEEL: {
                if(editor) {
                    const auto pos=display.point(event.wheel.mouse_x,event.wheel.mouse_y);
                    s.mx=pos.x;s.my=pos.y;
                    auto hit=s.hit(s.mx,s.my);
                    if(hit.action==A::WaveEdit) waveWheel(s,hit,int(std::round(event.wheel.y))*(event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-1:1),
                        (SDL_GetModState()&SDL_KMOD_SHIFT)!=0);
                    break;
                }
                auto pos = display.point(event.wheel.mouse_x, event.wheel.mouse_y);
                s.mx = pos.x; s.my = pos.y;
                const auto mod = SDL_GetModState();
                const auto direction = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1;
                const bool horizontal = std::abs(event.wheel.x)>std::abs(event.wheel.y);
                s.altDown=(mod & SDL_KMOD_ALT)!=0;
                s.wheel(direction * (horizontal ? -event.wheel.x : event.wheel.y),
                        mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI), horizontal || (mod & SDL_KMOD_SHIFT));
                break;
            }
            case SDL_EVENT_DROP_FILE:
                if (event.drop.data) {
                    release(s);
                    std::string path = event.drop.data;
                    while (!path.empty() && (path.back() == '/' || path.back() == '\\')) path.pop_back();
                    if(editor && (s.arcPage==4 || (s.wt && s.wt->menu==5)) && hasEnding(path,".wav")) {s.file(A::WaveImport,path);break;}
                    if (editor && !hasEnding(path, ".arc.json")) break;
                    if(!editor && hasEnding(path,".ghtab.json")){s.openTab(path);break;}
                    bool plugin = hasEnding(path, ".vst3");
#if defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__))
                    plugin = plugin || hasEnding(path, ".dll");
#endif
                    const auto pos=display.point(event.drop.x,event.drop.y);
                    if(hasEnding(path,".mid") || hasEnding(path,".midi")) {
                        s.importMidiPath(path,pos.x,pos.y);break;
                    }
                    const int kind=PreviewBank::fileKind(path);
                    if(!editor && kind>=0 && (kind==PreviewBank::Vst || !hasEnding(path,".arc.json") ||
                       (s.showLibrary && s.library.contains(pos.x,pos.y)))) {
                        s.addBankPath(path,true);
                        break;
                    }
                    if(!plugin && s.showLibrary && s.library.contains(pos.x,pos.y)) {
                        std::error_code ec;
                        if(fs::is_directory(fs::u8path(path),ec)) {
                            if(s.waveFilesOpen) s.file(A::WaveFolder,path);
                            else if(s.libraryFilter==3 && !s.midiFilesOpen && s.bank.source!=PreviewBank::Stock)
                                s.addBankPath(path,true);
                            else s.file(A::MidiFolder,path);
                            break;
                        }
                    }
                    if (plugin) {
                        if (s.e.recording()) { s.status = "Stop recording before adding a plug-in"; break; }
                        auto* track = s.track(s.row);
                        if (!track) break;
                        const auto message = "Load this plug-in on " + track->name +
                            "?\n\n" + path + "\n\nScanning and loading will run third-party code. Only load plug-ins you trust.";
                        if (ask(display.window,{PromptKind::Trust,"Load a third-party plug-in?",message,"Load plug-in",{}})) s.file(A::PluginDrop, path);
                    } else if (hasEnding(path, ".arc.json")) {
                        s.file(A::LoadPatch, path);
                    } else if (hasEnding(path, ".wav")) {
                        s.importWavePath(path,pos.x,pos.y);
                    } else {
                        s.status = "Drop MIDI, WAV, ARC patch (.arc.json) or supported plug-in";
                    }
                }
                break;
            case SDL_EVENT_KEY_DOWN:
                if (editor) editorKey(s, event.key);
                else {
                    shortcut(s, event.key);
                    syncSearch(s, display.window);
                }
                break;
            case SDL_EVENT_KEY_UP:
                if (event.key.key == held) release(s);
                break;
            default: break;
        }
    }
};

// A regular owned window stays above its DAW without blocking edits in the DAW.
// Its display has to be destroyed before the native window and parent.
#include "app/MeterWindows.inc"

struct InstrumentWindow {
    Window window{nullptr, SDL_DestroyWindow};
    std::unique_ptr<Display> display;
    bool resized = false;
    std::string title, device;
    int row = -1, slot = -1;

    void close(Studio& s) {
        s.closeEditor();
        display.reset();
        window.reset();
        title.clear();
        device.clear();
        resized = false;
    }

    bool draw(SDL_Window* parent, Frame& frame, bool hidden = false) {
        auto& s = *frame.studio;
        if (s.arcId.empty() || s.editorSlot() < 0) {
            if (window || !s.arcId.empty()) close(s);
            return true;
        }
        if (!window) {
            SDL_Rect area{};
            int w = 1220, h = 780;
            const auto monitor = SDL_GetDisplayForWindow(parent);
            if (SDL_GetDisplayUsableBounds(monitor, &area)) {
                // Size the floating insert in the display's native window coordinates.
                const float density=std::max(1.f,SDL_GetDisplayContentScale(monitor));
                const float factor=std::min({density,(area.w-48)/float(w),(area.h-75)/float(h),
                                             area.w*.8f/w,area.h*.8f/h});
                w=std::max(minWidth,int(std::lround(w*factor)));
                h=std::max(minHeight,int(std::lround(h*factor)));
            }
            window.reset(SDL_CreateWindow("ARC", w, h, SDL_WINDOW_RESIZABLE |
                                          SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN));
            if (!window) return false;
            SDL_SetWindowParent(window.get(), parent);
            SDL_SetWindowMinimumSize(window.get(), minWidth, minHeight);
            if (area.w && area.h)
                SDL_SetWindowPosition(window.get(), area.x + (area.w - w) / 2, area.y + (area.h - h) / 2);
            display = std::make_unique<Display>(window.get());
            resized = true;
            s.focusEditor = true;
        }
        row = s.editorRow();
        slot = s.editorSlot();
        device = s.arcId;
        const auto* track = s.track(row);
        const auto name = track->name + "   /   " + track->devices[slot].name + "   -   GHOVLZ DAW";
        if (name != title) {
            title = name;
            SDL_SetWindowTitle(window.get(), title.c_str());
        }
        if (std::exchange(s.focusEditor, false) && !hidden) {
            SDL_ShowWindow(window.get());
            if (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(window.get());
            SDL_RaiseWindow(window.get());
        }
        if (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED) return true;
        if (std::exchange(resized, false) && !display->resize(s.uiScale)) return false;
        return display->draw(frame, true);
    }

    void dispatch(const SDL_Event& event, Studio& s, Input& input) {
        if(event.type==SDL_EVENT_KEY_DOWN && event.key.key==SDLK_ESCAPE && s.wt && (s.wt->typing || s.wt->menu)) {
            if(s.wt->sample.playing!=SliceOp::None) s.e.stopPreview();
            s.wt->sample.playing=SliceOp::None;
            s.wt->typing=false;s.wt->menu=0;SDL_StopTextInput(window.get());return;
        }
        if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ||
            (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE)) {
            input.release(s);
            close(s);
            return;
        }
        // An edit or undo on the other surface can move or remove the insert
        // between queued events. Never use stale hit coordinates for a new slot.
        if (device != s.arcId || row != s.editorRow() || slot != s.editorSlot()) return;
        EditorInput scope(s);
        input.dispatch(event, s, *display, true);
    }
};

#include "app/WorkspaceSmoke.inc"

bool smokeDesktop(Frame& frame, Display& display, Input& input, InstrumentWindow& editor) {
    Studio& s = *frame.studio;
    frame.usage=processUsage();
    if(const auto* setting=SDL_getenv("GHOVLZ_METER_BENCH")) {
        const int block=std::string_view(setting)=="64"?64:std::string_view(setting)=="128"?128:256;
        s.e.prepare(48000,block);
        s.navigate(View::Arrangement);s.select(4,0);s.panel=1;
        s.left=48;s.span=64;s.mx=s.my=-1;
        if(SDL_getenv("GHOVLZ_ROG_BENCH")) {
            s.scope.choose(3);s.scope.values[ScopeStrip::Fft]=2;s.scope.values[ScopeStrip::Peak]=1;
        }
        MeterWindows extra;
        const bool multi=SDL_getenv("GHOVLZ_MULTI_BENCH")!=nullptr;
        struct Run {std::vector<double> audio,analysis,draw,total;};
        Run samples[2];
        std::array<float,512> out{};
        const auto now=[](){return SDL_GetTicksNS();};
        const auto diff=[](Uint64 a,Uint64 b){return double(b-a)/1.e6;};
        for(const int enabled:{0,1,1,0,1,0}) {
            auto& stats=samples[enabled];
            s.scope.clear(s.e);s.scope.visible=enabled;
            if(multi) s.scope.hosts[ScopeStrip::Tiled].open=s.scope.hosts[ScopeStrip::Spectrum].open=enabled;
            s.e.seek(64);s.e.play();
            if(!display.draw(frame)) return false;
            for(int n=0;n<82;++n) {
                for(int j=0;j<768/block;++j) {
                    auto t=now();
                    s.e.process(out.data(),nullptr,block);
                    if(n>=22) stats.audio.push_back(diff(t,now()));
                }
                auto before=now();
                if(enabled) s.scope.update(s.e,s.p.master.id);
                auto after=now();
                if(!display.draw(frame) || (multi && !extra.draw(display.window,frame,true))) return false;
                const auto done=now();
                if(n>=22) {
                    stats.analysis.push_back(diff(before,after));
                    stats.draw.push_back(diff(after,done));
                    stats.total.push_back(diff(before,done));
                }
            }
        }
        std::cout<<"Meter benchmark  "<<frame.backend<<"  "<<display.canvas->width()<<" x "<<display.canvas->height()
                 <<"  "<<s.e.exportRate()<<" Hz  "<<block<<" frames, 180 display frames per condition\n";
        for(int i=0;i<2;++i) {
            auto& r=samples[i];
            std::cout<<(i?"ON ":"OFF");
            for(auto* list:{&r.audio,&r.analysis,&r.draw,&r.total}) {
                std::sort(list->begin(),list->end());
                double sum=0;for(double x:*list) sum+=x;
                std::cout<<"   "<<sum/list->size()<<" / "<<(*list)[list->size()/2]<<" / "<<(*list)[list->size()*95/100];
            }
            std::cout<<"   ms mean / median / p95 for callback, analysis, draw, display total"
                     <<"   max callback "<<r.audio.back()<<" ms, "<<std::count_if(r.audio.begin(),r.audio.end(),
                        [&](double t){return t>=block/48.;})<<" over budget, "<<r.audio.size()<<" measured"
                     <<(multi && i?" with tiled and spectrum views":"")<<"\n";
        }
        return true;
    }
    const bool benchmark = SDL_getenv("GHOVLZ_UI_BENCH") != nullptr;
    const auto measure = [](const char* name, Display& surface, auto draw) {
        for (int i = 0; i < 10; ++i)
            if (!draw()) return false;
        std::array<double, 60> ms{};
        for (auto& sample : ms) {
            const auto start = SDL_GetTicksNS();
            if (!draw()) return false;
            sample = double(SDL_GetTicksNS() - start) / 1.0e6;
        }
        std::sort(ms.begin(), ms.end());
        std::cout << "UI benchmark " << name << " " << surface.canvas->width() << "x"
                  << surface.canvas->height() << " (60 frames) median " << (ms[29] + ms[30]) / 2
                  << " ms, p95 " << ms[56] << " ms\n";
        return true;
    };
    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    for (int i = 0; i < 8; ++i) {
        key.key.key = i == 7 ? SDLK_9 : SDLK_1 + i;
        input.dispatch(key, s, display);
        if(i==int(View::Browser)) {
            if(s.view!=View::Piano || s.showLibrary || !display.draw(frame) || s.library.w!=0) return false;
            input.dispatch(key,s,display);
            if(s.view!=View::Piano || !s.showLibrary || !display.draw(frame) || s.library.w<=0) return false;
        } else if (s.view != static_cast<View>(i) || !display.draw(frame) || s.library.w<=0) return false;
    }
    s.navigate(View::Arrangement);
    const auto original = layoutText(s);
    if(s.theme!=UiTheme::NeutralDark) return false;
    if(!applyLayout(s,"GHOVLZ_LAYOUT 4 0 185 261 306 180 1 76 210 80 100 0") ||
       s.theme!=UiTheme::CoolDark || !applyLayout(s,original)) return false;
    if (applyLayout(s, "GHOVLZ_LAYOUT 1 2 10 800 3 76 210") || layoutText(s) != original) return false;
    if (applyLayout(s, "GHOVLZ_LAYOUT 2 0 185 12 306 180 1 76 210 80") || layoutText(s) != original) return false;
    if (!applyLayout(s, "GHOVLZ_LAYOUT 1 0 235 180 1 76 210") ||
        s.panelHeights != std::array<float, 5>{0, 235, 235, 235, 0} || s.velocityHeight != 0) return false;
    const std::array<float, 5> distinct{0, 185, 261, 306, 270};
    s.panelHeights = distinct;
    s.velocityHeight = 80;
    s.uiScale=85;
    s.theme=UiTheme::WarmDark;
    s.audition.automatic=false;
    s.audition.level=43;
    s.showOverview=false;
    const auto saved = layoutText(s);
    // v11 added the six guitar settings after v10's Overview switch.
    const auto header=saved.find('\n');
    if(header==std::string::npos) return false;
    auto legacyData=saved.substr(header);
    for(int i=0;i<6;i++){
        auto space=legacyData.rfind(' ');
        if(space==std::string::npos)return false;
        legacyData.resize(space);
    }
    s.guitarRealistic=false; s.guitarWood=2;
    if(!applyLayout(s,"GHOVLZ_LAYOUT 10"+legacyData) || s.showOverview ||
       !s.guitarRealistic || s.guitarWood!=0 || s.guitarSpan!=3 || s.panelHeights[4]!=0) return false;
    auto legacy="GHOVLZ_LAYOUT 9"+legacyData.substr(0,legacyData.rfind(' '));
    if(!applyLayout(s,legacy) || !s.showOverview || s.audition.level!=43) return false;
    if (!applyLayout(s, "GHOVLZ_LAYOUT 1 1 0 210 0 0 0 91") ||
        s.panelHeights != std::array<float, 5>{} || s.velocityHeight != 91) return false;
    if(s.theme!=UiTheme::NeutralDark || applyLayout(s, "GHOVLZ_LAYOUT 4 0 185 261 306 180 1 76 210 80 100 3")) return false;
    if(!applyLayout(s, "GHOVLZ_LAYOUT 3 0 185 261 306 180 1 76 210 80 100") || s.theme!=UiTheme::NeutralDark) return false;
    if (applyLayout(s, "GHOVLZ_LAYOUT 3 0 185 261 306 180 1 76 210 80 300")) return false;
    if (!applyLayout(s, saved) || s.uiScale!=85 || s.panelHeights != distinct || s.velocityHeight != 80 ||
        s.browserWidth != 180 || !s.showLibrary || s.trackHeight != 76 || s.headerWidth != 210 ||
        s.panel != 0 || s.audition.automatic || s.audition.level!=43 || s.showOverview || layoutText(s) != saved) return false;
    if(applyLayout(s,saved.substr(0,saved.rfind(' '))+" 101") || layoutText(s)!=saved) return false;
    s.audition.automatic=true;
    s.audition.level=75;
    s.showOverview=true;
    key.key.mod = SDL_KMOD_CTRL | SDL_KMOD_ALT;
    for (auto shortcut : {SDLK_D, SDLK_M, SDLK_3, SDLK_G}) {
        key.key.mod = shortcut==SDLK_G?SDL_KMOD_ALT:SDL_KMOD_CTRL | SDL_KMOD_ALT;
        key.key.key = shortcut;
        const int expected = shortcut == SDLK_D ? 1 : shortcut == SDLK_M ? 2 : shortcut==SDLK_3 ? 3 : 4;
        input.dispatch(key, s, display);
        if (s.panel != expected || s.noteFocus != (expected == 3) || !display.draw(frame)) return false;
        if (benchmark && expected == 3 &&
            !measure("Arrange+Piano", display, [&] { return display.draw(frame); })) return false;
        input.dispatch(key, s, display);
        if (s.panel != 0 || !display.draw(frame)) return false;
    }
    const int focus=s.row;
    auto press=[&](SDL_Keycode code,SDL_Keymod mods=SDL_KMOD_NONE) {
        key.key.key=code;key.key.mod=mods;input.dispatch(key,s,display);
    };
    press(SDLK_TAB);
    if(s.view!=View::Session || s.row!=focus) return false;
    press(SDLK_TAB);
    if(s.view!=View::Arrangement || s.row!=focus) return false;
    press(SDLK_M,SDL_KMOD_ALT|SDL_KMOD_SHIFT);
    if(s.view!=View::Mixer || s.row!=focus) return false;
    const bool rack=s.mixRack;
    press(SDLK_4,SDL_KMOD_CTRL|SDL_KMOD_ALT);
    if(s.mixRack==rack || s.view!=View::Mixer) return false;
    press(SDLK_4,SDL_KMOD_CTRL|SDL_KMOD_ALT);
    press(SDLK_TAB);
    if(s.view!=View::Arrangement || s.row!=focus || s.panel) return false;
    press(SDLK_4,SDL_KMOD_CTRL|SDL_KMOD_ALT);
    if(s.panel!=1 || s.view!=View::Arrangement) return false;
    press(SDLK_TAB,SDL_KMOD_SHIFT);
    if(s.panel!=3) return false;
    press(SDLK_F12);
    if(s.panel!=1) return false;
    press(SDLK_4,SDL_KMOD_CTRL|SDL_KMOD_ALT);
    key.key.mod = SDL_KMOD_NONE;
    if (s.dirty || !applyLayout(s, original)) return false;
    key.key.mod=SDL_KMOD_CTRL;
    key.key.key=SDLK_COMMA;
    input.dispatch(key,s,display);
    if (!s.settingsOpen || !display.draw(frame)) return false;
    key.key.mod=SDL_KMOD_NONE;
    key.key.key=SDLK_ESCAPE;
    input.dispatch(key,s,display);
    if (s.settingsOpen) return false;
    if (!display.draw(frame)) return false;
    const auto mainTargets = s.targets.size();
    s.run(A::EditDevice, 4, 0);
    if (!editor.draw(display.window, frame, true) || !editor.window || s.editorTargets.empty()) return false;
    if (benchmark && !measure("ARC", *editor.display, [&] { return editor.draw(display.window, frame, true); }))
        return false;
#ifdef _WIN32
    // Optional diagnostic captures of the application's own hidden swap chains.
    if (const auto* path=SDL_getenv("GHOVLZ_UI_CAPTURES")) {
        const fs::path directory(path);
        fs::create_directories(directory);
        const auto grab=[&](Display& surface,const std::string& name,bool child) {
            const auto file=directory/(name+".png");
            captureNextDirect2DFrame(*surface.canvas,file.string());
            if (!surface.draw(frame,child) || !fs::exists(file)) return false;
            int w,h;
            SDL_GetWindowSizeInPixels(surface.window,&w,&h);
            std::cout<<name<<"  "<<w<<"x"<<h<<" physical   "<<surface.canvas->width()<<"x"
                <<surface.canvas->height()<<" layout   "<<SDL_GetWindowDisplayScale(surface.window)<<" system\n";
            return true;
        };
        for (int pct:{100,85,75,110}) {
            s.run(A::UiScale,pct);
            auto suffix=std::to_string(pct);
            if (!grab(display,"arrange-"+suffix,false) || !grab(*editor.display,"arc-"+suffix,true)) return false;
            if (pct==100) {
                const char* names[]={"cool-dark","neutral-dark","warm-dark"};
                for(int i=0;i<3;++i) {
                    s.run(A::ChooseTheme,i);
                    if(!grab(display,names[i],false) ||
                       !grab(*editor.display,std::string("arc-")+names[i],true)) return false;
                }
                s.run(A::ChooseTheme,int(defaultTheme));
                s.arcPage=4;
                wavePress(s,{{},A::WaveEdit,int(WT::Wobble)},false,false);
                if(!grab(*editor.display,"arc-wt",true)) return false;
                s.wt->view=1;
                if(!grab(*editor.display,"arc-wt-stack",true)) return false;
                s.wt->menu=1;
                if(!grab(*editor.display,"arc-wt-bank",true)) return false;
                s.run(A::Undo);s.arcPage=0;
                s.run(A::Settings);
                if(!grab(display,"settings",false)) return false;
                s.run(A::Settings);
            }
        }
        s.run(A::UiScale,100);
        if (!display.draw(frame) || !editor.draw(display.window,frame,true)) return false;
    }
#endif
    key.key.windowID = SDL_GetWindowID(editor.window.get());
    key.key.key = SDLK_A;
    editor.dispatch(key, s, input);
    if (s.arcKey != 12 * (s.arcOctave + 1)) return false;
    key.type = SDL_EVENT_KEY_UP;
    editor.dispatch(key, s, input);
    if (s.arcKey != -1 || s.targets.size() != mainTargets) return false;
    if (!SDL_SetWindowSize(editor.window.get(), minWidth, minHeight)) return false;
    SDL_SyncWindow(editor.window.get());
    editor.resized = true;
    for (s.arcPage = 0; s.arcPage <= 3; ++s.arcPage)
        if (!editor.draw(display.window, frame, true)) return false;
    key.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    editor.dispatch(key, s, input);
    if (editor.window || !s.arcId.empty() || s.view != View::Arrangement || !display.draw(frame)) return false;
#ifdef _WIN32
    if (const auto* path=SDL_getenv("GHOVLZ_UI_CAPTURES")) {
        auto capture=[&](const char* name) {
            auto file=fs::path(path)/name;
            captureNextDirect2DFrame(*display.canvas,file.string());
            return display.draw(frame) && fs::exists(file);
        };
        s.select(4,0);
        s.left=48; s.span=64; s.panel=1;
        {
            const double cursor=s.e.playhead();
            s.mx=s.my=-1;
            s.navigate(View::Arrangement);
            key.type=SDL_EVENT_KEY_DOWN;
            press(SDLK_F8,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
            if(!s.scope.visible || !display.draw(frame)) return false;
            const auto withMeters=layoutText(s);
            if(!applyLayout(s,withMeters) || layoutText(s)!=withMeters) return false;
            float preview[512]{};
            {
                auto* track=s.track(4);
                const auto armed=track->arm;
                const auto saved=s.countInBars;
                s.countInBars=0;
                s.run(A::CountIn);
                const auto withCount=layoutText(s);
                if(!applyLayout(s,withCount) || s.countInBars!=1) return false;
                s.e.stop();s.e.seek(64);
                track->arm=true;s.e.setArm(track->id,true);
                s.run(A::Record);
                if(!s.e.countInBeats()) return false;
                for(int i=0;i<103;++i) s.e.process(preview,nullptr,256);
                if(s.e.playhead()!=64 || s.e.countInBeats()!=3 || !capture("record-count-in.png")) return false;
                s.stop();
                if(s.e.lastTakeCount()) return false;
                track->arm=armed;s.e.setArm(track->id,armed);s.countInBars=saved;
                s.e.seek(cursor);s.status.clear();
            }
            {
                // Deterministic stereo line-in and MIDI, with no hardware or
                // project writes. Keep the demo take out of the main session.
                auto song=std::make_shared<Project>(Project::makeShowcase());
                song->tracks[3].arm=song->tracks[4].arm=true;
                song->tracks[3].name="Guitar DI";
                song->tracks[3].clips.clear();song->tracks[4].clips.clear();
                Engine recorder;recorder.prepare(48000,256);recorder.setProject(song);
                song->tracks[3].takeLanesEnabled=song->tracks[4].takeLanesEnabled=true;
                Studio session(recorder);session.select(3,-1);session.left=60;session.span=32;
                session.panel=1;session.scope.visible=true;session.scope.follow=true;
                session.countInBars=1;session.run(A::Record);
                auto takeFrame=frame;takeFrame.studio=&session;
                if(!recorder.recording() || !display.draw(takeFrame)) return false;
                float input[512]{};
                constexpr int keys[]={48,55,60,62,63,62,58,55,51,58,63,65,67,65,60,58};
                for(int b=0;b<1710;++b) {
                    const int f=b*256-90000;
                    for(int i=0;i<256;++i) {
                        float t=(f+i)/48000.f;
                        float amp=.72f*std::exp(-6.f*std::fmod(std::abs(t),.46875f));
                        input[i*2]=amp*std::sin(6.2831853f*110*t);
                        input[i*2+1]=amp*.8f*std::sin(6.2831853f*164.81f*t);
                    }
                    if(f>=0) {
                        int k=f/11250,delta=f%11250;
                        if(delta<256) recorder.pushMidi(0,0x90,keys[k%16],110);
                        if(delta>=8900 && delta<9156) recorder.pushMidi(0,0x80,keys[k%16],0);
                    }
                    recorder.process(preview,input,256);
                    if(b%80==0) session.scope.update(recorder,song->tracks[3].id);
                }
                auto* view=recorder.takePreview();
                if(!view || view->notes.empty() || view->audio.empty()) return false;
                auto liveFile=fs::path(path)/"record-live.png";
                captureNextDirect2DFrame(*display.canvas,liveFile.string());
                if(!display.draw(takeFrame) || !fs::exists(liveFile)) return false;
                session.stop();
                if(recorder.lastTakeCount()!=2) return false;
                // Exercise loop capture, hit testing and a comp on a fresh
                // channel, using the same input path as a real device.
                song->tracks[3].clips.clear();song->tracks[3].takes.clear();
                song->tracks[4].arm=false;
                song->tracks[3].inputSource=InputSource::Left;
                song->tracks[6].inputSource=InputSource::Right;
                song->tracks[6].arm=true;song->tracks[6].clips.clear();
                song->tracks[6].name="Guitar mic";
                song->fixedLoop=song->loop=true;song->loopStart=64;song->loopEnd=72;
                recorder.setProject(song);recorder.seek(64);
                session.countInBars=0;session.panel=0;session.left=63;session.span=10;
                session.run(A::Record);
                for(int b=0;b<2109;++b) {
                    for(int sample=0;sample<256;++sample) {
                        const int frameNo=b*256+sample,pass=frameNo/180000;
                        const float t=frameNo/48000.f;
                        const float period=pass==0?.46875f:pass==1?.234375f:.9375f;
                        const float phase=std::fmod(t,period)/period;
                        const float v=.68f*std::exp(-3.2f*phase)*std::sin(6.2831853f*(110+pass*20)*t);
                        input[2*sample]=v;
                        input[2*sample+1]=.54f*std::exp(-1.85f*phase)*std::sin(6.2831853f*(110+pass*20)*t+.4f);
                    }
                    recorder.process(preview,input,256);
                    if(b%40==0) session.scope.update(recorder,song->tracks[3].id);
                }
                session.stop();
                if(song->tracks[3].takes.size()!=3 || !session.takesOpen) return false;
                session.run(A::TakeUse,3,0);
                auto swipe=[&](int index,double from,double to) {
                    if(!display.draw(takeFrame)) return false;
                    auto it=std::find_if(session.targets.begin(),session.targets.end(),[&](const auto& target) {
                        return target.action==A::TakeSwipe && target.index==index;});
                    if(it==session.targets.end()) return false;
                    auto time=[&](double q){return float(session.timeline.x+(q-session.left)*session.timeline.w/session.span);};
                    const float y=it->box.y+it->box.h*.5f;
                    session.press(time(from),y);
                    if(session.drag.action!=A::TakeSwipe) return false;
                    session.move(time(to),y);session.release();
                    return true;
                };
                if(!swipe(1,66,68) || !swipe(2,69,71)) return false;
                recorder.seek(67.5);session.mx=session.my=-1;
                auto grab=[&](const char* name) {
                    const auto file=fs::path(path)/name;
                    captureNextDirect2DFrame(*display.canvas,file.string());
                    return display.draw(takeFrame) && fs::exists(file);
                };
                if(!grab("arrange-comp.png")) return false;
                session.navigate(View::Mixer);
                session.run(A::BrowseSources,int(song->tracks.size()));
                if(!grab("mixer-sources.png")) return false;
                session.run(A::BrowseInsert,-1);
                session.run(A::BrowseSources,8);
                if(!grab("mixer-return.png")) return false;
                session.run(A::BrowseInsert,-1);
                session.navigate(View::Arrangement);
                session.select(0);session.trackSelection={"kick","drums","snare"};
                session.run(A::GroupTracks);
                if(session.track(session.row)->type!=TrackType::Group) return false;
                session.track(session.row)->name="Drum bus";
                session.run(A::FoldGroup,session.row);
                session.select(3);session.trackSelection={"bass","vox"};
                session.run(A::LinkTracks);
                session.run(A::GroupTracks);
                if(session.track(session.row)->type!=TrackType::Group) return false;
                session.track(session.row)->name="Guitars";
                session.select(3);session.run(A::ToggleTakes,3);
                session.run(A::TakeUse,3,0);
                if(!swipe(1,66,68) || !swipe(2,69,71) || song->tracks[6].clips.size()!=5) return false;
                song->loopStart=66;song->loopEnd=69;recorder.publishRack();
                session.run(A::PunchIn);session.run(A::PunchOut);
                session.mx=session.my=-1;session.headerWidth=234;session.first=0;
                recorder.seek(64.5);
                if(!grab("arrange-linked.png")) return false;
                session.run(A::Record);
                if(!recorder.waitingForPunch() || !grab("punch-wait.png")) return false;
                for(int b=0;b<408;++b) {
                    for(int k=0;k<256;++k) {
                        const float time=(b*256+k)/48000.f;
                        const float amp=.65f*std::exp(-6*std::fmod(time,.234375f));
                        input[2*k]=amp*std::sin(6.2831853f*146.83f*time);
                        input[2*k+1]=amp*.61f*std::sin(6.2831853f*146.83f*time+.25f);
                    }
                    recorder.process(preview,input,256);
                    if(b%30==0) session.scope.update(recorder,song->tracks[3].id);
                    if(b==285 && !grab("punch-record.png")) return false;
                }
                session.finishPendingTake();
                if(recorder.recording() || song->tracks[3].takes.size()!=4 ||
                   song->tracks[6].takes.size()!=4 || !grab("punch-result.png")) return false;
            }
            const auto playScope=[&](int blocks) {
                if(!display.draw(frame)) return false;
                s.e.seek(64);s.e.play();
                for(int i=0;i<blocks;++i) {
                    s.e.process(preview,nullptr,256);
                    if(i%50==49) s.scope.update(s.e,s.scope.follow?s.track(s.row)->id:s.p.master.id);
                }
                return true;
            };
            if(!playScope(1500) || !capture("meters-arrange.png")) return false;
            for(auto filename:{"meters-compact.png","meters-detail.png","meters-rog.png"}) {
                s.run(A::ScopeLayout);
                if(!capture(filename)) return false;
            }
            s.run(A::Settings);s.run(A::ScopeSettings,1);
            if(!s.scope.settings || !capture("meters-settings.png")) return false;
            s.run(A::Scope3D);
            if(!capture("meters-3d-settings.png")) return false;
            s.run(A::Settings);
            using M=ScopeStrip;
            MeterWindows scopes;
            s.run(A::ScopeFloat,M::Waterfall);
            if(!scopes.draw(display.window,frame,true)) return false;
            auto& cube=scopes.panels[M::Waterfall];
            auto* cameraWindow=cube.window.get();
            int cw=0,ch=0;SDL_GetWindowSize(cameraWindow,&cw,&ch);
            auto capture3D=[&](const char* title) {
                auto file=fs::path(path)/title;
                captureNextDirect2DFrame(*cube.view->canvas,file.string());
                return scopes.draw(display.window,frame,true) && fs::exists(file);
            };
            if(!capture3D("meters-3d.png")) return false;
            cube.mx=cube.view->canvas->width()*.51f;cube.my=cube.view->canvas->height()*.56f;
            s.run(A::ScopeHold);
            if(!capture3D("meters-probe.png")) return false;
            s.run(A::ScopeHold);
            cube.mx=cube.my=-1;
            SDL_Event op{};op.type=SDL_EVENT_MOUSE_BUTTON_DOWN;op.button.button=SDL_BUTTON_LEFT;
            op.button.x=cw*.42f;op.button.y=ch*.57f;
            if(!scopes.dispatch(cameraWindow,op,s) || !cube.orbit) return false;
            op.type=SDL_EVENT_MOUSE_MOTION;op.motion.x=cw*.76f;op.motion.y=ch*.47f;
            if(!scopes.dispatch(cameraWindow,op,s) || s.scope.camera.yaw<0) return false;
            op.type=SDL_EVENT_MOUSE_BUTTON_UP;scopes.dispatch(cameraWindow,op,s);
            op.type=SDL_EVENT_MOUSE_WHEEL;op.wheel.mouse_x=cw/2;op.wheel.mouse_y=ch/2;op.wheel.y=1;
            if(!scopes.dispatch(cameraWindow,op,s) || s.scope.camera.zoom<=1) return false;
            s.scope.values[M::Palette]=0;s.scope.values[M::Style]=1;
            if(!capture3D("meters-3d-contours.png")) return false;
            op.type=SDL_EVENT_KEY_DOWN;op.key.key=SDLK_HOME;
            if(!scopes.dispatch(cameraWindow,op,s) || s.scope.camera.zoom!=1) return false;
            s.scope.values[M::Palette]=1;s.scope.values[M::Style]=0;
            s.run(A::ScopeFloat,M::Waterfall);
            s.run(A::ScopeFloat,M::Tiled);s.run(A::ScopeFloat,M::Spectrum);
            if(!scopes.draw(display.window,frame,true)) return false;
            auto& tiled=scopes.panels[M::Tiled];
            auto& graph=scopes.panels[M::Spectrum];
            auto file=fs::path(path)/"meters-tiled.png";
            captureNextDirect2DFrame(*tiled.view->canvas,file.string());
            if(!scopes.draw(display.window,frame,true) || !fs::exists(file)) return false;
            auto* tiles=tiled.window.get();
            const float tileWidth=float(tiled.view->canvas->width());
            int tw=0,th=0;SDL_GetWindowSize(tiles,&tw,&th);
            SDL_Event gesture{};gesture.type=SDL_EVENT_MOUSE_BUTTON_DOWN;
            gesture.button.x=(5+(tileWidth-10)/3)*tw/tileWidth;
            gesture.button.y=th*.24f;gesture.button.button=SDL_BUTTON_LEFT;
            if(!scopes.dispatch(tiles,gesture,s) || tiled.split!=0) return false;
            gesture.type=SDL_EVENT_MOUSE_MOTION;gesture.motion.x=tw*.44f;gesture.motion.y=th*.24f;
            if(!scopes.dispatch(tiles,gesture,s) || s.scope.splits[0]<.4f) return false;
            gesture.type=SDL_EVENT_MOUSE_BUTTON_UP;
            if(!scopes.dispatch(tiles,gesture,s) || tiled.split!=-1) return false;
            std::stringstream saved;M restored;
            s.scope.write(saved);
            if(!restored.read(saved) || restored.splits[0]<.4f) return false;
            s.scope.splits=M::defaultSplits;
            auto* child=graph.window.get();
            if(!SDL_SetWindowSize(child,810,390)) return false;
            SDL_SyncWindow(child);graph.resized=true;
            if(!scopes.draw(display.window,frame,true)) return false;
            int winW=0,winH=0;
            SDL_GetWindowSize(child,&winW,&winH);
            if(winW!=810 || winH!=390) return false;
            SDL_Event action{};action.type=SDL_EVENT_KEY_DOWN;action.key.key=SDLK_F11;
            if(!scopes.dispatch(child,action,s) || !scopes.draw(display.window,frame,true) || !graph.full) return false;
            action.key.key=SDLK_ESCAPE;
            if(!scopes.dispatch(child,action,s) || !scopes.draw(display.window,frame,true) || graph.full || !graph.window) return false;
            action.type=SDL_EVENT_WINDOW_CLOSE_REQUESTED;
            if(!scopes.dispatch(child,action,s) || !scopes.dispatch(tiled.window.get(),action,s) ||
               !scopes.draw(display.window,frame,true) || graph.window || tiled.window) return false;
            s.run(A::ScopeFull,M::Waveform);
            if(!scopes.draw(display.window,frame,true)) return false;
            action.type=SDL_EVENT_KEY_DOWN;action.key.key=SDLK_ESCAPE;
            if(!scopes.dispatch(scopes.panels[M::Waveform].window.get(),action,s) ||
               !scopes.draw(display.window,frame,true) || scopes.panels[M::Waveform].window) return false;
            std::cout<<"Meters: hidden tiled and spectrum windows, resize, F11, Escape, close and dock passed\n";
            s.run(A::ScopeLayout);
            s.navigate(View::Mixer);
            if(!capture("meters-mixer.png")) return false;
            s.run(A::ScopeSwap);
            s.run(A::ScopeSource);
            s.scope.height=168;
            if(!playScope(800) || !capture("meters-track.png")) return false;
            s.run(A::ScopeHold);
            s.scope.focus=2;
            if(!capture("meters-focus.png")) return false;
            s.stop();s.e.seek(cursor);
            press(SDLK_F8,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
            if(s.scope.visible || !applyLayout(s,original)) return false;
            s.navigate(View::Arrangement);s.select(4,0);s.left=48;s.span=64;s.panel=1;
            if(SDL_getenv("GHOVLZ_SCOPES_ONLY")) return true;
        }
        {
            // Presentation-only data. Hidden smoke windows never request a
            // scan, query installed software or load a third-party binary.
            auto previous=s.plugins;
            auto fixture=std::make_shared<PluginCatalogState>();
            fixture->defaults={
                R"(C:\Program Files\Common Files\VST3)",
                R"(C:\Users\Studio\AppData\Local\Programs\Common\VST3)",
                R"(C:\Program Files\VstPlugins)",
                R"(C:\Program Files\Steinberg\VstPlugins)",
                R"(C:\Program Files\Common Files\VST2)"
            };
            s.plugins=fixture;
            s.pluginSetup=s.pluginBrowserOpen=true;
            s.pluginRow=s.row;
            s.pluginScroll=s.pluginTab=0;
            key.type=SDL_EVENT_KEY_DOWN;
            key.key.key=SDLK_ESCAPE;
            input.dispatch(key,s,display);
            if(!s.pluginSetup || !s.pluginBrowserOpen || !capture("plugin-setup.png")) return false;
            fixture->configured=true;
            fixture->entries={
                {R"(C:\Program Files\VstPlugins\GHOVLZ Legacy Gain.dll)","GHOVLZ Legacy Gain","Decksounds","Fx"},
                {R"(C:\Program Files\Common Files\VST3\GHOVLZ Test Gain.vst3)","GHOVLZ Test Gain","Decksounds","Fx",{},true}
            };
            fixture->completed=fixture->total=2;
            fixture->status="Scan complete   /   2 probed";
            s.pluginSetup=false;
            if(!capture("plugins.png")) return false;
            s.run(A::PluginVendor,-1,-1,1);
            key.key.key=SDLK_DOWN;
            input.dispatch(key,s,display);
            if(!s.pluginMenu || !capture("plugin-filter.png")) return false;
            key.key.key=SDLK_RETURN;
            input.dispatch(key,s,display);
            if(s.pluginMenu || s.pluginVendor!="Decksounds") return false;
            s.run(A::PluginClear);
            s.pluginBrowserOpen=false;
            s.pluginRow=-1;
            s.plugins=std::move(previous);
            s.targets.clear();
        }
        auto& lead=*s.track(4);
        auto* arc=s.e.device(lead.devices.front().id);
        if(!arc || !arc->find("cut1")) return false;
        const auto prefix="device:"+arc->id+":";
        s.p.automation={
            {prefix+"cut1",{{48,520,.2f},{58,8500,-.45f},{64,1400,.2f},{80,2400,.35f},{92,14000,-.4f},{103,780},{112,5200}}},
            {prefix+"res1",{{48,.3f,.3f},{56,.68f},{64,.25f,-.4f},{78,.6f},{86,.34f},{96,.71f,.25f},{112,.22f}}},
            {"track:"+lead.id+":pan",{{48,0,.3f},{60,-.58f,-.4f},{72,.52f,.25f},{84,-.52f,-.4f},{96,.52f,.2f},{108,0}}}
        };
        s.e.publishAutomation();
        s.run(A::AutoRecord);
        s.run(A::ShowUsedLanes);
        s.e.seek(64); s.e.play();
        float audio[512]{};
        s.e.process(audio,nullptr,256);
        if(!display.draw(frame)) return false;
        const int cut=int(arc->find("cut1")-arc->params.data());
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const Target& h){
            return h.action==A::Parameter && h.index==0 && h.sub==cut;
        });
        if(it==s.targets.end()) return false;
        auto r=it->box;
        const float x=r.x+r.w/2,y=r.y+r.h/2;
        s.press(x,y);
        for(int n=0;n<=80;++n) {
            s.e.seek(64.02+n*.2);
            s.move(x,y+4.f-46.f*std::sin(n*.062f));
            for(int i=0;i<4;++i) s.e.process(audio,nullptr,256);
        }
        if(!s.writing() || !capture("writing.png")) return false;
        s.release();
        if(!capture("stacked.png")) return false;
        s.run(A::AutoRecord);
        s.run(A::MidiLearn);
        s.learnTarget=prefix+"cut1";s.midiCC(0,74,72);
        s.learnTarget=prefix+"res1";s.midiCC(0,71,60);
        s.learnTarget="track:"+lead.id+":pan";s.midiCC(0,10,64);
        if(s.p.midiBindings.size()<3 || !capture("learn.png")) return false;
        s.run(A::MidiLearn);
        s.run(A::MidiBindings);
        if(!capture("maps.png")) return false;
        s.run(A::MidiBindings);
        s.run(A::AutoRecord);
        for(int n=0;n<55;++n) {
            s.e.seek(81+n*.18);
            s.midiCC(0,74,62+int(48*std::sin(n*.128f)));
            s.midiCC(0,71,70+int(33*std::cos(n*.148f)));
            s.midiCC(0,10,64+int(54*std::sin(n*.09f)));
            s.e.process(audio,nullptr,256);
        }
        if(s.externalValues.size()!=3 || !capture("cc-recording.png")) return false;
        s.run(A::AutoRecord);
        s.run(A::ViewTab,int(View::Device));
        auto sat=std::find_if(lead.devices.begin(),lead.devices.end(),[](const auto& d){return d.type=="saturator";});
        if(sat==lead.devices.end()) return false;
        s.e.setDeviceParam(sat->id,"routing",3);
        s.e.setDeviceParam(sat->id,"s2shape",2);
        s.e.setDeviceParam(sat->id,"s2bias",.31f);
        s.driveStages[sat->id]=2;
        s.e.setDeviceParam(arc->id,"fx0on",1);
        s.e.setDeviceParam(arc->id,"fx0routing",1);
        s.e.setDeviceParam(arc->id,"fx0s1shape",3);
        s.e.setDeviceParam(arc->id,"fx0s1drive",11);
        s.driveStages[arc->id]=1;
        for(int i=0;i<32;++i) s.e.process(audio,nullptr,256);
        if(!capture("devices.png")) return false;
        s.run(A::EditDevice,4,0);
        s.arcPage=2;
        if(!editor.draw(display.window,frame,true)) return false;
        captureNextDirect2DFrame(*editor.display->canvas,(fs::path(path)/"arc-fx.png").string());
        if(!editor.draw(display.window,frame,true)) return false;
        s.arcPage=1;
        captureNextDirect2DFrame(*editor.display->canvas,(fs::path(path)/"arc-detail.png").string());
        if(!editor.draw(display.window,frame,true)) return false;
        for(int type:{0,1,3,6,10,11}) s.run(A::Insert,type);
        s.rack=0;
        if(!capture("chain.png")) return false;
        if(s.rackSlots>=2) {
            const auto area=s.rackArea;
            const float stride=area.w/s.rackSlots;
            s.press(area.x+stride+50,area.y+13);
            s.move(area.x+area.w-13,area.y+44);
            if(!s.movingDevice || !capture("rack-move.png")) return false;
            s.cancelRackDrag();
            s.press(area.x+stride,area.y+40);
            s.release();
            if(s.insertBefore!=1 || !capture("rack-insert.png")) return false;
        }
        s.run(A::BrowseInsert,4,1);
        for(int id:{20,0,6,10,14}) s.run(A::NativeFavorite,id);
        s.run(A::NativeTags,20);
        for(auto name:{"synth-lead","warm","live-set"}) {
            s.tagQuery=name;
            s.run(A::TagAdd);
        }
        if(!s.tagError.empty() || !capture("tags.png")) return false;
        s.run(A::TagClose);
        key.type=SDL_EVENT_KEY_DOWN;
        key.key.key=SDLK_F;
        key.key.mod=SDL_KMOD_CTRL|SDL_KMOD_SHIFT;
        input.dispatch(key,s,display);
        SDL_Event typed{};
        typed.type=SDL_EVENT_TEXT_INPUT;
        typed.text.text="#d";
        input.dispatch(typed,s,display);
        if(s.nativeQuery!="#d" || !capture("search.png")) return false;
        key.type=SDL_EVENT_KEY_DOWN;
        key.key.key=SDLK_TAB;
        key.key.mod=SDL_KMOD_NONE;
        input.dispatch(key,s,display);
        if(s.nativeQuery=="#d") return false;
        s.run(A::NativeClear);
        s.nativeSearchFocus=false;
        s.run(A::NativeFavorites);
        if(!capture("favorites.png")) return false;
        s.run(A::BrowseInsert,-1);
        s.run(A::ViewTab,int(View::Mixer));
        if(!display.draw(frame)) return false;
        Rect source{},destination{};
        for(const auto& t:s.targets) {
            if(t.action==A::EditDevice && t.row==4 && t.index==0) source=t.box;
            if(t.action==A::Track && t.row==1) destination=t.box;
        }
        if(!source.w || !destination.w) return false;
        s.press(source.x+8,source.y+8,false,false,true);
        s.move(destination.x+destination.w/2,destination.y+destination.h*.45f);
        if(!s.movingDevice || s.deviceDrop().row!=1 || !capture("mixer-copy.png")) return false;
        s.cancelRackDrag();
        // Exercise the same catalog and tag paths as live browsing, with
        // presentation fixtures only. Never probe installed software here.
        auto mixed=std::make_shared<PluginCatalogState>();
        mixed->configured=true;
        mixed->entries={
            {R"(C:\Test\Legacy Gain.dll)","Legacy Gain","Decksounds","Fx",{},true},
            {R"(C:\Test\Test Gain.vst3)","Test Gain","Decksounds","Fx",{},true}
        };
        s.plugins=mixed;
        s.deviceSearch.toggleTag(pluginSearchItem(mixed->entries[1]).key,"live-set");
        s.browserWidth=249;
        s.mx=s.my=-1;
        s.mixerTop=0;
        if(!capture("library-mixer.png")) return false;
        s.run(A::EditDevice,1,0);
        for(int i=0;i<24;++i) s.e.process(audio,nullptr,256);
        if(!s.mixRack || s.view!=View::Mixer || !capture("mixer-rack.png")) return false;
        s.run(A::Solo,1);
        s.run(A::Export);
        s.run(A::ExportTail,4000);
        if(!s.exportOpen || !capture("export.png")) return false;
        key.type=SDL_EVENT_KEY_DOWN;
        key.key.key=SDLK_ESCAPE;
        key.key.mod=SDL_KMOD_NONE;
        input.dispatch(key,s,display);
        if(s.exportOpen) return false;
        s.run(A::Solo,1);
        s.run(A::MixRack);
        s.select(4,0);
        s.run(A::BrowseInsert,4,1);
        if(!capture("mixed-picker.png")) return false;
        s.run(A::BrowseInsert,-1);
        s.run(A::NativeFavorites);
        s.run(A::ViewTab,int(View::Arrangement));
        s.panel=1;
        s.rack=0;
        if(!capture("library-arrange.png")) return false;
        auto dragResult=[&](int id) {
            auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& t){
                return t.action==A::LibraryItem && t.row==id;
            });
            if(it==s.targets.end()) return false;
            auto b=it->box;
            s.press(b.x+b.w*.5f,b.y+b.h*.5f);
            return s.libraryDrag;
        };
        if(!dragResult(1000)) return false;
        for(auto& t:s.targets) if(t.action==A::Track && t.row==4) destination=t.box;
        s.move(destination.x+60,destination.y+24);
        if(s.deviceDrop().row!=4 || !capture("library-drop.png")) return false;
        s.cancelRackDrag();
        s.run(A::ViewTab,int(View::Piano));
        if(!capture("library-piano.png") || !dragResult(20)) return false;
        s.move(420,143);
        if(!capture("library-targets.png")) return false;
        s.cancelRackDrag();
        s.run(A::ViewTab,int(View::Session));
        if(!capture("library-session.png")) return false;
        s.run(A::ViewTab,int(View::Device));
        if(!capture("library-devices.png")) return false;
        s.run(A::NativeSearch);
        s.nativeQuery="#li";
        if(!capture("library-search.png")) return false;
        s.run(A::NativeClear);
        s.nativeSearchFocus=false;
        s.run(A::ViewTab,int(View::Arrangement));
        s.automationOpen=false;
        s.panel=3;
        for(int i=0;i<int(s.p.tracks.size());++i)
            if(s.track(i)->arm!=(i==4)) s.run(A::Arm,i);
        s.e.seek(80);s.run(A::Record);
        if(!s.e.recording()) return false;
        for(int i=0;i<12;++i) {
            const uint8_t note=60+(i*7)%12;
            s.e.pushMidi(0,144,note,88);
            for(int n=0;n<65;++n) s.e.process(audio,nullptr,256);
            s.e.pushMidi(0,128,note,0);
            s.e.process(audio,nullptr,256);
        }
        if(!capture("record.png")) return false;
        s.run(A::Stop);
        if(!s.selected() || s.selected()->notes.size()!=12 || !capture("recorded.png")) return false;
        s.reset(Project::makeShowcase());
        s.panel=0; s.span=32; s.left=48; s.first=0; s.trackHeight=0;
        s.e.seek(67);
        if(!display.draw(frame)) return false;
        auto rowCenter=[&](int r) {
            for(auto& h:s.targets) if(h.action==A::Lane && h.row==r) return h.box.y+h.box.h*.5f;
            return -1.f;
        };
        auto atBeat=[&](double q){return s.timeline.x+float((q-s.left)/s.span)*s.timeline.w;};
        s.press(atBeat(68),rowCenter(1));
        if(s.drag.action!=A::MoveClip) return false;
        s.move(atBeat(64),rowCenter(1));
        s.release();
        if(!s.selected() || s.selected()->linkIn.peer.empty()) return false;
        s.mx=atBeat(62);
        if(!capture("linked.png")) return false;
        s.press(atBeat(52),rowCenter(4));
        s.move(atBeat(69),rowCenter(1));
        if(s.preview.marquee.size()<5 || !capture("marquee.png")) return false;
        s.cancelArrangementDrag();
        s.press(atBeat(58),rowCenter(7),false,false,true);
        s.move(atBeat(72),rowCenter(6));
        if(!s.preview.valid || !capture("copy.png")) return false;
        s.cancelArrangementDrag();
        s.run(A::ViewTab,int(View::Mixer));
        s.run(A::NewGroup);
        const int drumBus=s.row;
        if(!s.track(drumBus) || s.track(drumBus)->type!=TrackType::Group) return false;
        s.track(drumBus)->name="Drum Bus";
        for(int i:{0,1,2}) s.run(A::RouteOutput,i,drumBus);
        s.mixerTop=0; s.mixRack=false; s.mx=s.my=-1; s.browserWidth=210;
        s.e.play();
        for(int i=0;i<48;++i) s.e.process(audio,nullptr,256);
        if(!capture("groups.png")) return false;
        s.run(A::AudioSource,0,1);
        s.run(A::MonitorMode,0,2);
        s.run(A::BrowseOutput,0);
        if(!capture("input.png")) return false;
        s.run(A::BrowseInsert,-1);
        s.run(A::BrowseOutput,2);
        if(s.routeRow!=2 || !capture("routing.png")) return false;
        s.run(A::BrowseInsert,-1);s.stop();
        s.nativeFavoritesOnly=false;
        s.run(A::LibraryFilter,3);
        s.nativeQuery="dyn";s.libraryTop=0;
        s.browserWidth=261;s.select(4,0);
        s.run(A::ViewTab,int(View::Session));
        s.run(A::Scene,1);
        for(int i=0;i<24;++i) s.e.process(audio,nullptr,256);
        if(!capture("session.png")) return false;
        s.run(A::ViewTab,int(View::Perform));
        if(!capture("perform.png")) return false;
        s.e.seek(65.25);s.e.play();s.run(A::LaunchGrid,2);s.run(A::Scene,2);
        s.e.process(audio,nullptr,256);
        if(!capture("queued.png")) return false;
        s.run(A::ViewTab,int(View::Session));
        if(!capture("queued-session.png")) return false;
        s.run(A::CancelLaunch);
        s.run(A::Back);s.stop();
        s.run(A::ViewTab,int(View::Mixer));
        s.mixerTop=0;
        if(s.libraryResults().empty() || !capture("presets.png")) return false;
        {
            auto preview=[&](const char* name,int blocks,const char* file) {
                const auto& results=s.libraryResults();
                const auto pos=std::find_if(results.begin(),results.end(),[&](int id){return s.browserItem(id).name==name;});
                if(pos==results.end()) return false;
                s.nativeCursor=int(pos-results.begin());
                SDL_Event play{};
                play.type=SDL_EVENT_KEY_DOWN;play.key.key=SDLK_RETURN;play.key.mod=SDL_KMOD_CTRL;
                s.audition.focused=true;
                input.dispatch(play,s,display);
                for(int i=0;i<5000 && s.audition.pending;++i) {
                    SDL_Delay(1);
                    s.pollLibraryAudition();
                }
                if(!s.audition.playing) return false;
                for(int i=0;i<blocks;++i) s.e.process(audio,nullptr,256);
                if(s.e.previewProgress()<=0 || !capture(file)) return false;
                play.key.key=SDLK_ESCAPE;play.key.mod=SDL_KMOD_NONE;
                input.dispatch(play,s,display);
                return !s.audition.active() && s.e.previewProgress()<0;
            };
            s.nativeQuery="#808";s.libraryTop=0;s.browserWidth=288;
            s.run(A::ViewTab,int(View::Arrangement));
            if(!preview("South Slide",180,"preset-audition.png")) return false;
            s.nativeQuery="dyn";
            s.run(A::BrowseInsert,4);
            if(!preview("OTT+",260,"preset-compare.png")) return false;
            s.run(A::BrowseInsert,-1);
            s.chooseBank(PreviewBank::Chains);
            for(int i=0;i<5000 && s.bank.pending;++i) {SDL_Delay(1);s.pollBank();}
            if(!preview("Drum Bus",260,"preset-chains.png")) return false;
            s.chooseBank(PreviewBank::Stock);
            if(const auto* base=SDL_GetBasePath()) {
                auto previewFiles=[&](const char* folder,bool wave,const char* file) {
                    const auto bundle=fs::u8path(base)/folder;
                    if(!fs::is_directory(bundle)) return true;
                    const auto path=bundle.u8string();
                    if(wave) s.addWaveFolder({path.begin(),path.end()});
                    else s.addMidiFolder({path.begin(),path.end()});
                    if(s.activeFiles().files.empty()) return false;
                    s.run(A::NativeMove,1);
                    for(int i=0;i<5000 && s.audition.pending;++i) {SDL_Delay(1);s.pollLibraryAudition();}
                    if(!s.audition.playing) return false;
                    for(int i=0;i<(wave?70:235);++i) s.e.process(audio,nullptr,256);
                    bool ok=s.e.previewProgress()>0 && capture(file);
                    s.run(A::LibraryFilter,3);
                    return ok;
                };
                if(!previewFiles("808 One Shots",true,"samples.png") ||
                   !previewFiles("Starter MIDI",false,"midi-library.png")) return false;
            }
            s.browserWidth=261;
        }
        s.run(A::LibraryFilter,0);s.nativeQuery.clear();
        s.select(4,0);s.run(A::ViewTab,int(View::Arrangement));s.panel=3;
        s.left=48;s.span=64;s.revealTrack=true;
        if(!capture("piano-grid.png")) return false;
        s.run(A::Settings);
        if(!capture("preferences.png")) return false;
        s.run(A::AudioSetup);
        AsioBackend::enumerate(s.audioPanel.devices);
        if(!s.audioPanel.open || !capture("audio-setup.png")) return false;
        if(s.audioPanel.devices.asioAvailable) {
            s.run(A::AudioBackend,1);
            if(!capture("audio-asio.png")) return false;
        }
        s.run(A::AudioSetup);
        s.run(A::Settings);
        s.navigate(View::Piano);
        if(!display.draw(frame)) return false;
        s.move(s.keys.x+s.keys.w*.4f,s.keys.y+8);
        s.wheel(1,true,false);s.wheel(1,true,false);
        if(!display.draw(frame)) return false;
        s.press(s.keys.x+8,s.keys.y+7);
        s.move(s.keys.x+s.keys.w*.73f,s.keys.y+s.keys.h*.8f);
        if(!capture("piano-edit.png")) return false;
        s.release();
        s.navigate(View::Arrangement);
        s.panel=0;s.fit();
        s.run(A::MixMidi);
        s.run(A::MixStart);
        const auto started=SDL_GetTicks();
        while(s.analysis.job && SDL_GetTicks()-started<120000) {
            SDL_Delay(12);
            s.pollMix();
        }
        if(!s.analysis.any() || !capture("mix-to-midi.png")) return false;
        for(auto& part:s.analysis.parts())
            std::cout<<"Detected "<<part.notes.size()<<" notes for "<<part.name<<"\n";
        s.run(A::MixOutput,1);
        if(!s.analysis.hasStems() || !capture("stem-split.png")) return false;
        s.run(A::MixOutput,2);
        {
            auto restore=s.analysis;
            s.run(A::MixRebuild);
            s.run(A::AgentDemo);
            if(!s.sound.take || !capture("assistant-rebuild.png")) return false;
            s.sound.resetConversation();
            s.analysis=std::move(restore);
        }
        s.addMixTracks(true);
        if(s.analysis.open || s.p.tracks.size()<5 || !s.p.tracks[0].mute || s.row!=1) return false;
        s.e.play();
        for(int j=0;j<48;++j) s.e.process(audio,nullptr,256);
        if(!capture("midi-tracks.png")) return false;
        s.navigate(View::Device);
        if(!capture("drum-machine.png")) return false;
        s.navigate(View::Piano);
        s.pianoLeft=0;
        if(!display.draw(frame)) return false;
        s.move(s.keys.x+2,s.keys.y+5);
        s.wheel(1,true,false);s.wheel(1,true,false);s.wheel(1,true,false);
        if(!capture("drum-roll.png") || !s.drumRows) return false;
        s.stop();
        s.select(0);
        s.run(A::Mute,0);
        s.run(A::Solo,0);
        const auto& chainList=factoryChains();
        auto reel=std::find_if(chainList.begin(),chainList.end(),[](const auto& item){return item.name=="Four Band Colour";});
        if(reel==chainList.end()) return false;
        s.chainAppend=false;
        s.applyChain(0,*reel);
        s.navigate(View::Device);
        s.rack=0;
        s.e.play();
        for(int j=0;j<160;++j) s.e.process(audio,nullptr,256);
        if(!capture("tape-analog.png")) return false;
        s.run(A::BrowseChains);
        s.run(A::ChainMode,1);
        if(!capture("fx-chains.png")) return false;
        s.run(A::BrowseInsert,-1);
        s.chainAppend=false;
        s.run(A::FocusDevice,0,1);
        if(!capture("analog-wide.png")) return false;
        s.run(A::FocusDevice,0,1);
        for(auto name:{"Vocal Control","Drum Edge","Moving Keys"}) {
            auto it=std::find_if(chainList.begin(),chainList.end(),[&](const auto& chain){return chain.name==name;});
            if(it==chainList.end()) return false;
            s.applyChain(0,*it);
            s.rack=0;
            for(int j=0;j<88;++j) s.e.process(audio,nullptr,256);
            if(!capture(name==std::string("Vocal Control")?"vocal-fx.png":name==std::string("Moving Keys")?"stereo-fx.png":"drum-fx.png")) return false;
        }
        for(int i=0;i<5;++i) {
            const char* types[][3]={{"eq","dyn","filter"},{"chorus","flanger","phaser"},{"compressor","gate","limiter"},
                                   {"delay","reverb","utility"},{"saturator","analyzer","clipper"}};
            const char* names[]={"eq-fx.png","motion-fx.png","dynamics-fx.png","space-fx.png","analysis-fx.png"};
            EffectChain chain;chain.name="Effects";
            for(auto type:types[i]) {
                DeviceState d;d.name=deviceDisplayName(type);d.type=type;
                if(d.type=="delay") d.params["sync"]=1;
                chain.devices.push_back(std::move(d));
            }
            s.applyChain(0,chain);s.rack=0;
            for(int j=0;j<80;++j) s.e.process(audio,nullptr,256);
            if(!capture(names[i])) return false;
        }
        s.stop();
        s.navigate(View::Assistant);
        s.run(A::AgentPrompt);
        typed.text.text="A rhythm guitar chain after NAM";
        input.dispatch(typed,s,display);
        if(s.sound.prompt!="A rhythm guitar chain after NAM") return false;
        press(SDLK_RETURN);
        if(s.sound.typing || s.sound.pending) return false;
        s.run(A::AgentClear);s.run(A::AgentDemo);
        if(!capture("assistant.png")) return false;
        s.run(A::AgentMode,EditRack);
        s.run(A::AgentDemo);
        if(s.sound.plan.devices.empty() || !capture("assistant-edit.png")) return false;
        s.run(A::AgentPrompt);
        typed.text.text="Less drive on the first stage";
        input.dispatch(typed,s,display);
        if(s.sound.prompt.empty() || !s.sound.hasPreview()) return false;
        press(SDLK_RETURN);
        s.run(A::AgentDemo);
        if(!capture("assistant-followup.png")) return false;
        s.run(A::AgentMode,WriteMidi);
        s.run(A::AgentDemo);
        if(s.sound.midi.notes.empty() || !capture("assistant-midi.png")) return false;
        s.run(A::AgentDismiss);
        s.run(A::AgentPart);
        s.run(A::AgentDemo);
        if(!s.sound.spec.drums || !capture("assistant-drums.png")) return false;
        s.run(A::AgentApply);
        if(s.view!=View::Piano || !capture("assistant-insert.png")) return false;
        s.e.resetPerformance();
        s.e.play();
        for(int i=0;i<180;++i) s.e.process(audio,nullptr,256);
        frame.usage=processUsage();
        press(SDLK_F10,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
        if(!s.monitor.open || !capture("performance.png")) return false;
        s.run(A::PerfSort,5);
        if(!capture("performance-memory.png")) return false;
        press(SDLK_ESCAPE);
        if(s.monitor.open) return false;
        s.stop();
        s.browserWidth=264;
        s.chooseBank(PreviewBank::Racks);
        for(int i=0;i<5000 && s.bank.pending;++i) {SDL_Delay(1);s.pollBank();}
        s.navigate(View::Device);
        for(int j=0;j<2;++j) {
            int destination=j?4:3;
            const auto preset=std::find_if(s.bank.rows.begin(),s.bank.rows.end(),[&](auto& item){
                return item.item.name==(j?"Parallel Drum Crush":"Velvet Glass");
            });
            if(preset==s.bank.rows.end()) return false;
            s.insertBankItem(bankBase+int(preset-s.bank.rows.begin()),destination,0);
            s.run(A::EditDevice,destination,0);
            s.run(A::LayerSelect,0,1);
            s.e.play();
            for(int k=0;k<165;++k) s.e.process(audio,nullptr,256);
            if(!capture(j?"effect-rack.png":"instrument-rack.png")) return false;
            s.stop();
        }
    }
#endif
    std::cout << "Native desktop renderer: " << frame.backend << " (ARC window tested)\n";
    return true;
}

int desktop(Frame& frame, bool smokeTest, bool localControl) {
    Studio& s = *frame.studio;
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (smokeTest) flags |= SDL_WINDOW_HIDDEN;
    SDL_Rect area{};
    int w = 1680, h = 980;
    if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &area)) {
        w = std::clamp(area.w - 20, minWidth, w);
        h = std::clamp(area.h - 56, minHeight, h);
    }
    if (!smokeTest) {
        flags|=SDL_WINDOW_MAXIMIZED|SDL_WINDOW_HIDDEN;
    } else if (SDL_getenv("GHOVLZ_UI_CAPTURES") && SDL_GetDisplayBounds(SDL_GetPrimaryDisplay(),&area)) {
        flags|=SDL_WINDOW_BORDERLESS;
        w=area.w;h=area.h;
    }
    Window window(SDL_CreateWindow("GHOVLZ DAW", w, h, flags), SDL_DestroyWindow);
    if (!window) return 1;
    SDL_SetWindowMinimumSize(window.get(), minWidth, minHeight);
    Display display{window.get()};
    if (!display.resize(s.uiScale)) return 1;
    PromptHost prompts{display,frame};
    Input input;
    InstrumentWindow editor;
    MeterWindows meters;
#ifdef _WIN32
    if(smokeTest && SDL_getenv("GHOVLZ_UI_CAPTURES") && !SDL_getenv("GHOVLZ_METER_BENCH")) {
        s.scope.visible=display.canvas->height()>=minHeight+ScopeStrip::defaultHeight;
        const auto file=fs::path(SDL_getenv("GHOVLZ_UI_CAPTURES"))/"meters-startup.png";
        captureNextDirect2DFrame(*display.canvas,file.string());
        if(!display.draw(frame) || !fs::exists(file)) return 1;
        s.scope.visible=false;
        if(!display.draw(frame)) return 1;
    }
#endif
    if (smokeTest) {
        if(SDL_getenv("GHOVLZ_WORKFLOW_TEST"))return workflowSmoke(frame,display,input)?0:1;
        return smokeDesktop(frame, display, input, editor) ? 0 : 1;
    }
    s.sound.studio=agentStudio();
    if(!s.sound.studio) s.sound.keySource=agentKeySource();
    s.sound.configured=s.sound.studio || !s.sound.keySource.empty();
    std::future<SoundReply> reply;
    struct Playback {uint64_t ticket;std::shared_ptr<const Media> audio;};
    std::future<Playback> playback;
    const auto preferences = layoutPath();
    s.scope.visible=display.canvas->height()>=minHeight+ScopeStrip::defaultHeight;
    loadLayout(s, preferences);
    if(!preferences.empty()) s.loadRecents(preferences+".recent.json");
    // A hidden maximized window may still report its restored bounds. Never
    // show that back buffer stretched over the maximized desktop.
    if(!prompts.curtain() || !SDL_ShowWindow(window.get()))return 1;
    SDL_SyncWindow(window.get());
    SDL_PumpEvents();
    if(!prompts.fit() || !prompts.curtain())return 1;
    endLoading();
    Recovery recovery(preferences.empty()?fs::path{}:fs::u8path(preferences).parent_path()/"Recovery");
    s.interruptedDraft=recovery.interrupted();
    std::string restoredFrom;
    uint64_t restoredGeneration=0;
    auto restoreDraft=[&] {
        if(s.interruptedDraft.empty() || s.e.recording() || !discard(window.get(),s)) return;
        bool opened=loadWithProgress(window.get(),s,A::Open,s.interruptedDraft);
        if(!opened && s.request==A::OpenPlugins) {
            s.request=A::None;
            if(!ask(window.get(),projectTrust(s.interruptedDraft,true))) return;
            opened=loadWithProgress(window.get(),s,A::OpenPlugins,s.interruptedDraft);
        }
        if(!opened) {s.status="Recovery failed. The recovery folder was kept.";return;}
        restoredFrom=std::exchange(s.interruptedDraft,{});
        restoredGeneration=s.documentGeneration;
        s.folder.clear();
        s.markEdited();
        s.status="Recovered an interrupted session   /   Save As to keep a new copy";
    };
    if(!s.interruptedDraft.empty() && ask(window.get(),{PromptKind::Restore,"Recover the interrupted session?",
       "A local recovery copy is available. Open it as an unsaved project, or cancel to keep it available in Settings.","Recover session",{}}))
        restoreDraft();
    prompts.opening=!s.requestedProject.empty() && restoredFrom.empty();
    if(!prompts.fit() || !(prompts.opening?prompts.curtain():display.draw(frame)))return 1;
    std::string libraryPath,midiPath;
    if(!preferences.empty()) {
        auto path=fs::u8path(preferences).parent_path()/"device-library.json";
        auto utf8=path.u8string();
        libraryPath.assign(utf8.begin(),utf8.end());
        s.deviceSearch.load(libraryPath);
        const auto midiFile=(path.parent_path()/"midi-library.json").u8string();
        midiPath.assign(midiFile.begin(),midiFile.end());
        s.readMidiLibrary(midiPath);
        if(const auto* base=SDL_GetBasePath()) {
            // Index only the bundled files here. Never rescan a user's remote
            // folders at startup. Use Refresh for changes in those folders.
            auto starters=[&](MidiLibrary& library,const char* name,bool wave) {
                const auto bundled=fs::u8path(base)/name;
                std::error_code ec;
                if(!fs::is_directory(bundled,ec)) return;
                MidiLibrary local(wave);
                const auto bytes=bundled.u8string();
                local.addFolder({bytes.begin(),bytes.end()});
                for(auto it=local.files.rbegin();it!=local.files.rend();++it)
                    if(library.files.size()<4096) library.remember(it->path);
            };
            starters(s.waveFiles,"808 One Shots",true);
            starters(s.midiFiles,"Starter MIDI",false);
        }
        const auto presets=(path.parent_path()/"preset-library.json").u8string();
        s.bank.read({presets.begin(),presets.end()});
    }
    const auto saveLibrary=[&] {
        if(s.midiFilesDirty) {
            if(!s.writeMidiLibrary(midiPath)) s.status="Could not save the local sample and MIDI libraries";
            s.midiFilesDirty=false;
        }
        if(!s.libraryDirty) return;
        if(!s.deviceSearch.save(libraryPath)) s.status="Could not save device favorites and tags";
        s.libraryDirty=false;
    };

    DeviceWatcher devices;
    Uint64 devicesDue=0,midiDue=0;
    AudioIO audio;
#ifdef _WIN32
    audio.setOwner(SDL_GetPointerProperty(SDL_GetWindowProperties(window.get()),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr));
#endif
    MidiIO midi;
    const auto audioPath=preferences.empty()?std::string{}:preferences+".audio";
    auto& initial=s.audioPanel;
    initial.active=loadAudioSettings(audioPath,initial.automatic);
    if(initial.automatic) {
        audio.enumerate(initial.devices);
        initial.active=detectInterface(initial.devices);
    }
    if(!audio.open(&s.e,initial.active) && initial.automatic && initial.active!=AudioSettings{}) {
        initial.active=AudioSettings{};
        if(audio.open(&s.e,initial.active))
            s.status="Interface unavailable   /   Using system audio";
    } else if(audio.running() && initial.automatic && initial.active!=AudioSettings{})
        s.status="Detected   /   "+audio.playbackName();
    initial.draft=initial.active;
    initial.autoDraft=initial.automatic;
    AudioSession session;
    session.updateAudioState(s,frame,audio);
    if (!s.outputAvailable) s.status = "Audio offline   /   Retry in Settings";
    midi.setEngine(&s.e);
    midi.open();
    frame.audioBackend = audio.backendName();
    frame.midiPort = midi.portName();
    s.midiInput=frame.midiPort;
    struct PluginWindows {
        Studio& studio;
        ~PluginWindows(){studio.closePlugins();}
    } closeOnExit{s};

    Pointers pointers;
    std::shared_ptr<Dialog> dialog;
    if(!s.requestedProject.empty() && restoredFrom.empty()) {
        s.request=A::OpenRecent;
        dialog=Dialog::show(window.get(),s);
    }
    std::string title;
    bool resized = false;
    double capturePosition=-1;
    uint64_t lastCountCallback=0;
    Uint64 captureTick=0;
    LocalControl control;
    if(localControl) {
        if(control.start()) s.status="Local control enabled for this launch";
        else {
            s.status="Local control unavailable   /   Running without control";
            std::cerr<<"Could not open the private control pipe\n";
        }
    }
    for (;;) {
        const auto start = SDL_GetTicksNS();
        s.pollPlugins();
        s.pollLibraryAudition();
        frame.usage=processUsage();
        // Both workers own detached data. Neither can write to the session.
        // A later prompt, discard or project switch retires the old ticket.
        auto& draft=s.sound;
        if(reply.valid() && reply.wait_for(std::chrono::seconds(0))==std::future_status::ready)
            s.receiveSound(reply.get());
        if(draft.pending) {
            draft.pending=false;
            if(reply.valid()) {
                draft.busy=false;
                draft.message="An earlier request is finishing. Try again shortly.";
            } else try {
                reply=std::async(std::launch::async,[job=draft.job()]{
                    SoundReply result;result.revision=job.revision;
                    try {
                        std::string body;
                        if(requestAgentPlan(job.request(agentModel()),body,result.error)) return decodeSoundJob(job,body);
                    } catch(...) {result.error="Cannot create a safe preview. Try a smaller request.";}
                    return result;
                });
            } catch(...) {draft.busy=false;draft.message="Could not start the request.";}
        }
        if(playback.valid() && playback.wait_for(std::chrono::seconds(0))==std::future_status::ready) {
            auto rendered=playback.get();
            if(rendered.ticket==draft.listenTicket) {
                draft.previewBusy=false;
                if(s.view==View::Assistant && !s.e.recording() && !s.e.playPreview(std::move(rendered.audio)))
                    draft.message="Preview unavailable. Check audio settings and try again.";
            }
        }
        if(draft.previewPending && !playback.valid()) {
            draft.previewPending=false;
            if(!s.outputAvailable) {draft.previewBusy=false;draft.message="Audio offline. Open Audio setup to listen.";}
            else try {
                playback=std::async(std::launch::async,[notes=draft.midi,spec=draft.spec,take=draft.take,rate=int(s.e.exportRate()),ticket=draft.listenTicket]{
                    try {return Playback{ticket,take?renderRebuildPreview(take->plan,take->input,rate):renderMidiPreview(notes,spec,rate)};}
                    catch(...) {return Playback{ticket,{}};}
                });
            } catch(...) {draft.previewBusy=false;draft.message="Could not start the preview.";}
        }
        s.finishPendingTake();
        if(s.e.recording()) {
            const double seconds=s.e.recordingSeconds();
            // The take timer deliberately remains at zero during count-in.
            // Use the callback counter until the first recorded frame arrives.
            const uint64_t callbacks=(s.e.countInBeats() || s.e.waitingForPunch() || s.e.finishingPunch())?s.e.performance().callbacks:0;
            if(seconds!=capturePosition || callbacks!=lastCountCallback) {
                lastCountCallback=callbacks;
                capturePosition=seconds;
                captureTick=SDL_GetTicks();
            } else if(SDL_GetTicks()-captureTick>2500) {
                audio.noteStopped();
            }
        } else capturePosition=-1;
        s.tickControls();
        MidiCC cc{};
        for(int events=0;events<512 && midi.popCC(cc);++events)
            if(!dialog) s.midiCC(cc.channel,cc.cc,cc.value);
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            auto* source = SDL_GetWindowFromEvent(&event);
            if(meters.dispatch(source,event,s)) continue;
            const bool child = source && source == editor.window.get();
            if (!child && source != window.get() && event.type != SDL_EVENT_QUIT) continue;
            if (!dialog && !child && event.type==SDL_EVENT_KEY_DOWN &&
                event.key.key==SDLK_F11 && !event.key.repeat && !s.renaming && !s.pluginBrowserOpen &&
                !(event.key.mod&(SDL_KMOD_CTRL|SDL_KMOD_ALT|SDL_KMOD_SHIFT)) && !s.picking && !s.nativeSearchFocus &&
                !s.tagOpen && !s.midiBindingsOpen && !s.sound.typing && !s.analysis.open && !s.exportOpen &&
                !s.monitor.open && !s.headerPopup.open() && !s.timeSelection.menu && !s.fileMenu) {
                const auto hit=s.hit(s.mx,s.my);
                if(hit.action==A::ScopeOrbit) {s.run(A::ScopeFull,ScopeStrip::Waterfall);continue;}
                if(hit.action==A::ScopePane && unsigned(hit.row)<s.scope.order.size()) {
                    s.run(A::ScopeFull,s.scope.order[hit.row]);continue;
                }
                SDL_SetWindowFullscreen(window.get(),!(SDL_GetWindowFlags(window.get()) & SDL_WINDOW_FULLSCREEN));
                resized=true;
                continue;
            }
            switch (event.type) {
                case SDL_EVENT_QUIT:
                case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                    if (dialog) break;
                    if (child) {
                        editor.dispatch(event, s, input);
                        break;
                    }
                    input.finishName(s, window.get(), true);
                    input.release(s);
                    if (s.e.recording()) s.stop();
                    if (discard(window.get(), s)) {
                        saveLibrary();
                        saveLayout(s, preferences);
                        recovery.discard();
                        if(!restoredFrom.empty()) recovery.resolved(restoredFrom);
                        return 0;
                    }
                    break;
                case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
                    if (child) editor.resized = true;
                    else resized = true;
                    break;
                case SDL_EVENT_RENDER_DEVICE_RESET:
                    if (child) { editor.display->texture.reset(); editor.resized = true; }
                    else { display.texture.reset(); resized = true; }
                    break;
                default:
                    if (!dialog) {
                        if (child) editor.dispatch(event, s, input);
                        else input.dispatch(event, s, display);
                        if (s.request != A::None) {
                            input.release(s);
                            if(s.request==A::RestoreDraft) {
                                s.request=A::None;
                                restoreDraft();
                            } else dialog = Dialog::show(source, s);
                        }
                    }
                    break;
            }
        }
        s.pollMix();
        if(devices.changed() && !devicesDue)devicesDue=SDL_GetTicks()+450;
        const bool hardwareChanged=devicesDue && SDL_GetTicks()>=devicesDue && !dialog;
        if(hardwareChanged) devicesDue=0;
        session.service(s,frame,audio,hardwareChanged,[&](const AudioSettings& next,bool automatic){
            return saveAudioSettings(audioPath,next,automatic);
        });
        const bool checkMidi=hardwareChanged || SDL_GetTicks()>=midiDue;
        if(checkMidi)midiDue=SDL_GetTicks()+1500;
        if(midi.checkPort(checkMidi)){
            s.midiInput=frame.midiPort=midi.portName();
            if(!s.e.recording() && s.outputAvailable)s.status=s.midiInput;
        }
        if(s.cycleInput) {
            s.cycleInput=false;
            auto ports=midi.inputPorts();
            unsigned next=ports.empty()?0:unsigned(midi.portIndex()+1)%unsigned(ports.size());
            if(!ports.empty()){
                midi.close();
                s.e.silenceMidi();
                midi.open(next);
            }
            s.midiInput=frame.midiPort=midi.portName();
        }
        if(!s.pluginEditorRequest.empty()) {
            auto id=std::exchange(s.pluginEditorRequest,std::string{});
            void* owner=nullptr;
#ifdef _WIN32
            owner=SDL_GetPointerProperty(SDL_GetWindowProperties(window.get()),SDL_PROP_WINDOW_WIN32_HWND_POINTER,nullptr);
#endif
            std::string error;
            auto* live=s.e.device(id);
            if(!live || !PluginHost::openEditor(*live,error,owner)) {
                s.navigate(View::Device);
                s.status=error.empty()?"Use the plug-in controls in Devices":error;
            }
            s.pollPlugins();
        }
        s.tickAutomation();
        if(localControl) control.poll(s,bool(dialog) || s.request!=A::None);
        if (dialog && dialog->ready.load(std::memory_order_acquire)) {
            auto finished=std::move(dialog);
            finished->apply(s);
            if(s.request==A::LocateAudio) {
                dialog=Dialog::show(window.get(),s);
                if(dialog) {
                    const bool retry=finished->action==A::LocateAudio;
                    dialog->originalAction=retry?finished->originalAction:finished->action;
                    dialog->originalFolder=retry?finished->originalFolder:finished->path;
                }
            }
        }
        s.updatePlugins();
        saveLibrary();
        if(!restoredFrom.empty() && restoredGeneration!=s.documentGeneration) {
            recovery.resolved(restoredFrom);
            restoredFrom.clear();
            s.interruptedDraft=recovery.interrupted();
        }
        const bool draftSafe=!dialog && !s.e.recording() && !s.writing() &&
            !s.recordingControls() && s.drag.action==A::None && !s.renaming;
        // Use only the UI-owned project and immutable media. A background
        // checkpoint must never stop the engine to query a vendor editor.
        const auto recoveryResult=recovery.tick(s.p,s.documentGeneration,s.editRevision,s.dirty,
                                       draftSafe,SDL_GetTicks(),s.draftNow);
        switch(recoveryResult) {
            case Recovery::Result::Writing:
                s.draftNow=false;s.recoveryInfo="Saving recovery copy...";break;
            case Recovery::Result::Ready:
                s.recoveryInfo=recovery.current(s.editRevision)?"Recovery copy saved":"Autosave pending";break;
            case Recovery::Result::Failed:
                s.draftNow=false;s.recoveryInfo="Recovery copy failed";
                s.status="Autosave failed   /   Save a project copy and check free space";break;
            case Recovery::Result::Cleared:
                s.recoveryInfo=s.dirty?"Autosave after edits":"No unsaved changes";break;
            default:break;
        }
        input.syncSearch(s, window.get());
        if (SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED) {
            // Preserve the active loudness history when playback continues.
            if(s.scope.visible) {
                auto* t=s.scope.follow?s.track(s.row):nullptr;
                s.scope.update(s.e,t?t->id:s.p.master.id);
            }
            SDL_Delay(50);
            continue;
        }
        if(prompts.opening && dialog) {
            if(resized && (!prompts.fit() || !prompts.curtain()))return 1;
            resized=false;SDL_Delay(12);continue;
        }
        if ((prompts.opening || resized) && !prompts.fit()) return 1;
        prompts.opening=false;resized=false;
        const std::string nextTitle = (s.dirty ? "* " : "") + s.p.name + "   -   GHOVLZ DAW";
        if (nextTitle != title) {
            title = nextTitle;
            SDL_SetWindowTitle(window.get(), title.c_str());
        }
        s.followPlayback();
        if (!display.draw(frame)) return 1;
        meters.draw(window.get(),frame);
        if (!editor.draw(window.get(), frame)) {
            editor.close(s);
            s.status = "Could not open the ARC editor window";
        }
        if(!dialog) {
            auto* focus=SDL_GetMouseFocus();
            if(focus==window.get() || (editor.window && focus==editor.window.get())) pointers.update(s,focus==editor.window.get());
            else {
                auto* cursor=SDL_GetDefaultCursor();
                const auto& tiles=meters.panels[ScopeStrip::Tiled];
                if(focus && focus==tiles.window.get() && tiles.view) {
                    ScopeTiles mesh(float(tiles.view->canvas->width()),float(tiles.view->canvas->height()),s.scope);
                    int split=tiles.split>=0?tiles.split:mesh.divider(tiles.mx,tiles.my);
                    if(split>=0) cursor=mesh.splits[split].vertical?pointers.horizontal.get():pointers.vertical.get();
                }
                if(cursor && cursor!=SDL_GetCursor()) SDL_SetCursor(cursor);
            }
        }
        const auto elapsed = SDL_GetTicksNS() - start;
        constexpr Uint64 frameTime = SDL_NS_PER_SECOND / 60;
        if (elapsed < frameTime) SDL_DelayNS(frameTime - elapsed);
    }
}

} // namespace

int runWindow(Frame& frame, bool smokeTest, bool localControl) {
    SDL_SetMainReady();
    const int result = SDL_Init(SDL_INIT_VIDEO) ? desktop(frame, smokeTest, localControl) : 1;
    if (result) std::cerr << "GHOVLZ desktop: " << SDL_GetError() << '\n';
    SDL_Quit();
    return result;
}

} // namespace ghovlz

