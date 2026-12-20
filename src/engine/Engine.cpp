#include "model/LoadProgress.h"
#include "model/Portable.h"
#include "engine/Engine.h"
#include "engine/VocalPitch.h"
#include "audio/SignalGuard.h"
#include "dsp/ArcTables.h"
#include "core/RtGuard.h"
#include "dsp/Devices.h"
#include "dsp/LayerRack.h"
#include "host/PluginHost.h"
#include "host/LegacyPlugin.h"
#include "io/WavFile.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cctype>
#include <string_view>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <thread>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace ghovlz {
namespace {

struct LiveSend {
    std::string target;
    std::atomic<float> db {-100.f};
    std::atomic<bool> pre {false};
};

using Points = std::vector<AutoPoint>;

struct AutomationTime {
    double quarter;
    int scene;
    double local;
    bool playing;
    double offsetQ;
};

struct ActiveCurve {
    const Points& points;
    double start;
};

struct Envelope {
    struct Local {
        double start, end;
        int scene;
        Points points;
    };
    Points track;
    std::vector<Local> clips;

    void add(const Lane& lane,const Clip* clip,int scene) {
        Points points=lane.points;
        std::erase_if(points,[](const AutoPoint& p){
            return !std::isfinite(p.quarter) || !std::isfinite(p.value) || !std::isfinite(p.curve);
        });
        if (points.empty()) return;
        std::stable_sort(points.begin(),points.end(),[](const auto& a,const auto& b){return a.quarter<b.quarter;});
        if (!clip) track=std::move(points);
        else clips.push_back({clip->startQ,clip->startQ+clip->lengthQ,scene,std::move(points)});
    }

    ActiveCurve select(const AutomationTime& time) const {
        if (!time.playing) return {empty,0};
        const double q=time.quarter-time.offsetQ;
        const Local* current=nullptr;
        for (const auto& clip:clips) {
            if (clip.scene!=time.scene) continue;
            if (time.scene>=0) {
                if (time.local<0) break;
                return {clip.points,time.local};
            }
            if (q>=clip.start && q<clip.end &&
                (!current || clip.start>=current->start)) current=&clip;
        }
        if (current) return {current->points,q-current->start};
        return {track,time.quarter};
    }
    inline static const Points empty{};
};

struct AutomationTarget {
    PlaybackValue* destination = nullptr;
    float lo=0, hi=1;
    int steps=0;
    float constrain(float value) const {
        value=std::clamp(value,lo,hi);
        if (steps>0 && hi>lo) {
            const float step=(hi-lo)/steps;
            value=std::clamp(lo+step*std::round((value-lo)/step),lo,hi);
        }
        return value;
    }
};

struct DeviceLane {
    AutomationTarget target;
    Envelope envelope;
};

struct ClipEdit {
    std::vector<Clip> clips;
    uint64_t revision=0;
    bool midi=false;
};
struct StripAutomation {
    std::shared_ptr<const ClipEdit> edits;
    Envelope gainLane,panLane;
    std::vector<DeviceLane> deviceLanes;
    std::vector<bool> activeSlots;
};

struct AutomationSnapshot {
    double loopEnd=0;
    std::vector<StripAutomation> strips;
    std::vector<double> clipEdges;
};

// One UI producer and one audio callback. The middle slot is exchanged
// atomically. Only the UI constructs/reclaims vectors. Multiple edits before
// a callback replace the pending edit without touching the active slot.
struct AutomationExchange {
    static constexpr int ready=4;
    AutomationSnapshot slots[3];
    int front=0, back=2;
    std::atomic<int> middle{1};
    void publish() {
        back=middle.exchange(back|ready,std::memory_order_acq_rel)&~ready;
    }
    void receive() {
        if (!(middle.load(std::memory_order_acquire)&ready)) return;
        for (const auto& strip:slots[front].strips)
            for (const auto& lane:strip.deviceLanes)
                lane.target.destination->write(PlaybackValue::inactive);
        front=middle.exchange(front,std::memory_order_acq_rel)&~ready;
    }
    const AutomationSnapshot& current() const { return slots[front]; }
};

// The high word is a publication serial. All tracks in one scene get the
// same serial before the UI thread commits it. The low word stores the slot
// and uses two high bits to encode the four non-immediate launch grids.
struct LaunchCue {
    std::atomic<uint64_t> requested{0};
    std::atomic<int> active{-1};
    std::atomic<double> origin{0};
    uint64_t scheduled=0; // Audio thread only.
    double target=0;
    static int index(uint64_t request) {return request?int(request&0x3fffffffu):-1;}
    static uint64_t token(uint32_t serial,int slot,Engine::LaunchGrid grid) {
        return (uint64_t(serial)<<32) | uint32_t(slot) | (grid==Engine::LaunchGrid::Bar?0x80000000u:grid==Engine::LaunchGrid::Eighth?0x40000000u:grid==Engine::LaunchGrid::Sixteenth?0xc0000000u:0u);
    }
};
using Clock = std::chrono::steady_clock;

// One audio writer, any number of UI readers. Only readers retry if a
// callback publishes mid-snapshot. The callback never waits for a reader,
// even when the UI resets the peak while a long block is still rendering.
struct PerformanceMeter {
    std::atomic<uint64_t> sequence{0},epoch{0},late{0};
    std::atomic<float> load{0},peak{0},lastMs{0},budgetMs{0};

    void record(Clock::duration spent,float budget,float weight,uint64_t generation) {
        constexpr auto relaxed=std::memory_order_relaxed;
        const auto version=sequence.load(relaxed);
        const float ms=std::chrono::duration<float,std::milli>(spent).count();
        const float raw=ms*100.f/budget;
        const float prior=load.load(relaxed);
        const bool reset=epoch.load(relaxed)!=generation;
        sequence.store(version+1,relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        load.store(version?prior+weight*(raw-prior):raw,relaxed);
        peak.store(std::max(raw,reset?0.f:peak.load(relaxed)),relaxed);
        lastMs.store(ms,relaxed);
        budgetMs.store(budget,relaxed);
        late.store((reset?0:late.load(relaxed))+(ms>budget),relaxed);
        epoch.store(generation,relaxed);
        sequence.store(version+2,std::memory_order_release);
    }

    PerformanceStats read(uint64_t generation,uint64_t bytes) const {
        constexpr auto relaxed=std::memory_order_relaxed;
        for(;;) {
            const auto version=sequence.load(std::memory_order_acquire);
            if(version&1) continue;
            const bool reset=epoch.load(relaxed)!=generation;
            PerformanceStats result{load.load(relaxed),reset?0.f:peak.load(relaxed),
                lastMs.load(relaxed),budgetMs.load(relaxed),reset?0:late.load(relaxed),version/2,bytes};
            std::atomic_thread_fence(std::memory_order_acquire);
            if(sequence.load(relaxed)==version) return result;
        }
    }
};

struct Node {
    std::string id;
    TrackType type = TrackType::Audio;
    std::string output;
    std::atomic<float> volumeDb {0.f};
    std::atomic<float> pan {0.f};
    std::atomic<bool> mute {false};
    std::atomic<bool> solo {false};
    std::atomic<bool> arm {false};
    // Resolved once at graph publication. An instrument feeds only Audio leaves.
    Node* producer=nullptr;
    // Older projects can explicitly route bus zero to a separate strip. Keep
    // this per insert so another instrument on the same track is unaffected.
    std::vector<uint8_t> separateMain;
    bool mainOnReturn(size_t index) const {
        return index<separateMain.size() && separateMain[index];
    }
    bool followsProducer() const {
        return producer && producer->mainOnReturn(tapIndex);
    }
    size_t tapIndex=0;
    int tapBus=0;
    bool routedInput=false,stageOutputs=false;
    int midiChannel=0;
    InputSource inputSource=InputSource::Stereo;
    Monitoring monitoring=Monitoring::Auto;
    double offsetQ=0;
    std::atomic<bool> releaseNotes{false};
    bool monitoringInput() const {
        return type==TrackType::Audio && !routedInput && (monitoring==Monitoring::In ||
            (monitoring==Monitoring::Auto && arm.load()));
    }
    std::vector<std::unique_ptr<LiveSend>> sends;
    std::vector<std::shared_ptr<Device>> devices;
    std::vector<std::string> rackLayouts,pluginPaths;
    std::vector<int> deviceLatencies;
    std::vector<size_t> deviceBytes;
    std::atomic<uint64_t> bufferBytes{0};
    std::shared_ptr<PerformanceMeter> timing;
    Clock::duration spent{}; // Audio thread, accumulated across callback splits.
    size_t stripIndex=0;
    uint32_t scopeId=0;
    const Device* scopeInstrument=nullptr;
    PlaybackValue gainTouch,panTouch;
    AutomationTime automationTime{};
    std::vector<Clip> clips;
    // UI owns publication. Only the callback reads the front snapshot and
    // changes the ramp history. Nothing is allocated or released in render.
    std::shared_ptr<const ClipEdit> stagedEdges;
    uint64_t heardEdit=0,lastSource=0;
    float edgeTail[2]{},edgeCorrection[2]{};
    int edgeRamp=0;
    bool hasTail=false;
    std::array<bool,128> arrangementHeld{};
    std::vector<std::optional<Clip>> slots;
    std::shared_ptr<LaunchCue> cue=std::make_shared<LaunchCue>();
    std::atomic<float> meter {0.f};
    std::atomic<float> meterL{0},meterR{0},heldPeak{0};
    std::atomic<float> inputPeak{0};
    std::atomic<int> gainOwner{0},panOwner{0};
    std::atomic<float> hold {0.f};
    std::atomic<uint8_t> clipLamp {0};
    int chainLatency = 0;
    bool hasLayers=false;
    bool hasArc = false;
    AudioBuffer work;
    AudioBuffer shaped;
    MidiBuffer midiIn;
    Engine::DelayLineState* delay = nullptr;
};

// Round once to the device clock. This keeps envelopes, notes, sample reads,
// Session and the end of an export on the same frame at fractional ms values.
double sampleOffsetQ(const Track& t,double bpm,double rate) {
    if (!(rate>0)) return t.playbackOffsetQ(bpm);
    return std::round(t.boundedOffsetMs()*rate/1000.)*bpm/(60.*rate);
}

double slotFrames(const Node& n,double q,double spq) {
    return std::round((std::max(0.,q-n.cue->origin.load())-n.offsetQ)*spq);
}

void startSlot(Node& n,int slot,double origin) {
    n.cue->origin.store(origin);
    n.cue->active.store(slot);
    for(auto& d:n.devices) d->allNotesOff();
}

struct EngineGraph {
    // Keep rejected state in the project for round-trip and recovery. It has
    // no processor, automation targets or MIDI delivery in the live graph.
    std::map<std::string,std::string> inactive;
    std::shared_ptr<PerformanceMeter> timing;
    std::atomic<uint64_t> bufferBytes{0};
    double bpm = 120;
    int numerator = 4;
    int denominator = 4;
    bool loop = false;
    double loopStart = 0;
    double loopEnd = 16;
    bool metronome = false;
    float metronomeLevel = 0.3f;
    std::map<std::string, MediaPtr> media;
    std::vector<std::unique_ptr<Node>> nodes;
    struct Insert { Device* device; std::string path; };
    std::vector<Insert> inserts;
    AutomationExchange automation;
    std::map<std::string,PlaybackValue*> touches; // UI thread only

    // Called while building a fresh graph or while the driver is stopped.
    // Count allocated capacities, not the span of the most recent split.
    void measureBuffers(size_t mixCapacity) {
        uint64_t total=mixCapacity*sizeof(float);
        for(auto& n:nodes) {
            uint64_t bytes=(n->work.data.capacity()+n->shaped.data.capacity())*sizeof(float);
            if(n->delay) for(const auto& channel:n->delay->data) bytes+=channel.capacity()*sizeof(float);
            for(auto size:n->deviceBytes) bytes+=size;
            n->bufferBytes.store(bytes,std::memory_order_relaxed);
            total+=bytes;
        }
        bufferBytes.store(total,std::memory_order_relaxed);
    }

    void releaseTouches() {
        for (const auto& [_,held]:touches) held->setTouch(PlaybackValue::inactive);
        touches.clear();
    }

