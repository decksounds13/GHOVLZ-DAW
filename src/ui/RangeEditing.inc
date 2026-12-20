// Apply all incoming intervals to the old content in one pass. Incoming clips
// never cut each other, even when source and destination rows intersect.
void Studio::resolveDrops(std::set<ClipKey>& placed,ClipKey& primary) {
    using Range=std::pair<double,double>;
    std::map<std::pair<int,bool>,std::vector<Range>> spans;
    for(auto [r,j]:placed) {
        const auto& c=track(r)->clips[j];
        spans[{r,c.mediaId.empty()}].emplace_back(c.startQ,c.startQ+c.lengthQ);
    }
    for(auto& [_,s]:spans)std::sort(s.begin(),s.end());
    std::set<ClipKey> remapped;
    const auto anchor=primary;
    for(int r=0;r<int(p.tracks.size());++r) {
        if(!spans.contains({r,false})&&!spans.contains({r,true}))continue;
        auto& t=*track(r);
        std::vector<Clip> keep;
        keep.reserve(t.clips.size());
        for(int j=0;j<int(t.clips.size());++j) {
            auto& c=t.clips[j];
            const ClipKey key{r,j};
            if(placed.contains(key)) {
                auto next=ClipKey{r,int(keep.size())};
                if(key==anchor) primary=next;
                remapped.insert(next);
                keep.push_back(std::move(c));
                continue;
            }
            const auto end=c.startQ+c.lengthQ;
            double q=c.startQ;
            for(const auto& [a,b]:spans[{r,c.mediaId.empty()}]) {
                if(a>=end-1e-8)break;
                if(b<=q+1e-8)continue;
                if(a>q+1e-8)keep.push_back(takeSlice(c,q,a));
                q=std::max(q,b);
                if(q>=end-1e-8)break;
            }
            if(q==c.startQ)keep.push_back(std::move(c));
            else if(q<end-1e-8)keep.push_back(takeSlice(c,q,end));
        }
        t.clips=std::move(keep);
        t.syncCrossfades();
    }
    placed=std::move(remapped);
}

int Studio::directRecording(int r,int first) {
    auto& t=*track(r);
    ClipKey primary{r,int(t.clips.size())-1};
    std::set<ClipKey> added;
    for(int j=first;j<=primary.second;++j)added.emplace(r,j);
    resolveDrops(added,primary);
    return primary.second;
}

// A dragged time range is not a list of whole clips. Use exact intersections
// for clipboard operations and make a single undo step for all tracks.
bool Studio::rangeCommand(Action action) {
    if(view!=View::Arrangement || !timeSelection.active() || automationFocus ||
       (!timeDragged && action!=A::Split))return false;
    const auto area=timeSelection;
    const double a=area.first,b=area.end;
    std::set<ClipKey> keys;
    for(int r:arrangeRows(false)) {
        if(r<area.row1 || r>area.row2 || unsigned(r)>=p.tracks.size())continue;
        auto& clips=track(r)->clips;
        for(int j=0;j<int(clips.size());++j)
            if((!timeDragged || clipSelection.contains({r,j})) && clips[j].startQ<b-1e-8 && clips[j].startQ+clips[j].lengthQ>a+1e-8)
                keys.emplace(r,j);
    }
    expandLinked(keys);
    if(keys.empty()) {status="No clips in this range";return true;}
    if(action==A::Split) {
        bool any=false;
        std::set<ClipKey> split;
        for(auto [r,j]:keys) {
            const auto& c=track(r)->clips[j];
            const double start=c.startQ,end=start+c.lengthQ;
            const bool left=start<a-1e-8 && a<end-1e-8;
            const bool right=timeDragged && start<b-1e-8 && b<end-1e-8;
            if(!left && !right)continue;
            if(!any)checkpoint();
            any=true;
            if(right)splitOne(r,j,b);
            split.emplace(r,left?splitOne(r,j,a):j);
        }
        if(any) {
            select(split.begin()->first,split.begin()->second);
            clipSelection=std::move(split);
            refresh(true);
        } else status="Insert marker is already on a boundary";
        return true;
    }
    const bool copy=action==A::Copy || action==A::Cut;
    const bool erase=action==A::Delete || action==A::Cut;
    if(!copy && !erase && action!=A::Duplicate)return false;
    if(erase || action==A::Duplicate)checkpoint();
    EditClipboard next;
    std::set<ClipKey> fresh;
    const int anchor=keys.begin()->first;
    for(auto it=keys.rbegin();it!=keys.rend();++it) {
        auto [r,j]=*it;
        auto& list=track(r)->clips;
        const Clip source=list[j];
        const double start=source.startQ,end=start+source.lengthQ;
        if(end<=a+1e-8 || start>=b-1e-8)continue;
        if(copy || action==A::Duplicate) {
            auto part=takeSlice(source,std::max(a,start),std::min(end,b));
            part.takeId.clear();part.passId.clear();
            if(copy) {
                part.startQ-=a;
                next.clips.push_back({r-anchor,std::move(part),track(r)->id});
            } else {
                part.startQ+=b-a;
                fresh.emplace(r,int(list.size()));
                list.push_back(std::move(part));
            }
        }
        if(erase) {
            list.erase(list.begin()+j);
            if(start<a-1e-8)list.push_back(takeSlice(source,start,a));
            if(end>b+1e-8)list.push_back(takeSlice(source,b,end));
        }
    }
    if(copy)clipboard=std::move(next);
    if(erase) {
        select(anchor);syncCrossfades(false);refresh(true);
    } else if(!fresh.empty()) {
        auto key=*fresh.begin();
        resolveDrops(fresh,key);
        select(key.first,key.second);
        clipSelection=std::move(fresh);
        timeSelection=area;timeSelection.first=b;timeSelection.end=2*b-a;timeDragged=true;
        if(!p.fixedLoop)p.loopEnd=std::max(p.loopEnd,timeSelection.end);
        refresh(true);
    }
    status=erase?"Range removed   /   Ctrl+Z to restore":copy?"Range copied":"Range duplicated";
    return true;
}
