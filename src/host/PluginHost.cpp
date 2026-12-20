#include "model/DevicePlacement.h"
#include "host/PluginHost.h"
#include "host/PluginPrograms.h"
#if defined(_WIN32)
#include "host/LegacyPlugin.h"
#endif

#if !defined(GHOVLZ_NO_VST3) && __has_include("public.sdk/source/vst/hosting/module.h")
#define GHOVLZ_HOST_SDK 1
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/vstpresetfile.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/base/keycodes.h"
#else
#define GHOVLZ_HOST_SDK 0
#endif

#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <fstream>
#include <filesystem>
#include <map>
#include <sstream>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <spawn.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

#if GHOVLZ_HOST_SDK
#include "host/VstController.h"
#if defined(_WIN32)
#include "host/VstWindow.h"
#endif
#endif

namespace ghovlz {
namespace {

#if GHOVLZ_HOST_SDK
std::string utf16ToAscii(const Steinberg::Vst::TChar* s) {
    std::string out;
    if (!s) return out;
    for (int i = 0; i < 128 && s[i]; ++i)
        out.push_back(static_cast<char>(s[i] & 0x7F));
    return out;
}

#endif
} // namespace

constexpr size_t maxStateBytes=32u*1024u*1024u;
std::string encodePluginState(const char* data, size_t n) {
    if (!data || !n || n>maxStateBytes) return {};
    static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    o.reserve((n+2)/3*4);
    for (size_t i = 0; i < n; i += 3) {
        unsigned v = static_cast<unsigned char>(data[i]) << 16;
        if (i + 1 < n) v |= static_cast<unsigned char>(data[i + 1]) << 8;
        if (i + 2 < n) v |= static_cast<unsigned char>(data[i + 2]);
        o.push_back(k[(v >> 18) & 63]);
        o.push_back(k[(v >> 12) & 63]);
        o.push_back(i + 1 < n ? k[(v >> 6) & 63] : '=');
        o.push_back(i + 2 < n ? k[v & 63] : '=');
    }
    return o;
}
std::string decodePluginState(const std::string& in) {
    if (in.empty() || in.size()%4 || in.size()>(maxStateBytes+2)/3*4) return {};
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    std::string o;
    o.reserve(in.size()/4*3);
    unsigned buf=0, bits=0;
    const size_t end=in.size()-(in.ends_with("==")?2:in.ends_with("=")?1:0);
    for (size_t i=0;i<end;++i) {
        int v = val(in[i]);
        if (v < 0) return {};
        buf = (buf << 6) | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            o.push_back(static_cast<char>((buf >> bits) & 0xFF));
        }
    }
    if ((buf&((1u<<bits)-1))!=0 || o.size()>maxStateBytes) return {};
    return o;
}

namespace {

namespace fs = std::filesystem;
fs::path fromUtf8(const std::string& s) {
    return fs::u8path(s);
}

bool validPath(const std::string& s) {
    if (s.empty() || s.find_first_of("\r\n\0",0,3)!=std::string::npos) return false;
#if defined(_WIN32)
    if (s.size()>32767*4 || s.find('"')!=std::string::npos ||
        !MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0)) return false;
#endif
    return true;
}

std::string modulePath(const std::string& path) {
#if defined(_WIN32)
    // The SDK's package branch uses the ANSI filesystem constructor in
    // some builds. Resolve the conventional bundle in UTF-16 first, then
    // pass its binary through the SDK's UTF-8 LoadLibraryW branch.
    std::error_code ec;
    auto package=fromUtf8(path).lexically_normal();
    if (fs::is_directory(package,ec)) {
        if (package.filename().empty()) package=package.parent_path();
#if defined(_M_ARM64) || defined(__aarch64__)
        constexpr auto arch="arm64-win";
#elif defined(_WIN64)
        constexpr auto arch="x86_64-win";
#else
        constexpr auto arch="x86-win";
#endif
        auto file=package/"Contents"/arch/package.filename();
        if (fs::is_regular_file(file,ec)) {
            const auto u8=file.u8string();
            return {u8.begin(),u8.end()};
        }
    }
#endif
    return path;
}

