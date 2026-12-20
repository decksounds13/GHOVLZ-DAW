#pragma once

#include <filesystem>
#include <map>
#include <string>

namespace ghovlz {
class Device;

bool savePresetFile(const std::filesystem::path& path, const Device& device, std::string& error);
// Only replace values after validating the entire file against the target device.
bool loadPresetFile(const std::filesystem::path& path, const Device& device,
                    std::map<std::string, float>& values, std::string& error,bool arcFile=false,std::string* tables=nullptr);
} // namespace ghovlz
