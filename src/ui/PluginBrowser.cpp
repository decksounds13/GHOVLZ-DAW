#include "ui/Studio.h"
#include <algorithm>
#include <cctype>

namespace ghovlz {
namespace {
using A=Action;
std::string fold(std::string s) {
    for(char& c:s) c=char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string_view vendorName(const PluginEntry& entry) {
    return entry.vendor.empty()?std::string_view("Unknown"):entry.vendor;
}
std::string_view categoryName(const PluginEntry& entry) {
    return entry.category.empty()?std::string_view("Other"):entry.category;
}
bool onTab(const PluginEntry& entry,int tab) {
    return entry.blocked==(tab==2) && (tab!=1 || entry.favorite);
}
bool inScope(const Studio& s,const PluginEntry& p) {
    return onTab(p,s.pluginTab)
        && (s.pluginVendor.empty() || vendorName(p)==s.pluginVendor)
        && (s.pluginCategory.empty() || categoryName(p)==s.pluginCategory);
}
// The normalized plug-in key is a path, so derive it once per immutable
// catalog snapshot. Tags are deliberately read live, independent of scans.
const std::vector<SearchItem>& searchItems(const Studio& s) {
    auto& cache=s.pluginCache;
    const bool refresh=s.pluginItemSource.lock()!=s.plugins || s.pluginItems.size()!=s.plugins->entries.size();
    if(refresh || cache.query!=s.pluginQuery || cache.vendor!=s.pluginVendor ||
       cache.category!=s.pluginCategory || cache.tab!=s.pluginTab ||
       cache.revision!=s.deviceSearch.tagRevision()) {
        cache={s.pluginQuery,s.pluginVendor,s.pluginCategory,s.pluginTab,s.deviceSearch.tagRevision(),{},{}};
    }
    if(refresh) {
        s.pluginItems.clear();
        s.pluginItems.reserve(s.plugins->entries.size());
        for(const auto& p:s.plugins->entries) s.pluginItems.push_back(pluginSearchItem(p));
        s.pluginItemSource=s.plugins;
    }
    return s.pluginItems;
}
void reveal(int cursor,int count,int rows,int& top) {
    if(cursor>=0) top=std::clamp(top,cursor-rows+1,cursor);
    top=std::clamp(top,0,std::max(0,count-rows));
}
}

void Studio::updatePlugins() {
    if(!pluginCatalog) return;
    auto next=pluginCatalog->snapshot();
    if(next==plugins) return;
    // Preserve the actual selected module across scanner updates. An index
    // alone could make Enter insert another binary after a re-sort.
    std::string path;
    if(pluginBrowserOpen && pluginCursor>=0 && pluginTab!=3) {
        const auto before=pluginResults();
        if(pluginCursor<int(before.size())) path=plugins->entries[before[pluginCursor]].path;
    }
    plugins=std::move(next);
    if(pluginBrowserOpen) {
        pluginCursor=-1;
        int n=int(plugins->defaults.size()+plugins->folders.size());
        if(pluginTab!=3) {
            const auto rows=pluginResults();
            n=int(rows.size());
            if(!path.empty()) for(int k=0;k<n;++k)
                if(plugins->entries[rows[k]].path==path) {pluginCursor=k;break;}
        }
        reveal(pluginCursor,n,pluginRows,pluginScroll);
    } else if(!tagOpen) {
        // A refresh can reorder the combined native/plug-in list. Retire
        // stale catalog hits without invalidating in-progress drop zones.
        nativeCursor=-1;
        std::erase_if(targets,[](const Target& target) {
            return target.action==A::LibraryItem || target.action==A::PluginFavorite ||
                   target.action==A::PluginTags;
        });
    }
}

std::vector<int> Studio::pluginResults() const {
    const auto& items=searchItems(*this);
    if(pluginCache.results) return *pluginCache.results;
    auto& results=pluginCache.results.emplace();
    for(int i=0;i<int(plugins->entries.size());++i) {
        const auto& p=plugins->entries[i];
        if(!inScope(*this,p)) continue;
        if(!pluginQuery.empty() && !deviceSearch.matches(items[i],pluginQuery)) continue;
        results.push_back(i);
    }
    return results;
}

std::vector<std::string> Studio::pluginSuggestions() const {
    if(pluginSetup || pluginTab>=2 || pluginMenu || pluginQuery.empty()) return {};
    // Match completed terms in the current filter scope. The last term may
    // only be a prefix of a tag and not yet have an exact result.
    const auto& items=searchItems(*this);
    if(pluginCache.suggestions) return *pluginCache.suggestions;
    auto& words=pluginCache.suggestions.emplace();
    const auto& entries=plugins->entries;
    const bool all=std::all_of(entries.begin(),entries.end(),[&](const auto& p){return inScope(*this,p);});
    std::vector<SearchItem> filtered;
    if(!all) for(size_t i=0;i<entries.size();++i)
        if(inScope(*this,entries[i])) filtered.push_back(items[i]);
    const auto& scope=all?items:filtered;
    // Empty item lists request global tags in the tag editor. Here the
    // browser should only offer completions for the current selection.
    if(scope.empty()) return {};
    words=deviceSearch.suggestions(scope,pluginQuery);
    std::erase_if(words,[&](const std::string& word) {
        const auto next=completeQuery(pluginQuery,word);
        return next==pluginQuery || std::count_if(next.begin(),next.end(),
            [](unsigned char c){return (c&0xc0)!=0x80;})>96;
    });
    if(words.size()>4) words.resize(4);
    return words;
}

void Studio::pluginCommand(A a,int i,int j,int direction,const DeviceState* preset) {
    if(pluginSetup && a!=A::PluginBrowser && a!=A::PluginDefaults && a!=A::PluginAddFolder &&
       a!=A::PluginRemoveFolder && a!=A::PluginStart && a!=A::PluginSkip && a!=A::PluginScroll) return;
    if(a==A::PluginComplete) {
        const auto words=pluginSuggestions();
        if(i<0 || i>=int(words.size())) return;
        pluginQuery=completeQuery(pluginQuery,words[i]);
        pluginSearchFocus=true;
        pluginScroll=0;
        pluginCursor=-1;
        return;
    }
    if(a!=A::PluginScroll && a!=A::PluginMove) pluginSearchFocus=false;
    auto dismiss=[&]{pluginMenu=0;pluginMenuItems.clear();pluginMenuTop=pluginMenuIndex=0;};
    if(a==A::PluginAccept) {
        if(pluginMenu) {a=A::PluginOption;i=pluginMenuIndex;}
        else {
            if(pluginTab>=2) return;
            auto results=pluginResults();
            if(pluginCursor<0 || pluginCursor>=int(results.size())) return;
            a=A::PluginInsert; i=results[pluginCursor];
        }
    }
    if(a!=A::PluginScroll && a!=A::PluginMove && a!=A::PluginOption &&
       a!=A::PluginVendor && a!=A::PluginCategory) dismiss();
    if(a!=A::PluginScroll && a!=A::PluginMove && a!=A::PluginSelect &&
       a!=A::PluginFavorite && a!=A::PluginRetry && a!=A::PluginDismiss) pluginCursor=-1;
    auto clear=[&]{ pluginVendor.clear(); pluginQuery.clear(); pluginCategory.clear(); pluginScroll=0; };
    const auto catalog=pluginCatalog;
    // Resolve the clicked row against the immutable snapshot that painted it.
    const auto shown=plugins;
    const auto* item=i>=0 && i<int(shown->entries.size()) ? &shown->entries[i] : nullptr;
    switch(a) {
    case A::PluginBrowser:
        if(!picking || settingsOpen || (i>=0 && row!=i)) insertBefore=-1;
        picking=chainPicking=automationPicking=midiBindingsOpen=settingsOpen=renaming=midiLearn=false;
        pluginRow=i<0?row:i;
        pluginBrowserOpen=true;
        pluginTab=(pluginSetup || j==3)?3:0;
        clear();
        break;
    case A::PluginClose: pluginBrowserOpen=false; insertBefore=-1; break;
    case A::PluginTab: pluginTab=std::clamp(i,0,3); clear(); break;
    case A::PluginSearch: pluginSearchFocus=true; break;
    case A::PluginClear: clear(); break;
    case A::PluginDismiss: break;
    case A::PluginVendor: case A::PluginCategory: {
        const bool vendor=a==A::PluginVendor;
        const int menu=vendor?1:2;
        const bool close=pluginMenu==menu;
        dismiss();
        if(close && direction>=0) break;
        auto& filter=vendor?pluginVendor:pluginCategory;
        std::set<std::string> choices;
        for(const auto& p:shown->entries) {
            if(!onTab(p,pluginTab)) continue;
            if(vendor && !pluginCategory.empty() && categoryName(p)!=pluginCategory) continue;
            if(!vendor && !pluginVendor.empty() && vendorName(p)!=pluginVendor) continue;
            choices.emplace(vendor?vendorName(p):categoryName(p));
        }
        pluginMenuItems.emplace_back(); // Pinned "All" row, outside the scrolling section.
        pluginMenuItems.insert(pluginMenuItems.end(),choices.begin(),choices.end());
        std::stable_sort(pluginMenuItems.begin()+1,pluginMenuItems.end(),
                         [](const auto& a,const auto& b){return fold(a)<fold(b);});
        auto it=std::find(pluginMenuItems.begin(),pluginMenuItems.end(),filter);
        if(it!=pluginMenuItems.end()) pluginMenuIndex=int(it-pluginMenuItems.begin());
        if(direction<0) {
            filter=pluginMenuItems[pluginMenuIndex?pluginMenuIndex-1:pluginMenuItems.size()-1];
            pluginScroll=0;
            dismiss();
        } else {
            pluginMenu=menu;
            reveal(pluginMenuIndex-1,int(choices.size()),pluginMenuRows,pluginMenuTop);
        }
        break;
    }
    case A::PluginOption:
        if(pluginMenu && i>=0 && i<int(pluginMenuItems.size())) {
            (pluginMenu==1?pluginVendor:pluginCategory)=pluginMenuItems[i];
            pluginScroll=0;
        }
        dismiss();
        break;
    case A::PluginSelect:
        if(i>=0 && i<int(pluginResults().size())) pluginCursor=i;
        break;
    case A::PluginMove: {
        if(pluginMenu) {
            const int last=int(pluginMenuItems.size())-1;
            pluginMenuIndex=std::clamp(pluginMenuIndex+i,0,last);
            reveal(pluginMenuIndex-1,last,pluginMenuRows,pluginMenuTop);
        } else if(pluginTab!=3) {
            const int count=int(pluginResults().size());
            if(!count) break;
            const int next=pluginCursor<0 ? pluginScroll+(i<0?pluginRows-1:0) : pluginCursor+i;
            pluginCursor=std::clamp(next,0,count-1);
            reveal(pluginCursor,count,pluginRows,pluginScroll);
        }
        break;
    }
    case A::PluginScroll: {
        if(pluginMenu) {
            const int last=int(pluginMenuItems.size())-1;
            pluginMenuTop=std::clamp(pluginMenuTop+i,0,std::max(0,last-pluginMenuRows));
            if(last) pluginMenuIndex=std::clamp(pluginMenuIndex,pluginMenuTop+1,
                                               std::min(last,pluginMenuTop+pluginMenuRows));
            break;
        }
        int count=pluginTab==3?int(shown->folders.size()+shown->defaults.size()):int(pluginResults().size());
        pluginScroll=std::clamp(pluginScroll+i,0,std::max(0,count-pluginRows));
        if(pluginCursor<pluginScroll || pluginCursor>=pluginScroll+pluginRows) pluginCursor=-1;
        break;
    }
    case A::PluginInsert: {
        // The manager stores its insertion target while browsing. A library
        // drop supplies its own channel and exact boundary in j and k.
        const int channel=pluginBrowserOpen?pluginRow:j;
        const int slot=pluginBrowserOpen?insertBefore:direction;
        const auto* destination=track(channel);
        if(!item || item->path.empty()) {status="This plug-in is no longer in the catalog"; break;}
        if(item->blocked) {status="This plug-in is blocked. Review it in the plug-in browser."; break;}
        if(!destination || slot < -1 || slot>int(destination->devices.size())) {
            status="That insertion point is no longer available";
            break;
        }
        if(e.recording()) {status="Stop recording before inserting a plug-in"; break;}
        if(!permitsInstruments(destination->type) && instrumentCategory(item->category)) {status=instrumentWarning;break;}
        auto backup=p;
        std::string error;
        if(!e.addPlugin(destination->id,item->path,error,preset?preset->name:item->name,slot,preset)) {
            status="Plug-in unavailable   /   "+error;
            break;
        }
        if(past.size()>=48) past.pop_front();
        past.push_back(std::move(backup));
        future.clear();
        markEdited();
        pluginBrowserOpen=picking=nativeSearchFocus=false;
        nativeCursor=-1;
        if(channel!=row) select(channel,0);
        const int last=int(track(row)->devices.size())-1;
        wideDevice.clear();
        rack=slot>=0?slot:last;
        insertBefore=-1;
        if(view==View::Arrangement && panel==0) panel=1;
        targets.clear();
        editorTargets.clear();
        status=track(row)->devices[rack].name+" added to "+track(row)->name;
        break;
    }
    case A::PluginAddFolder: if(!shown->scanning) {request=a;pluginScroll=0;} break;
    default:
        if(!catalog) return;
        switch(a) {
        case A::PluginFavorite:
            if(item && !item->blocked) {
                catalog->favorite(item->path);
            }
            break;
        case A::PluginRetry: if(item && item->blocked) catalog->retry(item->path); break;
        case A::PluginRemoveFolder:
            if(!shown->scanning && i>=0 && i<int(shown->folders.size())) catalog->removeFolder(shown->folders[i]);
            break;
        case A::PluginDefaults: if(!shown->scanning) catalog->setIncludeDefaults(!shown->includeDefaults); break;
        case A::PluginAuto: catalog->setAutoScan(!shown->autoScan); break;
        case A::PluginScan: catalog->scan(i==1); break;
        case A::PluginCancel: catalog->cancel(); break;
        case A::PluginSkip: case A::PluginStart: {
            const bool start=a==A::PluginStart;
            if(start && shown->folders.empty() && (!shown->includeDefaults || shown->defaults.empty())) break;
            catalog->configure(start);
            pluginBrowserOpen=start;
            pluginSetup=false;
            pluginTab=0;
            clear();
            break;
        }
        default: break;
        }
    }
    updatePlugins();
}
} // namespace ghovlz
