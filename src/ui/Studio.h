#pragma once
#include "engine/Engine.h"
#include "engine/VocalPitch.h"
#include <future>
#include "ui/MixAnalysis.h"
#include "audio/AudioSettings.h"
#include "host/PluginCatalog.h"
#include "ui/Canvas.h"
#include "ui/GuitarTab.h"
#include "ui/DeviceSearch.h"
#include "ui/LibraryAudition.h"
#include "ui/PreviewBank.h"
#include "ui/AutomationTake.h"
#include "ui/AssistantWork.h"
#include "ui/ProjectMemory.h"
#include "ui/ScopeStrip.h"
#include "ui/ArrangeGrid.h"
#include "ui/MidiLibrary.h"
#include "model/MidiRead.h"
#include "app/ProcessUsage.h"
#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <array>
#include <set>

namespace ghovlz {
struct EffectChain;
enum class View { Arrangement, Session, Perform, Mixer, Device, Piano, Browser, Assistant };
enum class Action {
    None, ViewTab, NewProject, Open, Save, SaveAs, PortableCopy, Import, LocateAudio, Export, Undo, Redo, Copy, Cut, Paste, Play, Stop, Record,
    Tempo, Loop, Metro, CountIn, Home, OptimizeWidth, OptimizeHeight, JoinNotes, Fit, FocusClips, ZoomBack, Zoom, Grid, Scroll, Track, AudioTrack, MidiTrack, Mute, Solo, Arm,
    Volume, Fader, Pan, TrackOffset, Send, Seek, Lane, MoveClip, Trim, Split, Duplicate, Delete, LoopClip,
    GroupTracks, UngroupTracks, FoldGroup, LinkTracks, UnlinkTracks, PunchIn, PunchOut,
    ToggleTakes, TakePage, TakeSwipe, TakeListen, TakeUse, TakeStore,
    LayerSelect, LayerAdd, LayerCopy, LayerDelete, StageSelect, StageAdd, StageRemove, StageMove, StageBrowse, StagePage,
    StagePreset, LayerMap, LayerAssign, LayerRange, LayerSave, LayerGroup, LayerExtract,
    Category, Insert, Bypass, Parameter, Page, RackScroll, FocusDevice, RemoveDevice, ShiftDevice, EditDevice,
    AddNote, MoveNote, ResizeNote, Velocity, Scene, Slot, Back, LibraryScroll, TrackScroll, PitchScroll,
    CaptureSlot, CaptureScene, ClearSlot, SlotToArrange, SceneToArrange, ScenePage,
    LaunchGrid, CancelLaunch,
    NoteLength, LoopAll, NewClip, Arc, WaveEdit, WaveImport, WaveExport, WaveCycle, Key, SavePatch, LoadPatch, RemoveTrack, PluginDrop, OpenPlugins,
    ResetMeters, GainTrim, BrowseInsert, Panel, ToggleLibrary, MixScroll, RackFocus, AddSend, TapSend,
    PanelResize, BrowserResize, HeaderResize, TrackHeight, VelocityResize, DockPiano, PianoSeek, PianoZoom, FadeIn, FadeOut,
    AutomationLane, AutomationPoint, AutomationParam, ToggleAutomation, Crossfade, SelectAll,
    BrowsePresets, PresetBank, ApplyPreset, SavePreset, LoadPreset,
    BrowseChains, ApplyChain, SaveChain, LoadChain, ChainMode,
    BrowseAutomation, AutomationPage, SelectAutomation, ToggleDraw, ToggleClipAutomation,
    EnvelopeNode, EnvelopeBend, ClearAutomation, EnableAutomation,
    Settings, UiScale, ScaleSlider, HideLane, AddLane, AddStripLane, ShowUsedLanes,
    ScrollLanes, AutoRecord, MidiLearn, MidiBindings, RemoveBinding, MidiBindingPage, MidiInput,
    DriveStage, ChooseTheme, RackDrag,
    MixRack, MixResize, ChannelScrollbar, ResetStrip, NewReturn, SendPage,
    NewGroup, BrowseOutput, BrowseSources, JumpSource, LinkSource, RouteOutput, RoutePage, AudioSource, MonitorMode,
    LibraryItem, LibraryDrop, NativeSearch, NativeClear, NativeFavorite, NativeFavorites, NativeMove, NativeComplete, NativeAccept, LibraryFilter, ListenPreset, AutoListen, PreviewLevel, BankSource, BankFolder, BankRefresh, BankBack, PickerScroll,
    NativeTags, PluginTags, TagAdd, TagRemove, TagComplete, TagFilter, TagClose,
    PluginBrowser, PluginClose, PluginTab, PluginSearch, PluginClear, PluginVendor, PluginCategory,
    PluginScroll, PluginFavorite, PluginRetry, PluginInsert, PluginAddFolder, PluginRemoveFolder,
    PluginScan, PluginCancel, PluginAuto, PluginDefaults, PluginStart,
    PluginOption, PluginDismiss, PluginMove, PluginAccept, PluginSelect, PluginComplete, PluginSkip,
    MixMidi, MixSource, MixFile, MixSensitivity, MixMap, MixKey, MixVoice, MixMinVelocity, MixPart, MixOutput, MixAssist, MixStem, MixStart, MixSave, SaveStems, MixInsert, MixNew, MixRebuild, MixClose, DrumFold, DrumTrack,
    ExportMix, ExportRange, ExportTail, ExportConfirm, ExportCancel,
    AudioSetup, AudioDetect, AudioBackend, AudioDriverStep, AudioPairIn, AudioPairOut, AudioAlign,
    AudioMonitorFast, AudioControl, AudioOutputStep, AudioInputStep, AudioBuffer, AudioRate, AudioRefresh, AudioDefaults, AudioApply,
    RestoreDraft, WriteDraft, PreviousSave, PreviousPlugins, RetryAudio, PianoGrid, Quantize,
    AgentMode, AgentPrompt, AgentClear, AgentDemo, AgentRequest, AgentApply, AgentInspect, AgentScope, AgentPart, AgentBars, AgentListen, AgentDestination,
    AgentMap, AgentTrack, AgentPage, AgentSave, AgentRevert, AgentKey, AgentForget, AgentDismiss, RebuildNew,
    Performance, PerfFreeze, PerfReset, PerfSort, PerfScroll, PerfTrack,
    MidiFiles, WaveFiles, MidiFolder, WaveFolder, MidiRescan, MidiStar, MidiFileDrag, AgentMidiDrag, MidiClipSave,
    Scope, ScopeSource, ScopeTap, ScopeHold, ScopeReset, ScopeSwap, ScopeSettings, ScopeLayout, ScopeModule, ScopeOption,
    ScopeFloat, ScopeFull, ScopeDefaults, Scope3D, ScopeCamera, ScopeOrbit, ScopePane, ScopeDivider, ScopeSize,
    FileMenu, OpenRecent, ForgetRecent, SplitOutputs, ToggleOverview, Overview, GuitarPart, GuitarSeek, GuitarSection, GuitarZoom, GuitarPhrase, GuitarNeck, GuitarSound,
    VocalOpen, VocalNoteDrag, VocalGrid, VocalBlendDrag, VocalCenter, VocalReset, VocalBypass, VocalPitchStep, VocalSmooth, VocalZoom, VocalPan, VocalFit, VocalSplit, AudioList, AudioChoose, AudioCursor, PunchFlag, PunchRange,
    DeviceMenu, CopyDevice, PasteDevice, DuplicateDevice, HeaderMenu, HeaderInsert, DuplicateTrack, HeaderTakes, TakeMenu, DeleteTake, DeleteUnusedTakes, HeaderInput, HeaderOutput, HeaderPage, HeaderRename,
    MidiChannel, TakeTrim, DeviceMixer, AutomationListen
};

struct Target {
    Rect box{};
    Action action = Action::None;
    int row = -1, index = -1, sub = -1;
    std::string hint;
    std::string laneId{};
    Rect plot{}; // Optional graph bounds for a two-axis parameter gesture.
};

class Studio {
public:
    explicit Studio(Engine& engine);
    Engine& e;
    Project& p;
    View view = View::Arrangement, deviceReturn = View::Arrangement;
    struct PerformancePanel {
        struct Channel {
            int index=0;
            std::string id,name;
            PerformanceStats audio;
            TrackMemory data;
            uint64_t bytes() const { return audio.bufferBytes+data.total; }
        };
        bool open=false,frozen=false;
        int first=0,visible=1,sort=0;
        int64_t lastSample=0,lastMemory=0;
        PerformanceStats audio;
        ProcessUsage usage;
        ProjectMemory memory;
        std::vector<Channel> rows;
        std::deque<float> history;
        int limit() const {return std::max(0,int(rows.size())-visible);}
        void refresh(Studio& s, ProcessUsage current);
        void order();
    } monitor;
    ScopeStrip scope;
    bool showOverview=true;
    bool overviewView() const {return view==View::Arrangement || view==View::Mixer;}
    float overviewHeight(float height) const;
    double overviewRange() const;
    int countInBars=0;
    SoundDraft sound;
    void receiveSound(SoundReply result);
    std::vector<int> soundSlots() const;
    std::vector<DeviceState> soundSnapshot() const;
    bool soundCurrent() const;
    void insertGeneratedMidi();
    bool saveGeneratedMidi(const std::string& path);
    bool mapGeneratedMidi(std::vector<Note>& notes, DeviceState& instrument);
    void soundApply();
    void beginRebuild();
    void applyRebuild();
    void soundCommand(Action action,int index);
    int row = 0, clip = -1, note = -1, rack = 0, category = 0, first = 0, libraryTop = 0;
    int insertBefore=-1,rackSlots=0;
    Rect rackArea{};
    // Only the focused layout has unequal widths. Keep its adjacent cards in
    // chain order, including in the frame between pointer-down and a redraw.
    int rackLead=0,rackTail=0;
    float neighborWidth=0;
    float rackEdge(int slot) const {
        if(slot<rack) return rackArea.x+(slot-rack+rackLead)*neighborWidth;
        const float start=rackArea.x+rackLead*neighborWidth;
        const float pitch=(rackArea.w-(rackLead+rackTail)*neighborWidth)/std::max(1,rackSlots);
        return start+std::min(slot-rack,rackSlots)*pitch+
            std::max(0,slot-rack-rackSlots)*neighborWidth;
    }
    struct LayerEdit {
        std::string id;
        int layer=0,stage=0,page=0,macro=-1;
        bool browse=false;
        std::string lastTarget;
    } layerEdit;
    void layerCommand(Action a,int slot,int at=-1,int value=-1);
    void groupRack();
    void extractLayer(int slot);
    int layerDrop(int* slot=nullptr) const;
    bool movingDevice=false;
    bool libraryDrag=false;
    std::string dragPluginPath,dragDeviceName;
    void finishLibraryDrag();
    void insertLibraryItem(int id,int channel,int slot);
    bool deviceCopy=false;
    struct DeviceDrop {
        int row=-1,slot=-1;
        Rect area{};
        float marker=-1;
    };
    DeviceDrop deviceDrop();
    void transferDevice(int from,int source,int to,int slot,bool copy);
    int rackBoundary() const;
    void cancelRackDrag();
    int high = 80, grid = ArrangeGrid::automatic, scene = -1, mixerTop = 0, pianoRows = 24;
    bool screenKeyHeld=false;
    int arcPage = 0, arcOctave = 3, arcPreset = 0, arcKey = -1;
    std::string arcId;
    std::shared_ptr<struct WaveEdit> wt;
    int wtOsc=0;
    std::map<std::string,int> driveStages;
    bool midiLearn=false,midiBindingsOpen=false,cycleInput=false;
    int midiBindingPage=0;
    std::string learnTarget,midiStatus,midiInput,pluginEditorRequest;
    std::string controlId(const Target& h);
    void midiCC(int channel,int cc,int value);
    void pollPlugins();
    std::shared_ptr<PluginCatalog> pluginCatalog;
    mutable std::weak_ptr<const PluginCatalogState> pluginItemSource;
    mutable std::vector<SearchItem> pluginItems;
    struct PluginSearchCache {
        std::string query,vendor,category;
        int tab=-1;
        size_t revision=0;
        std::optional<std::vector<int>> results;
        std::optional<std::vector<std::string>> suggestions;
    };
    mutable PluginSearchCache pluginCache;
    DeviceSearch deviceSearch;
    bool libraryDirty=false;
    MidiLibrary midiFiles,waveFiles{true};
    bool midiFilesOpen=false,waveFilesOpen=false,midiFilesDirty=false;
    bool fileBrowser() const {return !picking && (midiFilesOpen || waveFilesOpen);}
    MidiLibrary& activeFiles() {return waveFilesOpen?waveFiles:midiFiles;}
    static constexpr int fileBase=2000000;
    void resetFilePreview();
    bool importWavePath(const std::string& path,float x,float y);
    void addWaveFolder(const std::string& path);
    void pollWaveDrop();
    struct WaveDrop {
        std::future<std::shared_ptr<Media>> task;
        std::string path,target;
        uint64_t generation=0,revision=0;
        double start=0;
        int track=-1;
        bool cancel=false;
    } waveDrop;
    struct MidiTransfer {
        bool active=false,wave=false;
        View origin=View::Arrangement;
        double length=0;
        std::string name,path;
        MidiFileData file;
    } midiTransfer;
    struct MidiSite {
        int track=-2; // -1 creates new tracks
        double at=0;
        Rect bounds{};
        std::string reason;
        bool valid() const {return reason.empty() && track>=-1;}
    };
    bool draggingMidi() const {return drag.action==Action::MidiFileDrag || drag.action==Action::AgentMidiDrag;}
    void midiBrowserCommand(Action a,int index);
    void addMidiFolder(const std::string& path);
    void rememberMidi(const std::string& path);
    void readMidiLibrary(const std::string& path);
    bool writeMidiLibrary(const std::string& path);
    void moveMidiDrag();
    MidiSite midiSite(float x,float y,double length,bool wave=false);
    bool queueWaveDrop(const std::string& path,const MidiSite& site);
    void finishMidiDrag(bool cancel=false);
    bool importMidiPath(const std::string& path,float x,float y);
    bool placeMidiFile(MidiFileData& file,const MidiSite& site);
    bool saveClipMidi(const std::string& path);
    bool canSaveDraggedMidi();
    PreviewBank bank;
    LibraryAudition audition;
    void chooseBank(int source);
    void openPluginBank(int catalog);
    void pollBank();
    bool addBankPath(const std::string& path,bool reveal);
    void reloadBank();
    SearchItem browserItem(int id) const;
    bool canAudition(int id) const;
    void insertBankItem(int id,int channel,int slot);
    bool approvedPlugin(const std::string& path) const;
    void listenPreset(int id,bool toggle=true);
    void stopLibraryAudition(bool clear=false);
    void pollLibraryAudition();
    std::string nativeQuery;
    bool nativeSearchFocus=false,nativeFavoritesOnly=false;
    int nativeCursor=-1;
    int libraryFilter=0, pickerTop=0,pickerCount=0,pickerRows=0;
    const std::vector<int>& libraryResults() const;
    std::vector<std::string> librarySuggestions() const;
    struct LibraryCache {
        std::weak_ptr<const PluginCatalogState> source;
        int filter=-1;
        std::string query;
        size_t revision=0;
        std::set<std::string> favorites;
        bool only=false;
        std::vector<int> results;
        std::vector<std::string> suggestions;
    };
    mutable LibraryCache libraryCache;
    void nativeCommand(Action a,int i);
    bool tagOpen=false;
    SearchItem tagItem;
    std::string tagQuery,tagError;
    std::vector<std::string> tagSuggestions() const;
    void tagCommand(Action a,int i);
    std::vector<std::string> pluginSuggestions() const;
    int pluginMenu=0, pluginMenuTop=0, pluginMenuRows=8, pluginMenuIndex=0, pluginCursor=-1;
    std::vector<std::string> pluginMenuItems;
    std::shared_ptr<const PluginCatalogState> plugins=std::make_shared<PluginCatalogState>();
    bool pluginBrowserOpen=false, pluginSearchFocus=false, pluginSetup=false;
    int pluginTab=0, pluginScroll=0, pluginRows=8, pluginRow=-1;
    std::string pluginQuery, pluginVendor, pluginCategory;
    std::vector<int> pluginResults() const;
    void updatePlugins();
    void pluginCommand(Action a,int i,int j,int k,const DeviceState* preset=nullptr);
    void flushControls();
    void tickControls();
    void closePlugins();
    std::map<std::string,float> externalValues;
    bool recordingControls() const {return !touchValues.empty() || !externalValues.empty();}
    std::string presetDevice;
    int rackBank=0, arcBank=0;
    bool arcPitchView=false, arcAutoOctave=true;
    void showArcPatch(int index);
    int chainRow=-1;
    bool chainAppend=true, chainPicking=false;
    EffectChain currentChain(int r);
    void applyChain(int r,const EffectChain& chain);
    void applyPresetValues(const std::string& id,const std::map<std::string,float>& values,const std::string& tables={});
    bool focusEditor=false, showLibrary=true, picking=false;
    int panel=1;
    // Auto folds on short screens. A manual choice follows the user between views.
    enum class DeviceMix { Auto, Show, Hide };
    DeviceMix deviceMix=DeviceMix::Auto;
    float deviceMixHeight(float available) const {
        if(deviceMix==DeviceMix::Hide || available<388) return 0;
        if(available<510) return deviceMix==DeviceMix::Show?60.f:0.f;
        return std::clamp(available*.17f,104.f,152.f);
    }
    bool performanceMixer=true, mixRack=false, fineFader=false, faderGrab=false;
    double offsetPreviewMs=0;
    std::string inspectedDevice,wideDevice;
    float mixHeight=0,mixMax=158;
    int sendPage=0;
    int routeRow=-1,routePage=0;
    bool routeSources=false,routeConnected=false;
    std::string auditionId;
    bool inputAvailable=true,outputAvailable=true,retryAudio=false;
    struct AudioPanel {
        AudioSettings active,draft;
        AudioDevices devices;
        AsioRuntime asio;
        bool control=false,automatic=true,autoDraft=true;
        std::string outputName,inputName,message;
        double periodMs=0;
        enum Menu { Closed, Output, Input, Driver, PairIn, PairOut };
        int menu=Closed, cursor=0;
        std::vector<AudioEndpoint> options() const {
            if(menu==Output)return devices.outputs;
            if(menu==Input)return devices.inputs;
            if(menu==Driver)return devices.drivers;
            std::vector<AudioEndpoint> list;
            const bool in=menu==PairIn;
            if(in)list.push_back({"-1","Off (playback only)"});
            int count=asio.frames>0 && active.device==draft.device?(in?asio.inputs:asio.outputs):2;
            for(int k=0;k<std::min(128,count);k+=2){
                auto name=std::to_string(k+1);
                if(k+1<count)name+=" / "+std::to_string(k+2);
                list.push_back({std::to_string(k/2),name});
            }
            return list;
        }
        std::string choice() const {
            if(menu==Output)return draft.outputId;
            if(menu==Input)return draft.inputId;
            if(menu==Driver)return draft.device;
            return std::to_string(menu==PairIn?draft.asioInput:draft.asioOutput);
        }
        bool open=false,refresh=false,apply=false,error=false;
    } audioPanel;
    std::optional<Project> recordingBase;
    bool takeEdited=false;
    void finishPendingTake();
    void endAudition();
    void auditionMixer(const Target& h);
    bool settingsOpen=false;
    MixAnalysis analysis;
    void mixCommand(Action a,int i,int delta);
    void pollMix();
    void addMixTracks(bool fresh);
    bool mixFile(Action a,const std::string& path);
    bool exportOpen=false;
    ExportOptions exportOptions;
    ExportReport exportReport;
    bool exportReady() const;
    int uiScale=100, fittedScale=100;
    UiTheme theme=defaultTheme;
    std::array<float,5> panelHeights{};
    GuitarTab guitar;
    double guitarCursor=0, guitarPixels=58;
    int guitarZoom=1, guitarWood=0, guitarLegend=0, guitarSpan=3;
    bool guitarSettings=false, guitarRealistic=true;
    bool guitarSoundOpen=false;
    int guitarBank=0,guitarPatch=0,guitarVolume=70;
    std::string guitarSoundName(int patch=-1) const;
    int guitarSoundCount() const;
    void guitarSound(int command,int delta);
    void listenTab();
    bool openTab(const std::string& path);
    float browserWidth=210, trackHeight=0, headerWidth=0;
    bool automationOpen=false, automationChanged=false;
    bool automationFocus=false;
    std::string automationDevice, automationKey;
    bool automationPicking=false, automationDraw=false, altDown=false, clipAutomation=false;
    int automationPage=0, automationSlot=0;
    float automationBendY=0, automationBendStart=0;
    std::vector<AutoPoint> automationStroke;
    void chooseAutomation(int r,int slot,int control);
    void removeAutomation(Track& t,const std::string& id);
    void splitAutomation(Clip& original,Clip& tail,double cut);
    int automationParam=0, automationPoint=-1;
    std::vector<std::string> automationPins;
    int automationFirst=0, automationVisible=1;
    bool automationAdding=false, automationArm=false, automationListen=false;
    // Lane visibility belongs to the UI. A touch alone never creates a project envelope.
    struct LaneDisplay {std::vector<std::string> pins;std::string focused;};
    std::map<std::string,LaneDisplay> listenDisplays;
    void rememberLanes();
    void restoreLanes();
    void setAutomationListen(bool active);
    void listenControl(const std::string& id);
    void syncListenEditors();
    Rect automationArea{};
    std::map<std::string,float> touchValues;
    void revealLane(const std::string& id,bool append);
    void laneCommand(Action action,int i,int j);
    void tickAutomation();
    void writeParameter(int r,Device& device,Param& param,float value);
    void stepParameter(int r,Device& device,Param& param,float value);
    const std::vector<AutoPoint>* writePreview(const std::string& id) const;
    bool writing() const {return writeRow>=0;}
    using ClipKey=std::pair<int,int>;
    std::set<ClipKey> clipSelection;
    std::set<std::string> trackSelection;
    void groupCommand(Action a,int i);
    std::vector<int> arrangeRows(bool withReturns);
    int groupDepth(int r);
    int groupSize(int r);
    int linkNumber(int r);
    void expandLinked(std::set<ClipKey>& clips);
    // Command focus is separate from the selected track and the open dock.
    enum class Focus {Timeline, Track, Rack, Control, Slot, Library};
    Focus focus=Focus::Timeline;
    std::string focusDeviceId;
    int slotRow=-1,slotScene=0;
    bool midiDraw=false, pianoSnap=true, gridTriplet=false;
    int lastGrid=ArrangeGrid::automatic, gridDensity=0;
    double lockedStep=1;
    ArrangeGrid arrangeGrid() const;
    void changeArrangeGrid(int key);
    bool pianoFocused() const {return view==View::Piano || (view==View::Arrangement && panel==3 && noteFocus && !voice.active);}
    double noteDelta(double q) const {return pianoSnap && !altDown?std::round(q/pianoStep())*pianoStep():q;}
    void resolveDrops(std::set<ClipKey>& placed,ClipKey& primary);
    int directRecording(int r,int first);
    bool rangeCommand(Action action);
    void gridCommand(int key);
    void nudge(int x,int y,bool shift,bool ctrl);
    void toggleActive();
    bool rackCommand(Action action);
    void sessionKey(int x,int y,bool launch,bool stop);
    bool timeDragged=false,ctrlClipClick=false,fadeReveal=false;
    Action fadeFocus=Action::None;
    std::string fadeClip;
    void clearFade();
    void fadeRange();
    double playAnchor=-1;
    bool followPlayhead=false,computerKeys=false,renameClip=false;
    int computerOctave=3,computerVelocity=100;
    bool keyboardGroup=false;
    bool keyboardVelocity=false;
    std::string pianoFrameId;
    std::vector<std::pair<double,double>> pianoFrames;
    void adjustHeight(int direction);
    void centerNotes();
    void keyNotes(Action a);
    void selectLoop();
    void clearSelectionFades();
    void frameNotes(bool back);
    void followPlayback();
    std::set<ClipKey> beforeClick;
    std::map<ClipKey,Clip> fadeDraft;
    void previewFade(float dx);
    void finishFade(bool commit);
    const Clip& paintClip(int r,int j,const Clip& c) const {
        auto it=fadeDraft.find({r,j});return it==fadeDraft.end()?c:it->second;
    }
    struct TimeSelection {
        double first=0,end=0;
        int row1=0,row2=0;
        bool menu=false;
        float x=0,y=0;
        bool active() const {return end>first;}
    } timeSelection;
    TimeSelection gridRange(float a,float b,int lane) const;
    double punchOrigin=0;
    bool punchFree=false;
    struct ArrangementPreview {
        bool active=false, add=false, valid=false, copy=false;
        int rows=0;
        std::map<int,int> destinations;
        double beats=0;
        Rect bounds{};
        std::set<ClipKey> marquee;
        std::string message;
    } preview;
    void cancelArrangementDrag();
    void previewArrangement();
    std::set<int> noteSelection;
    struct NoteMarquee {
        bool active=false,add=false,draw=false;
        Rect box{};
        std::set<int> notes;
    } noteMarquee;
    void cancelNoteMarquee();
    double pianoLeft=0,pianoSpan=0;
    std::string pianoClip;
    void updatePianoViewport(const Clip& clip);
    void zoomPiano(int direction,float anchor);
    double pianoTime(float x) const;
    Rect pianoRect(const Note& note,double length) const;
    bool selectedClip(int r,int j) const {return clipSelection.contains({r,j});}
    bool selectedNote(int j) const {return noteSelection.contains(j);}
    float velocityHeight=0, velocityVisible=0, maxVelocity=180;
    Rect dock{}, headers{};
    bool evenHeights=false,fitWidth=false;
    int heightReturn=0;
    double previousLeft=0,previousSpan=0;
    float layoutBase=0;
    struct LaneSize {std::string id; float height,base,minimum;};
    std::vector<LaneSize> detailSizes;
    float laneWeight(const std::string& id) const;
    void resizeLane(const Target& grip,float height,bool reset);
    void resetHeights();
    float currentRowHeight=0, minPanel=158, maxPanel=500, maxBrowser=540, maxHeader=420;
    bool noteFocus=false, revealTrack=true;
    int centerPitch=64;
    bool foldDrums=true,drumRows=false;
    DrumMap padNotes=gmMap;
    int drumRow(int key) const;
    float editorX=-1,editorY=-1;
    std::vector<Target> editorTargets;
    int editorRow();
    int editorSlot();
    void closeEditor();
    std::map<std::string,int> pages;
    std::map<int,int> slots;
    std::map<int,int> queuedSlots;
    Engine::LaunchGrid launchGrid=Engine::LaunchGrid::Now;
    int queuedScene=-1;
    void pollLaunches();
    int scenePage=0;
    void sessionCommand(Action action,int i,int j);
    double left = 0, span = 128, noteLength = .5;
    float mx = -1, my = -1;
    Rect timeline{}, keys{}, library{};
    int rowsVisible = 8, channelsVisible = 8, libraryCount = 0;
    std::string status, folder;
    struct HeaderPopup {
        Action kind=Action::None;
        float x=0,y=0;
        int row=-1,page=0,item=-1;
        bool open() const {return kind!=Action::None;}
    } headerPopup;
    struct DeviceClipboard {
        DeviceState device;
        std::vector<Lane> automation;
        std::map<std::string,std::vector<Lane>> clips;
        std::string track;
    } deviceClipboard;
    void deviceCommand(Action,int,int);
    void duplicateTrack(int);
    void deleteTakes(int,int);
    bool headerPress(const Target&,float,float,bool);
    void headerCommand(Action,int,int);
    int insertAfter(int anchor);
    bool canArrangeClick(float x,float y) const;
    bool contextClick(const Target&,float,float) const;
    bool editingPan=false;
    bool setPanText(int r,std::string value);
    bool edgeFree=false,edgeOverlap=false;
    void dragEdge(double delta);
    bool fileMenu=false;
    std::string recentFile,requestedProject;
    std::vector<std::string> recents;
    void loadRecents(const std::string& path);
    bool rememberProject(const std::string& path);
    bool saveRecents() const;
    void splitOutputs(int trackIndex,int deviceIndex);
    bool dirty = false;
    uint64_t documentGeneration=0,editRevision=0;
    bool draftNow=false;
    std::string recoveryInfo="Autosave after edits", interruptedDraft;
    void markEdited() {
        if(!dirty || recoveryInfo=="Recovery copy saved") recoveryInfo="Autosave pending";
        dirty=true;
        ++editRevision;
    }
    void markClean() {dirty=false;draftNow=false;++documentGeneration;recoveryInfo="No unsaved changes";}
    bool renaming = false;
    std::string renameText;
    Action request = Action::None;
    std::vector<Target> targets;
    Target drag;
    bool takesOpen=false;
    int takeFirst=0,takeVisible=1;
    Rect takeArea{};
    double swipeStart=0,swipeEnd=0;
    bool swipeFree=false;
    enum class RulerMode { Waiting, Loop, Zoom, Pan } rulerMode=RulerMode::Waiting;
    double rulerLeft=0,rulerSpan=0;
    void cancelTakeGesture();
    std::deque<Project> past, future;
    Track* track(int i);
    static bool noteLane(const Track& t);
    Clip* selected();
    struct Voice {
        MediaPtr media;
        std::string clipId;
        InputSource source=InputSource::Stereo;
        std::shared_ptr<const VocalLayer> raw;
        std::shared_ptr<std::atomic<bool>> cancel;
        std::future<std::shared_ptr<const VocalLayer>> job;
        double left=0,span=1;
        float preview=0,step=14,blendPreview=0;
        int index=-1;
        bool active=false,fine=false;
        Rect grid;
        ~Voice(){if(cancel)cancel->store(true);}
    } voice;
    const VocalLayer* voiceNotes();
    void openVoice();
    void voiceCommand(Action a,int i=-1);
    void voiceCommit(float cents,float steady,float blend=-1);
    void voiceZoom(double factor,float anchor);
    void voicePan(int dir);
    double voiceStart() const;
    double voiceEnd() const;
    void select(int i, int j = -1);
    void navigate(View v);
    double step() const;
    int pianoGrid=0;
    double pianoStep() const {
        constexpr double steps[]={.25,.125,1./6,1./3,.5,1.};
        return steps[pianoGrid];
    }
    double end() const;
    double snap(double q) const;
    void fit();
    std::deque<std::pair<double,double>> zoomHistory;
    void frameTimeline(Action action);
    void zoom(double factor, float anchor);
    Target hit(float x, float y) const;
    void press(float x, float y, bool twice = false, bool right = false, bool copy = false, bool shift = false);
    void move(float x, float y);
    void release();
    void wheel(float delta, bool ctrl, bool shift);
    void run(Action action, int i = -1, int j = -1, int k = -1);
    std::vector<std::string> missingWavs;
    bool file(Action action, std::string path,const std::string& alternateAudio={});
    struct EditClipboard {
        struct Item {int offset;Clip clip;std::string track;};
        std::vector<Item> clips;
        std::vector<Note> notes;
    } clipboard;
    void clipboardEdit(Action action,bool notes);
    void reset(Project project);
    void refresh(bool rackOnly=false);
    void checkpoint();
    void stop();
private:
    struct External {
        AutomationTake take;
        int row=-1,clip=-1;
        bool recording=false,discrete=false,plugin=false;
        double last=0;
    };
    std::map<std::string,External> gestures;
    std::set<std::string> pluginHeld;
    void endControl(const std::string& id);
    void externalControl(const std::string& id,float normal,bool plugin);
    void learnControl(const std::string& id,bool remove);
    void midiCommand(Action a,int i);
    AutomationTake automationTake;
    std::set<std::string> touchDiscrete;
    int writeRow=-1,writeClip=-1;
    double lastTouchQ=0;
    bool beginWrite(const Target& target);
    void touchControl(const std::string& id,float value,float previous,bool discrete);
    void finishWrite();
    void changeMixer(int r,bool pan,float value);
    float startX = 0, startY = 0, base = 0;
    struct OverviewDrag {
        double left=0,span=0,range=0;
        bool moved=false,snapBar=false;
    } overviewDrag;
    float envelopeBase=0;
    bool changed = false;
    bool copyDrag = false;
    Clip original;
    Note oldNote;
    void history(bool redo);
    void addTrack(bool midi, std::shared_ptr<Media> media = {}, std::string name = {}, bool drums=false, const DeviceState* patch=nullptr,int after=-2);
    void splitAt(double q);
    int splitOne(int r,int index,double q);
    void selectHeader(int r,bool toggle,bool range);
    void linkTracks(bool unlink);
    void pruneLinks();
    std::string headerAnchor;
    std::map<int,std::string> recordingPasses;
    bool linkedComp(int lane,double from,double to);
    void matchEdges(Action a,bool restore=false);
    Clip takeSlice(const Clip& source,double from,double to);
    int promoteTake(Track& t,int lane,double from,double to);
    int stackRecording(Track& t);
    void takeCommand(Action a,int i,int j);
    void beginTakeGesture(const Target& h,bool free);
    void updateSwipe();
    void finishTakeGesture(bool commit);
    bool listenStarted=false;
    double listenCursor=0;
    void toggleClip(int r,int index);
    void editSelection(Action action,bool notes);
    void applyCrossfade();
    void syncCrossfades(bool autoLink);
    void beginNoteDrag();
    void updateNoteMarquee();
    void finishNoteMarquee();
    void moveNotes(float dx,float dy);
    void finishMarquee();
    bool commitClipMove();
    double dragLeft=0;
    std::map<int,Note> noteOrigins;
    int collapseTo=-1;
};
} // namespace ghovlz
