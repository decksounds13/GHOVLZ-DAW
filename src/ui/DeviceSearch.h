#pragma once

#include "host/PluginCatalog.h"
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ghovlz {

struct SearchItem {
    std::string key,name,vendor,category,format,path;
};

SearchItem nativeSearchItem(int index);
// 0..99 are devices, 100..999 are immutable factory patches. Scanned
// plug-ins retain their original 1000 + catalog index IDs.
inline constexpr int presetBase=100;
struct LibraryPreset {
    SearchItem item;
    int device,patch;
};
const std::vector<LibraryPreset>& presetLibrary();
const LibraryPreset* libraryPreset(int id);
SearchItem pluginSearchItem(const PluginEntry& entry);
std::string normalizeTag(const std::string& raw);
std::string completeQuery(const std::string& query,const std::string& suggestion);

struct DeviceSearch {
    // Plug-in favorites are maintained by PluginCatalog. This set holds
    // stable native device and factory patch keys, independent of list order.
    std::set<std::string> favorites;
    bool load(const std::string& file);
    bool save(const std::string& file) const;
    std::vector<std::string> tags(const std::string& key) const;
    std::vector<std::string> factoryTags(const SearchItem& item) const;
    bool toggleTag(const std::string& key,const std::string& tag);
    size_t tagRevision() const {return revision;}
    bool matches(const SearchItem& item,const std::string& query) const;
    std::vector<std::string> suggestions(const std::vector<SearchItem>& items,
                                         const std::string& query,bool tagsOnly=false) const;
private:
    size_t revision=0;
    std::map<std::string,std::vector<std::string>> custom;
};

} // namespace ghovlz