// Keep only a bounded tail of output. Plug-ins can write arbitrary amounts
// to stdout, even while hung. Check the deadline between bounded reads.
constexpr int64_t launchFailed=-1, timedOut=-2, cancelled=-3;
int64_t runProcess(const std::string& exe,const std::string& arg,std::string& output,
                   const std::atomic<bool>& cancel,int timeoutMs) {
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(std::max(0,timeoutMs));
    auto interrupted=[&]() -> int64_t {
        if (cancel.load(std::memory_order_relaxed)) return cancelled;
        return std::chrono::steady_clock::now()>=deadline ? timedOut : 0;
    };
    char buf[4096];
    auto append=[&](size_t n) {
        output.append(buf,n);
        if (output.size()>65536) output.erase(0,32768);
    };
#if defined(_WIN32)
    struct Handle {
        HANDLE value=nullptr;
        ~Handle() { if (value && value!=INVALID_HANDLE_VALUE) CloseHandle(value); }
    };
    Handle readPipe;
    PROCESS_INFORMATION pi{};
    {
        SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES),nullptr,TRUE};
        Handle writePipe,input;
        if (!CreatePipe(&readPipe.value,&writePipe.value,&sa,0) ||
            !SetHandleInformation(readPipe.value,HANDLE_FLAG_INHERIT,0)) return launchFailed;
        input.value=CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&sa,OPEN_EXISTING,0,nullptr);
        if (input.value==INVALID_HANDLE_VALUE) return launchFailed;
        // Concurrent foreground and worker scans must never inherit one
        // another's pipes, or unrelated handles held by the DAW.
        STARTUPINFOEXW si{};
        si.StartupInfo.cb=sizeof(si);
        si.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput=input.value;
        si.StartupInfo.hStdOutput=si.StartupInfo.hStdError=writePipe.value;
        SIZE_T bytes=0;
        InitializeProcThreadAttributeList(nullptr,1,0,&bytes);
        std::vector<unsigned char> storage(bytes);
        si.lpAttributeList=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        const auto program=fromUtf8(exe).wstring();
        const auto path=fromUtf8(arg).wstring();
        // Windows doubles trailing backslashes before a closing quote.
        auto trailing=path.size()-1-path.find_last_not_of(L'\\');
        std::wstring cmd=L"\""+program+L"\" \""+path+std::wstring(trailing,L'\\')+L"\"";
        if (!InitializeProcThreadAttributeList(si.lpAttributeList,1,0,&bytes)) return launchFailed;
        HANDLE handles[]{input.value,writePipe.value};
        const bool launched=UpdateProcThreadAttribute(si.lpAttributeList,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                    handles,sizeof(handles),nullptr,nullptr) &&
            CreateProcessW(program.c_str(),cmd.data(),nullptr,nullptr,TRUE,
                           CREATE_NO_WINDOW|EXTENDED_STARTUPINFO_PRESENT,nullptr,nullptr,&si.StartupInfo,&pi);
        DeleteProcThreadAttributeList(si.lpAttributeList);
        if (!launched) return launchFailed;
    }
    Handle process{pi.hProcess};
    CloseHandle(pi.hThread);
    auto drain=[&]() {
        for (int i=0;i<32;++i) {
            DWORD available=0,n=0;
            if (!PeekNamedPipe(readPipe.value,nullptr,0,nullptr,&available,nullptr) || !available) break;
            if (!ReadFile(readPipe.value,buf,std::min<DWORD>(available,sizeof(buf)),&n,nullptr) || !n) break;
            append(n);
        }
    };
    for (;;) {
        if (auto stop=interrupted()) {
            TerminateProcess(process.value,1);
            WaitForSingleObject(process.value,1000);
            return stop;
        }
        drain();
        const auto wait=WaitForSingleObject(process.value,10);
        if (wait==WAIT_TIMEOUT) continue;
        if (wait!=WAIT_OBJECT_0) {
            TerminateProcess(process.value,1);
            return launchFailed;
        }
        drain();
        DWORD code=0;
        if (!GetExitCodeProcess(process.value,&code)) return launchFailed;
        return code;
    }
#else
    int fds[2];
    if (pipe(fds)!=0) return launchFailed;
    posix_spawn_file_actions_t actions;
    if (fcntl(fds[0],F_SETFL,O_NONBLOCK)<0 || posix_spawn_file_actions_init(&actions)) {
        close(fds[0]); close(fds[1]); return launchFailed;
    }
    pid_t pid{};
    char* args[]{const_cast<char*>(exe.c_str()),const_cast<char*>(arg.c_str()),nullptr};
    const bool failed=posix_spawn_file_actions_addclose(&actions,fds[0]) ||
        posix_spawn_file_actions_adddup2(&actions,fds[1],STDOUT_FILENO) ||
        posix_spawn_file_actions_adddup2(&actions,fds[1],STDERR_FILENO) ||
        posix_spawn_file_actions_addclose(&actions,fds[1]) ||
        posix_spawn(&pid,exe.c_str(),&actions,nullptr,args,environ);
    posix_spawn_file_actions_destroy(&actions);
    close(fds[1]);
    if (failed) { close(fds[0]); return launchFailed; }
    auto drain=[&] {
        for (int i=0;i<32;++i) {
            const ssize_t n=read(fds[0],buf,sizeof(buf));
            if (n<=0) break;
            append(size_t(n));
        }
    };
    int status=0;
    for (;;) {
        if (auto stop=interrupted()) {
            kill(pid,SIGKILL);
            while (waitpid(pid,&status,0)<0 && errno==EINTR) {}
            close(fds[0]);
            return stop;
        }
        drain();
        const auto done=waitpid(pid,&status,WNOHANG);
        if (done==pid) {
            drain();
            close(fds[0]);
            if (WIFEXITED(status)) return WEXITSTATUS(status);
            return WIFSIGNALED(status)?128+WTERMSIG(status):1;
        }
        if (done<0 && errno!=EINTR) { close(fds[0]); return launchFailed; }
        pollfd data{fds[0],POLLIN,0};
        if (poll(&data,1,10)>0 && (data.revents&POLLHUP)) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
#endif
}

