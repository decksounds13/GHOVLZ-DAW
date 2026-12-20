#include "dsp/Presets.h"
#include "dsp/Arc.h"
#include "dsp/Devices.h"
#include "dsp/LayerRack.h"
#include <cmath>

namespace ghovlz {
namespace {
using Values=std::map<std::string,float>;
using Library=std::map<std::string,std::vector<FactoryPreset>>;
Library makeLibrary() {
    Library result;
    for (const auto& type:nativeDeviceTypes()) {
        if (isLayerRack(type)) continue; // A .ghrack also carries the routing graph.
        auto device=createDevice(type);
        if (!device || device->params.empty()) continue;
        Values defaults;
        for (const auto& param:device->params)
            defaults.emplace(param.id,param.target.load());
        result[type].push_back({"Default",std::move(defaults)});
    }
    auto add=[&](const std::string& type,const std::string& name,const Values& changes) {
        auto& bank=result.at(type);
        auto state=bank.front().params;
        for (const auto& [key,value]:changes) state.at(key)=value;
        bank.push_back({name,std::move(state)});
    };
    #include "dsp/FactoryBank.inc"
    for (const auto& patch:arcPresets()) add("arc",patch.name,patch.params);
    result.at("arc").erase(result.at("arc").begin()); // First ARC patch already uses the defaults.

    // Three-way parallel compression. Bound upward gain on tails and leave headroom at the output.
    add("dyn","OTT",{{"f1",110},{"f2",2400},{"threshold",-20},{"ratio",10},{"upThreshold",-34},
        {"upRatio",4},{"knee",6},{"amount",.8f},{"maxBoost",18},{"attack",3},{"release",120},
        {"lowAttack",2},{"highAttack",.5f},{"lowRelease",1.4f},{"highRelease",.8f},
        {"midGain",-1},{"highGain",1},{"makeup",-2}});
    add("dyn","OTT+",{{"f1",100},{"f2",2800},{"threshold",-24},{"ratio",18},{"upThreshold",-31},
        {"upRatio",8},{"knee",4},{"amount",1},{"maxBoost",24},{"attack",1.5f},{"release",85},
        {"lowAttack",3},{"highAttack",.4f},{"lowRelease",1.7f},{"highRelease",.7f},
        {"lowGain",1},{"midGain",-1},{"highGain",2},{"makeup",-3}});
    add("dyn","Bus Glue",{{"threshold",-16},{"ratio",1.6f},{"knee",9},{"attack",30},
        {"release",240},{"amount",.65f},{"lowDepth",.65f}});
    add("dyn","Drum Punch",{{"f1",150},{"f2",3800},{"threshold",-22},{"ratio",4},
        {"attack",24},{"release",90},{"lowAttack",1.4f},{"highAttack",.5f},{"mix",.6f},{"makeup",1}});
    add("dyn","Bass Control",{{"f1",160},{"threshold",-24},{"ratio",4},{"attack",12},
        {"release",160},{"knee",6},{"midDepth",.25f},{"highDepth",0}});
    add("dyn","Vocal Lift",{{"f1",180},{"f2",4800},{"threshold",-17},{"ratio",2.5f},
        {"upThreshold",-36},{"upRatio",1.6f},{"maxBoost",6},{"floor",-66},{"knee",6},
        {"lowDepth",.2f},{"highDepth",.45f},{"attack",8},{"release",135}});
    add("dyn","Tame Highs",{{"f1",180},{"f2",5200},{"threshold",-30},{"ratio",4},
        {"attack",.8f},{"release",65},{"knee",5},{"lowDepth",0},{"midDepth",0}});
    return result;
}
}

const std::vector<FactoryPreset>& factoryPresets(const std::string& type) {
    static const Library library=makeLibrary();
    static const std::vector<FactoryPreset> empty;
    auto it=library.find(type);
    return it==library.end()?empty:it->second;
}
int matchingPreset(const Device& device) {
    const auto& bank=factoryPresets(device.type);
    for (int i=0;i<int(bank.size());++i) {
        bool same=true;
        for (const auto& control:device.params) {
            // A transcription's MIDI layout is independent of its drum timbre.
            if(device.type=="beatbox" && control.id.starts_with("note")) continue;
            auto it=bank[i].params.find(control.id);
            if (it==bank[i].params.end() || std::abs(control.target.load()-it->second)>1e-5f) {
                same=false;
                break;
            }
        }
        if (same) return i;
    }
    return -1;
}
}
