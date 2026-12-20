#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace ghovlz {
class Device;

// Use a detached instance on its owner thread, before starting playback.
// Program indices refer to the list returned by the same plug-in version.
// Successful recalls update both the private state and host parameter targets.
std::vector<std::string> pluginPrograms(Device&);
bool selectPluginProgram(Device&,int index,std::string& error);
bool loadPluginPreset(Device&,const std::filesystem::path&,std::string& error);
} // namespace ghovlz
