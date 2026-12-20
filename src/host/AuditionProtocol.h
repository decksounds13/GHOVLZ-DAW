#pragma once

// Parent and scanner share a private, auto-deleting file. Never route state
// or samples through the command line or the plug-in's diagnostic streams.
#include <nlohmann/json.hpp>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace ghovlz::audition {
using Json=nlohmann::json;
using File=std::unique_ptr<std::FILE,decltype(&std::fclose)>;
inline File adopt(int fd) {
#if defined(_WIN32)
    auto* stream=fd<0?nullptr:_fdopen(fd,"r+b");
    if(!stream && fd>=0) _close(fd);
#else
    auto* stream=fd<0?nullptr:fdopen(fd,"r+b");
    if(!stream && fd>=0) close(fd);
#endif
    return File(stream,std::fclose);
}

constexpr uint32_t request=0x47484131,reply=0x47485231;
constexpr size_t metaLimit=8u<<20,stateLimit=88u<<20,sampleLimit=192000*2*8;
struct Packet {
    Json meta;
    std::string state;
    std::vector<float> samples;
};
struct Header {
    uint32_t kind,meta,state,samples;
};
inline bool write(std::FILE* file,uint32_t kind,const Json& meta,const std::string& state={},
                  const std::vector<float>& samples={}) {
    const auto text=meta.dump();
    if(text.size()>metaLimit || state.size()>stateLimit || samples.size()>sampleLimit) return false;
    Header h{kind,uint32_t(text.size()),uint32_t(state.size()),uint32_t(samples.size())};
    return !std::fseek(file,0,SEEK_SET) && std::fwrite(&h,sizeof(h),1,file)==1 &&
        std::fwrite(text.data(),1,h.meta,file)==h.meta &&
        (!h.state || std::fwrite(state.data(),1,h.state,file)==h.state) &&
        (!h.samples || std::fwrite(samples.data(),sizeof(float),h.samples,file)==h.samples) &&
        !std::fflush(file);
}
inline bool read(std::FILE* file,uint32_t kind,Packet& out) {
    Header h{};
    if(std::fseek(file,0,SEEK_SET) || std::fread(&h,sizeof(h),1,file)!=1 ||
       h.kind!=kind || h.meta>metaLimit || h.state>stateLimit || h.samples>sampleLimit ||
       h.samples%2 || (kind==request && h.samples)) return false;
    std::string text(h.meta,'\0');
    if(std::fread(text.data(),1,h.meta,file)!=h.meta) return false;
    out.meta=Json::parse(text,[](int depth,Json::parse_event_t,Json&){
        if(depth>4) throw std::runtime_error("Invalid preview message");
        return true;
    });
    if(!out.meta.is_object()) return false;
    out.state.resize(h.state);
    out.samples.resize(h.samples);
    return (!h.state || std::fread(out.state.data(),1,h.state,file)==h.state) &&
           (!h.samples || std::fread(out.samples.data(),sizeof(float),h.samples,file)==h.samples);
}
} // namespace ghovlz::audition
