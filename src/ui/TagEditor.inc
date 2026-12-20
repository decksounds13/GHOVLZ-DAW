    void tagEditor() {
        auto r=devicePickerShell(754,468,A::TagClose);
        const float x=r.x+20,y=r.y,right=r.x+r.w-20;
        const auto factory=s.deviceSearch.factoryTags(s.tagItem);
        const auto tags=s.deviceSearch.tags(s.tagItem.key);
        label("Device tags",x,y+12,20,text,true);
        label(s.tagItem.name,x+149,y+14,17,mint,true,422);
        label(s.tagItem.format,right-117,y+16,14,low,true,65);
        label("Built-in",x,y+66,14,low,true);
        float tx=x+75;
        for(int i=0;i<int(factory.size());++i) {
            S title="#"+factory[i];
            float width=std::min(158.f,c.textWidth(title,14,true)+18);
            if(tx+width>right) break;
            btn({tx,y+60,width,28},title,A::TagFilter,-1-i,false,mint,"Find "+title,-1,-1,14);
            tx+=width+5;
        }
        box({x,y+100,604,37},gold,5);
        box({x+1,y+101,602,35},black,4);
        label("#",x+10,y+108,17,gold,true);
        if(s.tagQuery.empty()) label("Type a tag, then press Enter",x+28,y+109,15,muted);
        else label(s.tagQuery+"|",x+28,y+108,16,text,false,566);
        btn({right-101,y+100,101,37},"Add tag",A::TagAdd,-1,true,gold);
        const auto suggested=s.tagSuggestions();
        if(!s.tagError.empty()) label(s.tagError,x,y+149,15,coral,false,710);
        else if(suggested.empty()) label("Spaces become hyphens. Use # in a device search to filter by tag.",x,y+149,14,low);
        else {
            for(int i=0;i<int(suggested.size());++i)
                btn({x+i*180.f,y+143,173,29},suggested[i],A::TagComplete,i,false,mint,"Complete "+suggested[i],-1,-1,14);
        }
        box({x,y+184,714,1},edge);
        label("Your tags",x,y+196,16,text,true);
        label(num(tags.size())+" / 16",right-52,y+197,14,muted,true);
        if(tags.empty()) center("Add a tag to group this device with others.",{x,y+269,714,44},16,muted,false);
        for(int i=0;i<int(tags.size());++i) {
            const float px=x+i%4*180.f,py=y+225+i/4*40.f;
            Rect filter{px,py,144,32};
            box({px,py,173,32},filter.contains(s.mx,s.my)?edge:raised,4);
            label("#"+tags[i],px+8,py+7,14,mint,true,132);
            zone(filter,A::TagFilter,i,-1,-1,"Find #"+tags[i]);
            btn({px+144,py+2,27,28},"x",A::TagRemove,i,false,coral,"Remove #"+tags[i]);
        }
        box({x,y+396,714,1},edge);
        label("Click a tag to search. Tab completes the first suggestion.",x,y+419,14,low);
        btn({right-101,y+411,101,34},"Done",A::TagClose,-1,true,mint);
    }
