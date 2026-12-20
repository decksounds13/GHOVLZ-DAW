#include "audio/AsioBackend.h"
#include "audio/AsioFormat.h"
#include "engine/Engine.h"

#if defined(_WIN32) && defined(GHOVLZ_WITH_ASIO)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include "iasiodrv.h"
#include <atomic>
#include <thread>
#include <cmath>

namespace ghovlz {
namespace {
std::string utf8(const wchar_t* name) {
    int n=WideCharToMultiByte(CP_UTF8,0,name,-1,nullptr,0,nullptr,nullptr);
    if(n<2) return {};
    std::string result(n,0);
    WideCharToMultiByte(CP_UTF8,0,name,-1,result.data(),n,nullptr,nullptr);
    result.pop_back();
    return result;
}
}
void AsioBackend::enumerate(AudioDevices& list) {
    list.asioAvailable=true;
    list.drivers.clear();
    HKEY key{};
    if(RegOpenKeyExW(HKEY_LOCAL_MACHINE,L"SOFTWARE\\ASIO",0,KEY_READ,&key)!=ERROR_SUCCESS) return;
    for(DWORD i=0;;++i) {
        wchar_t name[256]{},value[128]{},canonical[40]{};
        DWORD len=256,size=sizeof(value);
        auto rc=RegEnumKeyExW(key,i,name,&len,nullptr,nullptr,nullptr,nullptr);
        if(rc!=ERROR_SUCCESS) break;
        if(RegGetValueW(key,name,L"CLSID",RRF_RT_REG_SZ,nullptr,value,&size)!=ERROR_SUCCESS) continue;
        CLSID id{};
        if(!asioId(utf8(value)) || FAILED(CLSIDFromString(value,&id)) ||
           !StringFromGUID2(id,canonical,40)) continue;
        list.drivers.push_back({utf8(canonical),utf8(name)});
    }
    RegCloseKey(key);
    std::sort(list.drivers.begin(),list.drivers.end(),[](auto& a,auto& b){return a.name<b.name;});
}

// ASIO's callbacks have no user-data field. Only one driver owns them at a time.
// All driver configuration and teardown run on the window thread.
struct AsioBackend::Host {
    inline static std::atomic<Host*> active{nullptr};
    inline static std::atomic<unsigned> readers{0};
    struct Callback {
        Host* host;
        Callback(){readers.fetch_add(1);host=active.load();}
        ~Callback(){readers.fetch_sub(1);}
    };
    IASIO* driver=nullptr;
    Engine* engine=nullptr;
    bool com=false,created=false,started=false,postOutput=false,align=true;
    int inputs=0,outputs=0,rate=0,frames=0;
    ASIOBufferInfo ports[4]{};
    int types[4]{};
    std::vector<float> input,output;
    std::atomic<bool> reset{false},latencyDirty{false},ready{false};

