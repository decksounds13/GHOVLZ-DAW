#include "model/DevicePlacement.h"
#include "host/PluginCatalog.h"
#include "host/PluginHost.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ghovlz {
namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using Paths = std::vector<std::string>;

std::string utf8(const fs::path& p) {
    auto u = p.u8string();
    return {u.begin(),u.end()};
}
std::string lower(std::string s) {
    for (auto& c:s) if (c>='A' && c<='Z') c += 'a'-'A';
    return s;
}
std::string key(const std::string& path) {
#ifdef _WIN32
    return lower(utf8(fs::u8path(path).lexically_normal().make_preferred()));
#else
    return path;
#endif
}
std::string normalized(const std::string& path) {
    if (path.empty() || path.find_first_of("\r\n")!=std::string::npos || path.find('\0')!=std::string::npos) return {};
    auto p=fs::u8path(path).lexically_normal().make_preferred();
    if (!p.is_absolute()) return {};
    if (!p.has_filename() && p!=p.root_path()) p=p.parent_path();
    return utf8(p);
}
bool includes(const Paths& paths,const std::string& path) {
    const auto id=key(path);
    return std::any_of(paths.begin(),paths.end(),[&](const auto& existing){return key(existing)==id;});
}
struct Root {
    std::string path;
    bool dll=false;
};
std::vector<Root> standardRoots() {
    std::vector<Root> roots;
#ifdef _WIN32
    const auto add=[&](const wchar_t* var,const wchar_t* tail,bool dll=false){
        if (const auto* p=_wgetenv(var); p && *p) roots.push_back({utf8(fs::path(p)/tail),dll});
    };
    add(L"CommonProgramFiles",L"VST3");
    add(L"LOCALAPPDATA",L"Programs\\Common\\VST3");
#if defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__))
    add(L"ProgramFiles",L"VstPlugins",true);
    add(L"ProgramFiles",L"Steinberg\\VstPlugins",true);
    add(L"CommonProgramFiles",L"VST2",true);
#endif
#elif defined(__APPLE__)
    roots.push_back({"/Library/Audio/Plug-Ins/VST3"});
    if(const auto* home=std::getenv("HOME")) roots.push_back({utf8(fs::path(home)/"Library/Audio/Plug-Ins/VST3")});
#else
    roots.push_back({"/usr/lib/vst3"});
    roots.push_back({"/usr/local/lib/vst3"});
    if(const auto* home=std::getenv("HOME")) roots.push_back({utf8(fs::path(home)/".vst3")});
#endif
    return roots;
}
bool link(const fs::path& path) {
#ifdef _WIN32
    const auto attr=GetFileAttributesW(path.c_str());
    return attr==INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    std::error_code ec;
    return fs::is_symlink(path, ec) || ec;
#endif
}

Json readJson(const fs::path& path,size_t limit) {
    std::error_code ec;
    if (path.empty() || !fs::is_regular_file(path,ec)) return {};
    auto n=fs::file_size(path,ec);
    if (ec || !n || n>limit) return {};
    std::ifstream in(path,std::ios::binary);
    std::string data(size_t(n),'\0');
    if (!in.read(data.data(),std::streamsize(n))) return {};
    try {
        auto j=Json::parse(data,[](int depth,Json::parse_event_t,Json&){
            if (depth>6) throw std::runtime_error("Invalid catalog depth");
            return true;
        });
        if (j.is_object() && j.value("version",0)==1) return j;
    } catch (const std::exception&) {}
    return {};
}
bool saveJson(const fs::path& path,const Json& j) {
    if (path.empty()) return true;
    std::error_code ec;
    fs::create_directories(path.parent_path(),ec);
    if(ec) return false;
    auto temp=path;
    temp+="."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".tmp";
    std::ofstream out(temp,std::ios::binary);
    if(!out) return false;
    out<<j.dump(-1,' ',false,Json::error_handler_t::replace);
    out.close();
    if(out) {
        fs::rename(temp,path,ec);
        if(!ec) return true;
    }
    fs::remove(temp,ec);
    return false;
}
bool negative(const std::string& error) {
    return error=="not a plugin" || error=="incompatible architecture";
}