#if GHOVLZ_HOST_SDK
class FixedParamQueue final : public Steinberg::Vst::IParamValueQueue {
public:
    Steinberg::Vst::ParamID pid = 0;
    int count = 0;
    Steinberg::int32 offsets[8] {};
    Steinberg::Vst::ParamValue values[8] {};
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** obj) override {
        const Steinberg::FUID id = Steinberg::FUID::fromTUID(iid);
        if (id == Steinberg::Vst::IParamValueQueue::iid || id == Steinberg::FUnknown::iid) {
            *obj = static_cast<Steinberg::Vst::IParamValueQueue*>(this);
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1000; }
    Steinberg::uint32 PLUGIN_API release() override { return 1000; }
    Steinberg::Vst::ParamID PLUGIN_API getParameterId() override { return pid; }
    Steinberg::int32 PLUGIN_API getPointCount() override { return count; }
    Steinberg::tresult PLUGIN_API getPoint(Steinberg::int32 index, Steinberg::int32& offset, Steinberg::Vst::ParamValue& value) override {
        if (index < 0 || index >= count)
            return Steinberg::kInvalidArgument;
        offset = offsets[index];
        value = values[index];
        return Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API addPoint(Steinberg::int32 offset, Steinberg::Vst::ParamValue value, Steinberg::int32& index) override {
        if (count >= 8)
            return Steinberg::kResultFalse;
        index = count;
        offsets[count] = offset;
        values[count] = value;
        ++count;
        return Steinberg::kResultTrue;
    }
};

class FixedChanges final : public Steinberg::Vst::IParameterChanges {
public:
    // Allocated in prepare(), large enough for every exposed control even
    // when all parameters change together on the first block after seeking.
    std::vector<FixedParamQueue> queues;
    int count = 0;
    void reset() { count = 0; }
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** obj) override {
        const Steinberg::FUID id = Steinberg::FUID::fromTUID(iid);
        if (id == Steinberg::Vst::IParameterChanges::iid || id == Steinberg::FUnknown::iid) {
            *obj = static_cast<Steinberg::Vst::IParameterChanges*>(this);
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1000; }
    Steinberg::uint32 PLUGIN_API release() override { return 1000; }
    Steinberg::int32 PLUGIN_API getParameterCount() override { return count; }
    Steinberg::Vst::IParamValueQueue* PLUGIN_API getParameterData(Steinberg::int32 index) override {
        return index >= 0 && index < count ? &queues[index] : nullptr;
    }
    Steinberg::Vst::IParamValueQueue* PLUGIN_API addParameterData(const Steinberg::Vst::ParamID& id, Steinberg::int32& index) override {
        if (count >= static_cast<int>(queues.size()))
            return nullptr;
        index = count;
        queues[count].pid = id;
        queues[count].count = 0;
        return &queues[count++];
    }
};

class FixedEvents final : public Steinberg::Vst::IEventList {
public:
    Steinberg::Vst::Event items[64] {};
    int count = 0;
    void reset() { count = 0; }
    Steinberg::tresult PLUGIN_API queryInterface(const Steinberg::TUID iid, void** obj) override {
        const Steinberg::FUID id = Steinberg::FUID::fromTUID(iid);
        if (id == Steinberg::Vst::IEventList::iid || id == Steinberg::FUnknown::iid) {
            *obj = static_cast<Steinberg::Vst::IEventList*>(this);
            return Steinberg::kResultOk;
        }
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return 1000; }
    Steinberg::uint32 PLUGIN_API release() override { return 1000; }
    Steinberg::int32 PLUGIN_API getEventCount() override { return count; }
    Steinberg::tresult PLUGIN_API getEvent(Steinberg::int32 index, Steinberg::Vst::Event& e) override {
        if (index < 0 || index >= count)
            return Steinberg::kInvalidArgument;
        e = items[index];
        return Steinberg::kResultOk;
    }
    Steinberg::tresult PLUGIN_API addEvent(Steinberg::Vst::Event& e) override {
        if (count >= 64)
            return Steinberg::kResultFalse;
        items[count++] = e;
        return Steinberg::kResultTrue;
    }
};

class Vst3Device : public Device {
public:
    Steinberg::Vst::HostApplication host;
    VST3::Hosting::Module::Ptr module;
    Steinberg::IPtr<Steinberg::Vst::IComponent> component;
    Steinberg::IPtr<Steinberg::Vst::IAudioProcessor> processor;
    Steinberg::IPtr<Steinberg::Vst::IEditController> controller;
    Steinberg::IPtr<VstController> handler;
#if defined(_WIN32)
    Steinberg::IPtr<VstWindow> editor;
#endif
    std::map<std::string, Steinberg::Vst::ParamID> ids;
    Steinberg::Vst::HostProcessData processData;
    Steinberg::FUID classID;
    struct Selector {
        size_t param;
        int steps;
        Steinberg::Vst::UnitID unit;
    };
    std::vector<Selector> selectors;
    std::vector<Steinberg::Vst::ParamID> paramIds;
    std::vector<bool> listenable;
    std::vector<float> sent;
    std::vector<uint8_t> written;
    FixedChanges changes;
    FixedEvents events;
    bool separateController = false;
    bool prepared = false;
    bool restoredComponent = false;
    double sr = 48000;
    int maxBlock = 512;

    ~Vst3Device() override { shutdown(); }

    void shutdown() {
#if defined(_WIN32)
        if (editor) editor->close();
        editor.reset();
#endif
        if (handler) {
            handler->disconnect();
            if (controller) controller->setComponentHandler(nullptr);
            handler.reset();
        }
        if (processor)
            processor->setProcessing(false);
        if (component)
            component->setActive(false);
        if (separateController && controller && component) {
            Steinberg::FUnknownPtr<Steinberg::Vst::IConnectionPoint> from(component);
            Steinberg::FUnknownPtr<Steinberg::Vst::IConnectionPoint> to(controller);
            if (from && to) {
                from->disconnect(to);
                to->disconnect(from);
            }
            controller->terminate();
        }
        if (component)
            component->terminate();
        processor.reset();
        controller.reset();
        component.reset();
        module.reset();
    }

    void prepare(double sampleRate, int block) override {
        sr = sampleRate;
        maxBlock = std::max(32, block);
        if (!processor || !component)
            return;
        using namespace Steinberg::Vst;
        if(component->getBusCount(kAudio,kInput)) component->activateBus(kAudio,kInput,0,true);
        // Instrument outputs are negotiated before activation, never on the audio thread.
        const int outputs=std::clamp<int>(component->getBusCount(kAudio,kOutput),0,64);
        buses=component->getBusCount(kEvent,kInput)>0?outputs:std::min(outputs,1);
        activeOutputs=0;
        for(int bus=0;bus<buses;++bus)
            if(component->activateBus(kAudio,kOutput,bus,true)==Steinberg::kResultOk || bus==0)
                activeOutputs|=uint64_t(1)<<bus;
        if(component->getBusCount(kEvent,kInput)) component->activateBus(kEvent,kInput,0,true);
        ProcessSetup setup{};
        setup.processMode = kRealtime;
        setup.symbolicSampleSize = kSample32;
        setup.maxSamplesPerBlock = maxBlock;
        setup.sampleRate = sampleRate;
        processor->setupProcessing(setup);
        component->setActive(true);
        processor->setProcessing(true);
        // Multi-output instruments may write secondary buses even if only
        // the first stereo pair is routed. Give every channel real storage.
        processData.unprepare();
        processData.prepare(*component, maxBlock, kSample32);
        // A VST3 can expose MIDI controllers as parameters whose initial
        // value means "no event yet". Sending these zeros to an instrument
        // can turn down volume, hard-pan a channel or mute expression. Use
        // the loaded controller state as a baseline, retaining real project
        // overrides. Do this off the audio thread.
        sent.assign(params.size(),-1.f);
        written.assign(params.size(),0);
        if(controller) for(size_t i=0;i<paramIds.size();++i)
            sent[i]=float(controller->getParamNormalized(paramIds[i]));
        // Replaying the current program on first process would reset manual
        // parameter edits and settings just restored from a preset file.
        for(const auto& selector:selectors) {
            auto i=selector.param;
            sent[i]=restoredComponent?params[i].target.load():float(controller->getParamNormalized(paramIds[i]));
        }
        changes.queues.resize(params.size());
        prepared = true;
    }

    int buses=0;
    uint64_t activeOutputs=0;
    int outputBuses() const override { return std::min<int>(buses,processData.numOutputs); }
    void mixOutput(int bus,AudioBuffer& dest) const override {
        if(!prepared || wasBypassed || bus<0 || bus>=outputBuses() ||
           !(activeOutputs & (uint64_t(1)<<bus)) || dest.frames!=processData.numSamples) return;
        const auto& output=processData.outputs[bus];
        if(output.numChannels<1 || !output.channelBuffers32) return;
        for(int ch=0;ch<std::min(2,dest.channels);++ch) {
            const int src=std::min(ch,int(output.numChannels)-1);
            auto* samples=output.channelBuffers32[src];
            if(!samples || (output.silenceFlags & (uint64_t(1)<<src))) continue;
            for(int i=0;i<dest.frames;++i) dest.ch(ch)[i]+=samples[i];
        }
    }
    void process(AudioBuffer& audio, MidiBuffer& midi) override {
        if (effectivelyBypassed() || !prepared || !processor)
            return;
        using namespace Steinberg::Vst;
        changes.reset();
        events.reset();
        const int nparams = std::min(static_cast<int>(params.size()), static_cast<int>(paramIds.size()));
        for (int i = 0; i < nparams && i < static_cast<int>(sent.size()); ++i) {
            const auto pos=static_cast<size_t>(i);
            const auto& param=params[pos];
            const float playback=param.playback.read();
            const bool automated=playback!=PlaybackValue::inactive;
            const float v=std::clamp(automated?playback:param.target.load(std::memory_order_relaxed),0.f,1.f);
            // Explicit automation, including a zero-valued first point,
            // must reach the processor even if it equals the baseline.
            if (v==sent[pos] && (!automated || written[pos]))
                continue;
            Steinberg::int32 index = 0;
            if (auto* queue = changes.addParameterData(paramIds[static_cast<size_t>(i)], index)) {
                Steinberg::int32 point = 0;
                queue->addPoint(0, v, point);
                sent[pos]=v;
                written[pos]=1;
            }
        }
        for (const auto& ev : midi.events) {
            if (events.count >= 64)
                break;
            Event e {};
            e.busIndex = 0;
            e.sampleOffset = ev.sample;
            e.ppqPosition = 0;
            const uint8_t kind = ev.status & 0xF0;
            if (kind == 0x90 && ev.data2 > 0) {
                e.type = Event::kNoteOnEvent;
                e.noteOn.channel = ev.status & 0x0F;
                e.noteOn.pitch = ev.data1;
                e.noteOn.velocity = ev.data2 / 127.f;
                e.noteOn.noteId = ev.data1;
            } else if (kind == 0x80 || (kind == 0x90 && ev.data2 == 0)) {
                e.type = Event::kNoteOffEvent;
                e.noteOff.channel = ev.status & 0x0F;
                e.noteOff.pitch = ev.data1;
                e.noteOff.velocity = 0.f;
                e.noteOff.noteId = ev.data1;
            } else {
                continue;
            }
            events.items[events.count++] = e;
        }
        for (int done = 0; done < audio.frames; done += maxBlock) {
            const int n = std::min(maxBlock, audio.frames - done);
            for(int bus=0;bus<processData.numInputs;++bus) {
                auto& input=processData.inputs[bus];
                input.silenceFlags=0;
                for(int ch=0;ch<input.numChannels;++ch) {
                    auto* dest=input.channelBuffers32[ch];
                    if(!bus && ch<2 && audio.channels)
                        std::copy_n(audio.ch(std::min(ch,audio.channels-1))+done,n,dest);
                    else std::fill_n(dest,n,0.f);
                }
            }
            for(int bus=0;bus<processData.numOutputs;++bus) {
                auto& output=processData.outputs[bus];
                output.silenceFlags=0;
                for(int ch=0;ch<output.numChannels;++ch) std::fill_n(output.channelBuffers32[ch],n,0.f);
            }
            processData.numSamples = n;
            processData.inputParameterChanges = &changes;
            processData.inputEvents = &events;
            processor->process(processData);
            if(processData.numOutputs && processData.outputs[0].numChannels>0) {
                auto& output=processData.outputs[0];
                for(int ch=0;ch<std::min(audio.channels,2);++ch)
                    std::copy_n(output.channelBuffers32[std::min(ch,int(output.numChannels)-1)],n,audio.ch(ch)+done);
            }
        }
    }

    int latency() const override {
        if (!processor)
            return 0;
        return static_cast<int>(processor->getLatencySamples());
    }

    std::string pluginState() const override {
        if (!component)
            return {};
        Steinberg::MemoryStream stream;
        if (component->getState(&stream) != Steinberg::kResultOk)
            return {};
        auto state=encodePluginState(stream.getData(),static_cast<size_t>(stream.getSize()));
        if (separateController && controller) {
            Steinberg::MemoryStream editor;
            if (controller->getState(&editor)==Steinberg::kResultOk) {
                auto extra=encodePluginState(editor.getData(),static_cast<size_t>(editor.getSize()));
                if (!extra.empty()) return "V3:"+state+":"+extra;
            }
        }
        return state;
    }
    void setPluginState(const std::string& encoded) override {
        if (!component || encoded.empty())
            return;
        VstController::Mute mute(handler.get());
        const auto split=encoded.starts_with("V3:")?encoded.find(':',3):std::string::npos;
        auto raw=decodePluginState(split==std::string::npos?encoded:encoded.substr(3,split-3));
        if (raw.empty() && split==std::string::npos) return;
        Steinberg::MemoryStream stream;
        if (!raw.empty()) {
            stream.write(raw.data(),static_cast<Steinberg::int32>(raw.size()),nullptr);
            stream.seek(0,Steinberg::IBStream::kIBSeekSet,nullptr);
            if (component->setState(&stream)!=Steinberg::kResultOk || !controller) return;
            restoredComponent=true;
            stream.seek(0,Steinberg::IBStream::kIBSeekSet,nullptr);
            controller->setComponentState(&stream);
        }
        if (!controller) return;
        if (split!=std::string::npos && separateController) {
            auto data=decodePluginState(encoded.substr(split+1));
            if (!data.empty()) {
                Steinberg::MemoryStream editor;
                editor.write(data.data(),static_cast<Steinberg::int32>(data.size()),nullptr);
                editor.seek(0,Steinberg::IBStream::kIBSeekSet,nullptr);
                controller->setState(&editor);
            }
        }
        refreshControls();
    }
    void refreshControls() {
        if(!controller) return;
        for (size_t i=0;i<params.size();++i) {
            auto& p=params[i];
            const float value=static_cast<float>(controller->getParamNormalized(paramIds[i]));
            if (!std::isfinite(value)) continue;
            p.smoothed=p.value=std::clamp(value,0.f,1.f);
            p.target.store(p.value,std::memory_order_relaxed);
        }
    }
};

#endif
} // namespace

