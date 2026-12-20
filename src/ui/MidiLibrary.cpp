#include "ui/MidiLibrary.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <filesystem>
#include <map>
#include <string_view>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ghovlz {
namespace {
namespace fs=std::filesystem;
using Json=nlohmann::json;
constexpr size_t maxFiles=4096,maxFolders=32,maxVisits=16384,maxPath=16384;
constexpr int maxDepth=6;

std::string utf8(const fs::path& p) {
    const auto u=p.u8string();
    return {reinterpret_cast<const char*>(u.data()),u.size()};
}

fs::path fromText(const std::string& s,bool resolve=false) {
    if(s.empty() || s.size()>maxPath || s.find('\0')!=std::string::npos) return {};
    try {
        fs::path path{std::u8string(s.begin(),s.end())};
        if(!path.is_absolute()) {
            if(!resolve) return {};
            std::error_code ec;
            path=fs::absolute(path,ec);
            if(ec) return {};
        }
        path=path.lexically_normal().make_preferred();
        if(!path.has_filename() && path!=path.root_path()) path=path.parent_path();
        return path;
    } catch(const fs::filesystem_error&) {return {};}
}

std::string fold(std::string text) {
    bool wide=false;
    for(char& c:text) {
        if(c=='\\') c='/';
        if(c>='A' && c<='Z') c+=32;
        wide|=static_cast<unsigned char>(c)>=128;
    }
#ifdef _WIN32
    if(wide && text.size()<=maxPath) {
        std::wstring input(text.size(),0);
        int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),input.data(),int(input.size()));
        if(!size) return text;
        std::wstring lower(size*2,0);
        size=LCMapStringEx(LOCALE_NAME_INVARIANT,LCMAP_LOWERCASE,input.data(),size,lower.data(),int(lower.size()),nullptr,nullptr,0);
        if(size) {lower.resize(size);return utf8(fs::path(lower));}
    }
#else
    (void)wide;
#endif
    return text;
}

std::string key(const std::string& path) {
#ifdef _WIN32
    return fold(path);
#else
    return path;
#endif
}

bool accepts(const fs::path& p,bool audio) {
    const auto suffix=fold(utf8(p.extension()));
    if(audio) return suffix==".wav";
    return suffix==".mid" || suffix==".midi";
}

bool plain(const fs::path& path,bool directory) {
    std::error_code ec;
    const auto status=fs::symlink_status(path,ec);
    if(ec || !(directory?fs::is_directory(status):fs::is_regular_file(status))) return false;
#ifdef _WIN32
    // Junctions can appear as directories even when link following is off.
    const auto attr=GetFileAttributesW(path.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES || (attr&FILE_ATTRIBUTE_REPARSE_POINT)) return false;
#endif
    return true;
}
} // namespace

void MidiLibrary::index() {
    searchable.clear();
    searchable.reserve(files.size());
    for(const auto& entry:files) searchable.push_back(fold(entry.path));
}

void MidiLibrary::remember(const std::string& utf8Path) {
    const auto path=fromText(utf8Path,true);
    if(!accepts(path,audio) || !plain(path,false)) return;
    const auto full=utf8(path),id=key(full);
    auto found=std::find_if(files.begin(),files.end(),[&](const auto& e){return key(e.path)==id;});
    const bool favorite=found!=files.end() && found->favorite;
    if(found!=files.end()) files.erase(found);
    files.insert(files.begin(),{full,utf8(path.stem()),favorite});
    registered.insert(id);
    if(files.size()>maxFiles) {
        auto last=std::find_if(files.rbegin(),files.rend()-1,[](const auto& e){return !e.favorite;});
        if(last==files.rend()-1) last=files.rbegin();
        registered.erase(key(last->path));
        files.erase(std::prev(last.base()));
    }
    index();
}

void MidiLibrary::addFolder(const std::string& utf8Dir) {
    auto path=fromText(utf8Dir,true);
    if(path.empty() || !plain(path,true)) return;
    const auto full=utf8(path),id=key(full);
    auto found=std::find_if(folders.begin(),folders.end(),[&](const auto& f){return key(f)==id;});
    if(found!=folders.end()) folders.erase(found);
    if(folders.size()>=maxFolders) return;
    folders.insert(folders.begin(),full);
    refresh();
}

