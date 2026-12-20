#pragma once

#include "model/DevicePlacement.h"
#include "core/Types.h"
#include "engine/ScopeFeed.h"
#include "engine/TabMonitor.h"

#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ghovlz {

class PluginHost;

// Wall time as a percentage of one full hardware callback's duration.
// load is a 350 ms exponential average. peak and late (budget overruns,
// not driver xruns) are held until reset. lastMs is unsmoothed.
struct PerformanceStats {
    float load=0,peak=0,lastMs=0,budgetMs=0;
    uint64_t late=0,callbacks=0,bufferBytes=0;
};

struct ExportOptions {
    bool audition=false; // Keep the current solos. Both modes respect mutes.
    bool loopRange=false;
    double tailSeconds=.25;
};

struct ExportReport {
    int frames=0;
    float peak=0; // Maximum sample magnitude before 24-bit clipping.
    bool silent() const {return peak<.5f/8388607.f;}
};

class Engine {
public:
    Engine();
    ~Engine();

    void setPluginHost(std::shared_ptr<PluginHost> host);
    void prepare(double sampleRate, int block);
    void release();
    void setProject(std::shared_ptr<Project> project);
    // For chain insertion, removal and reordering only. Surviving device IDs
    // retain the same processing state, parameters and open plug-in views.
    void publishRack();
    // Clip boundaries and clip automation travel together. No graph replacement.
    void publishClipEdges(const std::vector<int>& rows);
    // Build a temporary playback graph for an audition, or restore the
    // arrangement and release any notes belonging to the previous comp.
    void publishComp(const Track& track,const Clip* audition=nullptr);
    void snapshotDevice(DeviceState& state);
    std::shared_ptr<Project> project() const;

    void process(float* interleavedOut, const float* interleavedIn, int frames);
    void pushMidi(int sampleOffset, uint8_t status, uint8_t data1, uint8_t data2);
    void pushScreenKey(int pitch,bool down,int velocity=100);
    // Monitor-only stereo preview. Ownership stays on the UI thread.
    bool playPreview(std::shared_ptr<const Media> audio);
    void stopPreview() { preview_.store(nullptr); }
    float previewProgress() const; // -1 when stopped
    void setPreviewGain(float linear);
    float previewGain() const { return previewGain_.load(std::memory_order_relaxed); }

    // UI thread. An isolated copy of the guitar track's instrument processor.
    std::shared_ptr<Device> tabAmp(const Track&,std::string& error);
    TabMonitor tabMonitor;
    void play();
    void playSelection(double from,double end);
    void stop();
    void setRecording(bool recording,int countInBars=0);
    struct TakePreview {
        static constexpr int bucket=128;
        struct Peak {float left=0,right=0,sum=0;};
        struct Key {double start,end;int pitch,velocity;bool held;};
        double startQ=0,audioStartQ=0,lengthQ=0,bucketQ=0;
        double audioLengthQ=0; // Compensated audio may trail the MIDI cursor.
        std::vector<Peak> audio;
        std::vector<Key> notes;
    };
    // UI only, valid until the next refresh or take finalization.
    const TakePreview* takePreview();
    bool waitingForPunch() const; // Playing up to the first captured sample.
    bool finishingPunch() const; // Waiting for the final delayed input samples.
    int countInBeats() const; // Remaining lead-in beats for the transport.
    // Driver-reported round trip at the current sample rate, latched per take.
    // Zero disables both hardware and backing-path recording compensation.
    void setRecordingLatencyFrames(int frames);
    void setLowLatencyMonitoring(bool enabled) {lowLatencyMonitoring_.store(enabled);}
    static constexpr int maxTakeSeconds = 10*60;
    // The same stereo buffer feeds every armed audio track. At rates above
    // 48 kHz keep memory bounded by reducing time instead of resampling.
    static constexpr int maxAudioTakeFrames = 48000*maxTakeSeconds;
    int recordingLimitSeconds() const;
    // UI/diagnostic access only. Absolute sample-frame frontier of prepared pages.
    int preparedRecordingFrames() const;
    // Audio callback requests a stop. The UI calls stop() to commit clips.
    bool recordingStopPending() const;
    double recordingSeconds() const;
    int lastTakeCount() const { return lastTakeCount_; }
    std::string takeStatus() const { return takeStatus_; }
    void seek(double quarters);
    bool playing() const { return playing_.load(); }
    bool recording() const { return recording_.load(); }
    double playhead() const { return playhead_.load(); }
    PerformanceStats performance(const std::string& trackId={}) const;
    void resetPerformance();
    uint32_t scopeSource(const std::string& id) const;
    ScopeFeed scopeFeed;
    float cpuLoad() const { return performance().load*.01f; }
    float meter(const std::string& trackId) const;
    float stripValue(const Track& track,bool pan) const;
    float holdMeter(const std::string& trackId) const;
    bool clipLamp(const std::string& trackId) const;
    struct StripMeter {
        float left=0,right=0,peak=0;
        // 0 manual, 1 track automation, 2 clip automation.
        int gainOwner=0,panOwner=0;
        float inputPeak=0;
    };
    StripMeter stripMeter(const std::string& trackId) const;
    void resetStripPeak(const std::string& trackId);

