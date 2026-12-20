#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"

#include <filesystem>
#include <iostream>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <stdlib.h>
#include "host/LegacyPlugin.h"
#endif

#include "audition.inc"

namespace {
// A plug-in's diagnostics can share stdout. Emit one recognizable, bounded
// UTF-8 line and keep field separators out of vendor-supplied names.
std::string clean(const std::string& s) {
    std::string out;
    for (size_t i=0;i<s.size() && out.size()<1024;) {
        const auto ch=static_cast<unsigned char>(s[i]);
        if (ch<128) {
            out+=ch<32 || ch==127?' ':char(ch);
            ++i;
            continue;
        }
        const size_t width=ch<194 || ch>244?0:ch<224?2:ch<240?3:4;
        bool valid=width && i+width<=s.size();
        for (size_t k=1;valid && k<width;++k) valid=(s[i+k]&0xC0)==0x80;
        if (valid) {
            const auto second=static_cast<unsigned char>(s[i+1]);
            valid=!(ch==224 && second<160) && !(ch==237 && second>=160) &&
                  !(ch==240 && second<144) && !(ch==244 && second>=144);
        }
        if (valid) {out.append(s,i,width); i+=width;}
        else {out+='?'; ++i;}
    }
    return out;
}

int metadata(const std::string& name,const std::string& vendor,const std::string& category) {
    std::cout<<"\nGHOVLZ_PLUGIN\t"<<clean(name)<<'\t'<<clean(vendor)<<'\t'<<clean(category)<<std::endl;
    return 0;
}
int skip(bool arch) {
    std::cout<<"\nGHOVLZ_SKIP"<<std::endl;
    return arch?8:7;
}

int scan(const std::string& path) {
    std::string error;
#if defined(_WIN32)
    if (ghovlz::isLegacyPlugin(path)) {
        ghovlz::PluginInfo info;
        if (!ghovlz::probeLegacyPlugin(path,info,error)) {
            if(error=="not a plugin" || error=="incompatible architecture") return skip(error=="incompatible architecture");
            std::cout<<"\nGHOVLZ_ERROR\t"<<clean(error)<<std::endl;
            return 9;
        }
        return metadata(info.name,info.vendor,info.category);
    }
#endif
    // Instantiate only the first audio class, exactly as the host does.
    // Validate initialization and teardown here while still out of process.
    Steinberg::Vst::HostApplication context;
    auto module=VST3::Hosting::Module::create(path,error);
    if (!module) return skip(false);
    const auto& factory=module->getFactory();
    factory.setHostContext(&context);
    for (const auto& ci:factory.classInfos()) {
        if (ci.category()!=kVstAudioEffectClass) continue;
        auto component=factory.createInstance<Steinberg::Vst::IComponent>(ci.ID());
        if (!component) return 4;
        if (component->initialize(&context)!=Steinberg::kResultOk) return 5;
        Steinberg::FUnknownPtr<Steinberg::Vst::IAudioProcessor> processor(component);
        const bool source=component->getBusCount(Steinberg::Vst::kAudio,Steinberg::Vst::kInput)<=0;
        component->terminate();
        if (!processor) return 6;
        const auto category=source?std::string("Instrument"):ci.subCategoriesString();
        return metadata(ci.name().empty()?"VST3":ci.name(),ci.vendor(),category.empty()?"Fx":category);
    }
    return skip(false);
}
} // namespace

int main(int argc,char** argv) {
#if defined(_WIN32)
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior(0,_WRITE_ABORT_MSG|_CALL_REPORTFAULT);
#endif
    if(argc==3 && std::string_view(argv[1])=="--ghovlz-audition")
        return auditionRequest(argv[2]);
#if defined(_WIN32)
    // main's narrow argv uses the active ANSI code page, which can lose a
    // Unicode path even when the host started us with CreateProcessW.
    int count=0;
    auto args=CommandLineToArgvW(GetCommandLineW(),&count);
    if (!args) return 2;
    std::filesystem::path file;
    if (count==2) file=args[1];
    LocalFree(args);
    if (file.empty()) return 2;
    const auto bytes=file.u8string();
    return scan(std::string(bytes.begin(),bytes.end()));
#else
    return argc==2?scan(argv[1]):2;
#endif
}
