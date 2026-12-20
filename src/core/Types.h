#pragma once

#include "core/RtGuard.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace ghovlz {

struct AudioBuffer {
    int channels = 0;
    int frames = 0;
    std::vector<float> data;

    AudioBuffer() = default;
    AudioBuffer(int ch, int n) { resize(ch, n); }

    void resize(int ch, int n) {
        channels = std::max(0, ch);
        frames = std::max(0, n);
        const size_t need = static_cast<size_t>(channels) * static_cast<size_t>(frames);
        if (data.size() < need)
            data.resize(need);
        std::fill(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(need), 0.f);
    }
    void clear() {
        const size_t need = static_cast<size_t>(channels) * static_cast<size_t>(frames);
        std::fill(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(std::min(need, data.size())), 0.f);
    }
    float* ch(int c) { return data.data() + static_cast<size_t>(c) * static_cast<size_t>(frames); }
    const float* ch(int c) const { return data.data() + static_cast<size_t>(c) * static_cast<size_t>(frames); }
    void addFrom(const AudioBuffer& src, float gain = 1.f) {
        const int nch = std::min(channels, src.channels);
        const int n = std::min(frames, src.frames);
        for (int c = 0; c < nch; ++c) {
            float* d = ch(c);
            const float* s = src.ch(c);
            for (int i = 0; i < n; ++i)
                d[i] += s[i] * gain;
        }
    }
    float peak() const {
        float p = 0.f;
        for (float s : data)
            p = std::max(p, std::abs(s));
        return p;
    }
};

struct MidiEvent {
    int sample = 0;
    uint8_t status = 0;
    uint8_t data1 = 0;
    uint8_t data2 = 0;
    bool isNoteOn() const { return (status & 0xF0) == 0x90 && data2 > 0; }
    bool isNoteOff() const { return (status & 0xF0) == 0x80 || ((status & 0xF0) == 0x90 && data2 == 0); }
};

struct MidiBuffer {
    std::vector<MidiEvent> events;
    void clear() { events.clear(); }
    void add(int sample, uint8_t status, uint8_t d1, uint8_t d2) { events.push_back({sample, status, d1, d2}); }
};

// The manual value belongs to the editor. Only the audio thread publishes
// the optional playback value. A finite sentinel also works with fast-math.
struct PlaybackValue {
    static constexpr float inactive = std::numeric_limits<float>::max();
    std::atomic<float> value {inactive};
    // Gesture monitoring has its own UI-written slot. The audio thread can
    // keep advancing the underlying lane throughout a touch.
    std::atomic<float> touch {inactive};
    float read() const {
        const float held=touch.load(std::memory_order_relaxed);
        return held==inactive ? value.load(std::memory_order_relaxed) : held;
    }
    void setTouch(float v) { touch.store(v,std::memory_order_relaxed); }
    void write(float v) { value.store(v,std::memory_order_relaxed); }
    float resolve(const std::atomic<float>& manual) const {
        const float v=read();
        return v==inactive ? manual.load(std::memory_order_relaxed) : v;
    }
};

struct Param {
    std::string id;
    std::string name;
    float minV = 0.f;
    float maxV = 1.f;
    float value = 0.f;
    float skew = 1.f;
    // Audio thread reads target and writes smoothed. The message thread writes
    // target only. smoothed is snapped from set() when no callback is running.
    std::atomic<float> target {0.f};
    float smoothed = 0.f;
    std::vector<std::string> choices;
    int stepCount = 0;
    PlaybackValue playback;
    bool wasAutomated = false;
    int steps() const { return choices.empty() ? stepCount : int(choices.size())-1; }
    bool automated() const { return playback.read()!=PlaybackValue::inactive; }
    float effectiveTarget() const { return playback.resolve(target); }