void MidiLibrary::refresh() {
    // Keep the previous order of retained files. Explicit saves and drops
    // have priority over newly discovered entries when the index is full.
    std::map<std::string,Entry> scanned;
    std::set<std::string> visited;
    size_t budget=maxVisits;
    for(const auto& folder:folders) {
        if(!budget || scanned.size()>=maxFiles) break;
        const auto root=fromText(folder);
        if(!plain(root,true) || !visited.insert(key(folder)).second) continue;
        std::error_code ec;
        fs::recursive_directory_iterator it(root,fs::directory_options::skip_permission_denied,ec),end;
        while(!ec && it!=end && budget && scanned.size()<maxFiles) {
            --budget;
            const auto& path=it->path();
            if(it.depth()>=maxDepth || !plain(path,true)) it.disable_recursion_pending();
            try {
                const auto full=utf8(path);
                if(full.size()>maxPath) it.disable_recursion_pending();
                else if(it.recursion_pending()) {
                    if(!visited.insert(key(full)).second) it.disable_recursion_pending();
                } else if(accepts(path,audio) && plain(path,false)) {
                    // Some Unix filesystems permit non-UTF-8 names. Such a
                    // name cannot be stored in the user's JSON preferences.
#ifndef _WIN32
                    (void)Json(full).dump();
#endif
                    scanned.emplace(key(full),Entry{full,utf8(path.stem()),false});
                }
            } catch(const fs::filesystem_error&) {it.disable_recursion_pending();}
              catch(const Json::exception&) {it.disable_recursion_pending();}
            it.increment(ec);
        }
    }
    std::vector<Entry> fresh;
    std::set<std::string> kept;
    for(const auto& old:files) {
        auto id=key(old.path);
        auto match=scanned.find(id);
        if(match!=scanned.end()) {
            match->second.favorite=old.favorite;
            fresh.push_back(std::move(match->second));
            scanned.erase(match);
        } else if(registered.contains(id) && plain(fromText(old.path),false)) fresh.push_back(old);
        else continue;
        if(registered.contains(id)) kept.insert(id);
    }
    for(auto& [id,entry]:scanned) {
        if(fresh.size()>=maxFiles) break;
        fresh.push_back(std::move(entry));
    }
    registered=std::move(kept);
    files=std::move(fresh);
    index();
}

std::vector<int> MidiLibrary::search(const std::string& query,bool favoritesOnly) const {
    constexpr auto spaces=" \r\n\t";
    const auto text=fold(query);
    std::vector<std::string_view> words;
    for(auto i=text.find_first_not_of(spaces);i!=std::string::npos;) {
        const auto end=text.find_first_of(spaces,i);
        words.push_back(std::string_view(text).substr(i,end-i));
        i=text.find_first_not_of(spaces,end);
    }
    std::vector<int> matches;
    matches.reserve(files.size());
    for(size_t i=0;i<files.size();++i) {
        if(favoritesOnly && !files[i].favorite) continue;
        if(i<searchable.size() && std::all_of(words.begin(),words.end(),
            [&](auto token){return searchable[i].find(token)!=std::string::npos;}))
            matches.push_back(int(i));
    }
    return matches;
}

Json MidiLibrary::save() const {
    Json rows=Json::array();
    for(const auto& f:files)
        rows.push_back({{"path",f.path},{"favorite",f.favorite},{"manual",registered.contains(key(f.path))}});
    return {{"version",1},{"folders",folders},{"files",std::move(rows)}};
}

void MidiLibrary::load(const Json& preferences) {
    folders.clear();files.clear();registered.clear();searchable.clear();
    if(!preferences.is_object() || !preferences.contains("version") || preferences.at("version")!=1) return;
    // Do not stat, scan or open cached paths on startup, including network drives.
    std::set<std::string> seen;
    if(auto it=preferences.find("folders"); it!=preferences.end() && it->is_array()) {
        for(size_t i=0;i<std::min(it->size(),maxFolders);++i) {
            const auto& value=it->at(i);
            if(!value.is_string()) continue;
            const auto path=fromText(value.get_ref<const std::string&>());
            if(path.empty()) continue;
            const auto full=utf8(path);
            if(seen.insert(key(full)).second) folders.push_back(full);
        }
    }
    seen.clear();
    if(auto it=preferences.find("files"); it!=preferences.end() && it->is_array()) {
        for(size_t i=0;i<std::min(it->size(),maxFiles);++i) {
            const auto& row=it->at(i);
            if(!row.is_object() || !row.contains("path") || !row.at("path").is_string()) continue;
            const auto path=fromText(row.at("path").get_ref<const std::string&>());
            if(!accepts(path,audio)) continue;
            const auto full=utf8(path),id=key(full);
            if(!seen.insert(id).second) continue;
            files.push_back({full,utf8(path.stem()),row.contains("favorite") && row.at("favorite")==true});
            if(row.contains("manual") && row.at("manual")==true) registered.insert(id);
        }
    }
    index();
}
} // namespace ghovlz
