    // Keep the ruler and its switches in the same vertical space with a
    // wide library, short track headers or the piano roll docked below.
    void editTools(float labels,bool scroll) {
        const auto* target=s.track(s.row);
        const bool group=target && target->type==TrackType::Group && s.trackSelection.size()<=1;
        const bool linked=target && !target->editLink.empty() &&
            std::all_of(s.trackSelection.begin(),s.trackSelection.end(),[&](const S& id){
                const auto* t=p.findTrack(id);
                return t && t->editLink==target->editLink;
            });
        const float unit=(labels-21)/4;
        const float x=side+6,y=head+36;
        if(group) {
            btn({x,y,unit*2+3,19},"Ungroup",A::UngroupTracks,s.row,false,mint,
                "Release children to this group's output   /   Ctrl+Shift+G",-1,-1,12);
        } else {
            btn({x,y,unit+4,19},"Group",A::GroupTracks,s.row,false,mint,
                "Route selected tracks through a new group   /   Ctrl+G",-1,-1,12);
            btn({x+unit+7,y,unit-1,19},linked?"Unlink":"Link",linked?A::UnlinkTracks:A::LinkTracks,-1,
                linked,lilac,linked?"Unlink selected tracks":
                "Ctrl-click track headers to link matching edits",-1,-1,11);
        }
        const float start=x+unit*2+10;
        const float width=(x+labels-12-start-3)*.5f;
        btn({start,y,width,19},width>=54?"Punch In":"P.In",A::PunchIn,-1,p.punchIn,coral,
            "Punch in at the left ruler marker",-1,-1,11);
        btn({start+width+3,y,width,19},width>=60?"Punch Out":"P.Out",A::PunchOut,-1,p.punchOut,coral,
            "Punch out at the right ruler marker",-1,-1,11);
        const float available=labels-(scroll?68:12),autoWidth=available*.55f;
        btn({x,y+22,autoWidth-2,19},autoWidth>94?"Automation":"Auto",A::ToggleAutomation,-1,s.automationOpen,
            rgb(0x67ddf7),"Track, device and clip envelopes   /   A",-1,-1,12);
        btn({x+autoWidth+1,y+22,available-autoWidth-1,19},available<130?"X-f":"X-fade",A::Crossfade,-1,
            s.clipSelection.size()==2 && s.clipSelection.begin()->first==s.clipSelection.rbegin()->first,
            gold,"Crossfade overlapping clips   /   Ctrl+Alt+F",-1,-1,12);
        if(scroll) {
            btn({x+available+3,y+22,25,19},"-",A::TrackScroll,-1,false,gold,"Previous track",-1,-1,12);
            btn({x+available+31,y+22,25,19},"+",A::TrackScroll,1,false,gold,"Next track",-1,-1,12);
        }
    }

    void groupOverview(int r,Rect area) {
        const auto& bus=*s.track(r);
        const auto tint=color(r);
        box(area,tint.withAlpha(17));
        std::vector<int> layers;
        for(int index=0;index<int(p.tracks.size());++index) {
            const auto* child=s.track(index);
            if(child->type!=TrackType::Audio && child->type!=TrackType::Midi) continue;
            for(int depth=0;depth<16 && child && !child->output.empty() && child->output!="master";++depth) {
                if(child->output==bus.id) {layers.push_back(index);break;}
                child=p.findTrack(child->output);
            }
        }
        if(layers.empty()) {
            label("No channels   /   Choose this group from a channel output",area.x+12,area.y+area.h*.5f-9,13,muted);
            return;
        }
        // Draw the child clips using their real colors and positions.
        const float bar=std::min(13.f,(area.h-10)/layers.size());
        float top=area.y+(area.h-bar*layers.size())*.5f;
        for(int index:layers) {
            const auto& child=*s.track(index);
            for(auto& clip:child.clips) {
                const float x=area.x+float((clip.startQ-s.left)/s.span)*area.w;
                const float width=float(clip.lengthQ/s.span)*area.w;
                if(x+width<=area.x || x>=area.x+area.w) continue;
                box({x,top,std::max(1.f,width-1),std::max(.8f,bar-2)},color(index).withAlpha(child.mute?56:177),1);
            }
            top+=bar;
        }
    }

    void punchGuides(float top,float bottom) {
        if(s.drag.action==A::Seek || !(p.punchIn || p.punchOut)) return;
        auto guide=[&](bool in,double q) {
            const float x=s.timeline.x+float((q-s.left)/s.span)*s.timeline.w;
            if(x<s.timeline.x || x>s.timeline.x+s.timeline.w) return;
            for(float y=top;y<bottom-4;y+=8) box({x,y,1,4},coral.withAlpha(171));
            const float flagWidth=in?26:34;
            float flagX=in?x:x-flagWidth;
            if(flagX<s.timeline.x || flagX+flagWidth>s.timeline.x+s.timeline.w) flagX=in?x-flagWidth:x;
            box({x,top-43,2,43},coral);
            const bool narrow=(p.loopEnd-p.loopStart)/s.span*s.timeline.w<66 && p.punchIn && p.punchOut;
            Rect flag{flagX,top-43+(narrow&&!in?17.f:0.f),flagWidth,16};
            if(!e.recording())zone(flag,A::PunchFlag,in?0:1,-1,-1,"Drag punch marker   /   Shift ignores the grid");
            box(flag,coral,2);
            center(in?"IN":"OUT",flag,10,black,true);
        };
        if(p.punchIn) guide(true,s.drag.action==A::PunchFlag?s.swipeStart:p.loopStart);
        if(p.punchOut) guide(false,s.drag.action==A::PunchFlag?s.swipeEnd:p.loopEnd);
    }
