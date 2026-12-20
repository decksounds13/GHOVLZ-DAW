#include "ui/Studio.h"
#include <algorithm>
#include <chrono>

namespace ghovlz {

void Studio::PerformancePanel::order() {
    // Repeated measurements use project order as the deterministic tie-break.
    std::sort(rows.begin(),rows.end(),[&](const Channel& a,const Channel& b){
        if(sort==1 && a.audio.load!=b.audio.load) return a.audio.load>b.audio.load;
        if(sort==2 && a.audio.peak!=b.audio.peak) return a.audio.peak>b.audio.peak;
        if(sort==3 && a.audio.lastMs!=b.audio.lastMs) return a.audio.lastMs>b.audio.lastMs;
        if(sort==4 && a.data.media!=b.data.media) return a.data.media>b.data.media;
        if(sort==5 && a.bytes()!=b.bytes()) return a.bytes()>b.bytes();
        return a.index<b.index;
    });
}

void Studio::PerformancePanel::refresh(Studio& s,ProcessUsage current) {
    using namespace std::chrono;
    const auto now=duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    if(!open || frozen || (lastSample && now-lastSample<250)) return;
    lastSample=now;
    usage=current;
    audio=s.e.performance();
    if(!lastMemory || now-lastMemory>=1000) {
        memory=projectMemory(s.p);
        lastMemory=now;
    }
    rows.clear();
    for(int i=0;i<=int(s.p.tracks.size());++i) {
        const auto& t=*s.track(i);
        rows.push_back({i,t.id,t.name,s.e.performance(t.id),memory.tracks[t.id]});
    }
    first=std::clamp(first,0,limit());
    order();
    history.push_back(audio.load);
    if(history.size()>80) history.pop_front();
}

} // namespace ghovlz