    Node* find(const std::string& id) {
        for (auto& n : nodes)
            if (n->id == id)
                return n.get();
        return nullptr;
    }
};

void rememberPeak(Node* n, const AudioBuffer& signal) {
    const auto* l=signal.ch(0);
    const auto* r=signal.ch(1);
    float left=0,right=0;
    for(int i=0;i<signal.frames;++i) {
        left=std::max(left,std::abs(l[i]));
        right=std::max(right,std::abs(r[i]));
    }
    n->meterL.store(std::max(left,n->meterL.load()*.92f));
    n->meterR.store(std::max(right,n->meterR.load()*.92f));
    const float pk=std::max(left,right);
    if(pk>n->heldPeak.load()) n->heldPeak.store(pk);
    n->meter.store(std::max(pk, n->meter.load() * 0.92f));
    n->hold.store(std::max(pk, n->hold.load() * 0.998f));
    if (pk >= 0.98f)
        n->clipLamp.store(1);
}
void fitBuffer(AudioBuffer& b, int frames) {
    if (b.channels != 2 || b.frames != frames || b.data.size() < static_cast<size_t>(frames) * 2)
        b.resize(2, frames);
    else
        b.clear();
}

// Use the same half-open sample interval for both edges. Truncating small
// negative offsets to zero would deliver an event twice at a block boundary.
void clipMidi(const Clip& clip,MidiBuffer& midi,double local,double spq,int frames,
              double cycleSamples=0,bool wrapped=false) {
    const double remaining=cycleSamples>0?cycleSamples-std::round(local*spq):0;
    for (const auto& note:clip.notes) {
        const double on=std::ceil((note.startQ-local)*spq-1e-8);
        double off=std::ceil((note.startQ+note.lengthQ-local)*spq-1e-8);
        // A slot restarts at local time zero. Deliver its final note-offs
        // before the next cycle's note-ons, including exact block boundaries.
        if (cycleSamples>0) off=std::min(off,remaining);
        if (on>=off) continue;
        if (wrapped && off==cycleSamples) off=0;
        const auto pitch=static_cast<uint8_t>(std::clamp(note.pitch,0,127));
        if (on>=0 && on<frames)
            midi.add(int(on),0x90,pitch,static_cast<uint8_t>(std::clamp(note.velocity,0.f,1.f)*127));
        if (off>=0 && off<frames) midi.add(int(off),0x80,pitch,0);
    }
}

// Envelope time follows the visible clip, independently of media offset or
// source looping. The last audible sample reaches zero at a faded right edge.
float clipGain(const Clip& clip, double elapsedQ, double sampleQ) {
    // The paired curves share the same time axis, so their squared gains
    // sum to one even when the overlap straddles a processing block.
    constexpr double halfPi = 1.5707963267948966;
    if (clip.fadeInQ > 0 && elapsedQ < clip.fadeInQ) {
        const double t = automationShape(float(std::max(0., elapsedQ / clip.fadeInQ)),clip.bendIn);
        return static_cast<float>(clip.powerIn ? std::sin(t * halfPi) : t);
    }
    if (clip.fadeOutQ > 0) {
        const double remaining = clip.lengthQ - elapsedQ;
        if (clip.powerOut) {
            if (remaining >= clip.fadeOutQ) return 1.f;
            return static_cast<float>(std::sin(automationShape(float(std::max(0., remaining / clip.fadeOutQ)),clip.bendOut) * halfPi));
        }
        return automationShape(float(std::clamp((remaining - sampleQ) / clip.fadeOutQ, 0., 1.)),clip.bendOut);
    }
    return 1.f;
}

void delayWriteAdd(Engine::DelayLineState& line, const AudioBuffer& src, AudioBuffer& dst, int delaySamples) {
    delaySamples = std::max(0, delaySamples);
    if (line.cap <= delaySamples) {
        line.cap = std::max(8, delaySamples + 8);
        for (auto& ch : line.data)
            ch.assign(line.cap, 0.f);
        line.w = 0;
    }
    if (line.delay != delaySamples) {
        line.delay = delaySamples;
        for (auto& ch : line.data)
            std::fill(ch.begin(), ch.end(), 0.f);
        line.w = 0;
    }
    const int n = std::min(src.frames, dst.frames);
    for (int i = 0; i < n; ++i) {
        for (int c = 0; c < 2; ++c) {
            const float in = c < src.channels ? src.ch(c)[i] : 0.f;
            float y = in;
            if (delaySamples > 0)
                y = line.data[c][(line.w - delaySamples + line.cap * 4) % line.cap];
            line.data[c][line.w] = in;
            if (c < dst.channels)
                dst.ch(c)[i] += y;
        }
        line.w = (line.w + 1) % line.cap;
    }
}

// Search once per audio block and advance through each breakpoint only once.
struct LaneReader {
    const std::vector<AutoPoint>& points;
    size_t next;
    LaneReader(const std::vector<AutoPoint>& lane,double start):points(lane),
        next(std::lower_bound(lane.begin(),lane.end(),start,[](const auto& point,double q){
            return point.quarter<q;
        })-lane.begin()) {}
    float value(double q,bool hold=false) {
        while(next<points.size() && points[next].quarter<=q) ++next;
        if(!next) return points.front().value;
        if(hold || next==points.size()) return points[next-1].value;
        const auto& a=points[next-1]; const auto& b=points[next];
        return a.value+(b.value-a.value)*automationShape(float((q-a.quarter)/(b.quarter-a.quarter)),
                                                        std::clamp(a.curve,-1.f,1.f));
    }
};

// All name resolution and curve construction happen on the UI thread.
AutomationTarget targetFor(Node& n,const std::string& id) {
    if (id=="track:"+n.id+":gain") return {&n.gainTouch,-100,12};
    if (id=="track:"+n.id+":pan") return {&n.panTouch,-1,1};
    if (!id.starts_with("device:")) return {};
    for (auto& d:n.devices) {
        const std::string prefix="device:"+d->id+":";
        if (!id.starts_with(prefix)) continue;
        const auto key=id.substr(prefix.size());
        if (key=="@input") return {&d->playbackInput,-36,18};
        if (key=="@output") return {&d->playbackOutput,-36,18};
        if (key=="@bypass") return {&d->playbackBypass,0,1,1};
        if (auto* p=d->find(key)) return {&p->playback,p->minV,p->maxV,p->steps()};
    }
    return {};
}

void bindLane(Node& n,StripAutomation& strip,const Lane& lane,const Clip* clip=nullptr,int scene=-1) {
    if (!lane.enabled || lane.points.empty()) return;
    auto target=targetFor(n,lane.id);
    if (!target.destination) return;
    if (target.destination==&n.gainTouch) return strip.gainLane.add(lane,clip,scene);
    if (target.destination==&n.panTouch) return strip.panLane.add(lane,clip,scene);
    for (auto& existing:strip.deviceLanes)
        if (existing.target.destination==target.destination) return existing.envelope.add(lane,clip,scene);
    strip.deviceLanes.push_back({target,{}});
    strip.deviceLanes.back().envelope.add(lane,clip,scene);
}

void prepareAutomation(EngineGraph& graph,const Project& project,const Track* preview=nullptr) {
    auto& exchange=graph.automation;
    auto& snapshot=exchange.slots[exchange.back];
    snapshot.loopEnd=project.loopEnd;
    snapshot.strips.clear();
    snapshot.strips.resize(graph.nodes.size());
    snapshot.clipEdges.clear();
    for (const auto& n:graph.nodes) {
        auto& strip=snapshot.strips[n->stripIndex];
        strip.edits=n->stagedEdges;
        for (const auto& lane:project.automation) bindLane(*n,strip,lane);
        const auto* track=project.findTrack(n->id);
        if (!track) continue;
        for (const auto& clip:track==preview?n->clips:track->clips) {
            if (clip.disabled || (clip.automation.empty() && clip.notes.empty()) || !(clip.lengthQ>0)) continue;
            snapshot.clipEdges.push_back(clip.startQ+n->offsetQ);
            snapshot.clipEdges.push_back(clip.startQ+clip.lengthQ+n->offsetQ);
            for (const auto& lane:clip.automation) bindLane(*n,strip,lane,&clip);
        }
        strip.activeSlots.resize(track->slots.size());
        for (int i=0;i<int(track->slots.size());++i) {
            const auto& slot=track->slots[i];
            if (!slot || slot->disabled || (slot->automation.empty() && slot->notes.empty())) continue;
            strip.activeSlots[i]=true;
            for (const auto& lane:slot->automation) bindLane(*n,strip,lane,&*slot,i);
        }
    }
    std::sort(snapshot.clipEdges.begin(),snapshot.clipEdges.end());
    exchange.publish();
}

void updateDevices(const StripAutomation& strip,const AutomationTime& time) {
    for (const auto& lane:strip.deviceLanes) {
        const auto curve=lane.envelope.select(time);
        float value=PlaybackValue::inactive;
        if (!curve.points.empty()) {
            LaneReader reader(curve.points,curve.start);
            value=lane.target.constrain(reader.value(curve.start,lane.target.steps>0));
        }
        lane.target.destination->write(value);
    }
}

void panGains(float pan, float& l, float& r) {
    const float angle = (pan + 1.f) * 0.78539816f;
    l = std::cos(angle);
    r = std::sin(angle);
}

} // namespace

struct Engine::Graph : EngineGraph {};

// All armed tracks currently share one stereo input and one MIDI source.
// Reserve once on the UI thread. A producer touches pages ahead of recording
// so neither allocation nor first-use zeroing happens on the audio thread.
struct Engine::RecSlot {
    struct Key { int start=0,end=-1,pitch=0,velocity=0,channel=16; };
    std::vector<std::pair<std::string,InputSource>> audioTargets;
    std::vector<std::string> midiTargets;
    std::vector<float> samples;
    std::vector<Key> notes;
    std::atomic<int> publishedNotes{0};
    TakePreview preview;
    int held[17][128] {}; // index + 1, or zero for idle keys
    int count=0, rate=0, limitSeconds=maxTakeSeconds;
    int latencyFrames=0;
    std::atomic<int> frames{0}, audioFrames{0};
    bool punchIn=false,punchOut=false;
    double inQ=0,outQ=0,windowFrames=0;
    std::atomic<bool> waiting{false},finishing{false};
    int latencyLeft=0;
    uint8_t preroll[17][128]{};
    bool punch() const {return punchIn || punchOut;}
    int64_t leadFrames=0;
    std::atomic<int64_t> leadLeft{0};
    double framesPerBeat=1;
    double startQ=0, spq=1;
    TakeStop reason=TakeStop::None;

    // Logical time and dry input run on different clocks during a punch.
    // Skip the latency prefix, then fill the matching tail with the transport
    // parked at OUT. Neither clock can write beyond the prepared frontier.
    void writeAudio(const float* input,int count) {
        const int skip=std::min(count,latencyLeft);
        latencyLeft-=skip;
        if(skip==count) return;
        const int pos=audioFrames.load(std::memory_order_relaxed);
        for(int i=skip;i<count;++i) for(int c=0;c<2;++c)
            destination[2*size_t(pos+i-skip)+c]=capturedFrameValue(input[2*size_t(i)+c]);
        audioFrames.store(pos+count-skip,std::memory_order_release);
    }
    void finishPunch(const float* input,int available) {
        finishing.store(true);
        if(destination && available && audioFrames.load()<frames.load()) {
            if(!input) {reason=TakeStop::NoInput;return;}
            writeAudio(input,std::min(available,latencyLeft+frames.load()-audioFrames.load()));
        }
        if(!destination || audioFrames.load()==frames.load()) reason=TakeStop::PunchOut;
    }
    int capacityFrames() const {return limitSeconds*rate;}
    // reserve() keeps this pointer valid while resize() constructs disjoint
    // chunks at the end. The callback never touches the vector's metadata.
    float* destination=nullptr;
    std::atomic<int> ready{0};
    std::atomic<bool> closing{false};
    std::thread worker;
    static constexpr int chunk=1024*1024; // 8 MiB of stereo float samples

    void prepareAudio() {
        limitSeconds=std::min(maxTakeSeconds,maxAudioTakeFrames/rate);
        for(;;) {
            try {
                samples.reserve(size_t(capacityFrames())*2);
                break;
            } catch(const std::bad_alloc&) {
                if(limitSeconds<=60) throw;
                limitSeconds=std::max(60,limitSeconds/2);
            }
        }
        const int first=std::min(capacityFrames(),chunk);
        samples.resize(size_t(first)*2);
        destination=samples.data();
        ready.store(first);
        if(first==capacityFrames()) return;
        worker=std::thread([this,first] {
            int filled=first;
            while(filled<capacityFrames() && !closing.load()) {
                if(frames.load()+chunk/2<filled) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    continue;
                }
                filled=std::min(filled+chunk,capacityFrames());
                samples.resize(size_t(filled)*2);
                ready.store(filled,std::memory_order_release);
            }
        });
    }
    void finishAudio() {
        closing.store(true);
        if(worker.joinable()) worker.join();
    }
    ~RecSlot() {finishAudio();}
};

Engine::Engine() = default;
Engine::~Engine() {
    published_.store(nullptr, std::memory_order_release);
    while (readers_.load(std::memory_order_acquire) != 0) {
    }
    owned_.clear();
}

Engine::Graph* Engine::acquire() const {
    readers_.fetch_add(1, std::memory_order_acq_rel);
    return published_.load(std::memory_order_acquire);
}
void Engine::releaseGraph() const { readers_.fetch_sub(1, std::memory_order_release); }

void Engine::setPluginHost(std::shared_ptr<PluginHost> host) { plugins_ = std::move(host); }

void Engine::prepare(double sampleRate, int block) {
    tabMonitor.stop();
    stopPreview();
    previewRamp_={};
    const bool rateChanged=sampleRate!=sampleRate_;
    sampleRate_ = sampleRate;
    block_ = block;
#if defined(__SSE__)
    _mm_setcsr(_mm_getcsr() | 0x8040);
#endif
    fitBuffer(mix_,block_);
    mixCapacity_=mix_.data.capacity();
    Graph* g = acquire();
    if (g) {
        bool movedEdges=false;
        for (auto& n : g->nodes) {
            // Device reopens can increase the callback block size without
            // publishing another graph. Grow these before audio resumes.
            fitBuffer(n->work,block_);
            fitBuffer(n->shaped,block_);
            if (rateChanged && project_) {
                if (const auto* t=project_->findTrack(n->id)) {
                    const double shift=sampleOffsetQ(*t,g->bpm,sampleRate_);
                    movedEdges|=n->offsetQ!=shift;
                    n->offsetQ=shift;
                }
            }
            n->chainLatency=0;
            for (size_t i=0;i<n->devices.size();++i) {
                auto& d=n->devices[i];
                d->prepare(sampleRate_,block_);
                n->deviceBytes[i]=d->workingBytes();
                n->deviceLatencies[i]=d->latency();
                n->chainLatency+=n->deviceLatencies[i];
            }
        }
        g->measureBuffers(mixCapacity_);
        if (movedEdges) prepareAutomation(*g,*project_);
    }
    releaseGraph();
}

void Engine::release() {}

std::shared_ptr<Device> Engine::makeLive(const DeviceState& state,TrackType track) {
    std::shared_ptr<Device> live;
    const bool external=state.type=="vst3" || state.type=="vst2";
    if (external && plugins_) {
        std::string err;
        live = plugins_->instantiate(state.pluginPath,err,!permitsInstruments(track));
    }
    if (isLayerRack(state.type) && !state.state.empty()) {
        RackLayout layout;
        std::string error;
        live=decodeRack(state.state,state.type=="instrumentrack",layout,error)
            ? makeLayerRack(state.type,layout,project_?project_->samplerDirectory:std::string{}) : createDevice("missing");
    }
    if(state.type=="sampler" && project_) {
        live=projectSampler(project_->samplerDirectory);
        if(state.state.starts_with(samplerMediaPrefix)){
            auto it=project_->media.find(state.state.substr(samplerMediaPrefix.size()));
            if(it!=project_->media.end() && it->second && it->second->channels>0){
                const auto& m=*it->second;
                live->loadSample(m.interleaved.data(),int(m.interleaved.size()/m.channels),m.channels);
            }
        }
    }
    if (!live)
        live = createDevice(external ? "missing" : state.type);
    if(state.type=="arc" && !state.state.empty() && !loadArcTables(*live,state.state)) live=createDevice("missing");
    live->id = state.id;
    if (!state.name.empty())
        live->name = state.name;
    if(external && live->type != "missing") live->type=state.type;
    live->bypass.store(state.bypass);
    live->inputTrim.store(state.inputTrim);
    live->outputTrim.store(state.outputTrim);
    if (external && !state.state.empty() && plugins_)
        plugins_->setState(*live, state.state);
    for (const auto& kv : state.params)
        live->set(kv.first, kv.second);
    live->prepare(sampleRate_, block_);
    return live;
}

void Engine::capturePluginStates(Project& destination) {
    auto* graph=published_.load(std::memory_order_acquire);
    if (!plugins_ || !graph || graph->inserts.empty()) return;
    for (auto& insert:graph->inserts) {
        auto& live=*insert.device;
        auto* state=destination.findDevice(live.id);
        if (!state || state->pluginPath!=insert.path || state->type!=live.type) continue;
        capturePluginState(live,*state);
    }
}

void Engine::capturePluginState(Device& live,DeviceState& state) {
    std::string encoded;
    {
        // Only the UI waits for a block to finish. Never run getState or
        // getChunk concurrently with the audio processor.
        capturingState_.store(true);
        struct Release {
            std::atomic<bool>& flag;
            ~Release() { flag.store(false); }
        } release{capturingState_};
        while (processing_.load()) std::this_thread::yield();
        encoded=plugins_->stateOf(live);
    }
    if(!encoded.empty()) state.state=std::move(encoded);
    // A chunk may contain the value of a playing automation lane.
    for(const auto& p:live.params) state.params[p.id]=p.target.load(std::memory_order_relaxed);
}