    void setVolumeDb(const std::string& track, float db);
    void setPan(const std::string& track, float pan);
    void setMute(const std::string& track, bool v);
    void setSolo(const std::string& track, bool v);
    void setArm(const std::string& track, bool v);
    void setSend(const std::string& track, const std::string& target, float db, bool pre);
    // Control thread only. Validate before editing the model or creating an undo point.
    bool canPlace(TrackType track,const DeviceState& state,std::string& error);
    std::string inactiveReason(const std::string& id);
    size_t inactiveCount();
    bool addDevice(const std::string& track, const std::string& type);
    bool addPlugin(const std::string& track, const std::string& path, std::string& error, const std::string& catalogName={}, int slot=-1, const DeviceState* preset=nullptr);
    void setBypass(const std::string& deviceId, bool bypass);
    void setDeviceParam(const std::string& deviceId, const std::string& param, float value);
    Device* device(const std::string& id);

    // UI thread only. Envelope edits retain the running graph. Touch values
    // are in native parameter units and do not change saved controls.
    void publishAutomation(bool releaseTouches=true);
    void touchAutomation(const std::string& laneId, float value);
    void endAutomationTouch(const std::string& laneId={});
    void silenceMidi();

    enum class LaunchGrid { Now, Beat, Bar, Eighth, Sixteenth };
    void launchScene(int scene,LaunchGrid grid=LaunchGrid::Now);
    void returnToArrangement();
    void launchSlot(const std::string& track, int scene,LaunchGrid grid=LaunchGrid::Now);
    int activeSlot(const std::string& track);
    int queuedSlot(const std::string& track);
    void cancelLaunches(const std::string& track={});
    Project portableSnapshot();
    bool saveProject(const std::string& folder);
    bool loadProject(const std::string& folder);
    bool renderToWav(const std::string& path);
    bool renderToWav(const std::string& path,const ExportOptions& options,ExportReport& report);
    // Create and destroy the private plug-in graph on the UI thread.
    std::unique_ptr<Engine> analysisRenderer(const Clip* only);
    int renderBlockSize() const {return block_;}
    double exportRate() const {return sampleRate_;}

    struct Graph;
    struct DelayLineState {
        int cap = 0;
        int w = 0;
        int delay = -1;
        std::vector<float> data[2];
    };
private:
    struct RecSlot;
    enum class TakeStop { None, Limit, NoInput, MidiOverflow, NoTracks, RateChange, BufferUnderrun, PunchOut };
    int captureInput(RecSlot& take,const float* input,int frames,double spq,int skip);
    int captureWindow(RecSlot& take,Graph& graph,const float* input,int frames,double spq,int lead,int& first);
    void publish(bool rackOnly=false, bool newProject=false,const Track* changed=nullptr,const Clip* audition=nullptr);
    void capturePluginStates(Project& destination);
    void capturePluginState(Device& live,DeviceState& state);
    void processBlock(Graph* graph, float* out, const float* in, int frames, double spq,
                      int64_t leadPosition,bool replacing,bool punchEdge);
    void finalizeTakes();
    std::shared_ptr<Device> makeLive(const DeviceState& state,TrackType track);

    Graph* acquire() const;
    void releaseGraph() const;

    std::shared_ptr<Project> project_;
    mutable std::atomic<Graph*> published_ {nullptr};
    mutable std::atomic<int> readers_ {0};
    std::vector<std::unique_ptr<Graph>> owned_;
    std::shared_ptr<PluginHost> plugins_;
    double sampleRate_ = 48000;
    int block_ = 512;
    std::atomic<bool> playing_ {false};
    std::atomic<bool> recording_ {false};
    std::atomic<int> recordingLatencyFrames_ {0};
    std::atomic<bool> lowLatencyMonitoring_ {false};
    std::atomic<bool> capturingState_{false}, processing_{false};
    std::atomic<double> playhead_ {0}, selectionEnd_{-1};
    std::atomic<uint32_t> launchSerial_ {0};
    double launchClock_=0; // Audio thread only. Continues through transport wraps.
    std::atomic<uint64_t> performanceEpoch_{0};
    size_t mixCapacity_=0; // Snapshot on prepare, never inspect a live audio buffer from the UI.
    bool offline_ = false;
    struct Preview {
        std::shared_ptr<const Media> audio;
        std::atomic<size_t> frame{0};
    };
    std::atomic<Preview*> preview_{nullptr};
    std::atomic<Preview*> previewReading_{nullptr};
    std::atomic<float> previewGain_{1.f};
    std::vector<std::unique_ptr<Preview>> previewStorage_;
    // Audio thread only. A short transition needs no access to a retired clip.
    struct PreviewRamp {
        float last[2]{}, from[2]{}, gain=1;
        int remaining=0;
        bool sounding=false;
    } previewRamp_;
    void mixPreview(float* output,int frames);

    struct LiveMidi {
        int offset = 0;
        uint8_t status = 0;
        uint8_t d1 = 0;
        uint8_t d2 = 0;
        bool screen=false;
    };
    AudioBuffer mix_;
    MidiBuffer silentMidi_;
    LiveMidi midiRing_[256] {};
    // MIDI port and screen keys have separate single-producer queues.
    LiveMidi screenRing_[64] {};
    std::atomic<int> screenW_{0},screenR_{0};
    LiveMidi midiBatch_[320] {};
    int midiCount_=0, midiBegin_=0, midiEnd_=0, midiBase_=0;
    std::atomic<bool> midiOverflow_ {false};
    std::atomic<int> midiW_ {0};
    std::atomic<int> midiR_ {0};
    std::map<std::string, DelayLineState> delays_;
    std::unique_ptr<RecSlot> take_;
    std::atomic<RecSlot*> activeTake_ {nullptr};
    std::atomic<TakeStop> takeStop_ {TakeStop::None};
    std::string takeStatus_;
    int lastTakeCount_ = 0;
};

} // namespace ghovlz
