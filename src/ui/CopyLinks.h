#pragma once
#include "model/Project.h"

namespace ghovlz {
// Allocate all destination IDs first. A copied link can only point to the
// corresponding copy of its peer. Single-sided copies are unlinked when
// syncCrossfades reconciles the destination track.
struct CopyLinks {
    std::map<std::string,std::string> ids;
    std::vector<std::string> fresh;
    size_t index=0;
    void reserveId(Project& p,const Clip& c) {
        fresh.push_back(p.newId("clip"));
        if(!c.id.empty()) ids.emplace(c.id,fresh.back());
    }
    void remap(Clip& copy) {
        copy.id=fresh.at(index++);
        copy.takeId.clear();
        for(auto* edge:{&copy.linkIn,&copy.linkOut}) {
            if(auto it=ids.find(edge->peer);it!=ids.end()) edge->peer=it->second;
        }
    }
};
} // namespace ghovlz