void Engine::snapshotDevice(DeviceState& state) {
    auto* live=device(state.id);
    if(!live || live->type=="missing") return;
    if(plugins_ && (live->type=="vst2" || live->type=="vst3")) capturePluginState(*live,state);
    else for(const auto& p:live->params) state.params[p.id]=p.target.load(std::memory_order_relaxed);
    state.inputTrim=live->inputTrim.load();
    state.outputTrim=live->outputTrim.load();
    state.bypass=live->bypass.load();
}

std::shared_ptr<Device> Engine::tabAmp(const Track& source,std::string& error) {
    error.clear();
    if(recording() || !plugins_ || !project_) {
        error="Track NAM unavailable. Select Clean DI Guitar for a dry guide.";
        return {};
    }
    for(auto& state:source.devices) {
        if(state.type!="vst3" || state.pluginPath.empty() || project_->findDevice(state.id)!=&state) continue;
        auto stem=std::filesystem::u8path(state.pluginPath).stem().string();
        std::string name;
        for(unsigned char c:stem) if(c!=' ' && c!='-' && c!='_') name+=char(std::tolower(c));
        if(name!="neuralampmodeler" && name!="neuralampmodeller") continue;
        auto* live=device(state.id);
        if(!live || live->type!="vst3" || live->effectivelyBypassed()){
            error="Enable Neural Amp Modeler on "+source.name+" to use its tone.";
            return {};
        }
        auto copy=state;
        snapshotDevice(copy);
        NamFiles original;
        if(!original.read(copy.state)) {
            error="Could not read the amp and cab in "+source.name+". Choose Clean DI Guitar to hear it dry.";
            return {};
        }
        auto exists=[](const std::string& path){
            std::error_code ec;
            return !path.empty() && std::filesystem::is_regular_file(std::filesystem::u8path(path),ec);
        };
        if(!exists(original.model) || !exists(original.ir)){
            error="Load both a NAM model and a cabinet IR on "+source.name+".";
            return {};
        }
        copy.id="tab-monitor-nam";
        if(!canPlace(TrackType::Audio,copy,error)) return {};
        auto clone=makeLive(copy,TrackType::Audio);
        NamFiles restored;
        if(!clone || clone->type!="vst3" || !restored.read(plugins_->stateOf(*clone)) ||
           original.model!=restored.model || original.ir!=restored.ir) {
            error="Could not restore the NAM amp and cab from "+source.name+".";
            return {};
        }
        return clone;
    }
    error="No active NAM VST3 on "+source.name+". Choose Clean DI Guitar for the dry sound.";
    return {};
}

void Engine::publishRack() { publish(true); }

void Engine::publishComp(const Track& track,const Clip* audition) {
    if(!recording()) publish(true,false,&track,audition);
}

void Engine::publish(bool rackOnly,bool newProject,const Track* changed,const Clip* audition) {
    if (!project_) {
        Graph* old = published_.exchange(nullptr, std::memory_order_acq_rel);
        while (readers_.load(std::memory_order_acquire) != 0) {
        }
        if (old)
            owned_.clear();
        return;
    }
    Graph* previous = published_.load(std::memory_order_acquire);
    auto g = std::make_unique<Graph>();
    g->timing=previous && !newProject?previous->timing:std::make_shared<PerformanceMeter>();
    g->bpm = project_->bpm;
    g->numerator = project_->numerator;
    g->denominator = project_->denominator;
    g->loop = project_->loop;
    g->loopStart = project_->loopStart;
    g->loopEnd = project_->loopEnd;
    g->metronome = project_->metronome;
    g->metronomeLevel = project_->metronomeLevel;
    g->media = project_->media;

    size_t loadingDevice=0,deviceCount=project_->master.devices.size();
    if(LoadProgress::callback)for(const auto& t:project_->tracks)deviceCount+=t.devices.size();
    auto addNode = [&](const Track& t) {
        auto n = std::make_unique<Node>();
        n->stripIndex=g->nodes.size();
        n->id = t.id;
        n->type = t.type;
        // Validate off the audio thread, including graphs supplied outside the UI.
        if(t.type!=TrackType::Master)
            n->output=!t.output.empty() && t.output!="master" && project_->canRoute(t,t.output)?t.output:"master";
        n->volumeDb.store(t.volumeDb);
        n->pan.store(t.pan);
        n->mute.store(t.mute);
        n->solo.store(t.solo);
        n->arm.store(t.arm);
        n->inputSource=t.inputSource;
        n->midiChannel=t.type==TrackType::Midi?t.midiChannel:0;
        n->monitoring=t.monitoring;
        n->offsetQ=sampleOffsetQ(t,g->bpm,sampleRate_);
        if(&t==changed || (changed && !audition && !changed->editLink.empty() && changed->editLink==t.editLink))
            n->releaseNotes.store(true);
        if(&t==changed && audition) {
            n->clips.push_back(*audition);
            n->monitoring=Monitoring::Off;
            n->arm.store(false);
        }
        else n->clips = t.clips;
        std::erase_if(n->clips,[](const Clip& c){return c.disabled;});
        n->slots = t.slots;
        for(auto& slot:n->slots) if(slot && slot->disabled) slot.reset();
        // Bake only visible notes into the playback copy. The project retains
        // full source lengths, and hidden events cost nothing in the callback.
        auto prepareClip=[](Clip& clip) {
            clip.normalizeFades();
            for (auto& note:clip.notes) note.lengthQ=clip.visibleLength(note);
            std::erase_if(clip.notes,[](const Note& note){return note.lengthQ<=0;});
            return clip.notes.size();
        };
        size_t maxNotes=0;
        for (auto& clip:n->clips) {
            maxNotes+=clip.notes.size(); // Retain room for notes exposed by untrim.
            prepareClip(clip);
        }
        for (auto& slot:n->slots) if (slot) maxNotes=std::max(maxNotes,prepareClip(*slot));
        for (const auto& s : t.sends) {
            const auto* ret=project_->findTrack(s.target);
            if(!ret || ret->type!=TrackType::Return || t.type==TrackType::Return || t.type==TrackType::Master) continue;
            auto ls = std::make_unique<LiveSend>();
            ls->target = s.target;
            ls->db.store(s.levelDb);
            ls->pre.store(s.pre);
            n->sends.push_back(std::move(ls));
        }
        // The new graph will run on the same single audio callback after the
        // handoff. Never prepare or query a surviving processor while it runs.
        auto* prior=(rackOnly && previous)?previous->find(t.id):nullptr;
        // An earlier note-off can disappear behind the playhead. Release
        // surviving instruments on the audio thread when the graph changes.
        if (prior && (prior->offsetQ!=n->offsetQ || prior->releaseNotes.load()))
            n->releaseNotes.store(true);
        std::map<std::string,size_t> existing;
        if(prior) for(size_t i=0;i<prior->devices.size();++i)
            existing.emplace(prior->devices[i]->id,i);
        int lat = 0;
        for (const auto& d : t.devices) {
            if(LoadProgress::callback)LoadProgress::report("Restoring devices",t.name+"   /   "+d.name,loadingDevice++,deviceCount);
            std::shared_ptr<Device> live;
            int latency=0;
            size_t bytes=0;
            if(auto match=existing.extract(d.id); !match.empty()) {
                const auto index=match.mapped();
                const auto& candidate=prior->devices[index];
                if(prior->type==t.type && candidate->type==d.type && prior->pluginPaths[index]==d.pluginPath &&
                   (!isLayerRack(d.type) || prior->rackLayouts[index]==d.state)) {
                    live=candidate;
                    latency=prior->deviceLatencies[index];
                    bytes=prior->deviceBytes[index];
                }
            }
            if(!live) {
                std::string reason;
                if(!canPlace(t.type,d,reason)) {
                    g->inactive.emplace(d.id,std::move(reason));
                    continue;
                }
                live=makeLive(d,t.type);
                latency=live->latency();
                bytes=live->workingBytes();
            }
            if (live->type=="vst2" || live->type=="vst3")
                g->inserts.push_back({live.get(),d.pluginPath});
            n->pluginPaths.push_back(d.pluginPath);
            n->rackLayouts.push_back(isLayerRack(d.type)?d.state:std::string{});
            n->hasLayers |= isLayerRack(live->type);
            if(isLayerRack(live->type)) setRackTempo(*live,g->bpm);
            if(d.type=="delay" || d.type=="arpeggiator") setEffectBpm(*live,g->bpm);
            n->hasArc |= d.type == "arc" || d.type=="instrumentrack";
            // Synth channels have no PCM at the head of the rack. A first
            // hosted instrument on MIDI may not advertise its category.
            if(t.type==TrackType::Midi && !n->scopeInstrument &&
               (d.type=="instrumentrack" || d.type=="arc" || d.type=="wavetable" || d.type=="beatbox" ||
                d.type=="sampler" || d.type=="drumrack" || d.type=="vst3" || d.type=="vst2"))
                n->scopeInstrument=live.get();
            lat += latency;
            n->deviceLatencies.push_back(latency);
            n->deviceBytes.push_back(bytes);
            n->devices.push_back(std::move(live));
        }
        n->chainLatency = lat;
        if (previous) {
            if (auto* old = previous->find(t.id)) {
                if(!newProject) {n->timing=old->timing;n->scopeId=old->scopeId;}
                n->meter.store(old->meter.load());
                n->meterL.store(old->meterL.load());
                n->meterR.store(old->meterR.load());
                n->heldPeak.store(old->heldPeak.load());
                n->hold.store(old->hold.load());
                n->clipLamp.store(old->clipLamp.load());
                // Keep the active phase and pending boundary together. A
                // launch may fire while the UI is building the new graph.
                auto same=[&](int j) {
                    return j<0 || (j<int(n->slots.size()) && n->slots[j] &&
                        j<int(old->slots.size()) && old->slots[j] && n->slots[j]->id==old->slots[j]->id);
                };
                const auto request=old->cue->requested.load();
                const int active=old->cue->active.load();
                if(same(active) && same(LaunchCue::index(request))) n->cue=old->cue;
                else if(same(active)) {
                    n->cue->origin.store(old->cue->origin.load());
                    n->cue->active.store(active);
                } else if(same(LaunchCue::index(request))) n->cue->requested.store(request);
            }
        }
        if(!n->timing) n->timing=std::make_shared<PerformanceMeter>();
        static std::atomic<uint32_t> nextScopeId{1};
        if(!n->scopeId) n->scopeId=nextScopeId.fetch_add(1,std::memory_order_relaxed);
        n->work.resize(2, std::max(1, block_));
        n->shaped.resize(2, std::max(1, block_));
        n->midiIn.events.reserve(std::max<size_t>(512,2*maxNotes+256));
        g->nodes.push_back(std::move(n));
    };
    for (const auto& t : project_->tracks)
        addNode(t);
    addNode(project_->master);
    for(size_t i=0;i<project_->tracks.size();++i) {
        const auto& t=project_->tracks[i];
        if(t.type!=TrackType::Audio || t.pluginSource.empty()) continue;
        auto& receive=*g->nodes[i];
        receive.routedInput=true;
        for(auto& sender:g->nodes) {
            if(sender->type!=TrackType::Midi) continue;
            for(size_t j=0;j<sender->devices.size();++j) {
                auto& d=*sender->devices[j];
                if(d.id!=t.pluginSource || d.outputBuses()<2 || t.pluginBus<0 || t.pluginBus>=d.outputBuses()) continue;
                sender->stageOutputs=true;
                if(t.pluginBus==0) {
                    sender->separateMain.resize(sender->devices.size());
                    sender->separateMain[j]=1;
                }
                receive.producer=sender.get();receive.tapIndex=j;receive.tapBus=t.pluginBus;
                break;
            }
            if(receive.producer) break;
        }
    }
    const int cap = std::max(64, static_cast<int>(sampleRate_) * 2);
    for (auto& n : g->nodes) {
        const bool leaf = n->type == TrackType::Audio || n->type == TrackType::Midi || n->type == TrackType::Return;
        if (!leaf)
            continue;
        auto& line = delays_[n->id];
        if (line.cap < cap) {
            line.cap = cap;
            line.w = 0;
            line.delay = 0;
            line.data[0].assign(static_cast<size_t>(cap), 0.f);
            line.data[1].assign(static_cast<size_t>(cap), 0.f);
        }
        n->delay = &line;
    }
    g->measureBuffers(mixCapacity_);
    prepareAutomation(*g,*project_,audition?changed:nullptr);
    Graph* raw = g.get();
    owned_.push_back(std::move(g));
    Graph* old = published_.exchange(raw, std::memory_order_acq_rel);
    while (readers_.load(std::memory_order_acquire) != 0) {
    }
    if (old) {
        owned_.erase(std::remove_if(owned_.begin(), owned_.end(), [&](const std::unique_ptr<Graph>& p) { return p.get() == old; }),
                     owned_.end());
    }
}

void Engine::setProject(std::shared_ptr<Project> project) {
    const bool newProject=project!=project_;
    tabMonitor.stop();
    stopPreview();
    if(project!=project_) cancelLaunches();
    if (recording() && project!=project_) stop();
    if (project && project != project_) playhead_.store(project->playhead);
    project_ = std::move(project);
    publish(false,newProject);
}
std::shared_ptr<Project> Engine::project() const { return project_; }

void Engine::publishClipEdges(const std::vector<int>& rows) {
    auto* g=published_.load(std::memory_order_acquire);
    if(!g || !project_)return;
    for(int row:rows) {
        if(row<0 || row>=int(project_->tracks.size()))continue;
        const auto& track=project_->tracks[row];
        auto* n=g->find(track.id);
        if(!n)continue;
        auto update=std::make_shared<ClipEdit>();
        update->revision=n->stagedEdges?n->stagedEdges->revision+1:1;
        update->clips=track.clips;
        std::erase_if(update->clips,[](const Clip& c){return c.disabled;});
        for(auto& c:update->clips) {
            c.normalizeFades();
            update->midi|=!c.notes.empty();
            for(auto& note:c.notes)note.lengthQ=c.visibleLength(note);
            std::erase_if(c.notes,[](const Note& note){return note.lengthQ<=0;});
        }
        n->stagedEdges=std::move(update);
    }
    prepareAutomation(*g,*project_);
}

void Engine::publishAutomation(bool releaseTouches) {
    // Graph replacement and these calls share the UI producer thread.
    auto* g=published_.load(std::memory_order_acquire);
    if (!g || !project_) return;
    prepareAutomation(*g,*project_);
    if(releaseTouches) g->releaseTouches();
}

void Engine::touchAutomation(const std::string& laneId,float value) {
    auto* g=published_.load(std::memory_order_acquire);
    if (!g || !std::isfinite(value)) return;
    for (const auto& n:g->nodes) {
        auto target=targetFor(*n,laneId);
        if (!target.destination) continue;
        g->touches[laneId]=target.destination;
        target.destination->setTouch(target.constrain(value));
        return;
    }
}

