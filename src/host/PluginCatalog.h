#pragma once

#include <memory>
#include <string>
#include <vector>

namespace ghovlz {

struct PluginEntry {
    std::string path, name, vendor, category, error;
    bool favorite = false, blocked = false;
};

struct PluginCatalogState {
    std::vector<PluginEntry> entries;
    std::vector<std::string> defaults, folders;
    bool autoScan = true, scanning = false, configured = false, includeDefaults = true;
    int completed = 0, total = 0;
    std::string current, status;
};

// Construct with the host's scanner and blacklist paths. No scan is triggered
// until the application requests one. Snapshots remain valid across updates.
class PluginCatalog {
public:
    PluginCatalog(std::string configDir, std::string scanner, std::string blacklist, bool useDefaults = true);
    ~PluginCatalog();
    std::shared_ptr<const PluginCatalogState> snapshot() const;
    void scan(bool force = false);
    void cancel();
    void configure(bool startScan);
    void setIncludeDefaults(bool enabled);
    void setAutoScan(bool enabled);
    void addFolder(const std::string& path);
    void removeFolder(const std::string& path);
    void favorite(const std::string& path);
    void retry(const std::string& path);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace ghovlz
