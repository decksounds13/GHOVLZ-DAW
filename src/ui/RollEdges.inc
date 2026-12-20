// Evaluate every move against the pre-gesture checkpoint. Collect the
// intersection of all linked source limits before applying a shared point.
void Studio::dragEdge(double delta) {
    if(past.empty())return;
    const auto& before=past.back();
    const bool leftEdge=drag.sub==1;
    const bool takes=drag.action==A::TakeTrim;
    const double anchor=original.startQ+(leftEdge?0.:original.lengthQ);
    double lo=0.,hi=1.e10;
    const double cell=step();
    auto constrain=[&](const Clip& c,bool start) {
        const double end=c.startQ+c.lengthQ;
        const double minimum=std::min({.0625,c.lengthQ,cell>0?cell:.0625});
        if(start) {
            hi=std::min(hi,end-minimum);
            if(!c.mediaId.empty())lo=std::max(lo,c.startQ-c.offsetQ);
        } else {
            lo=std::max(lo,c.startQ+minimum);
            auto media=p.media.find(c.mediaId);
            if(media!=p.media.end() && media->second) {
                const auto& m=*media->second;
                const double length=double(m.interleaved.size()/std::max(1,m.channels))*p.bpm/(60.*std::max(1,m.sampleRate));
                // Do not truncate a pre-existing loop. Do not wrap a new edit.
                hi=std::min(hi,std::max(end,c.startQ+length-c.offsetQ));
            }
        }
    };
    auto apply=[&](Clip& c,const Clip& old,bool start,double point) {
        if(start)trimStart(c,old,point);
        else c.lengthQ=point-old.startQ;
        c.fadeInQ=old.fadeInQ;c.fadeOutQ=old.fadeOutQ;
        c.powerIn=old.powerIn;c.powerOut=old.powerOut;c.normalizeFades();
    };
    auto requested=anchor+delta;
    if(!edgeFree && !altDown)requested=snap(requested);
    if(takes){
        constrain(original,leftEdge);
        apply(track(drag.row)->takes[drag.index],original,leftEdge,std::clamp(requested,lo,std::max(lo,hi)));
        status="Take range   /   Comp unchanged";
        return;
    }
    std::vector<ClipKey> peers;
    for(auto [r,j]:clipSelection) {
        const auto& clips=before.tracks[r].clips;
        const auto& main=clips[j];
        constrain(main,leftEdge);
        if(edgeOverlap)continue;
        int joined=-1;
        for(int k=0;k<int(clips.size());++k) {
            if(k==j)continue;
            const auto& other=clips[k];
            const double l=other.startQ,rr=l+other.lengthQ;
            const double neighbor=leftEdge?rr:l;
            if(std::abs(neighbor-anchor)<1e-7) {
                // Ambiguous stacked boundaries cannot be rolled safely.
                if(joined!=-1){lo=hi=anchor;break;}
                joined=k;
            } else if(leftEdge && rr<anchor)lo=std::max(lo,rr);
            else if(!leftEdge && l>anchor)hi=std::min(hi,l);
        }
        if(joined>=0) {
            constrain(clips[joined],!leftEdge);
            peers.emplace_back(r,joined);
            for(int k=0;k<int(clips.size());++k) {
                if(k==j || k==joined)continue;
                const auto& c=clips[k];
                if(c.startQ>=anchor)hi=std::min(hi,c.startQ);
                if(c.startQ+c.lengthQ<=anchor)lo=std::max(lo,c.startQ+c.lengthQ);
            }
        }
    }
    const double point=hi<lo?anchor:std::clamp(requested,lo,hi);
    for(auto [r,j]:clipSelection)apply(track(r)->clips[j],before.tracks[r].clips[j],leftEdge,point);
    for(auto [r,j]:peers)apply(track(r)->clips[j],before.tracks[r].clips[j],!leftEdge,point);
    status=std::string(peers.empty()?(leftEdge?"Start   ":"End   "):"Roll   ")+std::to_string(point)+" q";
}