void Engine::endAutomationTouch(const std::string& id) {
    if(auto* g=published_.load(std::memory_order_acquire)) {
        if(id.empty()) g->releaseTouches();
        else if(auto it=g->touches.find(id);it!=g->touches.end()) {
            it->second->setTouch(PlaybackValue::inactive);
            g->touches.erase(it);
        }
    }
}

static int routeOf(EngineGraph& g, Node* n, int guard = 0) {
    if (!n || guard > 16)
        return 0;
    int r = n->chainLatency;
    if(auto* source=n->producer) {
        for(size_t i=0;i<=n->tapIndex;++i)
            if(!source->devices[i]->effectivelyBypassed()) r+=source->deviceLatencies[i];
    }
    if (r>0 || n->hasLayers) for (size_t i=0;i<n->devices.size();++i) {
        if (n->devices[i]->effectivelyBypassed()) r-=n->deviceLatencies[i];
        // Rack latency follows bypass, lookahead and phase changes. The
        // processor publishes the last completed block's aligned length.
        else if(n->hasLayers && isLayerRack(n->devices[i]->type))
            r+=n->devices[i]->latency()-n->deviceLatencies[i];
    }
    if (n->type != TrackType::Master && !n->output.empty() && n->output != "master") {
        if (auto* p = g.find(n->output))
            if (p->type == TrackType::Group)
                r += routeOf(g, p, guard + 1);
    }
    return r;
}

static bool ancestorMuted(EngineGraph& g, Node* n) {
    Node* p = n;
    for (int i = 0; i < 16 && p && p->type != TrackType::Master && !p->output.empty() && p->output != "master"; ++i) {
        p = g.find(p->output);
        if (p && p->mute.load())
            return true;
    }
    return false;
}
static bool ancestorSolo(EngineGraph& g, Node* n) {
    Node* p = n;
    for (int i = 0; i < 16 && p && p->type != TrackType::Master && !p->output.empty() && p->output != "master"; ++i) {
        p = g.find(p->output);
        if (p && p->solo.load())
            return true;
    }
    return false;
}
static bool descendantSolo(EngineGraph& g, Node* n) {
    if(n->type!=TrackType::Group || n->id.empty() || n->id=="master") return false;
    for (auto& c : g.nodes) {
        if (c->output == n->id && (c->solo.load() || descendantSolo(g, c.get())))
            return true;
    }
    return false;
}

struct PlaybackRoutes {
    bool anySolo=false, reduce=false;
    int longest=0;
    PlaybackRoutes(EngineGraph& g,bool lowLatency):reduce(lowLatency) {
        for (auto& n:g.nodes) {
            if (n->solo.load()) anySolo=true;
            if (n->type==TrackType::Audio || n->type==TrackType::Midi || n->type==TrackType::Return)
                longest=std::max(longest,routeOf(g,n.get()));
        }
    }
    int padding(EngineGraph& g,Node* n) const {
        return reduce && n->monitoringInput()?0:std::max(0,longest-routeOf(g,n));
    }
    // The click is mixed after Master. Count plug-in latency only when a
    // backing clip runs through the mixer at the start of the audio take.
    int backingDelay(EngineGraph& g,double q) const {
        auto* master=g.find("master");
        if (!master || master->mute.load()) return 0;
        int delay=-1;
        for (auto& node:g.nodes) {
            auto* n=node.get();
            if ((n->type!=TrackType::Audio && n->type!=TrackType::Midi) || n->mute.load() ||
                ancestorMuted(g,n) || (anySolo && !n->solo.load() && !ancestorSolo(g,n) &&
                    !(n->followsProducer() && n->producer->solo.load()))) continue;
            if (n->followsProducer() && (n->producer->mute.load() || ancestorMuted(g,n->producer))) continue;
            auto hasSource=[&](const Clip& c) {
                return !c.notes.empty() || (!c.mediaId.empty() && g.media.contains(c.mediaId));
            };
            // A soloed return can be the only audible backing path. Its MIDI
            // lives on the instrument, but its latency belongs to the return.
            const auto* source=n->producer?n->producer:n;
            const int slot=source->cue->active.load();
            const double at=q-source->offsetQ;
            const auto& edit=g.automation.current().strips[source->stripIndex].edits;
            const auto& clips=edit?edit->clips:source->clips;
            const bool backing=slot>=0 && slot<int(source->slots.size()) && source->slots[slot] ?
                at>=source->cue->origin.load() && hasSource(*source->slots[slot]) :
                std::any_of(clips.begin(),clips.end(),[&](const Clip& c) {
                    return c.startQ<=at && at<c.startQ+c.lengthQ && hasSource(c);
                });
            if (backing) delay=std::max(delay,reduce && n->monitoringInput()?routeOf(g,n):longest);
        }
        return delay<0?0:delay+routeOf(g,master);
    }
};

void Engine::process(float* interleavedOut, const float* interleavedIn, int frames) {
    const auto started=offline_?Clock::time_point{}:Clock::now();
    const auto epoch=performanceEpoch_.load(std::memory_order_relaxed);
    RtScope audioThread;
    processing_.store(true);
    struct EndBlock {
        std::atomic<bool>& active;
        ~EndBlock() { active.store(false); }
    } endBlock{processing_};
    if (capturingState_.load()) {
        if (interleavedOut && frames>0) std::fill_n(interleavedOut,frames*2,0.f);
        return;
    }
    Graph* g = acquire();
    if (!g || frames <= 0) {
        releaseGraph();
        if (interleavedOut && frames > 0)
            std::fill(interleavedOut, interleavedOut + frames * 2, 0.f);
        return;
    }
#if defined(__SSE__)
    thread_local int ftz = 0;
    if (!ftz) {
        _mm_setcsr(_mm_getcsr() | 0x8040);
        ftz = 1;
    }
#endif
    g->automation.receive();
    const auto& automation=g->automation.current();
    const double spq = sampleRate_ * 60.0 / std::max(1.0, g->bpm);
    // Snapshot once per hardware callback. A loop wrap, block limit or
    // automation edge must not move later MIDI events into an earlier block.
    midiCount_=midiEnd_=0;
    const int onscreen=screenW_.load(std::memory_order_acquire);
    for(int r=screenR_.load(std::memory_order_relaxed);r!=onscreen;r=(r+1)&63)
        midiBatch_[midiCount_++]=screenRing_[r];
    screenR_.store(onscreen,std::memory_order_release);
    const int last=midiW_.load(std::memory_order_acquire);
    for(int r=midiR_.load(std::memory_order_relaxed);r!=last;r=(r+1)&255) {
        auto ev=midiRing_[r];
        ev.offset=std::clamp(ev.offset,0,frames-1);
        int i=midiCount_++;
        while(i && midiBatch_[i-1].offset>ev.offset) {
            midiBatch_[i]=midiBatch_[i-1];
            --i;
        }
        midiBatch_[i]=ev;
    }
    midiR_.store(last,std::memory_order_release);
    int transportFrames=frames;
    auto* take=activeTake_.load();
    const int64_t left=take && playing_.load()?take->leadLeft.load():0;
    const int lead=int(std::min<int64_t>(frames,left));
    const int64_t leadBase=lead?take->leadFrames-left:0;
    const bool punch=take && take->punch();
    const bool firstPass=punch && !take->frames.load();
    int first=lead;
    if(take && take->finishing.load()) {
        if(!recordingStopPending()) {
            if(take->rate!=int(std::round(sampleRate_)) || take->spq!=spq) take->reason=TakeStop::RateChange;
            else take->finishPunch(interleavedIn,frames);
            if(take->reason!=TakeStop::None) takeStop_.store(take->reason);
        }
        transportFrames=0;
    } else if (take && playing_.load() && frames>lead) {
        transportFrames=captureWindow(*take,*g,interleavedIn,frames,spq,lead,first);
        if (!transportFrames) {
            playing_.store(false);
            takeStop_.store(take->reason);
        }
    }
    // Render both sides of a loop boundary. A block that starts late in a
    // loop must still deliver note-ons at the first sample of the next pass.
    int done = 0;
    while (done < frames) {
        int length=std::min(frames-done, std::max(1,block_));
        if (done<transportFrames) length=std::min(length,transportFrames-done);
        const bool counting=done<lead;
        if(counting) length=std::min(length,lead-done);
        if(done<first) length=std::min(length,first-done);
        double start=playhead_.load();
        bool wrap=false;
        double selection=(!take && !counting)?selectionEnd_.load():-1.;
        if (!counting && playing_.load()) {
            if(selection>=0) {
                const double remaining=(selection-start)*spq;
                if(remaining<length)length=std::max(1,int(std::round(remaining)));
            }
            // Start a fresh parameter block exactly when a local envelope
            // becomes active or relinquishes its target to the track.
            constexpr double epsilon=1e-8;
            auto split=[&](double remaining) {
                const double samples=remaining*spq;
                if (samples>epsilon && samples<length)
                    length=std::max(1,int(std::ceil(samples-epsilon)));
            };
            const uint32_t serial=launchSerial_.load();
            const auto& edges=automation.clipEdges;
            auto edge=std::upper_bound(edges.begin(),edges.end(),start+epsilon/spq);
            if (edge!=edges.end()) split(*edge-start);
            for (const auto& n:g->nodes) {
                auto& cue=*n->cue;
                auto request=cue.requested.load();
                if(request && uint32_t(request>>32)<=serial) {
                    if(request!=cue.scheduled) {
                        cue.scheduled=request;
                        const auto unit=request&0xc0000000u;
                        const double step=unit==0xc0000000u?.25:unit==0x40000000u?.5:
                            (4./std::max(1,g->denominator))*(unit==0x80000000u?std::max(1,g->numerator):1);
                        const double phase=std::fmod(start,step);
                        cue.target=launchClock_+(phase*spq<=.5?0:step-phase);
                    }
                    const double until=(cue.target-launchClock_)*spq;
                    if(until<=.5) {
                        if(cue.requested.load()==request) {
                            startSlot(*n,LaunchCue::index(request),start);
                            // Publish the active slot before dismissing the
                            // queued indicator. Preserve a newer UI request.
                            cue.requested.compare_exchange_strong(request,0);
                        }
                    } else if(until<length) length=std::max(1,int(std::round(until)));
                }
                const int scene=n->cue->active.load();
                if (scene<0 || scene>=int(n->slots.size()) || !n->slots[scene]) continue;
                const auto& clip=*n->slots[scene];
                const double age=slotFrames(*n,start,spq);
                if (age<0) {split(-age/spq);continue;}
                const auto& active=automation.strips[n->stripIndex].activeSlots;
                if (scene>=int(active.size()) || !active[scene]) continue;
                const double len=std::max(1.,std::round(clip.lengthQ*spq));
                split((len-std::fmod(age,len))/spq);
            }
        }
        if (selection<0 && !counting && !punch && playing_.load() && g->loop && automation.loopEnd>g->loopStart) {
            const double until=(automation.loopEnd-start)*spq;
            if (until<=length+.5) {
                length=until>1?std::min(length,int(std::round(until))):1;
                wrap=true;
            }
        }
        midiBase_=done;
        midiBegin_=midiEnd_;
        while(midiEnd_<midiCount_ && midiBatch_[midiEnd_].offset<done+length) ++midiEnd_;
        processBlock(g,interleavedOut?interleavedOut+done*2:nullptr,
                     interleavedIn?interleavedIn+done*2:nullptr,length,spq,counting?leadBase+done:-1,
                     take && done>=first && done<transportFrames, firstPass && done==first && done<transportFrames);
        const bool listening=interleavedOut && !offline_ && !counting && !recording() && playing_.load();
        tabMonitor.mix(listening?interleavedOut+done*2:nullptr,length,start,spq);
        if (!counting && playing_.load()) {
            double next=wrap?g->loopStart:start+length/spq;
            if(punch && done+length==transportFrames && take->finishing.load()) next=take->outQ;
            const bool stopHere=selection>=0 && next+.5/spq>=selection;
            if(stopHere)next=selection;
            const bool advanced=playhead_.compare_exchange_strong(start,next);
            if(advanced && stopHere && selectionEnd_.compare_exchange_strong(selection,-1.)) {
                playing_.store(false);
                for(auto& node:g->nodes)for(auto& device:node->devices)device->allNotesOff();
            }
            if(advanced) launchClock_+=length/spq;
            if (advanced && wrap) {
                for (auto& n:g->nodes) {
                    // Preserve the running session phase across the transport
                    // wrap, even when the slot was launched partway through.
                    if (n->cue->active.load() >= 0) {
                        double origin = n->cue->origin.load();
                        n->cue->origin.compare_exchange_strong(origin, origin + next - (start + length / spq));
                    } else if(n->type==TrackType::Midi || n->hasArc)
                        for(auto& d:n->devices) d->allNotesOff();
                }
            }
        }
        done+=length;
        if (take && done==transportFrames && (take->reason!=TakeStop::None || take->finishing.load())) {
            // Publish the request only once transport reaches the final
            // captured frame. An immediate UI stop cannot truncate playback.
            playing_.store(false);
            takeStop_.store(take->reason);
        }
    }
    if(lead) take->leadLeft.store(left-lead);
    if(!interleavedOut || offline_ || recording_.load())
        previewRamp_={};
    else if(preview_.load() || previewRamp_.sounding || previewRamp_.remaining)
        mixPreview(interleavedOut,frames);
    if(!offline_ && sampleRate_>0) {
        // One budget and one sample per driver call, even if clip boundaries,
        // loop wraps or the prepared processing size subdivided the callback.
        const float budget=float(1000.*frames/sampleRate_);
        const float weight=-std::expm1(-budget/350.f);
        for(auto& n:g->nodes) {
            n->timing->record(n->spent,budget,weight,epoch);
            n->spent={};
        }
        g->timing->record(Clock::now()-started,budget,weight,epoch);
    }
    releaseGraph();
}

