// Only Paint reads these tentative clips. Release publishes every pair as
// one edit. Do not consume undo history or restart audio during a drag.
void Studio::previewFade(float dx) {
    fadeDraft.clear();
    if(!selected() || timeline.w<=0)return;
    const bool in=drag.action==A::FadeIn;
    if(drag.sub==2) {
        if(std::abs(my-startY)<2)return;
        for(auto key:clipSelection) {
            const auto& list=track(key.first)->clips;
            const auto& src=list[key.second];
            if(src.mediaId.empty())continue;
            auto& c=fadeDraft[key]=src;
            float& bend=in?c.bendIn:c.bendOut;
            bend=dx==0?0.f:std::clamp(bend+(my-startY)/50.f,-1.f,1.f);
            const auto& peer=(in?c.linkIn:c.linkOut).peer;
            if(peer.empty())continue;
            for(int i=0;i<int(list.size());++i)if(list[i].id==peer) {
                auto& p=fadeDraft[{key.first,i}]=list[i];
                (in?p.bendOut:p.bendIn)=-bend;
            }
        }
        status="Fade curve   /   Double-click straightens";return;
    }
    if(std::abs(dx)<2)return;
    const double value=(in?original.fadeInQ:original.fadeOutQ)+(in?dx:-dx)*span/timeline.w;
    double length=std::abs(value);
    const auto fail=[&](const char* why){status=why;fadeDraft.clear();};
    std::map<ClipKey,int> pairs;
    for(auto [r,j]:clipSelection) {
        const auto& list=track(r)->clips;
        const auto& c=list[j];
        if(c.mediaId.empty())continue;
        if(!(in?c.linkIn:c.linkOut).peer.empty())return fail("Trim the linked overlap to resize this crossfade");
        if(value>=0) {
            length=std::min(length,std::max(0.,c.lengthQ-(in?c.fadeOutQ:c.fadeInQ)));
            if(auto it=p.media.find(c.mediaId);it!=p.media.end() && it->second) {
                const auto& m=*it->second;
                double period=double(m.interleaved.size()/std::max(1,m.channels))*p.bpm/(60.*std::max(1,m.sampleRate));
                if(period>0) {
                    double room=in?period-std::fmod(c.offsetQ,period):std::fmod(c.offsetQ+c.lengthQ,period);
                    length=std::min(length,room<1e-8?period:room);
                }
            }
            continue;
        }
        const double at=c.startQ+(in?0:c.lengthQ);
        int peer=-1;
        for(int k=0;k<int(list.size());++k) {
            const auto& n=list[k];
            if(j==k || n.mediaId.empty())continue;
            const auto begin=n.startQ,end=begin+n.lengthQ;
            if(std::abs((in?end:begin)-at)<1.e-7) {
                if(peer!=-1)return fail("More than one clip touches this cut");
                peer=k;
                length=std::min({length,n.lengthQ*.999999,n.lengthQ-(in?n.fadeInQ:n.fadeOutQ)});
            } else if(begin<at-1e-7 && end>at+1e-7)return fail("Another clip covers this cut");
            else if(in && end<at)length=std::min(length,at-end);
            else if(!in && begin>at)length=std::min(length,begin-at);
        }
        if(peer<0)return fail("Crossfade needs a touching audio clip");
        auto media=p.media.find(c.mediaId);
        if(media==p.media.end() || !media->second)return fail("Missing audio source");
        const auto& m=*media->second;
        const double available=double(m.interleaved.size()/std::max(1,m.channels))*p.bpm/(60.*std::max(1,m.sampleRate));
        length=std::min(length,in?std::min(c.startQ,c.offsetQ):available-c.offsetQ-c.lengthQ);
        if(length<1.e-7)return fail("No source audio beyond this edge");
        pairs[{r,j}]=peer;
    }
    for(auto key:clipSelection) {
        auto [r,j]=key;
        auto& t=*track(r);
        const auto& old=t.clips[j];
        if(old.mediaId.empty())continue;
        auto& c=fadeDraft[key]=old;
        if(value>=0) {
            (in?c.fadeInQ:c.fadeOutQ)=length;
            (in?c.powerIn:c.powerOut)=false;
        } else {
            const int k=pairs.at(key);
            auto& other=fadeDraft[{r,k}]=t.clips[k];
            if(in)trimStart(c,old,c.startQ-length);
            else c.lengthQ+=length;
            if(!t.linkCrossfade(c,other))return fail("This edge already has a crossfade");
        }
    }
    status=std::string(value<0?"Crossfade":in?"Fade in":"Fade out")+"   /   "+
        std::to_string(int(std::round(length*60000/p.bpm)))+" ms"+
        (length+1.e-7<std::abs(value)?"   /   At limit":"")+"   /   Esc cancels";
}
void Studio::finishFade(bool commit) {
    if(commit && !fadeDraft.empty()) {
        checkpoint();
        std::vector<int> changedRows;
        for(auto& [key,c]:fadeDraft) {
            auto [r,j]=key;
            track(r)->clips[j]=std::move(c);
            if(changedRows.empty() || changedRows.back()!=r)changedRows.push_back(r);
        }
        e.publishClipEdges(changedRows);
        status="Fade applied   /   Ctrl+Z to undo";
        targets.clear();
    } else if(!commit)status="Fade cancelled";
    fadeDraft.clear();drag={};changed=copyDrag=false;
}

