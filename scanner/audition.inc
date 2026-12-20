#include "host/AuditionProtocol.h"
#include "host/PluginHost.h"
#include "host/PluginPrograms.h"
#include "model/Project.h"
#include "ui/PresetAudition.h"
#include <charconv>
#include <cmath>
#include <string_view>

namespace {
namespace ipc=ghovlz::audition;
template<typename T> bool parseNumber(std::string_view text,T& n) {
    const auto end=text.data()+text.size();
    const auto parsed=std::from_chars(text.data(),end,n);
    return parsed.ec==std::errc{} && parsed.ptr==end;
}

bool restore(ghovlz::Device& device,const ipc::Packet& in,std::string& error) {
    const std::string_view state=in.state;
    if(state.starts_with("program:")) {
        int index=-1;
        if(!parseNumber(state.substr(8),index) || index<0) {error="Invalid program index";return false;}
        return ghovlz::selectPluginProgram(device,index,error);
    }
    if(state.starts_with("file:")) {
        const auto path=std::filesystem::u8path(state.substr(5));
        return ghovlz::loadPluginPreset(device,path,error);
    }
    if(!state.empty()) device.setPluginState(in.state);
    for(const auto& [id,value]:in.meta.at("params").items()) {
        const float normalized=value.get<float>();
        if(!device.find(id) || !std::isfinite(normalized) || normalized<0 || normalized>1) {
            error="Saved parameters do not match this plug-in";
            return false;
        }
        device.set(id,normalized);
    }
    return true;
}

int auditionRequest(const char* argument) {
    try {
#if defined(_WIN32)
        uintptr_t raw=0;
        if(!parseNumber(argument,raw)) return 2;
        HANDLE h=reinterpret_cast<HANDLE>(raw);
        if(!SetHandleInformation(h,HANDLE_FLAG_INHERIT,0)) return 2;
        auto file=ipc::adopt(_open_osfhandle(intptr_t(raw),_O_RDWR|_O_BINARY|_O_NOINHERIT));
#else
        int fd=-1;
        if(!parseNumber(argument,fd) || fd<3 || fcntl(fd,F_SETFD,FD_CLOEXEC)<0) return 2;
        auto file=ipc::adopt(fd);
#endif
        ipc::Packet in;
        if(!file || !ipc::read(file.get(),ipc::request,in)) return 2;
        const auto action=in.meta.at("action").get<std::string>();
        const auto path=in.meta.at("path").get<std::string>();
        if(!std::filesystem::u8path(path).is_absolute() ||
           (action!="list" && action!="render" && action!="resolve")) return 2;
        auto failure=[&](std::string message) {
            if(message.empty()) message="Cannot load this plug-in preset";
            return ipc::write(file.get(),ipc::reply,{{"error",message.substr(0,1024)}})?0:3;
        };
        std::string error;
        ghovlz::PluginHost host;
        auto device=host.instantiate(path,error);
        if(!device) return failure(error);
        if(action=="list") {
            const auto programs=ghovlz::pluginPrograms(*device);
            return ipc::write(file.get(),ipc::reply,{{"programs",programs}})?0:3;
        }
        if(!restore(*device,in,error)) return failure(error);
        // Preserve the patch as selected, before note events and transport
        // time can modify an instrument's internal state.
        const auto state=device->pluginState();
        ipc::Json params=ipc::Json::object();
        for(const auto& p:device->params) params[p.id]=p.target.load();
        const ipc::Json meta{{"params",std::move(params)}};
        if(action=="resolve") return ipc::write(file.get(),ipc::reply,meta,state)?0:3;
        // A generic sampler's program name may identify a drum library.
        device->name+=" "+in.meta.at("name").get<std::string>();
        const auto audio=ghovlz::renderDeviceAudition(*device,in.meta.at("instrument").get<bool>(),
            in.meta.at("rate").get<int>(),in.meta.at("bpm").get<double>());
        if(!audio) return failure("No preview audio from this plug-in");
        return ipc::write(file.get(),ipc::reply,meta,state,audio->interleaved)?0:3;
    } catch(...) {
        return 3;
    }
}
} // namespace