bool Engine::playPreview(std::shared_ptr<const Media> audio) {
    if(!audio || recording() || offline_ || audio->sampleRate!=int(sampleRate_) ||
       audio->channels!=2 || audio->interleaved.empty() || audio->interleaved.size()%2) return false;
    auto next=std::make_unique<Preview>();
    next->audio=std::move(audio);
    auto* published=next.get();
    previewStorage_.push_back(std::move(next));
    // Publish first, then reclaim all but the new clip and the one pinned
    // by the audio thread. Destructors run only on this UI thread.
    preview_.store(published);
    const auto* reading=previewReading_.load();
    std::erase_if(previewStorage_,[&](const auto& p){
        return p.get()!=published && p.get()!=reading;
    });
    return true;
}
void Engine::setPreviewGain(float linear) {
    previewGain_.store(std::isfinite(linear)?std::clamp(linear,0.f,1.f):0.f,std::memory_order_relaxed);
}
float Engine::previewProgress() const {
    const auto* active=preview_.load();
    return active?float(active->frame.load()*2)/float(active->audio->interleaved.size()):-1.f;
}
void Engine::mixPreview(float* output,int frames) {
    // Pair with the UI's publication/reclamation order. Never dereference
    // an unverified pointer. A racing switch can wait until the next block.
    auto* active=preview_.load();
    previewReading_.store(active);
    if(active!=preview_.load()) active=nullptr;
    auto& ramp=previewRamp_;
    const size_t start=active?active->frame.load():0;
    const size_t limit=active?active->audio->interleaved.size()/2:0;
    const auto* samples=active?active->audio->interleaved.data()+2*start:nullptr;
    const int length=std::max(1,int(sampleRate_*.003));
    const float gain=previewGain(),step=1.f/length;
    if((active && !start && (ramp.sounding || ramp.remaining)) || (!active && ramp.sounding)) {
        // A second switch mid-ramp starts from the last audible sample.
        for(int c=0;c<2;++c) ramp.from[c]=ramp.last[c];
        ramp.remaining=length;
    }
    if(!start) ramp.gain=gain;
    const size_t count=std::min(size_t(frames),limit-start);
    const size_t total=std::max(count,size_t(std::min(frames,ramp.remaining)));
    for(size_t i=0;i<total;++i) {
        ramp.gain+=std::clamp(gain-ramp.gain,-step,step);
        const float t=ramp.remaining*step;
        const float fade=t*t*(3-2*t);
        for(int c=0;c<2;++c) {
            const float sample=i<count?samples[2*i+c]:0.f;
            const float value=std::isfinite(sample)?std::clamp(sample,-1.f,1.f)*ramp.gain:0.f;
            const float mix=value+fade*(ramp.from[c]-value);
            ramp.last[c]=mix;
            if(mix!=0) output[2*i+c]=std::clamp(output[2*i+c]+mix,-1.f,1.f);
        }
        if(ramp.remaining) --ramp.remaining;
    }
    ramp.sounding=active && start+count<limit;
    if(active) {
        active->frame.store(start+count);
        if(!ramp.sounding) preview_.compare_exchange_strong(active,nullptr);
    }
    previewReading_.store(nullptr);
}

void Engine::processBlock(Graph* g, float* interleavedOut, const float* interleavedIn, int frames, double spq,
                          int64_t leadPosition,bool replacing,bool punchEdge) {
    // One peak pass for the shared input pair, even with many armed tracks.
    float inputPeaks[3]{};
    if(interleavedIn) for(int i=0;i<frames;++i) {
        const float l=inputFrameValue(interleavedIn[i*2]),r=inputFrameValue(interleavedIn[i*2+1]);
        inputPeaks[0]=std::max(inputPeaks[0],std::abs(l));
        inputPeaks[1]=std::max(inputPeaks[1],std::abs(r));
        inputPeaks[2]=std::max(inputPeaks[2],std::abs(l*.5f+r*.5f));
    }
    const float inputDecay=float(std::exp(-3.0*frames/sampleRate_));
    const PlaybackRoutes routes(*g,interleavedIn && lowLatencyMonitoring_.load());

    fitBuffer(mix_, frames);
    const double qStart=playhead_.load();
    const bool play=leadPosition<0 && playing_.load();
    // During an explicit punch, existing ordinary clips are backed up to
    // source lanes on Stop. Keep them audible until the first punch sample.
    const auto* capture=replacing?activeTake_.load():nullptr;
    const bool replaceOriginal=capture && capture->punch();
    const double qStep=play?1.0/spq:0;
    auto boundary=offline_?Clock::time_point{}:Clock::now();
    for (auto& n : g->nodes) {
        n->midiIn.clear();
        if (n->releaseNotes.load() && n->releaseNotes.exchange(false))
            for (auto& d:n->devices) d->allNotesOff();
        n->automationTime={qStart+1e-8/spq,-1,0,play,n->offsetQ};
        const int scene=n->cue->active.load();
        if (scene>=0 && scene<int(n->slots.size()) && n->slots[scene]) {
            const double age=slotFrames(*n,qStart,spq);
            const double len=std::max(1.,std::round(n->slots[scene]->lengthQ*spq));
            n->automationTime.scene=scene;
            n->automationTime.local=(age<0?age:std::fmod(age,len))/spq;
        }
        updateDevices(g->automation.current().strips[n->stripIndex],n->automationTime);
        if (n->type == TrackType::Return)
            fitBuffer(n->work, frames);
        if(!offline_) {
            const auto now=Clock::now();
            n->spent+=now-boundary;
            boundary=now;
        }
    }

    // Per-node copies isolate one strip's MIDI effects from all others.
    const auto scopeTicket=offline_?uint64_t(0):scopeFeed.ticket();
    const uint32_t scopeId=uint32_t(scopeTicket);
    auto mapPair=[](AudioBuffer& signal,InputSource source) {
        if(source==InputSource::Stereo || signal.channels<2) return;
        auto* l=signal.ch(0);
        auto* r=signal.ch(1);
        if(source==InputSource::Left) std::copy_n(l,signal.frames,r);
        else if(source==InputSource::Right) std::copy_n(r,signal.frames,l);
        else for(int i=0;i<signal.frames;++i) l[i]=r[i]=.5f*(l[i]+r[i]);
    };
    auto processInserts = [&](Node* n, AudioBuffer& signal) {
        const bool tapped=scopeId && scopeId==n->scopeId;
        if(tapped && !n->scopeInstrument) scopeFeed.begin(scopeTicket,signal);
        if ((n->type == TrackType::Midi || n->hasArc) && n->arm.load()) {
            for (int r=midiBegin_;r<midiEnd_;++r) {
                if (n->midiIn.events.size() == n->midiIn.events.capacity()) {
                    for (auto& d : n->devices) d->allNotesOff();
                    n->midiIn.clear();
                    break;
                }
                const auto& ev=midiBatch_[r];
                if(n->midiChannel && !ev.screen && ev.status<0xf0 && (ev.status&15)+1!=n->midiChannel)continue;
                n->midiIn.add(ev.offset-midiBase_, ev.status, ev.d1, ev.d2);
            }
        }
        for (size_t index=0;index<n->devices.size();++index) {
            auto& d=n->devices[index];
            d->processMetered(signal, n->midiIn, sampleRate_);
            // A corrupt plug-in buffer must not poison the next insert's state.
            // Preserve the offline renderer's own invalid-audio error reporting.
            if(!offline_) for(int k=0;k<signal.channels*signal.frames;k++){
                if(!std::isfinite(signal.data[k])) {signal.clear();break;}
            }
            // Select the instrument pair before downstream stereo effects.
            // The other buses remain untouched in the plug-in's buffers.
            if(d.get()==n->scopeInstrument) mapPair(signal,n->inputSource);
            if(tapped && d.get()==n->scopeInstrument) scopeFeed.begin(scopeTicket,signal);
            if(n->mainOnReturn(index)) signal.clear(); // avoid duplicating an explicit bus-zero return
        }
    };

    auto mixStrip=[&](Node& node, const AudioBuffer& src, AudioBuffer& dst, bool audible) {
        if(!audible) {dst.clear(); return;}
        const float gainTouch=node.gainTouch.touch.load(std::memory_order_relaxed);
        const float panTouch=node.panTouch.touch.load(std::memory_order_relaxed);
        float gain=dbToGain(gainTouch==PlaybackValue::inactive?node.volumeDb.load():gainTouch);
        float left=1.f,right=1.f;
        const bool bus=node.type==TrackType::Master || node.type==TrackType::Return || node.type==TrackType::Group;
        auto pan=[&](float position) {
            position=std::clamp(position,-1.f,1.f);
            if (bus) {
                // Stereo buses pass both channels at unity when centered.
                left=std::min(1.f,1-position);
                right=std::min(1.f,1+position);
            } else panGains(position,left,right);
        };
        pan(panTouch==PlaybackValue::inactive?node.pan.load():panTouch);
        const auto& strip=g->automation.current().strips[node.stripIndex];
        const auto gains=strip.gainLane.select(node.automationTime);
        const auto pans=strip.panLane.select(node.automationTime);
        node.gainOwner.store(gains.points.empty()?0:(&gains.points==&strip.gainLane.track?1:2),std::memory_order_relaxed);
        node.panOwner.store(pans.points.empty()?0:(&pans.points==&strip.panLane.track?1:2),std::memory_order_relaxed);
        LaneReader db(gains.points,gains.start),balance(pans.points,pans.start);
        node.gainTouch.write(gains.points.empty()?PlaybackValue::inactive:db.value(gains.start));
        node.panTouch.write(pans.points.empty()?PlaybackValue::inactive:balance.value(pans.start));
        for (int i=0;i<frames;++i) {
            if (gainTouch==PlaybackValue::inactive && !gains.points.empty()) gain=dbToGain(db.value(gains.start+i*qStep));
            if (panTouch==PlaybackValue::inactive && !pans.points.empty()) pan(balance.value(pans.start+i*qStep));
            dst.ch(0)[i]=src.ch(0)[i]*gain*left;
            dst.ch(1)[i]=src.ch(1)[i]*gain*right;
        }
    };

    // Each recursive call mixes its result into the destination and returns
    // inclusive elapsed time. Subtract direct children once so nested groups
    // show just their own work, not the same instrument cost on every bus.
    auto render = [&](auto& self, Node* n, AudioBuffer& destination, bool stage=false) -> Clock::duration {
        const auto start=offline_?Clock::time_point{}:Clock::now();
        Clock::duration children{};
        AudioBuffer& buf = n->work;
        if(!n->stageOutputs || stage) {
        fitBuffer(n->work, frames);
        const bool group = n->type == TrackType::Group;
        if (group) {
            for (auto& c : g->nodes) {
                if (n->id.empty() || n->id=="master" || c->output != n->id)
                    continue;
                children+=self(self,c.get(),buf);
            }
        } else if (n->type == TrackType::Audio || n->type == TrackType::Midi) {
            const double q = qStart-n->offsetQ;
            if(!play || n->automationTime.local<0){n->hasTail=false;n->edgeRamp=0;}
            if (play && n->automationTime.local>=0) {
                const int scene = n->automationTime.scene;
                if(scene>=0){n->hasTail=false;n->edgeRamp=0;}
                if (scene >= 0 && scene < static_cast<int>(n->slots.size()) && n->slots[scene]) {
                    const Clip& clip = *n->slots[scene];
                    const double age = slotFrames(*n,qStart,spq);
                    const double local = n->automationTime.local;
                    if (!clip.mediaId.empty()) {
                        auto it = g->media.find(clip.mediaId);
                        if (it != g->media.end() && it->second) {
                            const auto& m = *it->second;
                            const double sampleQ = 1. / spq;
                            const double length = std::max(1., std::round(clip.lengthQ * spq));
                            double pos = std::fmod(age, length);
                            const double ratio = m.sampleRate / sampleRate_;
                            const double offset = clip.offsetQ * spq;
                            for (int i = 0; i < frames; ++i) {
                                const int idx = static_cast<int>(std::floor((pos + offset) * ratio + 1e-7));
                                const float gain = clipGain(clip, pos * sampleQ, sampleQ);
                                if (++pos >= length) pos = 0;
                                if (idx < 0 || idx >= static_cast<int>(m.interleaved.size() / m.channels))
                                    continue;
                                const auto* frame=vocalFrame(clip,m,idx);
                                for (int c = 0; c < 2; ++c)
                                    buf.ch(c)[i] += gain * inputSample(clip.recordedSource,frame,m.channels,c);
                            }
                        }
                    }
                    if (n->type == TrackType::Midi || n->hasArc) {
                        const double cycle=std::max(1.,std::round(clip.lengthQ*spq));
                        clipMidi(clip,n->midiIn,local,spq,frames,cycle,
                                 local==0 && age>=cycle);
                    }
                } else {
                    // Keep the previous comp out of the live monitor when
                    // recording a replacement. Leave backing layers audible.
                    const bool punching=replacing && n->arm.load(std::memory_order_relaxed);
                    const auto& edits=g->automation.current().strips[n->stripIndex].edits;
                    const auto& playlist=edits?edits->clips:n->clips;
                    const bool swapped=edits && edits->revision!=n->heardEdit;
                    if(swapped && edits->midi) {
                        // Keep sounding notes whose releases still exist. Never
                        // reset the synth or silence unrelated live MIDI input.
                        auto toRelease=n->arrangementHeld;
                        for(const auto& moved:playlist) {
                            const double position=q-moved.startQ;
                            if(position<0 || position>moved.lengthQ)continue;
                            for(const auto& note:moved.notes)
                                if(note.startQ<position && note.startQ+note.lengthQ>=position)
                                    toRelease[std::clamp(note.pitch,0,127)]=false;
                        }
                        for(int pitch=0;pitch<128;++pitch)
                            if(toRelease[pitch])n->midiIn.add(0,0x80,uint8_t(pitch),0);
                    }
                    uint64_t firstSource=0,lastSource=0;
                    for (const auto& clip : playlist) {
                        if(punching && (replaceOriginal || !clip.takeId.empty()) && (n->type==TrackType::Midi)==clip.mediaId.empty()) {
                            // The old take's note-offs would have been skipped
                            // after IN. Release only notes spanning that cut.
                            if(punchEdge && n->type==TrackType::Midi)
                                for(const auto& key:clip.notes) {
                                    const double at=q-clip.startQ-key.startQ;
                                    if(at>0 && at<=key.lengthQ+1e-8/spq)
                                        n->midiIn.add(0,0x80,uint8_t(std::clamp(key.pitch,0,127)),0);
                                }
                            continue;
                        }
                        if (q + frames / spq < clip.startQ || q > clip.startQ + clip.lengthQ + 1./spq)
                            continue;
                        if (!clip.mediaId.empty()) {
                            auto it = g->media.find(clip.mediaId);
                            if (it == g->media.end() || !it->second)
                                continue;
                            const auto& m = *it->second;
                            // Splits with unchanged source time must remain sample-identical.
                            const uint64_t signature=uint64_t(reinterpret_cast<uintptr_t>(&m))+
                                uint64_t(std::llround((clip.startQ-clip.offsetQ)*spq))*0x9e3779b97f4a7c15ULL+
                                unsigned(clip.recordedSource);
                            for (int i = 0; i < frames; ++i) {
                                const double qq = q + i / spq;
                                if (qq+1e-8/spq < clip.startQ || qq+1e-8/spq >= clip.startQ + clip.lengthQ)
                                    continue;
                                const double local = (qq - clip.startQ + clip.offsetQ) * spq * (m.sampleRate / sampleRate_);
                                const int idx = static_cast<int>(std::floor(local+1e-7));
                                const int total = static_cast<int>(m.interleaved.size() / std::max(1, m.channels));
                                if (idx < 0 || total <= 0)
                                    continue;
                                if(i==0)firstSource+=signature;
                                if(i==frames-1)lastSource+=signature;
                                const int wrapped = idx % total;
                                const float gain = clipGain(clip, qq - clip.startQ, 1. / spq);
                                const auto* frame=vocalFrame(clip,m,wrapped);
                                for (int c = 0; c < 2; ++c)
                                    buf.ch(c)[i] += gain * inputSample(clip.recordedSource,frame,m.channels,c);
                            }
                        }
                        clipMidi(clip,n->midiIn,q-clip.startQ,spq,frames);
                    }
                    // Only bridge a discontinuity *at* a live edit. The dry
                    // monitored input is mixed later and is never faded here.
                    if(frames>0) {
                        const int ramp=std::max(2,int(sampleRate_*.002));
                        if(swapped && n->hasTail && n->lastSource!=firstSource) {
                            n->edgeRamp=ramp;
                            for(int ch=0;ch<2;++ch)n->edgeCorrection[ch]=n->edgeTail[ch]-buf.ch(ch)[0];
                        }
                        for(int i=0;i<frames && n->edgeRamp>0;++i,--n->edgeRamp)
                            for(int ch=0;ch<2;++ch)buf.ch(ch)[i]+=n->edgeCorrection[ch]*(float(n->edgeRamp)/ramp);
                        for(int ch=0;ch<2;++ch)n->edgeTail[ch]=buf.ch(ch)[frames-1];
                        n->hasTail=true;n->lastSource=lastSource;
                        n->heardEdit=edits?edits->revision:0;
                    }
                }
            }
            auto& events=n->midiIn.events;
            if (events.size()>1) std::sort(events.begin(),events.end(),[](const auto& a,const auto& b){
                return a.sample!=b.sample?a.sample<b.sample:a.isNoteOff() && !b.isNoteOff();
            });
            if(!play || n->automationTime.scene>=0)n->arrangementHeld.fill(false);
            else for(const auto& event:events) {
                if(event.isNoteOn())n->arrangementHeld[event.data1]=true;
                else if(event.isNoteOff())n->arrangementHeld[event.data1]=false;
            }
            if (n->type == TrackType::Audio) {
                // Additional outputs are independent of the first pair's
                // fader, mute and solo. Preserve the old source-as-kit mode
                // only for projects with a dedicated first return.
                if(auto* source=n->producer;source && (!n->followsProducer() ||
                    (!source->mute.load() && !ancestorMuted(*g,source)))) {
                    auto& instrument=*source->devices[n->tapIndex];
                    if(n->inputSource==InputSource::Stereo) instrument.mixOutput(n->tapBus,buf);
                    else {
                        // Only fold the incoming bus, never a clip on the same strip.
                        fitBuffer(n->shaped,frames);
                        instrument.mixOutput(n->tapBus,n->shaped);
                        mapPair(n->shaped,n->inputSource);
                        buf.addFrom(n->shaped);
                    }
                }
                const bool armed=n->arm.load();
                const bool monitor=n->monitoringInput();
                const int left=inputChannel(n->inputSource,0),right=inputChannel(n->inputSource,1);
                const float selected=n->inputSource==InputSource::Sum?inputPeaks[2]:std::max(inputPeaks[left],inputPeaks[right]);
                const float peak=(armed || monitor) && interleavedIn && !n->routedInput?
                    std::max(selected,n->inputPeak.load(std::memory_order_relaxed)*inputDecay):0.f;
                n->inputPeak.store(peak,std::memory_order_relaxed);
                if(monitor && interleavedIn) for (int i = 0; i < frames; ++i) {
                    const float clean[2]={inputFrameValue(interleavedIn[2*i]),inputFrameValue(interleavedIn[2*i+1])};
                    buf.ch(0)[i] += inputSample(n->inputSource,clean,2,0);
                    buf.ch(1)[i] += inputSample(n->inputSource,clean,2,1);
                }
            }
        }

        // A group's inserts act on the sum of its children, before fader
        // and sends. MIDI tracks keep their existing independent synth path.
        if (n->type == TrackType::Midi) {
            fitBuffer(n->shaped, frames);
            processInserts(n, n->shaped);
            buf.addFrom(n->shaped);
        } else {
            processInserts(n, buf);
        }
        }
        if(stage) {
            if(!offline_) n->spent+=Clock::now()-start;
            return {};
        }

        fitBuffer(n->shaped, frames);
        AudioBuffer& post = n->shaped;
        const bool audible = !n->mute.load() && !ancestorMuted(*g, n) &&
                             (!routes.anySolo || n->solo.load() || ancestorSolo(*g, n) || descendantSolo(*g, n) ||
                              (n->followsProducer() && n->producer->solo.load()) ||
                              n->type == TrackType::Return);
        mixStrip(*n,buf,post,audible);
        if (audible) {
            for (auto& s : n->sends) {
                auto* ret = g->find(s->target);
                if (!ret)
                    continue;
                const float sg = dbToGain(s->db.load());
                const AudioBuffer& tap = s->pre.load() ? buf : post;
                ret->work.addFrom(tap, sg);
            }
        }
        if(scopeId && scopeId==n->scopeId) scopeFeed.end(post);
        rememberPeak(n, post);
        if(n->delay)
            delayWriteAdd(*n->delay,post,destination,routes.padding(*g,n));
        else
            destination.addFrom(post);
        if(offline_) return {};
        const auto elapsed=Clock::now()-start;
        n->spent+=elapsed-children;
        return elapsed;
    };


    // Generate each multi-output instrument once, before any consumer, regardless
    // of channel order or groups. Normal traversal still owns its fader and sends.
    for(auto& n:g->nodes) if(n->stageOutputs) render(render,n.get(),mix_,true);
    for (auto& n : g->nodes) {
        if (n->type == TrackType::Return || n->type == TrackType::Master)
            continue;
        if (!n->output.empty() && n->output != "master")
            continue;
        render(render,n.get(),mix_);
    }
    for (auto& n : g->nodes) {
        if (n->type != TrackType::Return)
            continue;
        const auto start=offline_?Clock::time_point{}:Clock::now();
        AudioBuffer& buf = n->work;
        processInserts(n.get(), buf);
        mixStrip(*n,buf,buf,!n->mute.load());
        if (n->delay)
            delayWriteAdd(*n->delay, buf, mix_, routes.padding(*g,n.get()));
        else
            mix_.addFrom(buf);
        if(scopeId && scopeId==n->scopeId) scopeFeed.end(buf);
        rememberPeak(n.get(), buf);
        if(!offline_) n->spent+=Clock::now()-start;
    }
    if (auto* mnode = g->find("master")) {
        const auto start=offline_?Clock::time_point{}:Clock::now();
        processInserts(mnode, mix_);
        mixStrip(*mnode,mix_,mix_,!mnode->mute.load());
        if(scopeId && scopeId==mnode->scopeId) scopeFeed.end(mix_);
        rememberPeak(mnode, mix_);
        if(!offline_) mnode->spent+=Clock::now()-start;
    }

    if ((leadPosition>=0 || g->metronome) && playing_.load()) {
        // Keep clicks 20 ms long even at 32 or 64 frames. Derive the phase
        // from the transport so splitting a block cannot truncate a pulse.
        const double beatQ=4./std::max(1,g->denominator);
        const double period=spq*beatQ;
        const double origin=leadPosition>=0?double(leadPosition):qStart*spq;
        const int pulse=std::max(1,int(.02*sampleRate_));
        if(period>=1 && std::isfinite(origin)) {
            const auto first=std::max<int64_t>(0,int64_t(std::floor((origin-pulse)/period)));
            for(int64_t beat=first;;++beat) {
                const auto offset=std::llround(beat*period-origin);
                if(offset>=frames) break;
                if(offset<=-pulse) continue;
                const float freq=beat%std::max(1,g->numerator)==0?1800.f:1000.f;
                for(int i=std::max(0,-int(offset));i<pulse && i+offset<frames;++i) {
                    const float env=1.f-float(i)/pulse;
                    const float y=std::sin(6.2831853f*freq*i/float(sampleRate_))*env*g->metronomeLevel;
                    mix_.ch(0)[offset+i]+=y;
                    mix_.ch(1)[offset+i]+=y;
                }
            }
        }
    }

    if (interleavedOut) {
        for (int i = 0; i < frames; ++i) {
            interleavedOut[i * 2] = mix_.ch(0)[i];
            interleavedOut[i * 2 + 1] = mix_.ch(1)[i];
        }
    }
}

