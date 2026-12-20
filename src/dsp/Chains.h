#pragma once

#include "model/Project.h"
#include <filesystem>

namespace ghovlz {
struct EffectChain {
    std::string name;
    std::vector<DeviceState> devices;
};

bool isChainEffect(const std::string& type);
const std::vector<EffectChain>& factoryChains();
bool saveChainFile(const std::filesystem::path& path, const EffectChain& chain, std::string& error);
bool loadChainFile(const std::filesystem::path& path, EffectChain& chain, std::string& error);
} // namespace ghovlz
