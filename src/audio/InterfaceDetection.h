#pragma once

#include "audio/AudioSettings.h"
#include <cctype>

namespace ghovlz {

// Only consider active endpoints, never arbitrary names from a project. Match
// distinctive terms shared by both directions and a registered ASIO driver.
inline AudioSettings detectInterface(const AudioDevices& devices) {
    auto words=[](std::string s) {
        for(auto& c:s) {
            const auto byte=static_cast<unsigned char>(c);
            c=std::isalnum(byte)?char(std::tolower(byte)):' ';
        }
        return " "+s+" ";
    };
    auto endpointMatches=[&](const auto& list,const std::string& word) {
        return std::any_of(list.begin(),list.end(),[&](const auto& d) {
            return !d.id.empty() && d.id!="off" && words(d.name).find(" "+word+" ")!=std::string::npos;
        });
    };
    int candidates=0,matched=0;
    std::string single,best;
    if(devices.asioAvailable) for(auto& d:devices.drivers) {
        if(!asioId(d.id)) continue;
        auto key=words(d.name);
        if(key.find("asio4all")!=std::string::npos || key.find("flexasio")!=std::string::npos ||
           key.find("generic")!=std::string::npos || key.find("fl studio")!=std::string::npos ||
           key.find("virtual")!=std::string::npos || key.find("voicemeeter")!=std::string::npos ||
           key.find("built in")!=std::string::npos || key.find("realtek")!=std::string::npos ||
           key.find("offline")!=std::string::npos) continue;
        ++candidates;
        single=d.id;
        std::istringstream stream(key);
        std::string term;
        while(stream>>term) {
            if(term.size()<3 || term=="asio" || term=="usb" || term=="driver" || term=="audio" ||
               term=="interface" || term=="device" || term=="pro" || term=="windows") continue;
            if(endpointMatches(devices.inputs,term) && endpointMatches(devices.outputs,term)) {
                ++matched;
                best=d.id;
                break;
            }
        }
    }
    AudioSettings choice;
    // Some ASIO-only interfaces expose no Windows endpoints. The driver must
    // still initialize and start successfully to count as connected.
    if(matched==1 || candidates==1) {
        choice.backend="asio";
        choice.device=matched==1?best:single;
        choice.frames=128;
        return choice;
    }
    // Windows commonly names a USB pair "Input (model USB)" / "Speakers
    // (model USB)". Require a single exact device label across both sides.
    auto usbLabel=[&](const AudioEndpoint& ep) -> std::string {
        if(ep.id.empty() || ep.id=="off") return {};
        auto left=ep.name.rfind('(');
        if(left==std::string::npos || ep.name.back()!=')') return {};
        auto name=words(ep.name.substr(left+1,ep.name.size()-left-2));
        return name.find(" usb ")!=std::string::npos?name:std::string{};
    };
    int pairs=0;
    for(auto& in:devices.inputs) {
        auto label=usbLabel(in);
        if(label.empty()) continue;
        for(auto& out:devices.outputs) if(usbLabel(out)==label) {
            ++pairs;
            choice.inputId=in.id;
            choice.outputId=out.id;
        }
    }
    return pairs==1?choice:AudioSettings{};
}

} // namespace ghovlz
