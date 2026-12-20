#pragma once
#include <filesystem>
#include <string>

namespace ghovlz {
struct Studio;
bool savePluginPatch(Studio& studio,const std::filesystem::path& file,const std::string& id,std::string& error);
}
