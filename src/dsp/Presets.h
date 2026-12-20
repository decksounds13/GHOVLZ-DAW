#pragma once
#include "core/Types.h"
#include <map>

namespace ghovlz {
struct FactoryPreset {
    std::string name;
    std::map<std::string,float> params;
};

// UI thread only. Every entry describes a complete starting point.
const std::vector<FactoryPreset>& factoryPresets(const std::string& type);
int matchingPreset(const Device& device);
}
