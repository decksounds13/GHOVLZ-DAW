#pragma once

#include <memory>
#include <stop_token>
#include <string>
#include <vector>

namespace ghovlz {
struct Media;
struct DeviceState;

// Blocking calls for the background browser queue. The caller supplies the
// installed scanner and an enabled plug-in from the current scan catalog.
// No plug-in code is loaded by the calling process.
std::vector<std::string> queryPluginPrograms(const std::string& scanner,const std::string& plugin,
                                             std::stop_token cancel,std::string& error);
// state.state accepts program:<index>, file:<UTF-8 path>, or an existing
// project snapshot. Only a successful reply commits state and parameters.
bool resolvePluginPreset(const std::string& scanner,DeviceState& state,
                         std::stop_token cancel,std::string& error);
std::shared_ptr<const Media> auditionPlugin(const std::string& scanner,DeviceState& state,
                                            bool instrument,int rate,double bpm,
                                            std::stop_token cancel,std::string& error);
} // namespace ghovlz