void Engine::pushScreenKey(int pitch,bool down,int velocity) {
    if(pitch<0 || pitch>127)return;
    const int w=screenW_.load(std::memory_order_relaxed);
    const int next=(w+1)&63;
    if(next==screenR_.load(std::memory_order_acquire)) {
        midiOverflow_.store(true);
        return;
    }
    screenRing_[w]=LiveMidi{0,uint8_t(down?0x90:0x80),uint8_t(pitch),uint8_t(down?std::clamp(velocity,1,127):0),true};
    screenW_.store(next,std::memory_order_release);
}
void Engine::pushMidi(int sampleOffset, uint8_t status, uint8_t data1, uint8_t data2) {
    const int w = midiW_.load(std::memory_order_relaxed);
    const int next = (w + 1) & 255;
    if (next == midiR_.load(std::memory_order_acquire)) {
        midiOverflow_.store(true);
        return;
    }
    midiRing_[w] = LiveMidi {sampleOffset, status, data1, data2};
    midiW_.store(next, std::memory_order_release);
}

void Engine::play() { selectionEnd_.store(-1);playing_.store(true); }
void Engine::playSelection(double from,double end) {
    if(recording() || !(from>=0 && end>from) || !std::isfinite(end))return;
    seek(from);selectionEnd_.store(end);playing_.store(true);
}
void Engine::silenceMidi() {
    if (auto* g=acquire())
        for (auto& node:g->nodes) for (auto& d:node->devices) d->allNotesOff();
    releaseGraph();
}
void Engine::stop() {
    selectionEnd_.store(-1);
    tabMonitor.stop();
    stopPreview();
    playing_.store(false);
    cancelLaunches();
    silenceMidi();
    recording_.store(false);
    if (project_) project_->playhead = playhead_.load();
    finalizeTakes();
}
bool Engine::recordingStopPending() const { return takeStop_.load()!=TakeStop::None; }
double Engine::recordingSeconds() const {
    return take_ ? double(take_->frames.load())/take_->rate : 0;
}
int Engine::recordingLimitSeconds() const {return take_?take_->limitSeconds:0;}
int Engine::preparedRecordingFrames() const {
    if(!take_) return 0;
    return take_->destination ? take_->ready.load(std::memory_order_acquire) : take_->capacityFrames();
}

void Engine::setRecordingLatencyFrames(int frames) {
    recordingLatencyFrames_.store(std::max(0,frames));
}

// Read only the completed prefix of a live recording. All reductions,
// vector growth and rendering stay on the UI thread.
const Engine::TakePreview* Engine::takePreview() {
    if(!take_ || !recording()) return nullptr;
    auto& take=*take_;
    const int frames=take.frames.load(std::memory_order_acquire);
    if(!frames) return nullptr;
    auto& view=take.preview;
    view.startQ=take.startQ;
    view.audioStartQ=take.punch()?take.startQ:take.startQ-take.latencyFrames/take.spq;
    const int available=std::min(frames,take.audioFrames.load(std::memory_order_acquire));
    view.audioLengthQ=available/take.spq;
    view.lengthQ=frames/take.spq;
    view.bucketQ=TakePreview::bucket/take.spq;
    if(take.destination) {
        const int columns=(available+TakePreview::bucket-1)/TakePreview::bucket;
        const int first=std::max(0,int(view.audio.size())-1);
        view.audio.resize(columns);
        for(int i=first;i<columns;++i) {
            auto& peak=view.audio[i];
            peak={};
            int end=std::min(available,(i+1)*TakePreview::bucket);
            for(int j=i*TakePreview::bucket;j<end;++j) {
                peak.left=std::max(peak.left,std::abs(take.destination[2*j]));
                peak.right=std::max(peak.right,std::abs(take.destination[2*j+1]));
                peak.sum=std::max(peak.sum,std::abs((take.destination[2*j]+take.destination[2*j+1])*.5f));
            }
        }
    }
    if(!take.midiTargets.empty()) {
        const int count=take.publishedNotes.load(std::memory_order_acquire);
        view.notes.clear();
        for(int i=0;i<count;++i) {
            auto& key=take.notes[i];
            if(key.start>=frames) break;
            // Only the release may change once a key has been published.
            int end=std::atomic_ref<int>(key.end).load(std::memory_order_relaxed);
            view.notes.push_back({key.start/take.spq,(end<0?frames:std::min(end,frames))/take.spq,
                                  key.pitch,key.velocity,end<0 || end>frames});
        }
    }
    return &view;
}

bool Engine::waitingForPunch() const {
    return take_ && recording() && take_->waiting.load();
}
bool Engine::finishingPunch() const {
    return take_ && recording() && take_->finishing.load() && !recordingStopPending();
}
int Engine::countInBeats() const {
    if(!take_ || !recording()) return 0;
    const auto left=take_->leadLeft.load();
    if(!left) return 0;
    // Display the beat being heard, including a fractional frames-per-beat.
    const auto beat=take_->framesPerBeat;
    return std::max(1,int(std::lround(take_->leadFrames/beat))-
                      int(std::floor((take_->leadFrames-left+.5)/beat)));
}

void Engine::setRecording(bool recording,int countInBars) {
    if (!recording) {
        if (recording_.exchange(false)) finalizeTakes();
        return;
    }
    if (recording_.load()) return;
    lastTakeCount_=0;
    if (!project_ || !(sampleRate_>=1 && sampleRate_<=384000)) {
        takeStatus_="Cannot record at this sample rate";
        return;
    }
    try {
        auto slot=std::make_unique<RecSlot>();
        slot->rate=int(std::round(sampleRate_));
        slot->punchIn=project_->punchIn;slot->punchOut=project_->punchOut;
        slot->inQ=project_->loopStart;slot->outQ=project_->loopEnd;
        if((slot->punchIn && (!std::isfinite(slot->inQ) || slot->inQ<0)) ||
           (slot->punchOut && (!std::isfinite(slot->outQ) || slot->outQ<=0)) ||
           (slot->punchIn && slot->punchOut && slot->outQ<=slot->inQ)) {
            takeStatus_="Set a valid punch range on the ruler";
            return;
        }
        if(slot->punchOut && playhead_.load()>=slot->outQ) {
            takeStatus_="Move the playhead before punch out";
            return;
        }
        slot->waiting.store(slot->punchIn && playhead_.load()<slot->inQ);
        if(!playing() && (countInBars==1 || countInBars==2 || countInBars==4)) {
            slot->framesPerBeat=sampleRate_*60./std::max(1.,double(project_->bpm))*4./std::max(1,project_->denominator);
            slot->leadFrames=std::llround(slot->framesPerBeat*std::clamp(project_->numerator,1,64)*countInBars);
            slot->leadLeft.store(slot->leadFrames);
        }
        slot->latencyFrames=std::min(slot->rate,recordingLatencyFrames_.load());
        for (const auto& t:project_->tracks) if (t.arm) {
            if (t.type==TrackType::Audio) slot->audioTargets.emplace_back(t.id,t.inputSource);
            if (t.type==TrackType::Midi) slot->midiTargets.push_back(t.id);
        }
        if (!slot->midiTargets.empty()) slot->notes.resize(65536);
        if (!slot->audioTargets.empty()) slot->prepareAudio();
        take_=std::move(slot);
    } catch (const std::bad_alloc&) {
        takeStatus_="Not enough memory for a take";
        return;
    } catch (const std::system_error&) {
        takeStatus_="Cannot start recording worker";
        return;
    }
    takeStatus_.clear();
    midiOverflow_.store(false);
    takeStop_.store(TakeStop::None);
    tabMonitor.stop();
    stopPreview();
    recording_.store(true);
    activeTake_.store(take_.get());
    // A MIDI note-off from the previous pass might now be suppressed.
    if(playing_.load() && !take_->punch()) {
        if(auto* graph=acquire()) for(auto& node:graph->nodes)
            if(node->type==TrackType::Midi && node->arm.load() &&
               std::any_of(node->clips.begin(),node->clips.end(),[](const Clip& c){return !c.takeId.empty();}))
                node->releaseNotes.store(true);
        releaseGraph();
    }
}