namespace {
// UI inserts and the catalog can use different PluginHost instances pointing
// at the same file. Hold this lock only during local file transactions.
std::mutex listMutex;

bool samePath(const std::string& a,const std::string& b) {
    if (a==b) return true;
#if defined(_WIN32)
    if (!validPath(a) || !validPath(b)) return false;
    const auto left=fromUtf8(a).lexically_normal().make_preferred();
    const auto right=fromUtf8(b).lexically_normal().make_preferred();
    return CompareStringOrdinal(left.c_str(),-1,right.c_str(),-1,TRUE)==CSTR_EQUAL;
#else
    return fromUtf8(a).lexically_normal()==fromUtf8(b).lexically_normal();
#endif
}
bool containsPath(const std::vector<std::string>& paths,const std::string& path) {
    return std::any_of(paths.begin(),paths.end(),[&](const auto& line){return samePath(line,path);});
}

std::vector<std::string> readList(const std::string& file,const std::vector<std::string>& unsaved) {
    auto paths=unsaved;
    if (!validPath(file)) return paths;
    std::ifstream in(fromUtf8(file),std::ios::binary);
    std::string line;
    while (std::getline(in,line)) {
        if (!line.empty() && line.back()=='\r') line.pop_back();
        if (validPath(line) && !containsPath(paths,line)) paths.push_back(line);
    }
    return paths;
}

bool writeList(const std::string& file,const std::vector<std::string>& paths) {
    if (!validPath(file)) return false;
    const auto dest=fromUtf8(file);
    std::error_code ec;
    if (dest.has_parent_path()) fs::create_directories(dest.parent_path(),ec);
    if (ec) return false;
    auto tmp=dest;
    tmp+=".tmp-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    std::ofstream out(tmp,std::ios::binary);
    if (!out) return false;
    for (const auto& path:paths) out<<path<<"\n";
    out.close();
    if (out) {
#if defined(_WIN32)
        if (MoveFileExW(tmp.c_str(),dest.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return true;
#else
        fs::rename(tmp,dest,ec);
        if (!ec) return true;
#endif
    }
    fs::remove(tmp,ec);
    return false;
}
}

#if GHOVLZ_HOST_SDK
namespace {
using Steinberg::Vst::kNoProgramListId;
using Steinberg::Vst::IUnitInfo;
using Steinberg::Vst::UnitInfo;

std::vector<std::string> vst3Programs(Vst3Device& d) {
    std::vector<std::string> names;
    if(!d.controller || d.selectors.empty()) return names;
    Steinberg::FUnknownPtr<IUnitInfo> units(d.controller);
    std::map<Steinberg::Vst::UnitID,UnitInfo> byUnit;
    if(units) {
        const int count=std::min(4096,int(units->getUnitCount()));
        for(int i=0;i<count;++i) {
            UnitInfo unit{};
            if(units->getUnitInfo(i,unit)==Steinberg::kResultOk) byUnit.emplace(unit.id,unit);
        }
    }
    for(const auto& selector:d.selectors) {
        auto unit=byUnit.find(selector.unit);
        const auto list=unit==byUnit.end()?kNoProgramListId:unit->second.programListId;
        std::string prefix;
        if(d.selectors.size()>1) {
            if(unit!=byUnit.end()) prefix=Steinberg::Vst::StringConvert::convert(unit->second.name,128);
            if(prefix.empty()) prefix=d.params[selector.param].id;
            prefix+=" / ";
        }
        for(int i=0;i<=selector.steps && names.size()<4096;++i) {
            Steinberg::Vst::String128 value{};
            if(!units || list==kNoProgramListId || units->getProgramName(list,i,value)!=Steinberg::kResultOk || !value[0]) {
                if(d.controller->getParamStringByValue(d.paramIds[selector.param],double(i)/selector.steps,value)!=Steinberg::kResultOk)
                    value[0]=0;
            }
            auto label=Steinberg::Vst::StringConvert::convert(value,128);
            if(label.empty()) label="Program "+std::to_string(i+1);
            names.push_back(prefix+label);
        }
        if(names.size()==4096) break;
    }
    return names;
}

bool selectVst3Program(Vst3Device& d,int index,std::string& error) {
    error="VST3 program unavailable";
    if(!d.controller || d.prepared || index<0 || index>=4096) return false;
    for(const auto& selector:d.selectors) {
        if(index>selector.steps) {index-=selector.steps+1;continue;}
        VstController::Mute mute(d.handler.get());
        const auto pos=selector.param;
        const auto value=double(index)/selector.steps;
        if(d.controller->setParamNormalized(d.paramIds[pos],value)!=Steinberg::kResultOk) return false;
        // VST3 can separate processor and controller in independent objects.
        // Apply only the program event on a detached, silent block before
        // capturing processor state. Sending the former controls here would
        // overwrite the newly loaded patch.
        d.refreshControls();
        d.set(d.params[pos].id,float(value));
        d.prepare(48000,64);
        for(size_t i=0;i<d.sent.size();++i) d.sent[i]=d.params[i].effectiveTarget();
        d.sent[pos]=-1;
        AudioBuffer silence(2,64);
        MidiBuffer empty;
        d.process(silence,empty);
        d.processor->setProcessing(false);
        d.component->setActive(false);
        d.prepared=false;
        if(d.separateController) {
            Steinberg::MemoryStream stream;
            if(d.component->getState(&stream)==Steinberg::kResultOk && stream.getSize()>0) {
                stream.seek(0,Steinberg::IBStream::kIBSeekSet,nullptr);
                d.controller->setComponentState(&stream);
            }
        }
        d.refreshControls();
        error.clear();
        return true;
    }
    return false;
}

bool loadVst3Preset(Vst3Device& d,std::string& bytes,std::string& error) {
    using namespace Steinberg::Vst;
    error="Invalid VST3 preset";
    if(d.prepared || bytes.size()<56 || !bytes.starts_with("VST3")) return false;
    // Validate the little-endian directory and every region before giving
    // a plug-in a substream. The SDK tolerates truncated chunk lists.
    const auto little=[&](size_t off,int n) {
        uint64_t result=0;
        for(int i=0;i<n;++i) result|=uint64_t(uint8_t(bytes[off+i]))<<(8*i);
        return result;
    };
    const auto table=little(40,8);
    if(little(4,4)!=1 || table<48 || table>bytes.size()-8) return false;
    const auto count=little(table+4,4);
    if(!count || count>128 || count>(bytes.size()-table-8)/20) return false;
    for(size_t i=0;i<count;++i) {
        const auto off=table+8+i*20;
        auto start=little(off+4,8),length=little(off+12,8);
        if(start<48 || start>table || length>table-start) return false;
    }
    Steinberg::MemoryStream stream(bytes.data(),Steinberg::TSize(bytes.size()));
    PresetFile preset(&stream);
    if(!preset.readChunkList() || size_t(preset.getEntryCount())!=count) return false;
    if(preset.getClassID()!=d.classID) {
        error="Preset belongs to another VST3 plug-in";
        return false;
    }
    const auto* entry=preset.getEntry(kComponentState);
    if(!entry || !entry->size) return false;
    VstController::Mute mute(d.handler.get());
    error="VST3 plug-in rejected this preset";
    if(!preset.restoreComponentState(d.component.get())) return false;
    if(d.separateController) {
        preset.restoreComponentState(d.controller.get());
        if(preset.contains(kControllerState) && !preset.restoreControllerState(d.controller.get())) return false;
    }
    d.refreshControls();
    error.clear();
    return true;
}
}
#endif

std::vector<std::string> pluginPrograms(Device& device) {
#if defined(_WIN32)
    if(device.type=="vst2") return legacyPrograms(device);
#endif
#if GHOVLZ_HOST_SDK
    if(auto* d=dynamic_cast<Vst3Device*>(&device)) return vst3Programs(*d);
#endif
    return {};
}

bool selectPluginProgram(Device& device,int index,std::string& error) {
    error.clear();
#if defined(_WIN32)
    if(device.type=="vst2") return selectLegacyProgram(device,index,error);
#endif
#if GHOVLZ_HOST_SDK
    if(auto* d=dynamic_cast<Vst3Device*>(&device)) return selectVst3Program(*d,index,error);
#endif
    error="This device does not expose VST programs";
    return false;
}

bool loadPluginPreset(Device& device,const std::filesystem::path& path,std::string& error) {
    std::error_code ec;
    const auto size=std::filesystem::file_size(path,ec);
    if(ec || !size || size>maxStateBytes) {error="Missing, empty or oversized plug-in preset";return false;}
    std::string bytes(size,'\0');
    std::ifstream input(path,std::ios::binary);
    if(!input.read(bytes.data(),std::streamsize(size))) {error="Could not read plug-in preset";return false;}
#if defined(_WIN32)
    if(device.type=="vst2") return loadLegacyPreset(device,bytes,error);
#endif
#if GHOVLZ_HOST_SDK
    if(auto* d=dynamic_cast<Vst3Device*>(&device)) return loadVst3Preset(*d,bytes,error);
#endif
    error="This device does not support VST presets";
    return false;
}

void PluginHost::setScannerExecutable(std::string path) {
    std::lock_guard guard(config_);
    verified_.clear();
    scanner_=std::move(path);
}
std::string PluginHost::lastName() const {
    std::lock_guard guard(config_);
    return lastName_;
}
void PluginHost::setBlacklistFile(std::string path) {
    std::lock_guard guard(listMutex);
    if (blacklist_!=path) unsaved_.clear();
    blacklist_=std::move(path);
}
std::vector<std::string> PluginHost::blockedPaths() const {
    std::lock_guard guard(listMutex);
    return readList(blacklist_,unsaved_);
}
bool PluginHost::isBlacklisted(const std::string& path) const {
    return containsPath(blockedPaths(),path);
}
void PluginHost::block(const std::string& path) {
    std::lock_guard guard(listMutex);
    auto paths=readList(blacklist_,unsaved_);
    if (containsPath(paths,path)) return;
    paths.push_back(path);
    if (writeList(blacklist_,paths)) unsaved_.clear();
    else unsaved_.push_back(path);
}
bool PluginHost::unblock(const std::string& path) {
    std::lock_guard guard(listMutex);
    auto paths=readList(blacklist_,unsaved_);
    if (!std::erase_if(paths,[&](const auto& p){return samePath(p,path);})) return false;
    if (writeList(blacklist_,paths)) {
        unsaved_.clear();
        return true;
    }
    return std::erase_if(unsaved_,[&](const auto& p){return samePath(p,path);})!=0;
}

bool PluginHost::probe(const std::string& path,PluginInfo& info,std::string& error) {
    const std::atomic<bool> cancel{false};
    return probe(path,info,error,cancel);
}
bool PluginHost::probe(const std::string& path,PluginInfo& info,std::string& error,
                       const std::atomic<bool>& cancel,int timeoutMs) {
    info={};
    error.clear();
    if (cancel.load()) {error="cancelled"; return false;}
    if (!validPath(path)) {error="invalid plug-in path"; return false;}
    if (isBlacklisted(path)) {error="blacklisted"; return false;}
    std::string scanner;
    {
        std::lock_guard guard(config_);
        scanner=scanner_;
    }
    if (!validPath(scanner)) {error="scanner executable is not set"; return false;}
    std::error_code ec;
    if (!fs::exists(fromUtf8(path),ec)) {error="plug-in is unavailable"; return false;}
    std::string output;
    const auto code=runProcess(scanner,modulePath(path),output,cancel,timeoutMs);
    if (code==cancelled || cancel.load()) {error="cancelled"; return false;}
    if (code==launchFailed) {error="could not launch plug-in scanner"; return false;}
    if (code==7 && output.find("GHOVLZ_SKIP")!=std::string::npos) {
        error="not a plugin"; return false;
    }
    if (code==8 && output.find("GHOVLZ_SKIP")!=std::string::npos) {
        error="incompatible architecture"; return false;
    }
    if (code==9) {
        constexpr char prefix[]="GHOVLZ_ERROR\t";
        if(auto pos=output.rfind(prefix);pos!=std::string::npos) {
            pos+=sizeof(prefix)-1;
            error=output.substr(pos,std::min<size_t>(1024,output.find_first_of("\r\n",pos)-pos));
            return false;
        }
    }
    if (code==0) {
        // Ignore unrelated plug-in stdout. The scanner writes its final
        // record only after validating the same class used by instantiate().
        constexpr char prefix[]="GHOVLZ_PLUGIN\t";
        auto marker=output.rfind(prefix);
        if (marker!=std::string::npos) {
            const auto start=marker+sizeof(prefix)-1;
            const auto line=output.substr(start,output.find_first_of("\r\n",start)-start);
            const auto a=line.find('\t'),b=line.find('\t',a+1);
            if (a!=std::string::npos && b!=std::string::npos && a>0 && line.size()<=8192) {
                info={line.substr(0,a),line.substr(a+1,b-a-1),line.substr(b+1)};
                return true;
            }
        }
        error="scanner returned no plug-in metadata";
        return false;
    }
    error=code==timedOut?"scanner timed out":"scanner exit "+std::to_string(code);
    block(path);
    return false;
}

bool PluginHost::scan(const std::string& pluginPath,std::string& error) {
    PluginInfo info;
    const bool ok=probe(pluginPath,info,error);
    std::lock_guard guard(config_);
    lastName_=std::move(info.name);
    return ok;
}

std::shared_ptr<Device> PluginHost::instantiate(const std::string& pluginPath, std::string& error,bool effectsOnly) {
    error.clear();
    if (!validPath(pluginPath)) {error="invalid plug-in path"; return nullptr;}
    if (isBlacklisted(pluginPath)) {
        error = "blacklisted";
        return nullptr;
    }
#if defined(_WIN32)
    if (isLegacyPlugin(pluginPath)) {
        auto device=loadLegacyPlugin(pluginPath,error,effectsOnly);
        if (device) {
            std::lock_guard guard(config_);
            lastName_=device->name;
        }
        return device;
    }
#endif
#if GHOVLZ_HOST_SDK
    auto dev = std::make_shared<Vst3Device>();
    dev->module = VST3::Hosting::Module::create(modulePath(pluginPath), error);
    if (!dev->module)
        return nullptr;
    using namespace Steinberg;
    using namespace Steinberg::Vst;
    const auto& factory = dev->module->getFactory();
    factory.setHostContext(&dev->host);
    for (const auto& ci : factory.classInfos()) {
        if (ci.category() != kVstAudioEffectClass)
            continue;
        if(effectsOnly && instrumentCategory(ci.subCategoriesString())) {error=instrumentWarning;return {};}
        dev->classID=FUID::fromTUID(ci.ID().data());
        dev->component = factory.createInstance<IComponent>(ci.ID());
        if (!dev->component) {
            error = "createInstance failed";
            return nullptr;
        }
        if (dev->component->initialize(&dev->host) != kResultOk) {
            error = "initialize failed";
            return nullptr;
        }
        if(effectsOnly && dev->component->getBusCount(kAudio,kInput)<=0) {error=instrumentWarning;return {};}
        dev->processor = FUnknownPtr<IAudioProcessor>(dev->component);
        dev->controller = FUnknownPtr<IEditController>(dev->component);
        if (!dev->processor) {
            error = "no audio processor";
            return nullptr;
        }
        if (!dev->controller) {
            TUID cid {};
            if (dev->component->getControllerClassId(cid) == kResultOk) {
                dev->controller = factory.createInstance<IEditController>(cid);
                if (dev->controller && dev->controller->initialize(&dev->host) == kResultOk) {
                    dev->separateController = true;
                    FUnknownPtr<IConnectionPoint> from(dev->component);
                    FUnknownPtr<IConnectionPoint> to(dev->controller);
                    if (from && to) {
                        from->connect(to);
                        to->connect(from);
                    }
                } else if (dev->controller) {
                    dev->controller->terminate();
                    dev->controller.reset();
                }
            }
        }
        if (dev->controller) {
            const int32 count = dev->controller->getParameterCount();
            for (int32 i = 0; i < count; ++i) {
                ParameterInfo info{};
                if (dev->controller->getParameterInfo(i, info) != kResultOk)
                    continue;
                if (info.flags & ParameterInfo::kIsReadOnly)
                    continue;
                Param p;
                p.name = utf16ToAscii(info.title);
                p.id = p.name.empty() ? std::to_string(info.id) : p.name;
                // Keep legacy title keys where possible. Duplicate titles and
                // reserved host controls still need unambiguous lane IDs.
                if (dev->ids.count(p.id) || p.id=="@input" || p.id=="@output" || p.id=="@bypass") {
                    p.id += "#" + std::to_string(info.id);
                    while (dev->ids.count(p.id)) p.id += "#";
                }
                p.minV = 0.f;
                p.maxV = 1.f;
                p.stepCount=std::max(0,int(info.stepCount));
                p.value = static_cast<float>(dev->controller->getParamNormalized(info.id));
                p.target.store(p.value,std::memory_order_relaxed);
                p.smoothed=p.value;
                if((info.flags & ParameterInfo::kIsProgramChange) && info.stepCount>0)
                    dev->selectors.push_back({dev->params.size(),int(info.stepCount),info.unitId});
                dev->params.push_back(p);
                dev->ids[p.id] = info.id;
                dev->paramIds.push_back(info.id);
                dev->listenable.push_back((info.flags & ParameterInfo::kCanAutomate) &&
                    !(info.flags & (ParameterInfo::kIsHidden|ParameterInfo::kIsProgramChange)));
            }
            dev->handler=IPtr<VstController>::adopt(new VstController(*dev,dev->paramIds,dev->listenable));
            dev->controller->setComponentHandler(dev->handler.get());
        }
        dev->type = "vst3";
        dev->name = ci.name();
        std::lock_guard guard(config_);
        lastName_ = ci.name();
        return dev;
    }
    error = "no audio effect class";
#else
    (void)pluginPath;
    error = "VST3 support is unavailable in this build";
#endif
    return nullptr;
}

void PluginHost::setState(Device& device, const std::string& encoded) { device.setPluginState(encoded); }
std::string PluginHost::stateOf(const Device& device) const { return device.pluginState(); }

void PluginHost::setListen(Device& device,bool enabled) {
#if GHOVLZ_HOST_SDK
    if(auto* d=dynamic_cast<Vst3Device*>(&device);d && d->handler)d->handler->setListen(enabled);
#else
    (void)device;(void)enabled;
#endif
}

bool PluginHost::canListen(const Device& device,size_t index) {
    if(index>=device.params.size())return false;
#if GHOVLZ_HOST_SDK
    if(auto* d=dynamic_cast<const Vst3Device*>(&device))
        return index<d->listenable.size() && d->listenable[index];
#endif
    return device.type!="missing" && device.type!="vst3";
}

bool PluginHost::pollEdit(Device& device,PluginEdit& edit) {
#if defined(_WIN32)
    if (device.type=="vst2") return pollLegacyEdit(device,edit);
#endif
#if GHOVLZ_HOST_SDK
    auto* d=dynamic_cast<Vst3Device*>(&device);
    if (d && d->controller && d->handler)
        return d->handler->poll(*d->controller,editorOpen(device),edit);
#else
    (void)device;
    (void)edit;
#endif
    return false;
}

bool PluginHost::editorOpen(const Device& device) {
#if defined(_WIN32)
    if (device.type=="vst2") return legacyEditorOpen(device);
#endif
#if GHOVLZ_HOST_SDK && defined(_WIN32)
    auto* d=dynamic_cast<const Vst3Device*>(&device);
    return d && d->editor && d->editor->isOpen();
#else
    (void)device;
    return false;
#endif
}

void PluginHost::closeEditor(Device& device) {
#if defined(_WIN32)
    if (device.type=="vst2") return closeLegacyEditor(device);
#endif
#if GHOVLZ_HOST_SDK && defined(_WIN32)
    if (auto* d=dynamic_cast<Vst3Device*>(&device); d && d->editor) {
        d->editor->close();
        d->editor.reset();
    }
#else
    (void)device;
#endif
}

bool PluginHost::openEditor(Device& device,std::string& error,void* owner) {
    error.clear();
#if defined(_WIN32)
    if (device.type=="vst2") return openLegacyEditor(device,error,owner);
#endif
#if GHOVLZ_HOST_SDK
    auto* d=dynamic_cast<Vst3Device*>(&device);
    if (!d || !d->controller || !d->handler) {
        error="This device has no VST3 edit controller";
        return false;
    }
#if defined(_WIN32)
    if (editorOpen(device)) {
        d->editor->activate();
        return true;
    }
#endif
    d->handler->sync(*d->controller,true);
    auto view=Steinberg::IPtr<Steinberg::IPlugView>::adopt(
        d->controller->createView(Steinberg::Vst::ViewType::kEditor));
    if (!view) {
        error="This plug-in has no editor. Use the device controls.";
        return false;
    }
#if defined(_WIN32)
    d->editor=Steinberg::IPtr<VstWindow>::adopt(new VstWindow(d->handler.get()));
    if (d->editor->open(std::move(view),static_cast<HWND>(owner),device.name,error)) return true;
    d->editor.reset();
#else
    (void)owner;
    error="Native plug-in editors currently require Windows. Use the device controls.";
#endif
#else
    (void)device;
    (void)owner;
    error="VST3 support is unavailable in this build";
#endif
    return false;
}

} // namespace ghovlz
