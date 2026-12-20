    // The header and quiet space select the channel. Only explicit controls write
    // to the existing mixer. No implicit arm, insert, route or gain changes.
    void deviceStrip(Rect r,int i,Color col) {
        auto& t=*s.track(i);
        const bool selected=i==s.row,mini=r.h<90;
        const bool solo=t.type==TrackType::Audio || t.type==TrackType::Midi || t.type==TrackType::Group;
        const auto levels=e.stripMeter(t.id);
        const auto gain=e.stripValue(t,false),pan=e.stripValue(t,true);
        const float pos=std::clamp((gain+60)/66,0.f,1.f);
        const auto gainColor=levels.gainOwner?lilac:col;
        const auto panColor=levels.panOwner?lilac:low;
        const auto panLabel=std::abs(pan)<.005f?S("C"):num(std::abs(pan)*100)+(pan<0?"L":"R");
        box(r,selected?raised:desk,4);
        if(selected) box(r,col.withAlpha(15),4);
        zone(r,A::Track,i,-1,-1,"Select or drop on "+t.name);
        const float x=r.x,y=r.y,b=y+r.h,right=x+r.w;
        const S panHelp="Pan   /   Drag to adjust   /   Double-click to center";
        const S volumeHelp="Gain   /   Drag to adjust   /   Shift for fine gain   /   Double-click for unity";
        auto panControl=[&](Rect bounds){
            if(t.type==TrackType::Return) {center("RTN",bounds,11.5f,muted);return;}
            if(bounds.contains(s.mx,s.my)) box(bounds,edge,3);
            if(bounds.h>=46) {
                const float radius=std::min(18.f,(bounds.h-22)*.5f);
                dial(bounds.x+bounds.w/2,bounds.y+bounds.h/2-9,radius,(1+pan)*.5f,col);
                center(panLabel,{bounds.x,bounds.y+bounds.h/2+radius-7,bounds.w,16},12,panColor);
            } else center(panLabel,bounds,12,panColor);
            zone(bounds,A::Pan,i,-1,-1,panHelp);
        };
        auto buttons=[&](float bx,float by,float width) {
            const float button=solo?(width-3)*.5f:width;
            btn({bx,by,button,22},"M",A::Mute,i,t.mute,coral,"Mute "+t.name,-1,-1,13);
            if(solo) btn({bx+button+3,by,button,22},"S",A::Solo,i,t.solo,gold,"Solo "+t.name,-1,-1,13);
        };
        Rect leds;
        if(mini) {
            const float inner=r.w-23;
            leds={right-15,y+5,11,r.h-10};
            const Rect slider{x+4,y+4,inner,22};
            box(slider,black,3);
            box({slider.x,slider.y,inner*pos,22},gainColor.withAlpha(68),3);
            box({slider.x+std::max(0.f,inner*pos-2),slider.y+1,2,20},gainColor,1);
            center(num(gain,1)+" dB",slider,12,text);
            zone(slider,A::Volume,i,-1,-1,"Drag gain   /   Double-click for unity");
            const float panWidth=std::min(48.f,inner-44);
            panControl({x+4,b-26,panWidth,22});
            buttons(x+6+panWidth,b-26,inner-panWidth-2);
        } else {
            const float fx=x+r.w*.205f;
            const float top=y+12,bottom=b-30,fy=bottom-pos*(bottom-top);
            const float mid=x+r.w*.41f;
            const float barW=std::clamp(r.w*.125f,12.f,19.f);
            leds={mid,y+6,barW,r.h-31};
            for(int db:{0,-12,-24,-36,-48,-60})
                box({fx-12,bottom-(bottom-top)*(60+db)/66,24,1},db==0?gold:edge);
            box({fx-3,top,6,bottom-top},black,3);
            box({fx-2,fy,4,bottom-fy},gainColor.withAlpha(150),2);
            box({fx-14,fy-6,28,17},black.withAlpha(166),3);
            box({fx-14,fy-8,28,16},rgb(0x656975),3);
            c.glass({fx-14,fy-8,28,16},3,.82f);
            box({fx-13,fy-1,26,2},black);box({fx-10,fy,20,1},gainColor);
            zone({x+2,y+2,mid-x-4,r.h-26},A::Fader,i,-1,-1,volumeHelp);
            const float px=mid+barW+3;
            panControl({px,y+4,right-px-3,r.h-32});
            const float split=std::clamp(r.w*.54f,44.f,r.w-47);
            const Rect value{x+2,b-26,split-2,22};
            center(num(gain,1)+(r.w>=120?" dB":""),value,12.5f,gainColor);
            zone(value,A::Volume,i,-1,-1,"Drag gain   /   Double-click for unity");
            buttons(x+split+1,b-26,r.w-split-5);
        }
        meter(leds,t);
        const auto peak=levels.peak>.00001f?num(20*std::log10(levels.peak),1):S("-inf");
        zone(leds,A::ResetStrip,i,-1,-1,"Stereo peak "+peak+" dBFS   /   Click to reset");
    }

    void devices() {
        const int n=int(p.tracks.size());
        const float width=w-side,available=foot-head-83;
        const float mix=s.deviceMixHeight(available);
        const bool paging=width<186+104*(n+1);
        const float usable=width-(paging?252:186);
        const int shown=std::min(n,std::max(1,int(usable/104)-1));
        s.rowsVisible=std::max(1,shown);
        if(s.revealTrack && s.row<n) s.first=std::clamp(s.first,s.row-shown+1,s.row);
        s.first=std::clamp(s.first,0,n-shown);
        s.revealTrack=false;
        const float start=side+9;
        const float stride=std::min(210.f,usable/(shown+1));
        box({side,head,width,44+mix},background);
        for(int j=0;j<=shown;++j) {
            const int i=j==shown?n:j+s.first;
            const float x=start+j*stride;
            const auto tint=i==n?gold:color(i);
            const S name=s.renaming && i==s.row?s.renameText+"|":s.track(i)->name;
            btn({x,head+7,stride-5,30},name,A::Track,i,i==s.row,tint,
                "Select or drop on "+s.track(i)->name,-1,-1,c.textWidth(name,14,true)>stride-12?12.f:14.f);
            if(s.row!=i) box({x+5,head+35,stride-15,2},tint.withAlpha(157),1);
            if(mix)deviceStrip({x,head+39,stride-5,mix-3},i,tint);
        }
        if(n>shown) {
            btn({w-240,head+7,27,30},"<",A::TrackScroll,-1,false,gold,"Previous channel");
            btn({w-209,head+7,27,30},">",A::TrackScroll,1,false,gold,"Next channel");
        }
        if(available>=388)
            btn({w-176,head+7,68,30},mix?"Hide mix":"Show mix",A::DeviceMixer,mix>0,mix>0,mint,
                mix?"Collapse channel controls":"Show channel controls",-1,-1,13);
        btn({w-102,head+7,94,30},"Remove track",A::RemoveTrack,-1,false,coral,
            "Remove selected track   /   Ctrl+Z to restore",-1,-1,13);
        rack(side,head+44+mix,true);
    }