    Param() = default;
    Param(const Param& o)
        : id(o.id), name(o.name), minV(o.minV), maxV(o.maxV), value(o.value), skew(o.skew),
          target(o.target.load(std::memory_order_relaxed)), smoothed(o.smoothed), choices(o.choices), stepCount(o.stepCount) {}
    Param& operator=(const Param& o) {
        if (this != &o) {
            id = o.id;
            name = o.name;
            minV = o.minV;
            maxV = o.maxV;
            value = o.value;
            skew = o.skew;
            target.store(o.target.load(std::memory_order_relaxed), std::memory_order_relaxed);
            smoothed = o.smoothed;
            choices = o.choices;
            stepCount = o.stepCount;
            playback.write(PlaybackValue::inactive);
            wasAutomated = false;
        }
        return *this;
    }
    Param(Param&& o) noexcept
        : id(std::move(o.id)), name(std::move(o.name)), minV(o.minV), maxV(o.maxV), value(o.value), skew(o.skew),
          target(o.target.load(std::memory_order_relaxed)), smoothed(o.smoothed), choices(std::move(o.choices)), stepCount(o.stepCount) {}
    Param& operator=(Param&& o) noexcept {
        if (this != &o) {
            id = std::move(o.id);
            name = std::move(o.name);
            minV = o.minV;
            maxV = o.maxV;
            value = o.value;
            skew = o.skew;
            target.store(o.target.load(std::memory_order_relaxed), std::memory_order_relaxed);
            smoothed = o.smoothed;
            choices = std::move(o.choices);
            stepCount = o.stepCount;
            playback.write(PlaybackValue::inactive);
            wasAutomated = false;
        }
        return *this;
    }

    float norm() const {
        if (!choices.empty()) {
            const float span = static_cast<float>(std::max<int>(1, static_cast<int>(choices.size()) - 1));
            return std::clamp(value / span, 0.f, 1.f);
        }
        const float span = maxV - minV;
        float t = span == 0.f ? 0.f : (value - minV) / span;
        t = std::clamp(t, 0.f, 1.f);
        if (skew != 1.f && skew > 0.f)
            t = std::pow(t, skew);
        return t;
    }
    void setNorm(float t) {
        t = std::clamp(t, 0.f, 1.f);
        if (!choices.empty()) {
            value = std::round(t * static_cast<float>(choices.size() - 1));
            return;
        }
        if (skew != 1.f && skew > 0.f)
            t = std::pow(t, 1.f / skew);
        value = minV + t * (maxV - minV);
    }
};

inline float dbToGain(float db) {
    if (db <= -100.f)
        return 0.f;
    return std::pow(10.f, db / 20.f);
}
inline float gainToDb(float g) {
    return 20.f * std::log10(std::max(g, 1.0e-8f));
}

// The audio thread publishes linear sample peaks. The UI converts to dBFS
// and can clear the latched maxima without blocking a callback.
struct StereoMeter {
    std::atomic<float> peak[2]{}, held[2]{};
    void reset() {
        for (auto& h : held) h.store(0, std::memory_order_relaxed);
    }
    void measure(const AudioBuffer& a, float decay) {
        for (int c=0;c<2;++c) {
            const float* data=a.ch(std::min(c,a.channels-1));
            float value=0;
            for (int i=0;i<a.frames;++i) value=std::max(value,std::abs(data[i]));
            peak[c].store(std::max(value,decay*peak[c].load(std::memory_order_relaxed)),std::memory_order_relaxed);
            if (value>held[c].load(std::memory_order_relaxed)) held[c].store(value,std::memory_order_relaxed);
        }
    }
};

