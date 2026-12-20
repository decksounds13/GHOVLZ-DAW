// Derive the Arrange tree from the actual bus routes. The mixer, Session and
// engine continue to use project indices, even when a subtree is collapsed.
std::vector<int> Studio::arrangeRows(bool withReturns) {
    const int count=int(p.tracks.size());
    std::vector<int> order;
    order.reserve(count+1);
    std::map<std::string,int> groups;
    for(int r=0;r<count;++r) {
        const auto& t=p.tracks[r];
        if(t.type!=TrackType::Group || t.id.empty() || t.id=="master") continue;
        auto [it,unique]=groups.emplace(t.id,r);
        if(!unique) it->second=count;
    }
    if(groups.empty()) {
        for(int r=0;r<count;++r)
            if(p.tracks[r].type!=TrackType::Return) order.push_back(r);
    } else {
        // count acts as the root. Guard malformed routes before traversing
        // the tree, matching the maximum bus depth accepted by canRoute().
        std::vector<int> parent(count,count);
        for(int r=0;r<count;++r) {
            const auto& t=p.tracks[r];
            if(t.type==TrackType::Return) continue;
            auto it=groups.find(t.output);
            if(it!=groups.end() && it->second!=r) parent[r]=it->second;
        }
        for(int r=0;r<count;++r) {
            int depth=0;
            for(int at=r;parent[at]!=count;at=parent[at])
                if(++depth>16) {parent[r]=count;break;}
        }
        // A group's first member determines its place among siblings, even
        // when the bus itself was added at the far right of the mixer.
        std::vector<std::vector<int>> children(count+1);
        std::vector<bool> placed(count);
        for(int r=0;r<count;++r) {
            if(p.tracks[r].type==TrackType::Return) continue;
            for(int at=r;at!=count && !placed[at];at=parent[at]) {
                placed[at]=true;
                children[parent[at]].push_back(at);
            }
        }
        auto append=[&](auto& visit,int r)->void {
            for(int child:children[r]) {
                order.push_back(child);
                if(!p.tracks[child].folded) visit(visit,child);
            }
        };
        append(append,count);
    }
    if(withReturns) {
        for(int r=0;r<count;++r)
            if(p.tracks[r].type==TrackType::Return) order.push_back(r);
        order.push_back(count);
    }
    return order;
}

int Studio::groupDepth(int r) {
    const auto* t=track(r);
    int depth=0;
    while(t && !t->output.empty() && t->output!="master" && depth<16) {
        t=p.findTrack(t->output);
        if(!t || t->type!=TrackType::Group) break;
        ++depth;
    }
    return depth;
}

int Studio::groupSize(int r) {
    const auto* bus=track(r);
    if(!bus || bus->type!=TrackType::Group || bus->id.empty()) return 0;
    return int(std::count_if(p.tracks.begin(),p.tracks.end(),[&](const Track& child) {
        return &child!=bus && child.type!=TrackType::Return && child.output==bus->id;
    }));
}

void Studio::groupCommand(Action action,int i) {
    if(e.recording()) {status="Stop recording before changing groups";return;}
    if(i<0) i=row;
    auto* target=track(i);
    if(!target) return;
    auto focus=[&](int index) {
        trackSelection.clear();
        select(index);
        revealTrack=true;
        noteFocus=false;
        targets.clear();
    };
    if(action==A::FoldGroup) {
        if(target->type!=TrackType::Group) return;
        target->folded=!target->folded;
        focus(i);
        // Persist the disclosure state without adding a step to edit history.
        markEdited();
        return;
    }
    auto destination=[](const Track& t) {return t.output.empty()?std::string("master"):t.output;};
    if(action==A::GroupTracks) {
        auto selectedIds=trackSelection;
        if(selectedIds.empty()) selectedIds.insert(target->id);
        std::vector<int> members;
        std::string parent;
        size_t found=0;
        for(int r=0;r<int(p.tracks.size());++r) {
            const auto& t=p.tracks[r];
            if(!selectedIds.contains(t.id)) continue;
            ++found;
            // Including an existing bus in a range already includes its
            // complete subtree. Do not flatten children into the new bus.
            const auto* at=&t;
            bool covered=false;
            for(int n=0;n<16 && at && !at->output.empty() && at->output!="master";++n) {
                if(selectedIds.contains(at->output)) {covered=true;break;}
                at=p.findTrack(at->output);
            }
            if(covered) continue;
            if(!p.canRoute(t,t.output,true)) {
                status=t.type==TrackType::Return?"Returns feed Master directly":"Cannot add another group to this route";
                return;
            }
            if(parent.empty()) parent=destination(t);
            if(parent!=destination(t)) {
                status="Select tracks with the same output to keep their routing";
                return;
            }
            members.push_back(r);
        }
        if(members.empty() || found!=selectedIds.size()) {
            status="Select audio, MIDI or group tracks";
            return;
        }
        Track bus;
        bus.id=p.newId("group");
        bus.type=TrackType::Group;
        bus.output=parent;
        int serial=0;
        do {bus.name="Group "+std::to_string(++serial);}
        while(std::any_of(p.tracks.begin(),p.tracks.end(),[&](const Track& t){return t.name==bus.name;}));
        checkpoint();
        for(int r:members) p.tracks[r].output=bus.id;
        for(auto* at=p.findTrack(parent);at && at->type==TrackType::Group;at=p.findTrack(at->output))
            at->folded=false;
        auto pos=std::find_if(p.tracks.begin(),p.tracks.end(),[](const Track& t){return t.type==TrackType::Return;});
        const int index=int(pos-p.tracks.begin());
        p.tracks.insert(pos,std::move(bus));
        focus(index);
        mixerTop=std::clamp(mixerTop,std::max(0,index-std::max(1,channelsVisible)+1),index);
        refresh(true);
        status=track(index)->name+" created   /   Ctrl+R to rename";
        return;
    }
    if(action!=A::UngroupTracks) return;
    if(target->type!=TrackType::Group) {
        auto* parent=p.findTrack(target->output);
        if(!parent || parent->type!=TrackType::Group) {
            status="Select a group or one of its members";
            return;
        }
        target=parent;
        i=int(target-p.tracks.data());
    }
    const auto parent=destination(*target);
    const auto prefix="track:"+target->id+":";
    const bool keep=!target->devices.empty() || !target->sends.empty() || !target->clips.empty() ||
        !target->takes.empty() || target->mute || target->solo || target->volumeDb!=0 ||
        target->pan!=0 || target->offsetMs!=0 ||
        std::any_of(target->slots.begin(),target->slots.end(),[](const auto& c){return c.has_value();}) ||
        std::any_of(p.automation.begin(),p.automation.end(),[&](const auto& lane){return lane.id.starts_with(prefix);}) ||
        std::any_of(p.midiBindings.begin(),p.midiBindings.end(),[&](const auto& b){return b.id.starts_with(prefix);});
    std::vector<int> members;
    for(int r=0;r<int(p.tracks.size());++r) if(p.tracks[r].output==target->id) {
        if(!p.canRoute(p.tracks[r],parent)) {status="Check the group output first";return;}
        members.push_back(r);
    }
    if(members.empty()) {status="This group has no members";return;}
    checkpoint();
    for(int r:members) p.tracks[r].output=parent;
    int next=members.front();
    if(keep) target->folded=false;
    else {
        p.tracks.erase(p.tracks.begin()+i);
        if(next>i) --next;
    }
    focus(next);
    refresh(true);
    status=keep?"Members released   /   Kept the bus and its settings":"Group dissolved   /   Ctrl+Z to restore";
}
