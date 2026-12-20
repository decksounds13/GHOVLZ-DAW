#pragma once
#include "host/PluginHost.h"
namespace ghovlz {
std::string encodePluginState(const char* bytes,size_t count);
std::string decodePluginState(const std::string& text);
bool isLegacyPlugin(const std::string& path);
bool probeLegacyPlugin(const std::string& path,PluginInfo& info,std::string& error);
std::shared_ptr<Device> loadLegacyPlugin(const std::string& path,std::string& error,bool effectsOnly=false);
bool openLegacyEditor(Device&,std::string&,void*);
void closeLegacyEditor(Device&);
bool legacyEditorOpen(const Device&);
bool pollLegacyEdit(Device&,PluginEdit&);
std::vector<std::string> legacyPrograms(Device&);
bool selectLegacyProgram(Device&,int index,std::string& error);
bool loadLegacyPreset(Device&,std::string& bytes,std::string& error);
}
