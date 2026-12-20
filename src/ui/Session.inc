void Studio::pollLaunches() {
    if(queuedSlots.empty()) return;
    for(auto it=queuedSlots.begin();it!=queuedSlots.end();) {
        auto* t=track(it->first);
        if(t && e.queuedSlot(t->id)==it->second) {++it;continue;}
        if(t && e.activeSlot(t->id)==it->second) {
            slots[it->first]=it->second;
            if(scene!=it->second) scene=-1;
        } else queuedScene=-1;
        it=queuedSlots.erase(it);
    }
    if(queuedSlots.empty() && queuedScene>=0) {scene=queuedScene;queuedScene=-1;}
}
void Studio::sessionCommand(Action a,int i,int j) {
    pollLaunches();
    if(a==A::LaunchGrid) {
        launchGrid=Engine::LaunchGrid(i<0?(int(launchGrid)+1)%5:std::clamp(i,0,4));
        return;
    }
    if(a==A::CancelLaunch || (a==A::Scene && queuedScene==i)) {
        e.cancelLaunches();
        queuedScene=-1;queuedSlots.clear();
        status="Launch cancelled";
        return;
    }
    const int count=int(p.scenes.size());
    auto eligible=[](const Track* t) {
        return t && (t->type==TrackType::Audio || t->type==TrackType::Midi);
    };
    auto filled=[&](const Track* t,int slot) {
        return eligible(t) && slot>=0 && slot<count && slot<int(t->slots.size()) && t->slots[slot].has_value();
    };
    if(a==A::ScenePage) {
        scenePage=std::clamp(scenePage+i,0,std::max(0,(count-1)/8));
        targets.clear();
        return;
    }
    if(a==A::Slot || a==A::ClearSlot) {
        auto* t=track(i);
        if(!filled(t,j)) return;
        if(a==A::Slot) {
            if(t->slots[j]->disabled){status="Slot disabled   /   0 to activate";return;}
            queuedScene=-1;
            if(e.queuedSlot(t->id)==j) {
                e.cancelLaunches(t->id);queuedSlots.erase(i);
                status="Launch cancelled";
                return;
            }
            e.launchSlot(t->id,j,launchGrid);
            if(e.queuedSlot(t->id)==j) queuedSlots[i]=j;
            else {
                slots[i]=j;queuedSlots.erase(i);
                if(scene!=j) scene=-1;
            }
        } else {
            checkpoint();
            if(e.queuedSlot(t->id)==j) e.cancelLaunches(t->id);
            if(e.activeSlot(t->id)==j) e.launchSlot(t->id,-1);
            t->slots[j].reset();
            refresh(true);
            status="Slot cleared   /   Ctrl+Z to restore";
        }
        return;
    }
    if(a==A::CaptureSlot || a==A::CaptureScene) {
        const bool single=a==A::CaptureSlot;
        std::map<int,int> source;
        for(auto [r,k]:clipSelection) {
            if(single && i!=r) continue;
            const auto* t=track(r);
            if(!eligible(t) || k<0 || k>=int(t->clips.size())) continue;
            if(!source.emplace(r,k).second) {
                status="Select just one clip per track in Arrange";return;
            }
        }
        if(source.empty()) {status="Select a clip on this track in Arrange first";return;}
        int dest=j;
        if(single) {
            if(dest<0 || dest>=count || filled(track(i),dest)) return;
        } else {
            dest=0;
            while(dest<count && std::any_of(p.tracks.begin(),p.tracks.end(),
                    [&](const Track& t){return filled(&t,dest);})) ++dest;
        }
        checkpoint();
        if(dest==count) p.scenes.push_back("Scene "+std::to_string(dest+1));
        for(auto [r,k]:source) {
            auto& t=*track(r);
            auto copy=t.clips[k];
            copy.id=p.newId("slot");
            copy.startQ=0;
            copy.linkIn={};copy.linkOut={};
            if(dest>=int(t.slots.size())) t.slots.resize(dest+1);
            t.slots[dest]=std::move(copy);
        }
        scenePage=dest/8;
        refresh(true);
        status="Copied to "+p.scenes[dest]+"   /   Click to launch";
        return;
    }
    const int slot=a==A::SlotToArrange?j:i;
    std::vector<int> rows;
    for(int r=0;r<int(p.tracks.size());++r)
        if((a!=A::SlotToArrange || r==i) && filled(track(r),slot)) rows.push_back(r);
    if(rows.empty()) {status="Empty scene   /   Copy clips from Arrange in Session";return;}
    if(a==A::Scene) {
        e.cancelLaunches();
        queuedSlots.clear();queuedScene=-1;
        e.launchScene(slot,launchGrid);
        // Empty cells leave other tracks playing their previous clips.
        for(int r:rows) {
            if(e.queuedSlot(track(r)->id)==slot) queuedSlots[r]=slot;
            else slots[r]=slot;
        }
        if(queuedSlots.empty()) scene=slot;
        else queuedScene=slot;
        return;
    }
    const double at=snap(e.playhead());
    checkpoint();
    std::set<ClipKey> added;
    double last=at;
    for(int r:rows) {
        auto& t=*track(r);
        Clip copy=*t.slots[slot];
        copy.startQ=at;
        copy.id=p.newId("clip");
        copy.linkIn={};copy.linkOut={};
        last=std::max(last,at+copy.lengthQ);
        added.emplace(r,int(t.clips.size()));
        t.clips.push_back(std::move(copy));
    }
    e.returnToArrangement();
    scene=queuedScene=-1;slots.clear();queuedSlots.clear();
    syncCrossfades(true);
    if(!p.fixedLoop) p.loopEnd=std::max(p.loopEnd,last);
    select(added.begin()->first,added.begin()->second);
    clipSelection=std::move(added);
    if(at<left || at>=left+span) left=std::max(0.,at-span*.15);
    refresh(true);
    navigate(View::Arrangement);
    status="Copied to Arrange at playhead   /   Ctrl+Z to undo";
}
