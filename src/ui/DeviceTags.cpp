#include "ui/Studio.h"
#include <algorithm>

namespace ghovlz {
using A=Action;

std::vector<std::string> Studio::tagSuggestions() const {
    auto prefix=normalizeTag(tagQuery);
    if(prefix.empty() && !tagQuery.empty() && tagQuery!="#") return {};
    const auto current=deviceSearch.tags(tagItem.key);
    const auto factory=deviceSearch.factoryTags(tagItem);
    auto choices=deviceSearch.suggestions({},"#"+prefix,true);
    std::erase_if(choices,[&](const auto& candidate){
        const auto name=normalizeTag(candidate);
        return std::find(current.begin(),current.end(),name)!=current.end() ||
               std::find(factory.begin(),factory.end(),name)!=factory.end();
    });
    if(choices.size()>4) choices.resize(4);
    return choices;
}

void Studio::tagCommand(A a,int i) {
    if(a==A::NativeTags || a==A::PluginTags) {
        if(tagOpen || pluginSetup) return;
        if(a==A::NativeTags) tagItem=browserItem(i);
        else {
            if(i<0 || i>=int(plugins->entries.size()) || plugins->entries[i].blocked) return;
            tagItem=pluginSearchItem(plugins->entries[i]);
        }
        if(tagItem.key.empty()) return;
        tagOpen=true;
        pluginSearchFocus=nativeSearchFocus=false;
        tagQuery.clear();tagError.clear();targets.clear();
        return;
    }
    if(!tagOpen) return;
    tagError.clear();
    if(a==A::TagClose) {
        tagOpen=false;tagQuery.clear();targets.clear();
        return;
    }
    if(a==A::TagComplete) {
        const auto choices=tagSuggestions();
        if(i>=0 && i<int(choices.size())) tagQuery=normalizeTag(choices[i]);
        return;
    }
    auto current=deviceSearch.tags(tagItem.key);
    const auto factory=deviceSearch.factoryTags(tagItem);
    if(a==A::TagFilter) {
        const auto& group=i<0?factory:current;
        const int index=i<0?-1-i:i;
        if(index>=int(group.size())) return;
        auto query="#"+group[index];
        tagCommand(A::TagClose,-1);
        if(pluginBrowserOpen) {
            pluginQuery=query;pluginCursor=-1;pluginScroll=0;
            pluginVendor.clear();pluginCategory.clear();
        } else {
            nativeQuery=query;nativeCursor=-1;libraryTop=pickerTop=0;
        }
        return;
    }
    const bool remove=a==A::TagRemove;
    if(remove && (i<0 || i>=int(current.size()))) return;
    const auto tag=remove?current[i]:normalizeTag(tagQuery);
    if(tag.empty()) {tagError="Use up to 24 letters, digits, spaces, hyphens or underscores.";return;}
    if(!remove && (std::find(current.begin(),current.end(),tag)!=current.end() ||
                   std::find(factory.begin(),factory.end(),tag)!=factory.end())) {
        tagError="This device already has #"+tag;return;
    }
    if(!deviceSearch.toggleTag(tagItem.key,tag)) {tagError="Remove a tag before adding another.";return;}
    if(!remove) tagQuery.clear();
    libraryDirty=true;
    pluginCursor=nativeCursor=-1;
    targets.clear();
}
} // namespace ghovlz
