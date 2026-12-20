#pragma once

#include "core/Types.h"

#include <memory>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace ghovlz {

struct PluginInfo {
    std::string name, vendor, category;
};

struct PluginEdit {
    enum class Phase { Begin, Perform, End, Touch, ToggleListen };
    Phase phase=Phase::Begin;
    std::string deviceId, paramId;
    float value=0; // VST3 normalized parameter value
    bool listened=false; // genuine editor intent at enqueue time, never a refresh
};

// Hosts VST 3 modules through the Steinberg SDK (MIT since 3.8).
// Scanning runs out of process so a plugin that aborts cannot take the DAW down.
class PluginHost {
public:
    void setScannerExecutable(std::string path);
    void setBlacklistFile(std::string path);

    bool scan(const std::string& pluginPath, std::string& error);
    // Paths are UTF-8. Worker probes do not affect the UI's lastName().
    bool probe(const std::string& path, PluginInfo& info, std::string& error);
    bool probe(const std::string& path, PluginInfo& info, std::string& error,
               const std::atomic<bool>& cancel, int timeoutMs=20000);
    bool isBlacklisted(const std::string& pluginPath) const;
    bool unblock(const std::string& path);
    std::vector<std::string> blockedPaths() const;
    bool effectInfo(const std::string& path,PluginInfo& info,std::string& error);
    std::shared_ptr<Device> instantiate(const std::string& pluginPath, std::string& error,bool effectsOnly=false);
    std::string lastName() const;

    void setState(Device& device, const std::string& encoded);
    std::string stateOf(const Device& device) const;

    // UI thread only. Drain pollEdit each UI tick, including after closing a
    // view. The caller routes Perform to manual controls or automation write.
    // Returning false also synchronizes playback values to any open editor.
    static void setListen(Device& device,bool enabled);
    static bool canListen(const Device& device,size_t index);
    static bool pollEdit(Device& device, PluginEdit& edit);
    static bool openEditor(Device& device, std::string& error, void* owner=nullptr);
    static bool editorOpen(const Device& device);
    static void closeEditor(Device& device);

private:
    void block(const std::string& path);
    mutable std::mutex config_;
    std::map<std::string,std::pair<std::string,PluginInfo>> verified_;
    std::string scanner_;
    std::string blacklist_;
    std::vector<std::string> unsaved_;
    std::string lastName_;
};

} // namespace ghovlz