struct Record {
    PluginEntry entry;
    std::string stamp;
};
using Cache=std::map<std::string,Record>;
using Files=std::map<std::string,std::string>;

void discover(const Root& root,Files& files,const std::atomic<bool>& stop) {
    const auto base=fs::u8path(root.path);
    std::error_code ec;
    if (base.empty() || !base.is_absolute() || link(base) || !fs::is_directory(base,ec)) return;
    // A custom path may point directly into a VST3 bundle's Contents tree.
    for (const auto& part:base.parent_path())
        if (lower(utf8(part.extension()))==".vst3") return;
    auto candidate=[&](const fs::path& path,bool directory) {
        const auto ext=lower(utf8(path.extension()));
        bool accept=ext==".vst3";
#if defined(_WIN64) && (defined(_M_X64) || defined(__x86_64__))
        accept |= root.dll && !directory && ext==".dll";
#endif
        if (!accept) return false;
        const auto full=normalized(utf8(path));
        if (!full.empty()) files.emplace(key(full),full);
        return true;
    };
    // A bundle is a single module, never another root of loose plug-ins.
    if (candidate(base,true)) return;
    for (fs::recursive_directory_iterator it(base,fs::directory_options::skip_permission_denied,ec),end;
         !stop && !ec && it!=end; it.increment(ec)) {
        const auto& path=it->path();
        if (link(path)) {it.disable_recursion_pending();continue;}
        std::error_code err;
        if (it->is_directory(err)) {
            if (candidate(path,true) || it.depth()>=48) it.disable_recursion_pending();
        } else if (it->is_regular_file(err)) candidate(path,false);
    }
}

std::string fingerprint(const std::string& path,const std::atomic<bool>& stop) {
    const auto module=fs::u8path(path);
    std::error_code ec;
    auto stamp=[&](const fs::path& p) {
        std::error_code err;
        const auto size=fs::file_size(p,err);
        if(err) return std::string{};
        const auto t=fs::last_write_time(p,err);
        return err?std::string{}:std::to_string(static_cast<int64_t>(t.time_since_epoch().count()))+":"+std::to_string(size);
    };
    if (fs::is_regular_file(module,ec)) return stamp(module);
    // Updating a bundle's binary in place needn't touch the outer folder.
    // Only examine direct architecture children, never resource trees.
    Paths parts;
    const auto contents=module/"Contents";
    if (link(contents)) return {};
    const auto options=fs::directory_options::skip_permission_denied;
    for (fs::directory_iterator it(contents,options,ec),end; !stop && !ec && it!=end; it.increment(ec)) {
        const auto& dir=it->path();
        const auto name=lower(utf8(dir.filename()));
        if (!(name.ends_with("-win") || name.ends_with("-linux") || name=="macos") || link(dir)) continue;
        std::error_code inner;
        for (fs::directory_iterator file(dir,options,inner); !stop && !inner && file!=end; file.increment(inner)) {
            const auto& binary=file->path();
            const auto ext=lower(utf8(binary.extension()));
            if (name!="macos" && ext!=".vst3" && ext!=".so") continue;
            if (link(binary)) continue;
            const auto version=stamp(binary);
            if(!version.empty()) parts.push_back(name+"/"+utf8(binary.filename())+":"+version);
        }
    }
    std::sort(parts.begin(),parts.end());
    std::string result;
    for(auto& part:parts) result+=part+";";
    return result;
}
} // namespace

