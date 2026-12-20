#pragma once
#include <nlohmann/json_fwd.hpp>
#include <set>
#include <string>
#include <vector>

namespace ghovlz {

// The cached listing belongs to the local user, independent of the project.
// Paths are UTF-8. Favorite flags may be changed directly in the browser.
struct MidiLibrary {
    MidiLibrary(bool audio=false):audio(audio) {}
    struct Entry {std::string path,name;bool favorite=false;};
    std::vector<Entry> files;
    void remember(const std::string& utf8Path);
    void addFolder(const std::string& utf8Dir);
    void refresh();
    std::vector<int> search(const std::string& query,bool favoritesOnly) const;
    nlohmann::json save() const;
    void load(const nlohmann::json& preferences);
private:
    bool audio=false;
    std::vector<std::string> folders;
    std::set<std::string> registered;
    std::vector<std::string> searchable;
    void index();
};

} // namespace ghovlz