    ~Host() {
        ready.store(false);
        Host* self=this;
        if(active.compare_exchange_strong(self,nullptr)) {
            while(readers.load()!=0)std::this_thread::yield();
        }
        if(started) driver->stop();
        if(created) driver->disposeBuffers();
        if(driver) driver->Release();
        if(engine) {
            engine->setRecordingLatencyFrames(0);
            engine->setLowLatencyMonitoring(false);
        }
        if(com) CoUninitialize();
    }
    static void swap(long side,ASIOBool) {
        Callback callback;
        auto* h=callback.host;
        if(!h || !h->ready.load() || h->reset.load() || (side!=0 && side!=1)) return;
        h->process(side);
    }
    static ASIOTime* timed(ASIOTime*,long side,ASIOBool now) {
        swap(side,now);
        return nullptr;
    }
    static void changed(ASIOSampleRate rate) {
        Callback callback;
        if(auto* h=callback.host;h && std::abs(h->rate-rate)>.5) h->reset=true;
    }
    static long message(long code,long value,void*,double*) {
        if(code==kAsioSelectorSupported) {
            return value==kAsioResetRequest || value==kAsioResyncRequest ||
                   value==kAsioBufferSizeChange || value==kAsioLatenciesChanged ||
                   value==kAsioSupportsTimeInfo || value==kAsioEngineVersion;
        }
        if(code==kAsioEngineVersion) return 2;
        if(code==kAsioSupportsTimeInfo) return 1;
        Callback callback;
        if(auto* h=callback.host) {
            if(code==kAsioLatenciesChanged) {h->latencyDirty=true;return 1;}
            if(code==kAsioResetRequest || code==kAsioResyncRequest || code==kAsioBufferSizeChange) {
                h->reset=true;return 1;
            }
        }
        return 0;
    }
    inline static ASIOCallbacks callbacks{swap,changed,message,timed};
    void process(int side) {
        if(inputs) for(int i=0;i<frames;++i) {
            input[2*i]=asio::read(ports[0].buffers[side],types[0],i);
            input[2*i+1]=inputs>1?asio::read(ports[1].buffers[side],types[1],i):input[2*i];
        }
        engine->process(output.data(),inputs?input.data():nullptr,frames);
        for(int i=0;i<frames;++i) {
            const auto left=output[2*i],right=output[2*i+1];
            asio::write(ports[inputs].buffers[side],types[inputs],i,outputs==1?(left+right)*.5f:left);
            if(outputs>1) asio::write(ports[inputs+1].buffers[side],types[inputs+1],i,right);
        }
        if(postOutput) driver->outputReady();
    }
    void latency(AsioRuntime& state) {
        long in=-1,out=-1;
        if(driver->getLatencies(&in,&out)!=ASE_OK) in=out=-1;
        state.inputLatency=inputs && in>=0 && in<=rate?in:-1;
        state.outputLatency=out>=0 && out<=rate?out:-1;
        engine->setRecordingLatencyFrames(align && inputs?std::max(0,state.roundTrip()):0);
    }
};

AsioBackend::AsioBackend()=default;
AsioBackend::~AsioBackend()=default;
void AsioBackend::close() {
    host_.reset();
    state_={};
    name_.clear();
    hasInput_=false;
}
bool AsioBackend::needsReopen() const {return host_ && host_->reset.load();}
bool AsioBackend::refreshLatency() {
    if(!host_ || host_->reset.load() || !host_->latencyDirty.exchange(false)) return false;
    host_->latency(state_);
    return true;
}
bool AsioBackend::showPanel() {
    if(!host_) return false;
    bool ok=host_->driver->controlPanel()==ASE_OK;
    host_->latencyDirty=true;
    return ok;
}
std::string AsioBackend::open(Engine* e,const AudioSettings& s,void* owner) {
    close();
    if(!validAudioChoice(s) || s.backend!="asio" || !e) return "Invalid ASIO settings";
    AudioDevices list;
    enumerate(list);
    for(auto& d:list.drivers) if(d.id==s.device) name_=d.name;
    if(name_.empty()) return "ASIO driver is unavailable";
    host_=std::make_unique<Host>();
    auto rc=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    host_->com=SUCCEEDED(rc);
    if(FAILED(rc) && rc!=RPC_E_CHANGED_MODE) {close();return "ASIO initialization failed";}
    std::wstring clsid(s.device.begin(),s.device.end());
    CLSID id{};
    if(FAILED(CLSIDFromString(clsid.c_str(),&id)) ||
       FAILED(CoCreateInstance(id,nullptr,CLSCTX_INPROC_SERVER,id,reinterpret_cast<void**>(&host_->driver)))) {
        close();
        return "Could not load the ASIO driver";
    }
    return start(e,s,owner);
}

#ifdef GHOVLZ_ASIO_TEST
std::string AsioBackend::testDriver(void* driver,Engine* e,const AudioSettings& s) {
    close();
    host_=std::make_unique<Host>();
    host_->driver=static_cast<IASIO*>(driver);
    host_->driver->AddRef();
    return start(e,s,nullptr);
}
#endif

std::string AsioBackend::start(Engine* e,const AudioSettings& s,void* owner) {
    auto fail=[&](const char* text) {close();return std::string(text);};
    auto& h=*host_;
    h.rate=s.sampleRate;
    auto* d=h.driver;
    Host* free=nullptr;
    if(!Host::active.compare_exchange_strong(free,&h)) return fail("Another ASIO driver is active");
    if(!d->init(owner)) return fail("ASIO driver busy or disconnected");
    ASIOSampleRate rate{};
    if(d->getSampleRate(&rate)!=ASE_OK || !std::isfinite(rate) || std::abs(rate-s.sampleRate)>.5) {
        if(d->setSampleRate(s.sampleRate)!=ASE_OK || d->getSampleRate(&rate)!=ASE_OK ||
           !std::isfinite(rate) || std::abs(rate-s.sampleRate)>.5)
            return fail("Driver refused sample rate");
    }
    long in{},out{},lo{},hi{},preferred{},step{};
    if(d->getChannels(&in,&out)!=ASE_OK || in<0 || out<1 || 2*s.asioOutput>=out ||
       (in && 2*s.asioInput>=in)) return fail("ASIO channel pair unavailable");
    state_.inputs=in;
    state_.outputs=out;
    h.inputs=in && s.asioInput>=0?std::min(2,int(in)-2*s.asioInput):0;
    h.outputs=std::min(2,int(out)-2*s.asioOutput);
    if(d->getBufferSize(&lo,&hi,&preferred,&step)!=ASE_OK) return fail("No ASIO buffer sizes");
    h.frames=asio::chooseFrames(s.frames,lo,hi,preferred,step);
    if(h.frames<=0 || h.frames>32768) return fail("Unsupported ASIO buffer size");
    const int n=h.inputs+h.outputs;
    for(int i=0;i<n;++i) {
        auto& port=h.ports[i];
        bool input=i<h.inputs;
        port.isInput=input?ASIOTrue:ASIOFalse;
        port.channelNum=input?s.asioInput*2+i:s.asioOutput*2+i-h.inputs;
        ASIOChannelInfo info{};
        info.channel=port.channelNum;
        info.isInput=port.isInput;
        if(d->getChannelInfo(&info)!=ASE_OK || !asio::supported(info.type))
            return fail("Unsupported ASIO channel format");
        h.types[i]=info.type;
    }
    h.postOutput=d->outputReady()==ASE_OK;
    if(d->createBuffers(h.ports,n,h.frames,&h.callbacks)!=ASE_OK) {
        if(h.frames==preferred || preferred>32768) return fail("Driver refused ASIO buffers");
        h.frames=preferred;
        for(auto& p:h.ports) p.buffers[0]=p.buffers[1]=nullptr;
        if(d->createBuffers(h.ports,n,h.frames,&h.callbacks)!=ASE_OK)
            return fail("Driver refused ASIO buffers");
    }
    h.created=true;
    for(int i=0;i<n;++i) if(!h.ports[i].buffers[0] || !h.ports[i].buffers[1])
        return fail("Incomplete ASIO buffers");
    h.input.resize(2*h.frames);
    h.output.resize(2*h.frames);
    h.engine=e;
    h.align=s.alignTakes;
    state_.frames=h.frames;
    e->prepare(s.sampleRate,h.frames);
    e->setLowLatencyMonitoring(s.fastMonitor);
    h.latency(state_);
    h.ready=true;
    if(d->start()!=ASE_OK) return fail("Could not start ASIO stream");
    h.started=true;
    hasInput_=h.inputs>0;
    h.latency(state_);
    return {};
}
}
#else
namespace ghovlz {
struct AsioBackend::Host {};
AsioBackend::AsioBackend()=default;
AsioBackend::~AsioBackend()=default;
void AsioBackend::enumerate(AudioDevices&) {}
std::string AsioBackend::open(Engine*,const AudioSettings&,void*) {return "ASIO unavailable in this build";}
void AsioBackend::close() {}
bool AsioBackend::needsReopen() const {return false;}
bool AsioBackend::refreshLatency() {return false;}
bool AsioBackend::showPanel() {return false;}
}
#endif