// Calculate one half-open capture window in hardware-buffer coordinates.
// Countdown freezes transport. Pre-roll advances it with the old comp playing.
// Only [first, last) reaches the MIDI writer and advances the take clock.
int Engine::captureWindow(RecSlot& take,Graph& graph,const float* input,int frames,double spq,int lead,int& first) {
    const double cursor=playhead_.load();
    const int pos=take.frames.load();
    // Match clip playback: the sample at IN is included and the first
    // sample at or beyond OUT is excluded. Compute both edges relative to
    // the same sample clock even if the locators fall between samples.
    const auto edge=[&](double q){return std::ceil((q-cursor)*spq-1e-8);};
    if(take.waiting.load()) {
        const double until=edge(take.inQ);
        first+=int(std::clamp(until,0.,double(frames-first)));
        // Retain notes still held on the downbeat, not pre-roll note events.
        // A release or retrigger precisely at IN supersedes a pending key.
        if(!take.midiTargets.empty()) for(int i=0;i<midiCount_;++i) {
            const auto& ev=midiBatch_[i];
            if(ev.offset<lead) continue;
            if(ev.offset>first) break;
            const int command=ev.status&0xf0;
            auto& keys=take.preroll[ev.screen?16:(ev.status&15)];
            if(command==0xb0 && (ev.d1==120 || ev.d1==123))
                for(auto& key:keys) key=0;
            else if((command==0x90 || command==0x80) && ev.d1<128 && ev.d2<128)
                keys[ev.d1]=ev.offset<first && command==0x90?ev.d2:0;
        }
        if(first==frames) return frames;
    }
    if(!pos) {
        // Starting from running playback can cross IN while the UI thread
        // prepares buffers. Never backdate a take across missed samples.
        take.startQ=take.waiting.exchange(false) && edge(take.inQ)>=0?take.inQ:cursor;
        if(take.punchOut) take.windowFrames=edge(take.outQ)-(first-lead);
        take.spq=spq;
        if(take.latencyFrames>0 && !take.audioTargets.empty() && input) {
            const PlaybackRoutes routes(graph,lowLatencyMonitoring_.load());
            take.latencyFrames+=routes.backingDelay(graph,take.startQ);
            if(take.punch()) take.latencyLeft=take.latencyFrames;
        }
    }
    int count=frames-first;
    bool ends=false;
    if(take.punchOut) {
        const double left=take.windowFrames-pos;
        if(left<=count) {ends=true;count=int(std::max(0.,left));}
    }
    const int last=first+captureInput(take,input?input+size_t(first)*2:nullptr,count,spq,first);
    if(ends && take.reason==TakeStop::None)
        take.finishPunch(input?input+size_t(last)*2:nullptr,frames-last);
    return last;
}

int Engine::captureInput(RecSlot& take,const float* input,int frames,double spq,int skip) {
    if (recordingStopPending()) return 0;
    if (take.midiTargets.empty() && take.audioTargets.empty()) {
        take.reason=TakeStop::NoTracks;
        return 0;
    }
    if (!take.audioTargets.empty() && !input) {
        take.reason=TakeStop::NoInput;
        return 0;
    }
    const int pos=take.frames.load();
    if (take.rate!=int(std::round(sampleRate_)) || spq!=take.spq) {
        take.reason=TakeStop::RateChange;
        return 0;
    }
    const int cap=take.capacityFrames();
    int count=std::min(frames,cap-pos);
    TakeStop reason=TakeStop::None;
    if(take.destination) {
        const int available=take.ready.load(std::memory_order_acquire)-pos;
        if(available<count) {
            count=available;
            reason=TakeStop::BufferUnderrun;
        }
    }
    // Record elapsed sample positions, not looped playhead positions. Each
    // pass follows the last in one linear clip, even for keys held over a wrap.
    if (!take.midiTargets.empty()) {
        if (midiOverflow_.exchange(false)) reason=TakeStop::MidiOverflow;
        if(!pos && take.punchIn && count) {
            for(int channel=0;channel<17;++channel)
                for(int pitch=0;pitch<128;++pitch) if(auto velocity=take.preroll[channel][pitch]) {
                    take.notes[take.count]={0,-1,pitch,velocity,channel};
                    take.held[channel][pitch]=++take.count;
                }
        }
        for (int i=0;i<midiCount_;++i) {
            auto ev=midiBatch_[i];
            if(ev.offset<skip) continue;
            ev.offset-=skip;
            if (ev.offset>=count) break;
            const int command=ev.status&0xf0;
            const int at=pos+ev.offset;
            auto& keys=take.held[ev.screen?16:(ev.status&15)];
            auto release=[&](int& key) {
                if (key) {
                    auto& note=take.notes[key-1];
                    std::atomic_ref<int>(note.end).store(std::max(note.start+1,at),std::memory_order_relaxed);
                    key=0;
                }
            };
            if (command==0xb0 && (ev.d1==120 || ev.d1==123)) {
                for (auto& key:keys) release(key);
                continue;
            }
            if ((command!=0x90 && command!=0x80) || ev.d1>127 || ev.d2>127) continue;
            int& key=keys[ev.d1];
            release(key);
            if (command==0x90 && ev.d2) {
                if (take.count==int(take.notes.size())) {
                    count=ev.offset;
                    reason=TakeStop::MidiOverflow;
                    break;
                }
                take.notes[take.count]={at,-1,ev.d1,ev.d2,ev.screen?16:(ev.status&15)};
                key=++take.count;
            }
        }
    }
    if (take.destination && count) take.writeAudio(input,count);
    if(!take.midiTargets.empty()) take.publishedNotes.store(take.count,std::memory_order_release);
    take.frames.store(pos+count,std::memory_order_release);
    if (reason!=TakeStop::None) take.reason=reason;
    else if (pos+count==cap) take.reason=TakeStop::Limit;
    return count;
}
void Engine::seek(double quarters) {
    selectionEnd_.store(-1);
    cancelLaunches();
    if (playing_.load()) {
        if (auto* g=acquire())
            for (auto& n:g->nodes) for(auto& d:n->devices) d->allNotesOff();
        releaseGraph();
    }
    playhead_.store(quarters);
    if (project_)
        project_->playhead = quarters;
}

float Engine::stripValue(const Track& track,bool pan) const {
    float level=pan?track.pan:track.volumeDb;
    if(!playing()) return level;
    Graph* g=acquire();
    if(g) if(auto* n=g->find(track.id)) {
        const float v=(pan?n->panTouch:n->gainTouch).read();
        if(v!=PlaybackValue::inactive) level=v;
    }
    releaseGraph();
    return level;
}
uint32_t Engine::scopeSource(const std::string& id) const {
    uint32_t key=0;
    if(auto* g=acquire()) if(auto* n=g->find(id)) key=n->scopeId;
    releaseGraph();
    return key;
}

PerformanceStats Engine::performance(const std::string& trackId) const {
    PerformanceStats result;
    if(offline_) return result;
    if(auto* g=acquire()) {
        const auto generation=performanceEpoch_.load(std::memory_order_relaxed);
        if(trackId.empty())
            result=g->timing->read(generation,g->bufferBytes.load(std::memory_order_relaxed));
        else if(auto* n=g->find(trackId))
            result=n->timing->read(generation,n->bufferBytes.load(std::memory_order_relaxed));
    }
    releaseGraph();
    return result;
}

void Engine::resetPerformance() {
    // Invalidate held history immediately. A pre-reset callback may still
    // finish, but its old generation cannot bring stale peaks back.
    performanceEpoch_.fetch_add(1,std::memory_order_relaxed);
}

Engine::StripMeter Engine::stripMeter(const std::string& id) const {
    StripMeter result;
    if(auto* g=acquire()) if(auto* n=g->find(id)) {
        result={n->meterL.load(),n->meterR.load(),n->heldPeak.load(),
                playing()?n->gainOwner.load():0,playing()?n->panOwner.load():0,n->inputPeak.load()};
    }
    releaseGraph();
    return result;
}
void Engine::resetStripPeak(const std::string& id) {
    if(auto* g=acquire()) if(auto* n=g->find(id)) {
        n->heldPeak.store(0);n->clipLamp.store(0);n->hold.store(0);
    }
    releaseGraph();
}
float Engine::meter(const std::string& trackId) const {
    Graph* g = acquire();
    float v = 0.f;
    if (g)
        for (auto& n : g->nodes)
            if (n->id == trackId)
                v = n->meter.load();
    releaseGraph();
    return v;
}
float Engine::holdMeter(const std::string& trackId) const {
    Graph* g = acquire();
    float v = 0.f;
    if (g)
        for (auto& n : g->nodes)
            if (n->id == trackId)
                v = n->hold.load();
    releaseGraph();
    return v;
}
bool Engine::clipLamp(const std::string& trackId) const {
    Graph* g = acquire();
    bool v = false;
    if (g)
        for (auto& n : g->nodes)
            if (n->id == trackId)
                v = n->clipLamp.load() != 0;
    releaseGraph();
    return v;
}

static Node* liveNode(Engine::Graph* g, const std::string& id) {
    if (!g)
        return nullptr;
    return g->find(id);
}

void Engine::setVolumeDb(const std::string& track, float db) {
    Graph* g = acquire();
    if (auto* n = liveNode(g, track))
        n->volumeDb.store(db);
    releaseGraph();
    if (project_)
        if (auto* t = project_->findTrack(track))
            t->volumeDb = db;
}
void Engine::setPan(const std::string& track, float pan) {
    Graph* g = acquire();
    if (auto* n = liveNode(g, track))
        n->pan.store(pan);
    releaseGraph();
    if (project_)
        if (auto* t = project_->findTrack(track))
            t->pan = pan;
}
void Engine::setMute(const std::string& track, bool v) {
    Graph* g = acquire();
    if (auto* n = liveNode(g, track))
        n->mute.store(v);
    releaseGraph();
    if (project_)
        if (auto* t = project_->findTrack(track))
            t->mute = v;
}
void Engine::setSolo(const std::string& track, bool v) {
    Graph* g = acquire();
    if (auto* n = liveNode(g, track))
        n->solo.store(v);
    releaseGraph();
    if (project_)
        if (auto* t = project_->findTrack(track))
            t->solo = v;
}
void Engine::setArm(const std::string& track, bool v) {
    Graph* g = acquire();
    if (auto* n = liveNode(g, track)) {
        if (n->arm.exchange(v) && !v)
            for (auto& d : n->devices) d->allNotesOff();
    }
    releaseGraph();
    if (project_)
        if (auto* t = project_->findTrack(track))
            t->arm = v;
}
void Engine::setSend(const std::string& track, const std::string& target, float db, bool pre) {
    Graph* g = acquire();
    if (auto* n = liveNode(g, track)) {
        for (auto& s : n->sends)
            if (s->target == target) {
                s->db.store(db);
                s->pre.store(pre);
            }
    }
    releaseGraph();
    if (project_)
        if (auto* t = project_->findTrack(track))
            for (auto& s : t->sends)
                if (s.target == target) {
                    s.levelDb = db;
                    s.pre = pre;
                }
}
bool Engine::canPlace(TrackType track,const DeviceState& state,std::string& error) {
    if(permitsInstruments(track)) return true;
    if(!acceptsNative(track,state.type)) {error=instrumentWarning;return false;}
    if(state.type=="effectrack" && !state.state.empty()) {
        RackLayout layout;
        if(!decodeRack(state.state,false,layout,error)) {
            error="Invalid audio effect rack. "+error;
            return false;
        }
    }
    if(state.type=="vst2" || state.type=="vst3") {
        if(!plugins_) {error="No plug-in host to verify audio effect";return false;}
        PluginInfo info;
        if(!plugins_->effectInfo(state.pluginPath,info,error)) {
            if(error!=instrumentWarning) error="Cannot verify audio effect. "+error;
            return false;
        }
    }
    return true;
}
std::string Engine::inactiveReason(const std::string& id) {
    std::string reason;
    auto* g=acquire();
    if(g) if(auto it=g->inactive.find(id);it!=g->inactive.end()) reason=it->second;
    releaseGraph();
    return reason;
}
size_t Engine::inactiveCount() {
    auto* g=acquire();
    auto count=g?g->inactive.size():0;
    releaseGraph();
    return count;
}
bool Engine::addDevice(const std::string& track, const std::string& type) {
    auto* t=project_?project_->findTrack(track):nullptr;
    if(!t || !acceptsNative(t->type,type) || type=="vst2" || type=="vst3") return false;
    DeviceState d;
    d.id = project_->newId("d");
    d.type = type;
    d.name = deviceDisplayName(type);
    t->devices.push_back(d);
    publishRack();
    return true;
}
bool Engine::addPlugin(const std::string& track, const std::string& path, std::string& error, const std::string& catalogName, int slot, const DeviceState* preset) {
    if (!project_ || !plugins_) {
        error = "no plugin host";
        return false;
    }
    auto* t = project_->findTrack(track);
    if (!t) {
        error = "missing track";
        return false;
    }
    DeviceState d;
    d.type = "vst3";
#ifdef _WIN32
    if(isLegacyPlugin(path)) d.type="vst2";
#endif
    PluginInfo info;
    if(!permitsInstruments(t->type)) {
        if(!plugins_->effectInfo(path,info,error)) return false;
    } else if(catalogName.empty() && !plugins_->probe(path,info,error)) return false;
    d.id = project_->newId("p");
    d.name = catalogName.empty()?info.name:catalogName;
    if(d.name.empty()) d.name=d.type;
    d.pluginPath = path;
    if(preset && preset->pluginPath==path) {
        d.state=preset->state;
        d.params=preset->params;
    }
    if (slot<0 || slot>int(t->devices.size())) slot=int(t->devices.size());
    t->devices.insert(t->devices.begin()+slot,d);
    publishRack();
    if (auto* live=device(d.id); !live || live->type=="missing") {
        t->devices.erase(t->devices.begin()+slot);
        publishRack();
        error="Cannot load this plug-in. Check the file or rescan.";
        return false;
    }
    return true;
}
void Engine::setBypass(const std::string& deviceId, bool bypass) {
    if(!inactiveReason(deviceId).empty()) return;
    if (auto* d = device(deviceId)) {
        d->bypass.store(bypass);
        if (d->effectivelyBypassed()) d->allNotesOff();
    }
    if (project_)
        if (auto* s = project_->findDevice(deviceId))
            s->bypass = bypass;
}
void Engine::setDeviceParam(const std::string& deviceId, const std::string& param, float value) {
    if(!inactiveReason(deviceId).empty()) return;
    if (auto* d = device(deviceId))
        if (auto* control = d->find(param))
            control->target.store(value, std::memory_order_relaxed);
    if (project_)
        if (auto* s = project_->findDevice(deviceId))
            s->params[param] = value;
}
Device* Engine::device(const std::string& id) {
    Graph* g = acquire();
    Device* found = nullptr;
    if (g)
        for (auto& n : g->nodes)
            for (auto& d : n->devices)
                if (d->id == id)
                    found = d.get();
    releaseGraph();
    return found;
}
void Engine::returnToArrangement() {
    cancelLaunches();
    if (auto* g = acquire())
        for (auto& n : g->nodes) if(n->cue->active.exchange(-1)>=0)
            for(auto& d:n->devices) d->allNotesOff();
    releaseGraph();
}

