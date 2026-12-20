#pragma once

#include "audio/AudioSettings.h"

namespace ghovlz {

class Engine;

class AudioIO {
public:
    AudioIO();
    ~AudioIO();
    AudioIO(const AudioIO&) = delete;
    AudioIO& operator=(const AudioIO&) = delete;

    bool open(Engine* engine, int sampleRate = 48000);
    bool open(Engine* engine, const AudioSettings& settings);
    void close();
    void pump(const float* input = nullptr);
    void noteStopped();
    bool recover();
    bool needsReopen() const;
    bool running() const { return running_; }
    bool hasInput() const { return running_ && inputAvailable_; }
    const char* backendName() const { return backend_; }
    const AudioSettings& settings() const { return settings_; }
    void setOwner(void* owner) {owner_=owner;}
    const std::string& error() const {return error_;}
    AsioRuntime asioState() const;
    bool showAsioPanel();
    bool refreshLatency();
    bool enumerate(AudioDevices& endpoints);
    std::string playbackName() const;
    std::string captureName() const;
    double playbackPeriodMs() const;

private:
    struct Impl;
    Impl* impl_ = nullptr;
    Engine* engine_ = nullptr;
    void* owner_=nullptr;
    std::string error_;
    AudioSettings settings_;
    bool running_ = false;
    bool inputAvailable_ = false;
    const char* backend_ = "Off";
};

} // namespace ghovlz