// Delete acts only on the focused handle. No clip removal can fall through.
void Studio::clearFade() {
    if(e.recording() || !selected() || selected()->id!=fadeClip)return;
    const bool in=fadeFocus==A::FadeIn;
    if(!(in?selected()->linkIn:selected()->linkOut).peer.empty()){
        auto& t=*track(row);auto& c=*selected();
        const double q=in?c.fadeInQ:c.fadeOutQ;
        if(!(q>0 && q<c.lengthQ))return;
        checkpoint();
        t.unlinkFade(c,in);
        if(in)trimStart(c,past.back().tracks[row].clips[clip],c.startQ+q);
        else c.lengthQ-=q;
        c.normalizeFades();t.syncCrossfades();
        e.publishClipEdges({row});targets.clear();status="Crossfade removed at the cut";return;
    }
    if(!(in?selected()->fadeInQ:selected()->fadeOutQ))return;
    checkpoint();
    std::vector<int> rows;
    for(auto [r,j]:clipSelection){
        auto& c=track(r)->clips[j];
        if(!(in?c.linkIn:c.linkOut).peer.empty())continue;
        (in?c.fadeInQ:c.fadeOutQ)=0;
        (in?c.bendIn:c.bendOut)=0;
        (in?c.powerIn:c.powerOut)=false;
        rows.push_back(r);
    }
    e.publishClipEdges(rows);targets.clear();status="Fade removed";
}
void Studio::fadeRange() {
    if(e.recording())return;
    if(!timeSelection.active()) {run(A::Crossfade);return;}
    auto [a,b,r,other,menu,x,y]=timeSelection;
    if(r!=other || unsigned(r)>=p.tracks.size()){status="Select a range on one audio track";return;}
    auto& t=*track(r);
    std::vector<int> clips;
    for(int i=0;i<int(t.clips.size());++i) {
        const auto& c=t.clips[i];
        if(!c.mediaId.empty() && c.startQ<b-1.e-8 && c.startQ+c.lengthQ>a+1.e-8)clips.push_back(i);
    }
    if(clips.size()==2) {
        int l=clips[0],h=clips[1];
        if(t.clips[l].startQ>t.clips[h].startQ)std::swap(l,h);
        auto left=t.clips[l],right=t.clips[h];
        const double cut=right.startQ;
        if(std::abs(left.startQ+left.lengthQ-cut)>1e-7 || a>=cut || b<=cut ||
           !p.media.contains(left.mediaId) || !p.media.at(left.mediaId) ||
           !p.media.contains(right.mediaId) || !p.media.at(right.mediaId)) {
            status="Select one touching audio cut";return;
        }
        const auto& m=*p.media.at(left.mediaId);
        const double available=double(m.interleaved.size()/std::max(1,m.channels))*p.bpm/(60.*std::max(1,m.sampleRate));
        const double start=std::max({a,cut-right.offsetQ,left.startQ+std::max(.00001,left.fadeInQ)});
        const double end=std::min({b,left.startQ+available-left.offsetQ,right.startQ+right.lengthQ-std::max(.00001,right.fadeOutQ)});
        if(end<=start+1e-7 || start>cut || end<cut){status="No source audio beyond the cut";return;}
        left.lengthQ=end-left.startQ;
        trimStart(right,t.clips[h],start);
        if(!t.linkCrossfade(left,right)){status="Cannot crossfade this range";return;}
        checkpoint();
        t.clips[l]=std::move(left);t.clips[h]=std::move(right);
        select(r,l);clipSelection.emplace(r,h);e.publishClipEdges({r});targets.clear();
        status="Crossfade applied";return;
    }
    if(clips.size()!=1){status="Select an audio edge or one cut";return;}
    const int j=clips.front();const auto& c=t.clips[j];
    const bool in=a<=c.startQ+1e-8,out=b>=c.startQ+c.lengthQ-1e-8;
    if(in==out){status="Include just the start or end of the clip";return;}
    const double length=in?b-c.startQ:c.startQ+c.lengthQ-a;
    select(r,j);original=c;
    fadeFocus=drag.action=in?A::FadeIn:A::FadeOut;fadeClip=c.id;
    const float dx=float((length-(in?c.fadeInQ:c.fadeOutQ))*(in?1:-1)*timeline.w/span);
    previewFade(dx);finishFade(true);
}