// Only reuse a result from this host's scanner for the same on-disk module.
// A saved patch or browser label is never evidence that a module is an effect.
bool PluginHost::effectInfo(const std::string& path,PluginInfo& info,std::string& error) {
    if(path.empty() || isBlacklisted(path)) {error="Plug-in unavailable or blocked";return false;}
    const std::atomic<bool> stop{false};
    const auto stamp=fingerprint(path,stop);
    bool cached=false;
    if(!stamp.empty()) {
        std::lock_guard guard(config_);
        auto it=verified_.find(path);
        if(it!=verified_.end() && it->second.first==stamp) {
            info=it->second.second;
            cached=true;
        }
    }
    if(!cached) {
        if(!probe(path,info,error)) return false;
        if(!stamp.empty()) {
            std::lock_guard guard(config_);
            verified_[path]={stamp,info};
        }
    }
    if(instrumentCategory(info.category)) {error=instrumentWarning;return false;}
    if(info.category.empty()) {error="Could not verify an audio effect";return false;}
    return true;
}

struct PluginCatalog::Impl {
    PluginHost host;
    fs::path settings, database;
    std::vector<Root> defaults;
    Cache cache; // Worker-owned after construction.
    std::mutex mutex;
    std::condition_variable wake;
    PluginCatalogState state;
    std::shared_ptr<const PluginCatalogState> view;
    std::set<std::string> favorites, retries;
    bool stopping=false, running=false, pending=false, force=false, saveSettings=false;
    std::atomic<bool> interrupt{false};
    std::thread worker;

    Impl(std::string dir,std::string scanner,std::string blacklist,bool useDefaults) {
        host.setScannerExecutable(std::move(scanner));
        host.setBlacklistFile(std::move(blacklist));
        if (useDefaults) defaults=standardRoots();
        for(const auto& root:defaults) state.defaults.push_back(root.path);
        if(!dir.empty()) {
            settings=fs::u8path(dir)/"plugin-folders.json";
            database=fs::u8path(dir)/"plugin-catalog.json";
        }
        auto prefs=readJson(settings,1024*1024);
        if(prefs.is_object()) {
            auto flag=[&](const char* name,bool fallback) {
                return prefs[name].is_boolean()?prefs[name].get<bool>():fallback;
            };
            state.configured=flag("configured",false);
            state.autoScan=flag("autoScan",true);
            state.includeDefaults=flag("includeDefaults",true);
            std::set<std::string> seen;
            for(const std::string field:{"folders","favorites"}) if(prefs[field].is_array()) {
                for(const auto& item:prefs[field]) {
                    if(!item.is_string()) continue;
                    auto path=normalized(item.get<std::string>());
                    if(path.empty()) continue;
                    if(field=="favorites") favorites.insert(key(path));
                    else if(seen.insert(key(path)).second) state.folders.push_back(path);
                }
            }
        }
        auto db=readJson(database,16*1024*1024);
        if(db.is_object() && db["entries"].is_array()) for(const auto& row:db["entries"]) {
            try {
                const auto path=normalized(row.at("path").get<std::string>());
                if(path.empty()) continue;
                PluginEntry entry{path,row.at("name").get<std::string>(),row.at("vendor").get<std::string>(),
                                  row.at("category").get<std::string>(),row.at("error").get<std::string>()};
                cache.emplace(key(path),Record{std::move(entry),row.at("stamp").get<std::string>()});
            } catch(const Json::exception&) {}
        }
        publish(blocked());
        worker=std::thread([this]{run();});
    }
    ~Impl() {
        {
            std::lock_guard lock(mutex);
            stopping=true;
            interrupt=true;
        }
        wake.notify_one();
        worker.join();
    }

    Files blocked() const {
        Files result;
        for(const auto& path:host.blockedPaths()) result[key(path)]=path;
        return result;
    }
    void publish(const Files& blockedPaths) {
        std::vector<PluginEntry> list;
        for(const auto& [id,record]:cache) {
            auto item=record.entry;
            if(negative(item.error) && !blockedPaths.contains(id)) continue;
            item.blocked=blockedPaths.contains(id) || !item.error.empty();
            if(item.blocked && item.error.empty()) item.error="Blocked by scanner";
            list.push_back(std::move(item));
        }
        for(const auto& [id,path]:blockedPaths) if(!cache.contains(id))
            list.push_back({path,utf8(fs::u8path(path).stem()),{},{}, "Blocked by scanner",false,true});
        std::sort(list.begin(),list.end(),[](const auto& a,const auto& b){
            if(a.blocked!=b.blocked) return !a.blocked;
            if(a.name!=b.name) return a.name<b.name;
            return a.path<b.path;
        });
        std::lock_guard lock(mutex);
        for(auto& entry:list) entry.favorite=favorites.contains(key(entry.path));
        state.entries=std::move(list);
        view.reset();
    }

