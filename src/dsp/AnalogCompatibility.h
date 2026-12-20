#pragma once

#include "dsp/Devices.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <string_view>

namespace ghovlz {

// 0.19 parameter identities are also automation and MIDI binding targets.
// Keep this schema independent of the current device's control order.
inline constexpr std::array<std::string_view,17> classicAnalogControls{
    "lowX","highX","lowDrive","lowFlavor","midDrive","midFlavor","highDrive","highFlavor",
    "tolerance","drift","speed","react","mix","output","lowMotion","midMotion","highMotion"
};

inline bool classicAnalogControl(std::string_view key) {
    return std::find(classicAnalogControls.begin(),classicAnalogControls.end(),key)!=classicAnalogControls.end();
}

// Presets and chains always stored all 17 controls. Accept only that exact
// layout and let the regular loader validate each saved number and choice.
inline void completeClassicAnalog(nlohmann::json& params) {
    if (!params.is_object() || params.size()!=classicAnalogControls.size()) return;
    for (auto it=params.begin();it!=params.end();++it)
        if (!classicAnalogControl(it.key())) return;
    // The preset destination may have been edited. Seed the added controls
    // from a fresh device so the same file always produces the same sound.
    const auto defaults=createDevice("analog");
    for (const auto& p:defaults->params)
        if (!params.contains(p.id)) params[p.id]=p.id=="bands"?0.f:p.target.load();
}

} // namespace ghovlz
