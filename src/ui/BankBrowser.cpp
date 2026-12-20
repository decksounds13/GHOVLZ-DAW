#include "ui/Studio.h"
#include "host/AuditionWorker.h"
#include <algorithm>
#include <chrono>
#include <filesystem>

namespace ghovlz {
namespace {
namespace fs=std::filesystem;
using A=Action;
using Bank=PreviewBank;
template<class T> bool done(std::future<T>& f) {
    return f.valid() && f.wait_for(std::chrono::seconds(0))==std::future_status::ready;
}
}

bool Studio::approvedPlugin(const std::string& path) const {
    return !path.empty() && plugins && std::any_of(plugins->entries.begin(),plugins->entries.end(),
        [&](const auto& entry){return !entry.blocked && entry.path==path;});
}

SearchItem Studio::browserItem(int id) const {
    if(auto* item=bank.find(id)) return item->item;
    return nativeSearchItem(id);
}

bool Studio::canAudition(int id) const {
    return libraryFilter==3 && (libraryPreset(id) || bank.find(id));
}

void Studio::chooseBank(int source) {
    if(source<Bank::Stock || source>Bank::Racks) return;
    libraryFilter=3;
    if(!picking) waveFilesOpen=midiFilesOpen=false;
    nativeFavoritesOnly=nativeSearchFocus=false;
    nativeQuery.clear();
    bank.source=source;
    bank.provider={};
    reloadBank();
}

void Studio::openPluginBank(int catalog) {
    if(!plugins || unsigned(catalog)>=plugins->entries.size()) return;
    const auto& entry=plugins->entries[catalog];
    if(entry.blocked || entry.path.empty() || e.recording()) {
        status="Choose an enabled plug-in while recording is stopped";
        return;
    }
    bank.provider=entry;
    nativeQuery.clear();
    nativeFavoritesOnly=nativeSearchFocus=false;
    reloadBank();
}

void Studio::reloadBank() {
    stopLibraryAudition(true);
    std::erase_if(audition.cache,[](const auto& c){return c.id>=bankBase;});
    bank.cancel.request_stop();
    bank.cancelInsert.request_stop();
    bank.rows.clear();
    libraryCache={};targets.clear();
    nativeCursor=-1;libraryTop=pickerTop=0;
    audition.focused=libraryFilter==3;
    bank.pending=bank.source!=Bank::Stock && !bank.listingPlugins();
    if(bank.pending) status=bank.source==Bank::Vst?"Reading plug-in programs...":"Reading preset files...";
    else if(bank.listingPlugins()) status="Choose a scanned plug-in to browse its programs";
    pollBank();
}

bool Studio::addBankPath(const std::string& path,bool reveal) {
    try {
        auto file=fs::absolute(fs::path(std::u8string(path.begin(),path.end()))).lexically_normal();
        const bool folder=fs::is_directory(file);
        const int kind=folder?bank.source:Bank::fileKind(path);
        if(kind<Bank::User || file==file.root_path() || (!folder && !fs::is_regular_file(file))) {
            status="Choose a preset file or preset folder";return false;
        }
        if(kind==Bank::Vst && (bank.source!=Bank::Vst || !approvedPlugin(bank.provider.path))) {
            status="Open Presets > VST and choose the plug-in for this file first";return false;
        }
        const auto name=file.u8string();
        bool saved=bank.remember({{name.begin(),name.end()},kind==Bank::Vst?bank.provider.path:""});
        if(reveal) {
            if(!picking) {showLibrary=true;waveFilesOpen=midiFilesOpen=false;}
            libraryFilter=3;
            if(kind!=Bank::Vst) {bank.source=kind;bank.provider={};}
            nativeFavoritesOnly=nativeSearchFocus=false;nativeQuery.clear();
        }
        if(libraryFilter==3 && bank.source==kind) reloadBank();
        if(!saved) status="Could not save this preset location";
        return saved;
    } catch(...) {status="Could not index this preset location";return false;}
}

void Studio::pollBank() {
    if(done(bank.insertion)) {
        try {
            auto item=bank.insertion.get();
            const auto* t=track(item.channel);
            if(!bank.cancelInsert.stop_requested()) {
                if(!item.error.empty()) status=item.error;
                else if(!t || t->id!=item.destination || documentGeneration!=item.generation ||
                        editRevision!=item.revision || e.recording() || pluginBrowserOpen ||
                        !approvedPlugin(item.state.pluginPath)) status="Session changed   /   Insert the preset again";
                else {
                    const auto it=std::find_if(plugins->entries.begin(),plugins->entries.end(),
                        [&](const auto& entry){return entry.path==item.state.pluginPath;});
                    pluginCommand(A::PluginInsert,int(it-plugins->entries.begin()),item.channel,item.slot,&item.state);
                }
            }
        } catch(...) {status="Could not load plug-in preset";}
    }
    if(libraryFilter==3 && bank.source==Bank::Vst && !bank.provider.path.empty() &&
       !approvedPlugin(bank.provider.path)) {
        chooseBank(Bank::Vst);status="Plug-in unavailable or blocked";return;
    }
    if(!bank.pending) return;
    try {
        if(bank.index.valid()) {
            if(!done(bank.index)) return;
            auto result=bank.index.get();
            if(!bank.cancel.stop_requested()) {
                bank.pending=false;
                bank.rows=std::move(result.rows);
                libraryCache={};targets.clear();
                if(!result.warning.empty()) status=result.warning;
                else {
                    status=std::to_string(bank.rows.size())+" available   /   "+
                        (bank.source==Bank::Vst?bank.provider.name:bank.source==Bank::Chains?"Effect chains":
                         bank.source==Bank::Racks?"Instrument and effect racks":"User presets");
                    if(result.skipped) status+="   /   "+std::to_string(result.skipped)+" invalid files skipped";
                }
                return;
            }
        }
        if(bank.source==Bank::Vst && (!approvedPlugin(bank.provider.path) || e.recording())) {
            bank.pending=false;status="Stop recording and choose an enabled plug-in";return;
        }
        bank.cancel=std::stop_source{};
        bank.index=std::async(std::launch::async,Bank::collect,bank.source,bank.locations,
                              bank.provider,bank.scanner,bank.cancel.get_token());
    } catch(...) {bank.pending=false;status="Could not read this preset bank";}
}

void Studio::insertBankItem(int id,int channel,int slot) {
    auto* t=track(channel);
    const auto* entry=bank.find(id);
    if(!t || !entry || entry->devices.empty() || e.recording()) return;
    if(slot < -1 || slot>int(t->devices.size())) {status="Invalid insert position";return;}
    if(entry->instrument && !permitsInstruments(t->type)) {status=instrumentWarning;return;}
    const auto& first=entry->devices.front();
    for(const auto& state:entry->devices) {
        if(!state.pluginPath.empty() && !approvedPlugin(state.pluginPath)) {status="Plug-in unavailable or blocked";return;}
        if(!e.canPlace(t->type,state,status)) return;
    }
    if(!first.pluginPath.empty()) {
        if(!approvedPlugin(first.pluginPath)) {status="Plug-in unavailable or blocked";return;}
        const auto found=std::find_if(plugins->entries.begin(),plugins->entries.end(),
            [&](const auto& item){return item.path==first.pluginPath;});
        const int catalog=int(found-plugins->entries.begin());
        // Prefer the state actually heard, even if the file changed since then.
        for(const auto& clip:audition.cache) if(clip.id==id && clip.resolved.pluginPath==first.pluginPath) {
            pluginCommand(A::PluginInsert,catalog,channel,slot,&clip.resolved);
            return;
        }
        if(bank.insertion.valid()) {status="Wait for the pending plug-in insert";return;}
        Bank::Insertion request{first,{},t->id,channel,slot,documentGeneration,editRevision};
        bank.cancelInsert=std::stop_source{};
        try {
            bank.insertion=std::async(std::launch::async,[scanner=bank.scanner,item=std::move(request),
                                                          token=bank.cancelInsert.get_token()]() mutable {
                if(!resolvePluginPreset(scanner,item.state,token,item.error) && item.error.empty())
                    item.error="Could not resolve this plug-in preset";
                return item;
            });
            status="Loading   /   "+entry->item.name;
        } catch(...) {status="Could not start the plug-in helper";}
        return;
    }
    if(channel!=row) select(channel,0);
    checkpoint();
    auto& list=t->devices;
    if(slot<0) slot=(first.type=="velocity" || first.type=="chord" || first.type=="arpeggiator")?0:int(list.size());
    auto devices=entry->devices;
    for(auto& d:devices) d.id=p.newId("device");
    list.insert(list.begin()+slot,devices.begin(),devices.end());
    wideDevice.clear();rack=slot;
    picking=nativeSearchFocus=false;insertBefore=nativeCursor=-1;
    if(view==View::Arrangement) panel=1;
    refresh(true);
    status=entry->item.name+" added   /   Ctrl+Z to undo";
}
} // namespace ghovlz