    // Called with mutex locked. No directory traversal or scanner calls here.
    void changed(bool refresh=false) {
        saveSettings=true;
        view.reset();
        if(refresh && state.configured) request(false,true);
        wake.notify_one();
    }
    void request(bool full,bool restart=false) {
        if(!state.configured) return;
        if(state.scanning && !restart && !full && !interrupt) return;
        force |= full;
        pending=true;
        if(state.scanning && restart) interrupt=true;
        state.scanning=true;
        state.status="Waiting to scan";
        state.completed=state.total=0;
        state.current.clear();
        view.reset();
        wake.notify_one();
    }

    std::string refresh(const std::vector<Root>& roots,bool full,const std::set<std::string>& retry) {
        Files files;
        for(const auto& root:roots) {
            if(interrupt) return "Scan cancelled";
            {
                std::lock_guard lock(mutex);
                state.status="Finding plug-ins";
                state.current=root.path;
                view.reset();
            }
            discover(root,files,interrupt);
        }
        if(interrupt) return "Scan cancelled";
        auto blockedPaths=blocked();
        for(const auto& path:retry) {
            auto id=key(path);
            if(auto it=blockedPaths.find(id);it!=blockedPaths.end() && host.unblock(it->second))
                blockedPaths.erase(it);
            cache.erase(id);
        }
        int completed=0,probed=0;
        for(const auto& [id,path]:files) {
            if(interrupt) break;
            const auto stamp=fingerprint(path,interrupt);
            if(interrupt) break;
            const auto old=cache.find(id);
            bool unchanged=old!=cache.end() && !stamp.empty() && old->second.stamp==stamp &&
                          (old->second.entry.error.empty() || negative(old->second.entry.error));
            bool probe=!blockedPaths.contains(id) && (full || !unchanged);
            if(probe || completed%64==0) {
                std::lock_guard lock(mutex);
                state.status="Scanning plug-ins";
                state.current=utf8(fs::u8path(path).filename());
                state.total=int(files.size());
                state.completed=completed;
                view.reset();
            }
            if(probe) {
                PluginInfo info;
                std::string error;
                ++probed;
                const bool ok=host.probe(path,info,error,interrupt);
                if(interrupt) break;
                if(!ok && error.empty()) error="Probe failed";
                if(info.name.empty()) info.name=utf8(fs::u8path(path).stem());
                cache[id]={{path,info.name,info.vendor,info.category,ok?std::string{}:error},stamp};
            }
            ++completed;
        }
        if(!interrupt) std::erase_if(cache,[&](const auto& pair){return !files.contains(pair.first);});
        publish(blocked());
        {
            std::lock_guard lock(mutex);
            state.completed=completed;
            state.total=int(files.size());
            view.reset();
        }
        Json entries=Json::array();
        for(const auto& [_,rec]:cache) {
            const auto& p=rec.entry;
            entries.push_back({{"path",p.path},{"stamp",rec.stamp},{"name",p.name},
                               {"vendor",p.vendor},{"category",p.category},{"error",p.error}});
        }
        if(!saveJson(database,Json{{"version",1},{"entries",std::move(entries)}}))
            return "Cannot save plug-in cache";
        if(interrupt) return "Scan cancelled";
        return "Scan complete   /   "+std::to_string(probed)+" probed";
    }