class Device {
public:
    virtual ~Device() = default;
    // Read-only taps for the current process block. The host owns the buffers.
    virtual int outputBuses() const { return 1; }
    virtual void mixOutput(int,AudioBuffer&) const {}
    // UI-thread estimate. Count only storage whose layout is stable during
    // playback. Third-party plug-ins expose their host controls, not their heap.
    virtual size_t workingBytes() const { return sizeof(Device)+controlBytes(); }
    size_t controlBytes() const {
        size_t bytes=params.capacity()*sizeof(Param);
        for(const auto& p:params) bytes+=p.choices.capacity()*sizeof(std::string);
        return bytes;
    }
    std::string id;
    std::string type;
    std::string name;
    std::atomic<bool> bypass {false};
    StereoMeter inputMeter, outputMeter;
    std::atomic<float> inputTrim{0}, outputTrim{0};
    PlaybackValue playbackInput, playbackOutput, playbackBypass;
    float effectiveInputTrim() const { return playbackInput.resolve(inputTrim); }
    float effectiveOutputTrim() const { return playbackOutput.resolve(outputTrim); }
    bool effectivelyBypassed() const {
        const float v=playbackBypass.read();
        return v==PlaybackValue::inactive ? bypass.load(std::memory_order_relaxed) : v>=.5f;
    }
    bool wasBypassed=false;
    float priorInput = -1, priorOutput = -1;
    virtual Device* internalFx(int) {return nullptr;}
    static void applyTrim(AudioBuffer& a, float db, float& previous) {
        if (db==0.f && previous==1.f) return;
        const float gain=dbToGain(db);
        if (previous<0) previous=gain;
        const float delta=(gain-previous)/a.frames;
        for (int c=0;c<a.channels;++c) {
            auto* samples=a.ch(c);
            for (int i=0;i<a.frames;++i) samples[i]*=previous+(i+1)*delta;
        }
        previous=gain;
    }
    void processMetered(AudioBuffer& a, MidiBuffer& midi, double sampleRate) {
        if (a.frames<1 || a.channels<1) return;
        const bool off=effectivelyBypassed();
        if (off && !wasBypassed) allNotesOff();
        wasBypassed=off;
        const float decay=std::exp(-2.76f*a.frames/float(sampleRate));
        if (!off) applyTrim(a,effectiveInputTrim(),priorInput);
        inputMeter.measure(a,decay);
        if (!off) {
            process(a,midi);
            applyTrim(a,effectiveOutputTrim(),priorOutput);
        }
        outputMeter.measure(a,decay);
    }
    std::vector<Param> params;

    Param* find(const char* pid) {
        if (!pid)
            return nullptr;
        for (auto& p : params)
            if (p.id == pid)
                return &p;
        return nullptr;
    }
    const Param* find(const char* pid) const {
        if (!pid)
            return nullptr;
        for (const auto& p : params)
            if (p.id == pid)
                return &p;
        return nullptr;
    }
    Param* find(const std::string& pid) { return find(pid.c_str()); }
    const Param* find(const std::string& pid) const { return find(pid.c_str()); }
    // Message-thread lookup. The audio callback uses at(), which does not
    // compare names. Calling get() from the callback is a real-time hit.
    float get(const char* pid) const {
        if (rtGuardActive())
            rtGuardHit("param-name");
        if (const auto* p = find(pid))
            return p->effectiveTarget();
        return 0.f;
    }
    float get(const std::string& pid) const { return get(pid.c_str()); }
    float at(int index) {
        if (index < 0 || index >= static_cast<int>(params.size()))
            return 0.f;
        auto& p = params[static_cast<size_t>(index)];
        const float t = p.effectiveTarget();
        const bool active=p.automated();
        if (active || p.wasAutomated || p.steps()>0) p.smoothed=t;
        else p.smoothed += (t - p.smoothed) * .35f;
        p.wasAutomated=active;
        return p.smoothed;
    }
    void set(const char* pid, float v) {
        if (auto* p = find(pid)) {
            p->value = v;
            p->target.store(v, std::memory_order_relaxed);
            if (!rtGuardActive())
                p->smoothed = v;
        }
    }
    void set(const std::string& pid, float v) { set(pid.c_str(), v); }

    virtual void prepare(double sampleRate, int maxBlock) = 0;
    virtual void process(AudioBuffer& audio, MidiBuffer& midi) = 0;
    virtual void previewNote(int) {}
    virtual void allNotesOff() {}
    virtual int latency() const { return 0; }
    virtual void loadSample(const float*, int, int) {}
    virtual std::string pluginState() const { return {}; }
    virtual void setPluginState(const std::string&) {}
};

struct AnalyzerSnapshot {
    float spectrum[256] {};
    float scope[512] {};
    float correlation = 0.f;
    float momentaryLufs = -70.f;
    float peakDb = -100.f;
};

} // namespace ghovlz
