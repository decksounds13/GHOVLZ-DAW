    void midiDragOverlay() {
        if(s.canSaveDraggedMidi()) {
            const auto b=s.library;
            box(b,black.withAlpha(205));
            box({b.x+6,b.y+6,b.w-12,b.h-12},mint.withAlpha(22),6);
            center("Save MIDI clip",{b.x,b.y+b.h*.5f-25,b.w,26},17,mint);
            center("Keep original in place",{b.x,b.y+b.h*.5f+4,b.w,25},13,low);
            return;
        }
        const auto& d=s.midiTransfer;
        if(!d.active || s.view!=View::Arrangement) return;
        const auto r=s.timeline;
        const auto site=s.midiSite(s.mx,s.my,d.length,d.wave);
        const bool valid=site.valid(),create=valid && site.track<0;
        const auto accent=valid?mint:coral;
        const float y=r.y-37;
        box({side+4,y,w-side-13,34},desk,4);
        box({side+4,y,w-side-13,34},mint.withAlpha(create?42:14),4);
        center(d.wave?"+ New audio track":"+ New MIDI track",{side+4,y,r.x-side-6,34},14,mint);
        center(d.wave?"Drop here for a new track   /   Drop on an audio lane below":"Drop here for new tracks   /   Drop on a MIDI lane below",{r.x,y,r.w,34},14,create?text:low);
        for(const auto& lane:s.targets) {
            if(lane.action!=A::Lane) continue;
            auto* t=s.track(lane.row);
            if(!t || (d.wave?t->type!=TrackType::Audio:!Studio::noteLane(*t))) continue;
            box({lane.box.x-5,lane.box.y+2,4,lane.box.h-4},mint,2);
        }
        if(site.bounds.w>0) {
            const auto bounds=site.bounds;
            box(bounds,accent.withAlpha(15),3);
            const float x0=r.x+float((site.at-s.left)*r.w/s.span);
            const float x1=x0+float(std::max(3.,d.length*r.w/s.span));
            const float a=std::max(r.x,x0),b=std::min(r.x+r.w,x1);
            if(b>a) {
                const float top=bounds.y+3,high=bounds.h-6;
                box({a,top,b-a,high},accent.withAlpha(76),3);
                box({a,top,b-a,2},accent);box({a,top+high-2,b-a,2},accent);
                box({a,top,2,high},accent);box({b-2,top,2,high},accent);
                if(valid && high>42 && b-a>40) {
                    label(create?"+ "+d.name:d.name,a+7,top+3,14,text,true,b-a-13);
                    const auto& notes=d.file.parts.empty()?s.sound.midi.notes:d.file.parts.front().notes;
                    const auto count=d.wave?0:std::min<size_t>(notes.size(),1500);
                    int lo=127,hi=0;
                    for(size_t i=0;i<count;++i) {lo=std::min(lo,notes[i].pitch);hi=std::max(hi,notes[i].pitch);}
                    for(size_t i=0;i<count;++i) {
                        const auto& n=notes[i];
                        const float l=x0+float(n.startQ/d.length)*(x1-x0);
                        const float z=l+std::max(2.f,float(n.lengthQ/d.length)*(x1-x0)-1);
                        const float pitch=(hi-n.pitch)/float(std::max(1,hi-lo));
                        box({std::max(a,l),top+23+pitch*(high-31),std::min(b,z)-std::max(a,l),3},mint,1);
                    }
                }
            }
        }
        const int extra=int(d.file.parts.size())-1;
        const S more=extra>0?"   /   +"+num(extra)+" more tracks":"";
        const S destination=create?(d.wave?"New audio track":"New MIDI track"):valid?s.track(site.track)->name:S{};
        const S hint=valid?position(site.at,p)+"   /   "+destination+more:site.reason;
        const float width=std::min(w-side-16,std::max(258.f,c.textWidth(hint,14,true)+30));
        const float l=std::clamp(s.mx+14,side+6,w-width-8),t=std::min(s.my+22,foot-37);
        box({l,t,width,32},black,5);box({l,t+4,3,24},accent,1);
        label(hint,l+12,t+7,14,accent,true,width-22);
        box({0,foot,w,28},background);
        label(S(d.wave?"Insert WAV":"Insert MIDI")+"   /   Scroll for tracks   /   Shift + wheel to pan   /   Ctrl + wheel to zoom   /   Esc cancels",14,foot+5,14,low,true,w-20);
    }
