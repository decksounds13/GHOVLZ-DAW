#include "audio/AudioIO.h"
#include "audio/SignalGuard.h"

#include "audio/AsioBackend.h"
#include "engine/Engine.h"

#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace ghovlz {

struct DeviceBridge {
    Engine* engine = nullptr;
    std::atomic<bool>* needsReopen = nullptr;
};

struct AudioIO::Impl {
    ma_context context {};
    ma_device device {};
    bool contextReady = false;
    bool inited = false;
    std::atomic<bool> needsReopen{false};
    DeviceBridge bridge;
    FakeBackend fake;
    AsioBackend asio;
    ma_device_id playback {};
    ma_device_id capture {};
    bool havePlayback = false;
    bool haveCapture = false;
};

static void audioCallback(ma_device* device, void* output, const void* input, ma_uint32 frameCount) {
    auto* bridge = static_cast<DeviceBridge*>(device->pUserData);
    if (!bridge || !bridge->engine || !output)
        return;
    bridge->engine->process(static_cast<float*>(output), static_cast<const float*>(input), static_cast<int>(frameCount));
    guardHardwareOutput(static_cast<float*>(output),size_t(frameCount)*2);
}

static void notifyCallback(const ma_device_notification* notification) {
    auto* bridge = static_cast<DeviceBridge*>(notification->pDevice->pUserData);
    if (!bridge || !bridge->needsReopen)
        return;
    // A rerouted stream is already up on the selected system default.
    // Only a stopped stream needs recovery. The UI also checks named IDs.
    if (notification->type == ma_device_notification_type_stopped)
        *bridge->needsReopen = true;
}

AudioIO::AudioIO() : impl_(new Impl) {}

// miniaudio compares the full ID byte array. Persist only a fingerprint
// and resolve against fresh enumeration on every open, never a list index.
static std::string endpointId(const ma_device_id& id,ma_backend backend) {
    std::uint64_t hash=14695981039346656037ULL^std::uint64_t(backend);
    auto bytes=reinterpret_cast<const unsigned char*>(&id);
    for(size_t i=0;i<sizeof(id);++i) hash=(hash^bytes[i])*1099511628211ULL;
    return std::to_string(hash);
}

bool AudioIO::enumerate(AudioDevices& endpoints) {
    endpoints=AudioDevices{};
    AsioBackend::enumerate(endpoints);
    ma_context temporary{};
    auto* context=impl_->contextReady?&impl_->context:&temporary;
    if(context==&temporary && ma_context_init(nullptr,0,nullptr,context)!=MA_SUCCESS) return false;
    ma_device_info *output=nullptr,*input=nullptr;
    ma_uint32 outputCount=0,inputCount=0;
    const bool ok=ma_context_get_devices(context,&output,&outputCount,&input,&inputCount)==MA_SUCCESS;
    if(ok) {
        auto append=[&](auto& list,ma_device_info* devices,ma_uint32 count) {
            for(ma_uint32 i=0;i<count;++i) {
                auto id=endpointId(devices[i].id,context->backend);
                std::string name=devices[i].name;
                for(ma_uint32 j=0;j<count;++j) if(i!=j && name==devices[j].name) {
                    name+="  (#"+std::to_string(i+1)+")";break;
                }
                list.push_back({id,name});
            }
        };
        append(endpoints.outputs,output,outputCount);
        append(endpoints.inputs,input,inputCount);
    }
    if(context==&temporary) ma_context_uninit(context);
    return ok;
}

AsioRuntime AudioIO::asioState() const {return impl_->asio.state();}
bool AudioIO::showAsioPanel() {return impl_->asio.showPanel();}
bool AudioIO::refreshLatency() {return impl_->asio.refreshLatency();}
std::string AudioIO::playbackName() const {
    if(settings_.backend=="asio") return impl_->asio.name();
    return impl_->inited?impl_->device.playback.name:"";
}
std::string AudioIO::captureName() const {
    if(hasInput() && settings_.backend=="asio") return impl_->asio.name();
    return impl_->inited && hasInput()?impl_->device.capture.name:"";
}
double AudioIO::playbackPeriodMs() const {
    if(running_ && settings_.backend=="asio") return 1000.*asioState().frames/settings_.sampleRate;
    const auto& output=impl_->device.playback;
    return impl_->inited && output.internalSampleRate?
        1000.*output.internalPeriodSizeInFrames/output.internalSampleRate:0.;
}

AudioIO::~AudioIO() {
    close();
    delete impl_;
}

bool AudioIO::open(Engine* engine, int sampleRate) {
    AudioSettings settings;
    settings.sampleRate = sampleRate;
    settings.backend = "wasapi";
    return open(engine, settings);
}