int Engine::activeSlot(const std::string& track) {
    auto* n=liveNode(acquire(),track);
    const int active=n?n->cue->active.load():-1;
    releaseGraph();
    return active;
}

int Engine::queuedSlot(const std::string& track) {
    auto* n=liveNode(acquire(),track);
    const int queued=n?LaunchCue::index(n->cue->requested.load()):-1;
    releaseGraph();
    return queued;
}

void Engine::cancelLaunches(const std::string& track) {
    if(auto* g=acquire()) for(auto& n:g->nodes)
        if(track.empty() || n->id==track) n->cue->requested.store(0);
    releaseGraph();
}

void Engine::launchScene(int scene,LaunchGrid grid) {
    Graph* g = acquire();
    bool fired=false;
    const double origin=playhead_.load();
    const bool schedule=grid!=LaunchGrid::Now && playing();
    const uint32_t next=launchSerial_.load()+1;
    if (g) {
        for (auto& n : g->nodes) {
            if (scene >= 0 && scene < static_cast<int>(n->slots.size()) && n->slots[scene]) {
                n->cue->requested.store(schedule?LaunchCue::token(next,scene,grid):0);
                if(!schedule) startSlot(*n,scene,origin);
                fired=true;
            }
        }
    }
    if(schedule && fired) launchSerial_.store(next);
    releaseGraph();
    if(fired) play();
}
void Engine::launchSlot(const std::string& track, int scene,LaunchGrid grid) {
    Graph* g = acquire();
    bool fired=false;
    if (auto* n = liveNode(g, track)) {
        if(scene<0) {
            n->cue->requested.store(0);
            if(n->cue->active.exchange(-1)>=0)
                for(auto& d:n->devices) d->allNotesOff();
        } else if(scene<int(n->slots.size()) && n->slots[scene]) {
            if(grid==LaunchGrid::Now || !playing()) {
                n->cue->requested.store(0);
                startSlot(*n,scene,playhead_.load());
            } else {
                const uint32_t next=launchSerial_.load()+1;
                n->cue->requested.store(LaunchCue::token(next,scene,grid));
                launchSerial_.store(next);
            }
            fired=true;
        }
    }
    releaseGraph();
    if(fired) play();
}

void Engine::finalizeTakes() {
    if (!project_)
        return;
    if (take_) {
        // Detach first, then wait only on the UI side. A callback that starts
        // after this point can no longer acquire a pointer to these buffers.
        activeTake_.store(nullptr);
        while (processing_.load()) std::this_thread::yield();
        screenR_.store(screenW_.load());
        auto take=std::move(take_);
        take->finishAudio();
        const int duration=take->frames.load();
        const auto reason=takeStop_.exchange(TakeStop::None);
        std::shared_ptr<Media> media;
        auto commit=[&](const std::string& target,bool midi,InputSource source=InputSource::Stereo) {
            const int frames=midi?duration:take->audioFrames.load();
            auto* track=project_->findTrack(target);
            if (!track || track->type!=(midi?TrackType::Midi:TrackType::Audio) || !frames) return;
            Clip clip;
            clip.startQ=take->startQ;
            // Keep the edit edge on its musical locator rather than leaving
            // a fractional-sample sliver of the old comp at the right.
            clip.lengthQ=reason==TakeStop::PunchOut?take->outQ-clip.startQ:frames/take->spq;
            clip.name=midi?"MIDI take":"Audio take";
            clip.color=track->color;
            if (midi) {
                clip.notes.reserve(take->count);
                for(int i=0;i<take->count;++i) {
                    const auto& note=take->notes[i];
                    if (note.start>=frames) break;
                    if(track->midiChannel && note.channel!=16 && note.channel+1!=track->midiChannel)continue;
                    const int end=note.end<0?frames:std::min(frames,note.end);
                    clip.notes.push_back({note.start/take->spq,(end-note.start)/take->spq,
                                          note.pitch,note.velocity/127.f});
                }
                if (clip.notes.empty()) return;
            } else {
                // Trim pre-zero samples non-destructively. Retain a selectable
                // clip and the complete recording even for sub-latency takes.
                const double aligned=take->punch()?clip.startQ:clip.startQ-take->latencyFrames/take->spq;
                clip.startQ=std::max(0.,aligned);
                clip.offsetQ=std::clamp(-aligned,0.,(frames-1)/take->spq);
                clip.lengthQ-=clip.offsetQ;
                if (!media) {
                    media=std::make_shared<Media>();
                    media->id=project_->newId("rec");
                    media->sampleRate=take->rate;
                    media->channels=2;
                    take->samples.resize(size_t(frames)*2);
                    // Compact short takes. On memory pressure retain the
                    // original storage rather than lose a valid capture.
                    if(take->samples.size()<take->samples.capacity()*3/4) {
                        try {take->samples.shrink_to_fit();}
                        catch(const std::bad_alloc&) {}
                    }
                    media->interleaved=std::move(take->samples);
                    project_->media[media->id]=media;
                }
                clip.mediaId=media->id;
                clip.recordedSource=source;
                if(source!=InputSource::Stereo) clip.name+=source==InputSource::Left?" L":source==InputSource::Right?" R":" Mono";
            }
            clip.id=project_->newId("c");
            track->clips.push_back(std::move(clip));
            ++lastTakeCount_;
        };
        for (const auto& [id,source]:take->audioTargets) commit(id,false,source);
        for (const auto& id:take->midiTargets) commit(id,true);
        switch(reason) {
            case TakeStop::PunchOut: takeStatus_="Punch out";break;
            case TakeStop::NoInput: takeStatus_="No audio input"; break;
            case TakeStop::Limit: takeStatus_=std::to_string(take->limitSeconds)+" s take limit"; break;
            case TakeStop::BufferUnderrun: takeStatus_="Recording buffer exhausted"; break;
            case TakeStop::MidiOverflow: takeStatus_="MIDI buffer full"; break;
            case TakeStop::NoTracks: takeStatus_="No armed tracks"; break;
            case TakeStop::RateChange: takeStatus_="Sample rate or tempo changed"; break;
            case TakeStop::None: takeStatus_.clear(); break;
        }
        if (!takeStatus_.empty()) takeStatus_+="  /  ";
        if (lastTakeCount_) {
            takeStatus_+="Recorded "+std::to_string(lastTakeCount_)+(lastTakeCount_==1?" clip":" clips");
            publish(true);
        } else {
            takeStatus_+=take->waiting.load()?"Punch canceled before IN":
                duration?(take->audioTargets.empty()?"No MIDI notes captured":"No aligned input captured"):
                take->leadFrames && reason==TakeStop::None?"Count-in canceled":"No frames captured";
        }
    }
    // Preserve open plug-in editors and release playback overrides immediately,
    // even if no further audio will run on the stopped backend.
    if(auto* current=acquire()) {
        current->releaseTouches();
        for(auto& node:current->nodes) {
            node->gainTouch.write(PlaybackValue::inactive);
            node->panTouch.write(PlaybackValue::inactive);
            for(auto& device:node->devices) {
                device->playbackInput.write(PlaybackValue::inactive);
                device->playbackOutput.write(PlaybackValue::inactive);
                device->playbackBypass.write(PlaybackValue::inactive);
                for(auto& p:device->params) p.playback.write(PlaybackValue::inactive);
            }
        }
    }
    releaseGraph();
}

Project Engine::portableSnapshot() {
    Project copy=*project_;
    copy.playhead=playhead_.load();
    capturePluginStates(copy);
    auto collect=[&](Track& track){
        for(auto& d:track.devices)if(d.type=="sampler") {
            auto* sampler=device(d.id);
            if(!sampler)continue;
            auto* samples=customSamplerAudio(*sampler);
            if(!samples || samples->empty())continue;
            auto audio=std::make_shared<Media>();
            audio->id=copy.newId("sample");
            audio->sampleRate=48000;audio->channels=1;audio->interleaved=*samples;
            copy.media[audio->id]=audio;
            d.state=std::string(samplerMediaPrefix)+audio->id;
        }
    };
    for(auto& t:copy.tracks)collect(t);
    collect(copy.master);
    return copy;
}
bool Engine::saveProject(const std::string& folder) {
    if (!project_)
        return false;
    capturePluginStates(*project_);
    project_->playhead = playhead_.load();
    return project_->saveToFolder(folder);
}
bool Engine::loadProject(const std::string& folder) {
    auto p = std::make_shared<Project>();
    if (!p->loadFromFolder(folder))
        return false;
    setProject(p);
    return true;
}
std::unique_ptr<Engine> Engine::analysisRenderer(const Clip* only) {
    if(!project_ || recording() || block_<=0) return {};
    std::shared_ptr<Project> copy;
    if(only) {
        auto found=project_->media.find(only->mediaId);
        if(found==project_->media.end() || !found->second) return {};
        copy=std::make_shared<Project>(Project::makeEmpty());
        copy->bpm=project_->bpm;
        copy->media.emplace(*found);
        copy->master.volumeDb=0;
        copy->master.devices.clear();
        Track source;
        source.id="source"; source.output="master";
        source.clips.push_back(*only);
        source.clips.front().startQ=0;
        source.clips.front().automation.clear();
        copy->tracks={std::move(source)};
    } else {
        copy=std::make_shared<Project>(*project_);
        capturePluginStates(*copy);
    }
    copy->metronome=copy->loop=copy->master.solo=false;
    for(auto& track:copy->tracks) track.solo=false;
    auto ghost=std::make_unique<Engine>();
    ghost->offline_=true;
    ghost->plugins_=plugins_;
    ghost->sampleRate_=sampleRate_;
    ghost->block_=block_;
    ghost->setProject(copy);
    ghost->prepare(sampleRate_,block_);
    ghost->seek(0);
    ghost->play();
    return ghost;
}

bool Engine::renderToWav(const std::string& path) {
    ExportReport report;
    return renderToWav(path,ExportOptions{},report);
}

bool Engine::renderToWav(const std::string& path,const ExportOptions& options,ExportReport& report) {
    namespace fs=std::filesystem;
    report={};
    if (!project_ || recording() || path.empty() || block_<=0 || !std::isfinite(sampleRate_) ||
        sampleRate_<1 || sampleRate_>768000 || !std::isfinite(project_->bpm) || project_->bpm<1 ||
        !std::isfinite(options.tailSeconds) || options.tailSeconds<0 || options.tailSeconds>30) return false;
    double last=0;
    for (const auto& track:project_->tracks) {
        const double extra=std::max(0.,sampleOffsetQ(track,project_->bpm,sampleRate_));
        for (const auto& clip:track.clips) last=std::max(last,clip.startQ+clip.lengthQ+extra);
    }
    const double start=options.loopRange?project_->loopStart:0;
    const double end=options.loopRange?project_->loopEnd:last;
    const double spq=sampleRate_*60.0/project_->bpm;
    if (!(last>0 && start>=0 && end>start && end*spq+options.tailSeconds*sampleRate_<=125000000)) return false;
    const int first=int(std::round(start*spq)), limit=int(std::round(end*spq));
    const int tail=int(std::round(options.tailSeconds*sampleRate_));
    if(limit<=first) return false;
    auto copy = std::make_shared<Project>(*project_);
    capturePluginStates(*copy);
    copy->metronome = false;
    copy->loop = false;
    if(!options.audition) copy->master.solo=false;
    for(auto& track:copy->tracks) {
        if(!options.audition) track.solo=false;
        if(!tail) continue;
        const double shift=sampleOffsetQ(track,copy->bpm,sampleRate_);
        std::erase_if(track.clips,[&](const Clip& clip){return clip.startQ+shift>=end;});
        // Release sustained notes at the cut without shifting clip fades or
        // local automation. Let the instrument and send returns ring out.
        for(auto& clip:track.clips) {
            const double boundary=std::min(clip.lengthQ,(limit-.5)/spq-clip.startQ-shift);
            std::erase_if(clip.notes,[&](const Note& n){return n.startQ>=boundary;});
            for(auto& note:clip.notes) note.lengthQ=std::min(note.lengthQ,boundary-note.startQ);
        }
    }
    Engine ghost;
    ghost.offline_ = true;
    ghost.plugins_ = plugins_;
    ghost.sampleRate_ = sampleRate_;
    ghost.block_ = block_;
    ghost.setProject(copy);
    ghost.prepare(sampleRate_, block_);
    ghost.seek(0);
    ghost.play();
    const int total=limit-first+tail;
    std::vector<float> interleaved(static_cast<size_t>(total) * 2);
    std::vector<float> block(static_cast<size_t>(block_) * 2);
    // Pre-roll the private graph so a selection can begin inside a held
    // note, a reverb decay or an automated device's smoothing ramp.
    for(int done=0;done<limit+tail;) {
        if(done==limit) {
            // Disconnect media in the private graph but retain note-offs
            // scheduled for the first tail sample and all effect state.
            for(auto& node:ghost.published_.load()->nodes)
                for(auto& clip:node->clips) clip.mediaId.clear();
        }
        const int next=done<limit?limit:limit+tail;
        const int n=std::min(block_,next-done);
        ghost.process(block.data(),nullptr,n);
        for(int i=std::max(0,first-done);i<n;++i) for(int ch=0;ch<2;++ch) {
            const float sample=block[2*i+ch];
            if(!std::isfinite(sample)) return false;
            report.peak=std::max(report.peak,std::abs(sample));
            interleaved[2*(done+i-first)+ch]=sample;
        }
        done+=n;
    }
    // Keep an existing bounce intact if the write, close or rename fails.
    const auto destination=fs::u8path(path);
    const auto temporary=destination.parent_path()/("ghovlz-"+
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".wav.tmp");
    std::error_code ec;
    if(fs::exists(temporary,ec) || ec) return false;
    std::ofstream out(temporary,std::ios::binary);
    if(!out) return false;
    const bool written=writeWav24(out,interleaved.data(),2,total,int(sampleRate_));
    out.close();
    if(written && out) fs::rename(temporary,destination,ec);
    if(!written || !out || ec) {
        fs::remove(temporary,ec);
        return false;
    }
    report.frames=total;
    return true;
}

} // namespace ghovlz
