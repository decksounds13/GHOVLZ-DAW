#include "ui/ProjectMemory.h"
#include <string_view>

namespace ghovlz {
namespace {
// Each containing struct is already counted. Only count dynamic storage here.
template<class T>
uint64_t storage(const std::vector<T>& v) {
    return uint64_t(v.capacity())*sizeof(T);
}
template<class T>
uint64_t spare(const std::vector<T>& v) {
    return uint64_t(v.capacity()-v.size())*sizeof(T);
}
uint64_t text(const std::string& s) {
    return s.capacity()>std::string{}.capacity()?uint64_t(s.capacity())+1:0;
}
template<class T>
uint64_t tree(const std::map<std::string,T>& m) {
    // Approximate a tree node by its payload, three links and colour/padding.
    using Pair=typename std::map<std::string,T>::value_type;
    uint64_t bytes=uint64_t(m.size())*(sizeof(Pair)+4*sizeof(void*));
    for(const auto& entry:m) bytes+=text(entry.first);
    return bytes;
}
uint64_t laneData(const Lane& lane) {
    return text(lane.id)+storage(lane.points);
}
uint64_t clipData(const Clip& clip) {
    uint64_t bytes=text(clip.id)+text(clip.name)+text(clip.mediaId)+text(clip.takeId)+text(clip.passId)+text(clip.linkIn.peer)+
                   text(clip.linkOut.peer)+storage(clip.notes)+storage(clip.automation);
    for(const auto& lane:clip.automation) bytes+=laneData(lane);
    return bytes;
}
template<class Visit>
void visitClips(const Track& t,Visit visit) {
    for(const auto& clip:t.clips) visit(clip);
    for(const auto& source:t.takes) visit(source);
    for(const auto& slot:t.slots) if(slot) visit(*slot);
}
struct AudioUse {
    const Track* last=nullptr;
    size_t owners=0, distributed=0;
};
using Owners=std::map<std::string_view,TrackMemory*>;
TrackMemory* automationOwner(std::string_view id,const Owners& tracks,const Owners& devices) {
    const bool device=id.starts_with("device:");
    if(!device && !id.starts_with("track:")) return nullptr;
    id.remove_prefix(device?7:6);
    const auto split=id.find(':');
    if(split==id.npos) return nullptr;
    const auto& index=device?devices:tracks;
    const auto it=index.find(id.substr(0,split));
    return it==index.end()?nullptr:it->second;
}
}

ProjectMemory projectMemory(const Project& p) {
    ProjectMemory result;
    auto& all=result.total;
    // The embedded master is accounted for alongside other strips below.
    all.total=sizeof(p)-sizeof(p.master)+text(p.name)+storage(p.scenes)+storage(p.markers)+
              spare(p.tracks)+spare(p.automation)+spare(p.midiBindings)+tree(p.media);
    for(const auto& scene:p.scenes) all.total+=text(scene);
    for(const auto& marker:p.markers) all.total+=text(marker.name);

    // Same PCM object may appear under more than one project ID.
    std::map<const Media*,AudioUse> audio;
    for(const auto& entry:p.media) {
        const auto* file=entry.second.get();
        if(file && audio.try_emplace(file).second) {
            all.total+=sizeof(Media)+text(file->id);
            all.media+=storage(file->interleaved);
        }
    }
    all.total+=all.media;
    auto lookup=[&](const Clip& clip)->const Media* {
        if(clip.mediaId.empty()) return nullptr;
        const auto it=p.media.find(clip.mediaId);
        return it==p.media.end()?nullptr:it->second.get();
    };

    Owners tracks,devices;
    auto measure=[&](const Track& t) {
        auto& strip=result.tracks[t.id];
        tracks.emplace(t.id,&strip);
        strip.total+=sizeof(t)+text(t.id)+text(t.name)+text(t.output)+text(t.editLink)+storage(t.sends)+
                     storage(t.clips)+storage(t.takes)+storage(t.slots);
        for(const auto& send:t.sends) strip.total+=text(send.target);
        strip.devices+=storage(t.devices);
        for(const auto& d:t.devices) {
            devices.emplace(d.id,&strip);
            strip.devices+=text(d.id)+text(d.type)+text(d.name)+text(d.pluginPath)+text(d.state)+tree(d.params);
        }
        visitClips(t,[&](const Clip& clip) {
            strip.total+=clipData(clip);
            if(const auto* file=lookup(clip)) {
                auto& use=audio.at(file);
                if(use.last!=&t) {use.last=&t;++use.owners;}
            }
        });
    };
    for(const auto& track:p.tracks) measure(track);
    measure(p.master);

    // Two passes use one counter per unique allocation, even for a large
    // session with thousands of clips pointing to the same recording.
    for(auto& [file,use]:audio) {
        use.last=nullptr;
        if(use.owners>1) all.shared+=storage(file->interleaved);
    }
    auto apportion=[&](const Track& t) {
        auto& strip=result.tracks.at(t.id);
        visitClips(t,[&](const Clip& clip) {
            const auto* file=lookup(clip);
            if(!file) return;
            auto& use=audio.at(file);
            if(use.last==&t) return;
            use.last=&t;
            // Assign indivisible remainder bytes in project order.
            const auto bytes=storage(file->interleaved);
            const auto share=bytes/use.owners+(use.distributed++<bytes%use.owners);
            strip.media+=share;
            if(use.owners>1) strip.shared+=share;
        });
    };
    for(const auto& track:p.tracks) apportion(track);
    apportion(p.master);

    auto attribute=[&](const std::string& id,uint64_t bytes) {
        if(auto* owner=automationOwner(id,tracks,devices)) owner->total+=bytes;
        else all.total+=bytes;
    };
    for(const auto& lane:p.automation) attribute(lane.id,sizeof(lane)+laneData(lane));
    for(const auto& binding:p.midiBindings) attribute(binding.id,sizeof(binding)+text(binding.id));
    for(auto& entry:result.tracks) {
        auto& strip=entry.second;
        all.devices+=strip.devices;
        strip.total+=strip.devices;
        all.total+=strip.total;
        strip.total+=strip.media; // all.total already includes the whole pool.
    }
    return result;
}
} // namespace ghovlz