bool AudioIO::open(Engine* engine, const AudioSettings& settings) {
    close();
    impl_->needsReopen.store(false);
    error_.clear();
    engine_ = engine;
    settings_ = settings;
    if (settings_.backend == "fake") {
        running_ = impl_->fake.open(engine, settings_);
        inputAvailable_ = running_;
        backend_ = "Fake";
        return running_;
    }
    if (settings_.backend == "asio") {
        error_=impl_->asio.open(engine,settings_,owner_);
        running_=error_.empty();
        inputAvailable_ = impl_->asio.hasInput();
        backend_ = running_ ? "ASIO" : "Off";
        return running_;
    }
    if (ma_context_init(nullptr, 0, nullptr, &impl_->context) != MA_SUCCESS) {
        backend_ = "Off";
        return false;
    }
    impl_->contextReady = true;
    ma_device_info* playback = nullptr;
    ma_uint32 playbackCount = 0;
    ma_device_info* capture = nullptr;
    ma_uint32 captureCount = 0;
    ma_context_get_devices(&impl_->context, &playback, &playbackCount, &capture, &captureCount);
    auto match = [&](ma_device_info* list, ma_uint32 count, ma_device_id& id,const std::string& requested) {
        if (settings_.device.empty() && requested.empty())
            return false;
        for (ma_uint32 i = 0; i < count; ++i) {
            if (requested.empty()?settings_.device==list[i].name:requested==endpointId(list[i].id,impl_->context.backend)) {
                id = list[i].id;
                return true;
            }
        }
        return false;
    };
    const bool playbackOnly=settings_.inputId=="off";
    impl_->havePlayback = match(playback, playbackCount, impl_->playback,settings_.outputId);
    impl_->haveCapture = !playbackOnly && match(capture, captureCount, impl_->capture,settings_.inputId);
    // Do not silently switch a named output to the speakers or a named
    // input to another microphone when the selected interface disappears.
    if((!settings_.outputId.empty() && !impl_->havePlayback) ||
       (!playbackOnly && !settings_.inputId.empty() && !impl_->haveCapture)) {
        close();
        return false;
    }

    ma_device_config config = ma_device_config_init(playbackOnly?ma_device_type_playback:ma_device_type_duplex);
    config.playback.format = ma_format_f32;
    config.playback.channels = 2;
    config.capture.format = ma_format_f32;
    config.capture.channels = playbackOnly?0:2;
    config.sampleRate = static_cast<ma_uint32>(settings_.sampleRate);
    config.dataCallback = audioCallback;
    config.notificationCallback = notifyCallback;
    impl_->bridge.engine = engine;
    impl_->bridge.needsReopen = &impl_->needsReopen;
    config.pUserData = &impl_->bridge;
    config.periodSizeInFrames = static_cast<ma_uint32>(settings_.frames);
    config.playback.shareMode = settings_.exclusive ? ma_share_mode_exclusive : ma_share_mode_shared;
    config.capture.shareMode = settings_.exclusive ? ma_share_mode_exclusive : ma_share_mode_shared;
#if defined(MA_HAS_WASAPI)
    config.wasapi.usage = ma_wasapi_usage_pro_audio;
#endif
    if (impl_->havePlayback)
        config.playback.pDeviceID = &impl_->playback;
    if (impl_->haveCapture)
        config.capture.pDeviceID = &impl_->capture;
    if (ma_device_init(&impl_->context, &config, &impl_->device) != MA_SUCCESS) {
        if(!settings_.inputId.empty()) {close();return false;}
        config.deviceType = ma_device_type_playback;
        config.capture.channels = 0;
        config.capture.pDeviceID = nullptr;
        if (ma_device_init(&impl_->context, &config, &impl_->device) != MA_SUCCESS) {
            ma_context_uninit(&impl_->context);
            impl_->contextReady = false;
            backend_ = "Off";
            return false;
        }
    }
    impl_->inited = true;
    // The device may invoke the first callback before ma_device_start returns.
    if (engine)
        engine->prepare(impl_->device.sampleRate, static_cast<int>(config.periodSizeInFrames));
    if (ma_device_start(&impl_->device) != MA_SUCCESS) {
        ma_device_uninit(&impl_->device);
        ma_context_uninit(&impl_->context);
        impl_->inited = false;
        impl_->contextReady = false;
        backend_ = "Off";
        return false;
    }
    running_ = true;
    inputAvailable_ = config.deviceType == ma_device_type_duplex;
    backend_ = ma_get_backend_name(impl_->device.pContext->backend);
    return true;
}

void AudioIO::close() {
    impl_->fake.close();
    impl_->asio.close();
    if (impl_->inited) {
        ma_device_uninit(&impl_->device);
        impl_->inited = false;
    }
    if (impl_->contextReady) {
        ma_context_uninit(&impl_->context);
        impl_->contextReady = false;
    }
    // Intentional stop/uninit also reports "stopped". Retire this stream's
    // notifications only after the backend has joined its callback thread.
    impl_->needsReopen=false;
    running_ = false;
    inputAvailable_ = false;
    backend_ = "Off";
}

void AudioIO::pump(const float* input) { impl_->fake.pump(input); }
void AudioIO::noteStopped() {
    impl_->needsReopen = true;
    if(settings_.backend=="fake")impl_->fake.noteStopped();
}
bool AudioIO::needsReopen() const {return running_ && (impl_->needsReopen.load() || (settings_.backend=="fake" && impl_->fake.needsReopen()) || impl_->asio.needsReopen());}
bool AudioIO::recover() {
    if (!needsReopen())
        return true;
    impl_->needsReopen = false;
    return open(engine_, settings_);
}

} // namespace ghovlz