    void run() {
        std::unique_lock lock(mutex);
        for(;;) {
            wake.wait(lock,[&]{return stopping || pending || saveSettings;});
            if(saveSettings) {
                saveSettings=false;
                Json prefs{{"version",1},{"configured",state.configured},{"autoScan",state.autoScan},
                           {"includeDefaults",state.includeDefaults},{"folders",state.folders},{"favorites",favorites}};
                lock.unlock();
                bool saved=false;
                try {saved=saveJson(settings,prefs);} catch(const std::exception&) {}
                lock.lock();
                if(!saved) {state.status="Cannot save plug-in preferences";view.reset();}
            }
            if(stopping) {
                if(saveSettings) continue;
                break;
            }
            if(!pending) continue;
            auto roots=state.includeDefaults?defaults:std::vector<Root>{};
            for(const auto& path:state.folders) roots.push_back({path,true});
            auto retry=std::move(retries);
            retries.clear();
            const bool full=force;
            force=pending=false;
            running=true;
            interrupt=false;
            lock.unlock();
            std::string status;
            try { status=refresh(roots,full,retry); }
            catch(const std::exception&) { status="Could not complete plug-in scan"; }
            lock.lock();
            state.current.clear();
            running=false;
            state.status=std::move(status);
            state.scanning=pending;
            view.reset();
        }
    }
};

PluginCatalog::PluginCatalog(std::string dir,std::string scanner,std::string blacklist,bool useDefaults)
    :impl_(std::make_unique<Impl>(std::move(dir),std::move(scanner),std::move(blacklist),useDefaults)) {}
PluginCatalog::~PluginCatalog()=default;

std::shared_ptr<const PluginCatalogState> PluginCatalog::snapshot() const {
    auto& m=*impl_;
    std::lock_guard lock(m.mutex);
    if(!m.view) m.view=std::make_shared<const PluginCatalogState>(m.state);
    return m.view;
}
void PluginCatalog::scan(bool force) {
    std::lock_guard lock(impl_->mutex);
    impl_->request(force);
}
void PluginCatalog::cancel() {
    auto& m=*impl_;
    std::lock_guard lock(m.mutex);
    m.interrupt=true;
    m.retries.clear();
    m.pending=m.force=false;
    m.state.scanning=m.running;
    m.state.current.clear();
    m.state.status="Scan cancelled";
    m.view.reset();
}
void PluginCatalog::configure(bool startScan) {
    auto& m=*impl_;
    std::lock_guard lock(m.mutex);
    m.state.configured=true;
    m.state.autoScan=startScan;
    m.changed(startScan);
}
void PluginCatalog::setAutoScan(bool enabled) {
    std::lock_guard lock(impl_->mutex);
    impl_->state.autoScan=enabled;
    impl_->changed();
}
void PluginCatalog::setIncludeDefaults(bool enabled) {
    std::lock_guard lock(impl_->mutex);
    if(impl_->state.includeDefaults==enabled) return;
    impl_->state.includeDefaults=enabled;
    impl_->changed(true);
}
void PluginCatalog::addFolder(const std::string& path) {
    auto p=normalized(path);
    if(p.empty()) return;
    auto& m=*impl_;
    std::lock_guard lock(m.mutex);
    if(includes(m.state.folders,p)) return;
    m.state.folders.push_back(std::move(p));
    m.changed(true);
}
void PluginCatalog::removeFolder(const std::string& path) {
    auto& m=*impl_;
    std::lock_guard lock(m.mutex);
    const auto id=key(normalized(path));
    if(std::erase_if(m.state.folders,[&](const auto& folder){return key(folder)==id;})) m.changed(true);
}
void PluginCatalog::favorite(const std::string& path) {
    auto& m=*impl_;
    std::lock_guard lock(m.mutex);
    const auto id=key(path);
    for(auto& entry:m.state.entries) if(key(entry.path)==id) {
        entry.favorite=!entry.favorite;
        if(entry.favorite) m.favorites.insert(id);
        else m.favorites.erase(id);
        m.changed();
        break;
    }
}
void PluginCatalog::retry(const std::string& path) {
    auto& m=*impl_;
    std::lock_guard lock(m.mutex);
    if(!m.state.configured) return;
    m.retries.insert(path);
    m.request(false,true);
}
} // namespace ghovlz
