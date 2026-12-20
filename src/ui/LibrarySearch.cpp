#include "ui/Studio.h"
#include <algorithm>
#include <array>
#include <string_view>

namespace ghovlz {
namespace {
using Text=std::string;
using Words=std::vector<Text>;
constexpr int catalogBase=1000;
constexpr std::array nativeOrder{20,14,21,15,16,17,18,19,0,31,30,1,2,3,4,5,24,25,6,22,23,28,29,7,8,9,10,11,12,26,27,13,32};

// Matching (including Unicode and native aliases) stays in DeviceSearch.
// This additional pass orders the matches by how directly they were named.
Text lower(Text value) {
    for (char& c:value) if (c>='A' && c<='Z') c+='a'-'A';
    return value;
}
Words termsOf(const Text& query) {
    constexpr std::string_view spaces=" \t\v\f\r\n";
    Words words;
    for (auto pos=query.find_first_not_of(spaces);pos!=Text::npos;) {
        auto end=query.find_first_of(spaces,pos);
        words.push_back(lower(query.substr(pos,end-pos)));
        pos=query.find_first_not_of(spaces,end);
    }
    return words;
}
int rank(const DeviceSearch& search,const SearchItem& item,bool native,
         const Words& terms,const Text& phrase) {
    if (terms.empty()) return 0;
    const auto name=lower(item.name);
    const auto metadata=lower(item.vendor+" "+item.category+" "+item.format);
    const auto user=search.tags(item.key);
    const auto factory=search.factoryTags(item);
    int score=name==phrase?300:name.starts_with(phrase)?80:0;
    for (const auto& term:terms) {
        const bool tagged=term.starts_with('#');
        const auto word=std::string_view(term).substr(tagged?1:0);
        int points=0;
        auto labels=[&](const Words& tags) {
            for (const auto& t:tags)
                if (t.starts_with(word)) points=std::max(points,t==word?80:50);
        };
        labels(user);
        labels(factory);
        if (!tagged) {
            if (native && item.key==term) points=std::max(points,95);
            const auto pos=name.find(term);
            if (pos!=Text::npos) {
                const bool start=pos==0 || name[pos-1]==' ' || name[pos-1]=='-';
                const auto end=pos+term.size();
                const bool whole=start && (end==name.size() || name[end]==' ' || name[end]=='-');
                points=std::max(points,whole?100:start?90:65);
            } else if (metadata.find(term)!=Text::npos) points=std::max(points,40);
            // A remaining native match is a type or alias. For plug-ins a
            // directory-only hit belongs below a visible metadata hit.
            if (!points && native) points=35;
        }
        score+=points;
    }
    return score;
}
}

const std::vector<int>& Studio::libraryResults() const {
    const auto snapshot=plugins;
    auto& cache=libraryCache;
    const auto revision=deviceSearch.tagRevision();
    if (cache.filter==libraryFilter && cache.query==nativeQuery &&
        cache.revision==revision && cache.only==nativeFavoritesOnly &&
        cache.favorites==deviceSearch.favorites &&
        !cache.source.owner_before(snapshot) && !snapshot.owner_before(cache.source))
        return cache.results;

    // Reuse the browser's normalized paths. If this view encounters a new
    // snapshot first, invalidate the browser's cached indices as well.
    const bool withPlugins=libraryFilter==0 || libraryFilter==2 || (libraryFilter==3 && bank.listingPlugins());
    if (snapshot && withPlugins &&
        (pluginItemSource.lock()!=snapshot || pluginItems.size()!=snapshot->entries.size())) {
        pluginItems.clear();
        pluginItems.reserve(snapshot->entries.size());
        for (const auto& entry:snapshot->entries) pluginItems.push_back(pluginSearchItem(entry));
        pluginItemSource=snapshot;
        pluginCache={};
    }

    LibraryCache next;
    next.source=snapshot;
    next.filter=libraryFilter;
    next.query=nativeQuery;
    next.revision=revision;
    next.only=nativeFavoritesOnly;
    next.favorites=deviceSearch.favorites;
    const auto terms=termsOf(nativeQuery);
    Text phrase;
    for (const auto& word:terms) {
        if (!phrase.empty()) phrase+=' ';
        phrase+=word;
    }

    struct Match {int id,score;};
    std::vector<Match> natives,external;
    std::vector<SearchItem> scope;
    auto consider=[&](const SearchItem& item,int id) {
        // Autocomplete needs the full filtered scope, including entries
        // whose last term is only partially typed.
        scope.push_back(item);
        if (!terms.empty() && !deviceSearch.matches(item,nativeQuery)) return;
        auto& hits=id<catalogBase?natives:external;
        hits.push_back({id,rank(deviceSearch,item,id<catalogBase,terms,phrase)});
    };
    if(libraryFilter==3 && bank.source!=PreviewBank::Stock) {
        for(int i=0;i<int(bank.rows.size());++i) {
            const auto& item=bank.rows[i].item;
            if(!nativeFavoritesOnly || deviceSearch.favorites.contains(item.key)) consider(item,bankBase+i);
        }
    } else if (libraryFilter==3) {
        const auto& presets=presetLibrary();
        for(int i=0;i<int(presets.size());++i) {
            const auto& item=presets[i].item;
            if(!nativeFavoritesOnly || deviceSearch.favorites.contains(item.key)) consider(item,presetBase+i);
        }
    } else if (libraryFilter!=2) {
        for (int id:nativeOrder) {
            const auto item=nativeSearchItem(id);
            if (!nativeFavoritesOnly || deviceSearch.favorites.contains(item.key)) consider(item,id);
        }
    }
    if (snapshot && withPlugins) {
        scope.reserve(scope.size()+snapshot->entries.size());
        for (int i=0;i<int(snapshot->entries.size());++i) {
            const auto& entry=snapshot->entries[i];
            if (entry.blocked || (nativeFavoritesOnly && !entry.favorite)) continue;
            consider(pluginItems[i],catalogBase+i);
        }
    }

    // Preserve keyboard order within each source while making both sources
    // discoverable on compact screens. Relevance takes precedence on search.
    std::vector<Match> mixed;
    mixed.reserve(natives.size()+external.size());
    size_t n=0,v=0;
    while (n<natives.size() || v<external.size()) {
        for (int i=0;i<3 && n<natives.size();++i) mixed.push_back(natives[n++]);
        if (v<external.size()) mixed.push_back(external[v++]);
    }
    if (!terms.empty()) std::stable_sort(mixed.begin(),mixed.end(),[](const auto& a,const auto& b){
        return a.score>b.score;
    });
    next.results.reserve(mixed.size());
    for (auto hit:mixed) next.results.push_back(hit.id);
    if (!scope.empty()) {
        for (const auto& word:deviceSearch.suggestions(scope,nativeQuery,terms.empty())) {
            const auto completed=completeQuery(nativeQuery,word);
            if (completed==nativeQuery || std::count_if(completed.begin(),completed.end(),
                [](unsigned char c){return (c&0xc0)!=0x80;})>96) continue;
            next.suggestions.push_back(word);
            if (next.suggestions.size()==4) break;
        }
    }
    cache=std::move(next);
    return cache.results;
}

std::vector<std::string> Studio::librarySuggestions() const {
    libraryResults();
    return libraryCache.suggestions;
}
} // namespace ghovlz
