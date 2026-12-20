    void takeLanes(const Track& track,float x,float y,float width,float height,float strip) {
        const int count=int(track.takes.size());
        const float labels=x-side;
        s.takeArea={side,y,x+width-side,height};
        const int first=s.takeFirst;
        const bool paged=count>s.takeVisible;
        const bool canStore=s.selected()!=nullptr;
        box({side,y,labels-1,strip-1},rgb(0x232831));
        box({x,y,width,strip-1},rgb(0x1a1e24));
        const float bh=std::min(23.f,strip-4),by=y+(strip-bh)*.5f;
        if(canStore)
            btn({side+8,by,60,bh},"+ Take",A::TakeStore,s.row,false,mint,
                "Keep the selected clip as a take at its current position",-1,-1,12);
        else label("TAKES",side+11,by+3,12,mint,true);
        if(paged) {
            btn({side+73,by,22,bh},"<",A::TakePage,-1,false,mint,"Newer takes",-1,-1,12);
            center(num(count-first-s.takeVisible+1)+"-"+num(count-first),{side+96,by,labels-127,bh},11,low);
            btn({x-30,by,22,bh},">",A::TakePage,1,false,mint,"Older takes",-1,-1,12);
        } else label(num(count)+(count==1?" lane":" lanes"),side+82,by+3,12,low);
        S info="Drag to comp     /     Shift skips grid     /     Hold Listen to compare";
        if(!count) info=track.takeLanesEnabled?"Record a pass or select an existing clip and click + Take":
            "Direct recording   /   Right-click the track and enable Record New Takes to capture passes";
        if(s.drag.action==A::TakeSwipe) info="Take "+num(s.drag.index+1)+"     /     "+
            position(s.swipeStart,p)+"  -  "+position(s.swipeEnd,p)+"     /     Esc cancels";
        if(s.drag.action==A::TakeListen) info="Listening to Take "+num(s.drag.index+1)+"     /     Release to return to the comp";
        label(info,x+10,by+(bh-14)*.5f,12,s.drag.action==A::TakeSwipe?gold:low,false,width-20);
        if(count==0) return;
        float nextY=y+strip;
        auto at=[&](double q) {return x+float((q-s.left)/s.span)*width;};
        for(int a=0;a<s.takeVisible;++a) {
            const int j=count-1-first-a;
            const auto& source=track.takes[j];
            const bool listen=s.drag.action==A::TakeListen && s.drag.index==j;
            const bool swipe=s.drag.action==A::TakeSwipe && s.drag.index==j;
            const float lane=s.detailSizes[a].height;
            const float top=nextY;nextY+=lane;
            zone({side,top,x+width-side,lane-1},A::TakeMenu,s.row,j,-1,"Right-click to delete this take");
            const float size=std::min(24.f,lane-6),mid=top+(lane-size)*.5f;
            const bool used=std::any_of(track.clips.begin(),track.clips.end(),[&](auto& clip){return clip.takeId==source.id;});
            box({side,top,labels-1,lane-1},rgb(0x1e2229));
            box({side,top,3,lane-1},used?mint:edge);
            label(source.name,side+10,top+(lane-16)*.5f,13,used?mint:low,true,labels-114);
            btn({x-100,mid,48,size},"Listen",A::TakeListen,s.row,listen,gold,
                "Hold to hear this take through the channel and its effects",j,-1,12);
            btn({x-48,mid,39,size},"Use",A::TakeUse,s.row,false,mint,
                "Use this pass for its whole length   /   Ctrl+Z to undo",j,-1,12);
            box({x,top+lane-1,width,1},edge);
            const float l=at(source.startQ),r=at(source.startQ+source.lengthQ);
            const float l0=std::max(x,l),r0=std::min(x+width,r);
            if(r0<=l0) {
                label(r<=x?"<  Earlier":"Later  >",r<=x?x+10:x+width-72,mid+4,12,low);
                continue;
            }
            const Rect hit{l0,top,r0-l0,lane-1};
            const bool hot=hit.contains(s.mx,s.my);
            zone(hit,A::TakeSwipe,s.row,j,-1,"Drag to promote a phrase   /   Shift skips snap   /   Esc cancels");
            const float grab=std::min(8.f,hit.w*.28f);
            if(grab>=1)for(bool start:{true,false}) {
                if(start?l<x:r>x+width)continue;
                Rect handle{start?l:r-grab,top,grab,lane-1};
                zone(handle,A::TakeTrim,s.row,j,start?1:-1,"Trim source lane   /   Shift for free timing   /   Comp unchanged");
            }
            c.clip(hit);
            box({l,top+2,r-l,lane-5},rgb(0x232932).withAlpha(195),2);
            if(hot || listen) box(hit,(listen?gold:mint).withAlpha(26));
            const auto grid=s.arrangeGrid();
            grid.ticks(std::max(s.left,source.startQ),std::min(s.left+s.span,source.startQ+source.lengthQ),
                [&](double q,ArrangeGrid::Rank rank){
                    box({std::round(at(q)),top+3,1,lane-7},whiteGlass((grid.enabled?12:7)+int(rank)*7));
                });
            const Rect wave{l,top+6,r-l,lane-12};
            waveform(source,wave,listen?gold:hot?text:low.withAlpha(160));
            for(const auto& clip:track.clips) if(clip.takeId==source.id) {
                const float from=at(clip.startQ),to=at(clip.startQ+clip.lengthQ);
                if(from>=r0 || to<=l0) continue;
                const float end=std::min(r0,to),start=std::max(l0,from);
                c.resetClip();c.clip({start,top,end-start,lane-1});
                box({from,top+2,to-from,lane-5},mint.withAlpha(48));
                waveform(source,wave,listen?gold:mint,start,end);
                c.resetClip();c.clip(hit);
                box({from,top+2,to-from,2},mint);
                box({from,top+2,1,lane-5},mint.withAlpha(122));
                box({to-1,top+2,1,lane-5},mint.withAlpha(122));
            }
            if(swipe && s.swipeEnd>s.swipeStart) {
                Rect band{at(s.swipeStart),top+1,at(s.swipeEnd)-at(s.swipeStart),lane-3};
                box(band,gold.withAlpha(55));c.strokeRect(band,gold,1.5f);
            }
            c.resetClip();
        }
    }
