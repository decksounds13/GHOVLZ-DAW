// Track numbers are presentation details. Stable IDs keep selection and edit
// membership independent of routing, folded rows and inserted tracks.
void Studio::selectHeader(int r,bool toggle,bool range) {
    auto* t=track(r);
    if(!t || t==&p.master || t->type==TrackType::Return) return;
    auto chosen=trackSelection;
    auto anchor=headerAnchor;
    const auto rows=arrangeRows(false);
    const auto at=std::find(rows.begin(),rows.end(),r);
    if(at==rows.end()) return;
    if(anchor.empty() && track(row)) anchor=track(row)->id;
    if(range) {
        auto start=std::find_if(rows.begin(),rows.end(),[&](int i){return track(i)->id==anchor;});
        if(start==rows.end()) start=at;
        if(!toggle) chosen.clear();
        for(auto it=std::min(start,at);it<=std::max(start,at);++it) chosen.insert(track(*it)->id);
    } else if(toggle) {
        if(chosen.empty() && std::find(rows.begin(),rows.end(),row)!=rows.end()) chosen.insert(track(row)->id);
        if(!chosen.erase(t->id)) chosen.insert(t->id);
        if(chosen.empty()) chosen.insert(t->id);
        if(!chosen.contains(t->id)) {
            auto next=std::find_if(rows.begin(),rows.end(),[&](int i){return chosen.contains(track(i)->id);});
            if(next==rows.end()) return;
            r=*next;
        }
        anchor=track(r)->id;
    } else {
        anchor=t->id;
        chosen={anchor};
    }
    select(r);
    noteFocus=false;
    trackSelection=std::move(chosen);
    headerAnchor=anchor;
    status=trackSelection.size()>1?std::to_string(trackSelection.size())+" tracks   /   Ctrl+G group   /   Link edits":
        "Shift-click a range or Ctrl-click more tracks   /   Ctrl+G group";
    targets.clear();
}
void Studio::pruneLinks() {
    std::map<std::string,int> count;
    for(const auto& t:p.tracks) if(!t.editLink.empty()) ++count[t.editLink];
    for(auto& t:p.tracks) if(!t.editLink.empty() && count[t.editLink]<2) t.editLink.clear();
}
int Studio::linkNumber(int r) {
    auto* t=track(r);
    if(!t || t->editLink.empty()) return 0;
    std::set<std::string> seen;
    for(auto& other:p.tracks) if(!other.editLink.empty()) {
        seen.insert(other.editLink);
        if(other.editLink==t->editLink) break;
    }
    return int(seen.size());
}
void Studio::linkTracks(bool unlink) {
    if(view!=View::Arrangement || e.recording()) return;
    std::vector<Track*> chosen;
    for(auto& t:p.tracks) {
        if(trackSelection.empty()?&t!=track(row):!trackSelection.contains(t.id)) continue;
        if(t.type!=TrackType::Audio && t.type!=TrackType::Midi) {
            status="Choose audio or MIDI track headers to link edits";return;
        }
        chosen.push_back(&t);
    }
    if(chosen.empty()) return;
    if(unlink) {
        if(std::none_of(chosen.begin(),chosen.end(),[](auto t){return !t->editLink.empty();})) {
            status="Choose a linked track to unlink";return;
        }
        checkpoint();
        for(auto* t:chosen) t->editLink.clear();
        status="Selected tracks unlinked   /   Routing unchanged";
    } else {
        if(chosen.size()<2) {status="Ctrl-click or Shift-click two or more track headers to link edits";return;}
        if(!chosen.front()->editLink.empty() && std::all_of(chosen.begin(),chosen.end(),
                [&](auto t){return t->editLink==chosen.front()->editLink;})) {
            status="Already linked   /   Use Unlink";return;
        }
        checkpoint();
        auto id=p.newId("edit");
        for(auto* t:chosen) t->editLink=id;
        status="Linked "+std::to_string(chosen.size())+" tracks   /   Edit matching clips and recorded passes together";
    }
    pruneLinks();
    const auto headers=trackSelection;
    const auto anchor=headerAnchor;
    select(row);
    headerAnchor=anchor;trackSelection=headers;
    targets.clear();
}

