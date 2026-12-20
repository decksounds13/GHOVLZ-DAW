    void vocalPanel(){
        auto& v=s.voice;
        auto* clip=s.selected();auto* layer=s.voiceNotes();
        const float x=side+12,y=deck+9,right=w-12;
        const bool shortPanel=w-side<905;
        auto pitchText=[&](int m){
            static constexpr const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
            return S(names[(m+120)%12])+num(m/12-1);
        };
        box({side,deck,w-side,foot-deck},desk);
        box({side,deck,w-side,1},edge);
        label("PITCH",x,y+5,15,gold,true);
        if(!layer){
            const bool pending=v.job.valid()&&clip->id==v.clipId;
            label(pending?"Finding the vocal line...":"Select a clip to tune",x+78,y+5,14,low);
            if(!pending)btn({x+10,y+54,168,31},"Analyze selected clip",A::VocalOpen,1,false,mint,"Analyze an isolated vocal");
            btn({right-30,y,30,26},"-",A::Panel,3,false,low,"Close");
            return;
        }
        s.voicePan(0);
        const int total=int(layer->notes.size());
        const bool has=v.index>=0&&v.index<total;
        const bool moving=s.drag.action==A::VocalNoteDrag;
        const auto* active=has?&layer->notes[v.index]:nullptr;
        const float amount=moving?v.preview:has?active->cents:0;
        const auto delta=[&](float n){return S(n>0?"+":"")+num(n,0)+" ct";};
        auto cmd=[&](float l,float size,S title,A key,int k,S tip,bool on=false){
            btn({l,y,size,26},title,key,k,on,gold,tip,-1,-1,13);
        };
        if(w-side>=920)label(clip->name,x+66,y+5,14,text,true,w-side-808);
        float at=right-628;
        if(has){
            if(w-side>=815)label(pitchText(int(std::round(active->center+amount*.01)))+"   "+delta(amount),std::max(x+58,at-101),y+5,13,mint,true,94);
            cmd(at,33,"-1",A::VocalPitchStep,-1,"Lower one cent");at+=37;
            cmd(at,33,"+1",A::VocalPitchStep,1,"Raise one cent");at+=37;
            cmd(at,65,"Center",A::VocalCenter,0,"Snap the note center to the closest semitone");at+=69;
            cmd(at,104,"Steady "+num(active->steady*100,0)+"%",A::VocalSmooth,0,"Tame pitch variation in 25% steps. Click after 100% to restore.");at+=108;
            cmd(at,55,"Reset",A::VocalReset,0,"Restore the selected note");
        }else label("Select a note",at,y+5,14,low);
        cmd(right-311,93,clip->vocalBypass?"Original":"Compare",A::VocalBypass,0,"Toggle original and tuned audio",clip->vocalBypass);
        cmd(right-207,29,"<",A::VocalPan,-1,"Earlier");
        cmd(right-174,29,">",A::VocalPan,1,"Later");
        cmd(right-140,29,"-",A::VocalZoom,-1,"Zoom out");
        cmd(right-107,29,"+",A::VocalZoom,1,"Zoom in");
        cmd(right-74,38,"Fit",A::VocalFit,0,"Fit this clip");
        cmd(right-30,30,"x",A::Panel,3,"Close pitch editor");
        Rect grid{x+44,y+47,right-x-44,foot-y-76};
        v.grid=grid;
        box({x,grid.y-18,right-x,grid.h+18},background,4);
        if(!total){
            center("No stable notes found. Try an isolated vocal take.",grid,15,low);return;
        }
        zone(grid,A::VocalGrid,-1,-1,-1,"Click empty space to move the playhead");
        const double sr=v.media->sampleRate,spq=sr*60./p.bpm;
        const double play=s.voiceStart()+(e.playhead()-clip->startQ)*spq;
        if(e.playing() && !moving && play>=s.voiceStart() && play<s.voiceEnd() && (play<v.left||play>=v.left+v.span)){
            v.left=play-.08*v.span;s.voicePan(0);
        }
        auto px=[&](double sample){return grid.x+float((sample-v.left)*grid.w/v.span);};
        int lo=127,hi=-1;
        for(const auto& n:layer->notes)if(n.end>v.left&&n.first<v.left+v.span){
            lo=std::min(lo,int(std::floor(n.center+std::min(0.f,n.cents*.01f))));
            hi=std::max(hi,int(std::ceil(n.center+std::max(0.f,n.cents*.01f))));
        }
        if(hi<lo){lo=56;hi=64;}
        const int count=std::max(9,hi-lo+5),bottom=std::max(0,(lo+hi-count+1)/2);
        const float dy=grid.h/count;
        if(!moving)v.step=dy;
        auto py=[&](float pitch){return grid.y+grid.h-(pitch-bottom+.5f)*dy;};
        for(int k=0;k<count;k++) {
            int m=bottom+k;
            float cy=py(float(m));
            int pc=m%12;
            const bool dark=pc==1||pc==3||pc==6||pc==8||pc==10;
            box({x,cy-dy*.5f,right-x,dy-.7f},dark?rgb(0x18191c):rgb(0x222326));
            if(dy>=13 || pc==0 || (dy>=7&&pc==7))center(pitchText(m),{x,cy-dy*.5f,42,dy},12,pc==0?gold:low);
        }
        const double startQ=clip->startQ+(v.left-s.voiceStart())/spq;
        const double beat=std::max(1.,4.*std::max(1,p.numerator)/std::max(1,p.denominator));
        double gridQ=spq*grid.w/v.span>64?1.:beat;
        while(gridQ*spq*grid.w/v.span<53)gridQ*=2;
        for(double q=std::ceil(startQ/gridQ)*gridQ;q<startQ+v.span/spq;q+=gridQ) {
            float l=px(s.voiceStart()+(q-clip->startQ)*spq);
            box({l,grid.y,1,grid.h},edge);
            if(l<right-40)label(num(int(q/beat)+1)+"."+num(1+int(std::fmod(q,beat))),l+3,grid.y-17,12,low);
        }
        c.clip(grid);
        for(int j=0;j<total;j++){
            auto& n=layer->notes[j];
            const float a=px(n.first),b=px(n.end);
            if(b<grid.x||a>=right)continue;
            const bool chosen=j==v.index;
            float shift=chosen&&moving?v.preview:n.cents;
            float cy=py(n.center+shift*.01f),hh=std::clamp(.79f*dy,6.f,22.f);
            Rect r{a+1,cy-hh*.5f,std::max(2.f,b-a-2),hh};
            const bool hot=r.contains(s.mx,s.my);
            const bool tuned=std::abs(shift)>.01f || n.steady>0;
            auto tint=chosen?gold:tuned?mint:rgb(0x82a8c2);
            if(hot&&!chosen)tint=text;
            if(tuned)box({r.x,py(n.center)-1,r.w,2},low.withAlpha(125),1);
            box(r,tint.withAlpha(clip->vocalBypass?46:chosen?210:138),std::min(hh*.47f,r.w*.5f));
            auto drawLine=[&](bool original) {
                const int samples=std::max(1,std::min(int(n.line.size()),int(r.w*1.5f)));
                float prevX=0,prevY=0;
                for(int k=0;k<=samples;++k){
                    const float u=float(k)/samples;
                    auto value=vocalPitchAt(n,u);
                    if(!original){
                        value+=shift*.01f+std::clamp(n.center-value,-1.5f,1.5f)*n.steady;
                        if(!moving){
                            const double frame=n.first+u*(n.end-n.first);
                            for(int join:{j,j+1})if(join>0 && join<total){
                                auto& rightNote=layer->notes[join];
                                const auto ms=s.drag.action==A::VocalBlendDrag && v.index==join?v.blendPreview:rightNote.blendMs;
                                auto curve=vocalBlend(layer->notes[join-1],rightNote,int(sr),ms);
                                if(curve.end>curve.first && frame>=curve.first && frame<=curve.end)value=curve.at(frame);
                            }
                        }
                    }
                    const float x0=r.x+u*r.w, y0=py(value);
                    if(k)c.line(prevX,prevY,x0,y0,original?low.withAlpha(170):chosen?black:text,original?1.f:1.45f);
                    prevX=x0;prevY=y0;
                }
            };
            if(tuned)drawLine(true);
            drawLine(false);
            if(chosen||hot)box({r.x+3,cy+hh*.5f,r.w-6,2},tint,1);
            const float l=std::max(grid.x,r.x),t=std::max(grid.y,r.y-2);
            zone({l,t,std::min(right,r.x+r.w)-l,std::min(grid.y+grid.h,r.y+r.h+2)-t},
                 A::VocalNoteDrag,j,-1,-1,pitchText(int(std::round(n.center+shift*.01f)))+
                 "   /   "+delta(shift)+"   /   Drag to tune   /   Shift for fine control");
        }
        // Transition handles are drawn last so short, neighbouring notes remain
        // addressable. Only consecutive voiced notes less than 120 ms apart join.
        const bool blending=s.drag.action==A::VocalBlendDrag;
        for(int j=1;j<total;j++){
            auto& a=layer->notes[j-1];auto& b=layer->notes[j];
            if(b.first-a.end>sr*.120 || px(a.end)>right+36 || px(b.first)<grid.x-36)continue;
            const bool selected=blending && j==v.index;
            const float ms=selected?v.blendPreview:b.blendMs;
            const auto ramp=vocalBlend(a,b,int(sr),ms>0?ms:28);
            if(ramp.end<=ramp.first)continue;
            const float left=px(ramp.first),end=px(ramp.end);
            const float handle=px(.5*(ramp.first+ramp.end));
            const float y0=py(.5f*(ramp.a+ramp.b));
            Rect hit{handle-7,y0-7,14,14};
            const bool hot=hit.contains(s.mx,s.my);
            const auto tint=hot||selected?gold:ms>0?mint:rgb(0x96a4b5);
            if(ms>0 || hot || selected){
                box({left,grid.y,std::max(1.f,end-left),grid.h},tint.withAlpha(selected?36:14));
                for(float dx:{left,end})box({dx,grid.y,1,grid.h},tint.withAlpha(80));
            }
            float lastY=py(ramp.a);
            for(int q=1;q<=24;q++){
                float curY=py(ramp.at(ramp.first+(ramp.end-ramp.first)*q/24.));
                c.line(left+(end-left)*(q-1)/24.f,lastY,left+(end-left)*q/24.f,curY,
                    tint.withAlpha(ms>0||hot?245:137),ms>0?2.15f:1.35f);
                lastY=curY;
            }
            c.fillEllipse(handle,y0,5,5,black);
            c.fillEllipse(handle,y0,3.6f,3.6f,tint);
            if(!ms)c.fillEllipse(handle,y0,1.9f,1.9f,desk);
            if(handle>grid.x+5 && handle<right-5 && y0>=grid.y+5 && y0<grid.y+grid.h-5) {
                zone(hit,A::VocalBlendDrag,j,-1,-1,"Pitch blend   /   Drag left or right for width   /   Double-click to clear");
                if(selected||hot){
                    Rect tip{std::clamp(handle-41,grid.x,right-82),std::max(grid.y,y0-34),82,21};
                    box(tip,black,4);center(ms>0?num(ms,0)+" ms":"Blend",tip,13,tint);
                }
            }
        }
        c.resetClip();
        if(play>=v.left && play<v.left+v.span)glowLine(px(play),grid.y-15,grid.h+15);
        const S guide=shortPanel?"Drag pitch   /   Shift fine   /   Drag dots to blend   /   Right-click split":
            "Shift-drag for cents    /    Double-click to center    /    Drag dots to blend    /    Right-click to split    /    Ctrl + wheel to zoom";
        label(guide,x,foot-23,13,low,false,right-x-144);
        if(has)label(pitchText(int(std::round(active->center+amount*.01)))+"   "+delta(amount),right-121,foot-23,13,clip->vocalBypass?low:mint,true,121);
        else label(num(total)+" notes",right-101,foot-23,13,low);
    }