void Studio::expandLinked(std::set<ClipKey>& keys) {
    if(view!=View::Arrangement || keys.empty()) return;
    // Match both edges. An unrelated, partially overlapping clip must not be
    // deleted, moved or split just because the tracks share an edit link.
    const auto seed=keys;
    for(auto [r,j]:seed) {
        auto* src=track(r);
        if(!src || src->editLink.empty() || j<0 || j>=int(src->clips.size())) continue;
        const auto& clip=src->clips[j];
        for(int i=0;i<int(p.tracks.size());++i) {
            const auto& t=p.tracks[i];
            if(i==r || src->editLink!=t.editLink) continue;
            int match=-1;
            for(int k=0;k<int(t.clips.size());++k) {
                const auto& candidate=t.clips[k];
                if(std::abs(candidate.startQ-clip.startQ)>1e-7 ||
                   std::abs(candidate.lengthQ-clip.lengthQ)>1e-7) continue;
                if(match!=-1) {match=-1;break;}
                match=k;
            }
            if(match>=0) keys.emplace(i,match);
        }
    }
}

// Recompute from the checkpoint on every pointer move. Source time never
// accumulates rounding error, even when reversing direction during a drag.
static void trimStart(Clip& c,const Clip& old,double position) {
    const double delta=position-old.startQ;
    c.startQ=position;c.lengthQ=old.startQ+old.lengthQ-position;
    if(!old.mediaId.empty())c.offsetQ=std::max(0.,old.offsetQ+delta);
    c.notes=old.notes;
    for(auto& n:c.notes){
        const double start=n.startQ-n.hiddenHeadQ-delta;
        const double full=n.lengthQ+n.hiddenLengthQ;
        n.hiddenHeadQ=std::max(0.,-start);
        n.hiddenLengthQ=std::min(full,n.hiddenHeadQ);
        n.startQ=std::max(0.,start);n.lengthQ=std::max(0.,full-n.hiddenLengthQ);
    }
    c.automation=old.automation;
    for(auto& lane:c.automation)for(auto& pt:lane.points)pt.quarter-=delta;
}
void Studio::matchEdges(Action a,bool restore) {
    if(!selected() || track(row)->editLink.empty() || past.empty()) return;
    for(auto [r,j]:clipSelection) {
        if(r==row || r>=int(past.back().tracks.size()) || j>=int(past.back().tracks[r].clips.size())) continue;
        auto& item=track(r)->clips[j];
        const auto& old=past.back().tracks[r].clips[j];
        if(a==A::Trim) {
            if(drag.sub==1)trimStart(item,old,selected()->startQ);
            else item.lengthQ=selected()->lengthQ;
            item.fadeInQ=old.fadeInQ;item.fadeOutQ=old.fadeOutQ;
            item.powerIn=old.powerIn;item.powerOut=old.powerOut;
            if(!restore) item.normalizeFades();
            else if(item.linkIn.peer.empty() && item.linkOut.peer.empty()) item.normalizeFades();
        } else if(!item.mediaId.empty()) {
            const bool in=a==A::FadeIn;
            track(r)->unlinkFade(item,in);
            (in?item.powerIn:item.powerOut)=false;
            (in?item.fadeInQ:item.fadeOutQ)=std::clamp(in?selected()->fadeInQ:selected()->fadeOutQ,
                0.,std::max(0.,item.lengthQ-(in?item.fadeOutQ:item.fadeInQ)));
        }
    }
}

bool Studio::linkedComp(int lane,double from,double to) {
    auto* t=track(row);
    if(!t || t->editLink.empty()) return false;
    const auto& source=t->takes[lane];
    std::vector<ClipKey> matches;
    const double tolerance=.51*p.bpm/(60.*std::max(1.,e.exportRate()));
    for(int r=0;r<int(p.tracks.size());++r) {
        if(r==row || p.tracks[r].editLink!=t->editLink) continue;
        const auto& takes=p.tracks[r].takes;
        int match=-1;
        for(int k=0;k<int(takes.size());++k) {
            const auto& pass=takes[k];
            // Pre-0.25 split stereo inputs shared a media file and offset.
            // A lane number alone is unreliable after a missed MIDI pass.
            const bool same=source.passId.empty()?(!source.mediaId.empty() && source.mediaId==pass.mediaId &&
                std::abs(source.offsetQ-pass.offsetQ)<tolerance):source.passId==pass.passId;
            if(!same || pass.startQ>from+tolerance || pass.startQ+pass.lengthQ<to-tolerance) continue;
            if(match!=-1) {match=-1;break;}
            match=k;
        }
        if(match<0) {
            status="No matching pass on "+p.tracks[r].name+"   /   Unlink to comp independently";
            return true;
        }
        matches.emplace_back(r,match);
    }
    if(matches.empty()) return false;
    checkpoint();
    for(auto [r,k]:matches) promoteTake(*track(r),k,from,to);
    const auto index=promoteTake(*t,lane,from,to);
    select(row,index);
    noteFocus=false;
    e.publishComp(*t);
    status="Comp   /   "+std::to_string(matches.size()+1)+" linked tracks   /   Ctrl+Z to undo";
    targets.clear();
    return true;
}
