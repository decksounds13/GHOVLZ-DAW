    // The preview covers only the table area. The current oscillator and the
    // piano stay accessible while a new source is staged.
    void samplePanel(Rect r,WaveEdit& u) {
        using Op=SliceOp;
        auto& a=u.sample;
        const bool shortPanel=r.h<510;
        const float h=shortPanel?23:30,pad=shortPanel?5:8,pitch=h+pad;
        const float x=r.x+pad,top=r.y+pad,bottom=r.y+r.h-pad,width=r.w-pad*2;
        auto action=[&](float xx,float yy,float ww,const S& label,Op cmd,const S& hint,
                        Color color=grey,bool on=false) {
            wtBtn({xx,yy,ww-3,h},label,WT::SliceTool,hint,int(cmd),on,color);
        };
        auto slider=[&](float xx,float yy,float ww,const S& label,Op cmd,const S& hint,float value,Color color) {
            Rect bar{xx,yy,ww-3,h};
            box(bar,hover(bar)?edge:plate,4);
            box({xx,yy,bar.w*std::clamp(value,0.f,1.f),h},color.withAlpha(64),3);
            center(bar,label,shortPanel?12:14,white);
            wtHit(bar,WT::SliceTool,int(cmd),hint);
        };
        box(r,coal,4);
        wtHit(r,WT::SliceTool,int(Op::None),"Staged preview. The playing patch changes only when you apply the table.");
        action(x,top,101,"Open WAV",Op::Open,"Choose a WAV file to slice",mint);
        action(x+width-69,top,72,"Close",Op::Close,"Return to the instrument without applying");
        if(a.source.empty()) {
            center({x+105,top,width-180,h},"SAMPLE   /   OSC "+std::to_string(u.osc+1),14,sky);
            Rect area{x,top+pitch,width,bottom-top-pitch};
            wtGrid(area,12,4);
            center({x,r.y+r.h*.5f-49,width,32},"Drop a WAV here to choose a section",18,white);
            center({x,r.y+r.h*.5f-13,width,26},"Drag the edges to trim. Preview the source and scan through the new table.",14,grey,false);
            center({x,r.y+r.h*.5f+26,width,25},a.error,13,rose);
            wtHit(area,WT::SliceTool,int(Op::Open),"Open WAV");
            return;
        }
        const int view=a.viewEnd-a.viewStart;
        const auto ms=[&](int samples){return decimal(1000.f*samples/a.rate,2)+" ms";};
        float progress=s.e.previewProgress();
        if(progress<0) a.playing=Op::None;
        const bool listening=a.playing==Op::Listen,playing=a.playing==Op::Source;
        center({x+104,top,width-369,h},a.name,14,white);
        center({x+width-264,top,187,h},decimal(a.rate*.001f,1)+" kHz    /    "+ms(a.last-a.first),13,sky);
        const float sourceY=top+pitch,half=std::floor((bottom-sourceY-5*pitch)*.59f);
        Rect src{x,sourceY,width,half};
        wtGrid(src,12,4);
        const auto sampleX=[&](int sample){return x+width*std::clamp((sample-a.viewStart)/float(view),0.f,1.f);};
        float start=sampleX(a.first),endX=sampleX(a.last);
        box({start,sourceY,endX-start,half},sky.withAlpha(24));
        a.histogram(int(width));
        const float dx=width/a.bins.size();
        float contour=0;
        const float cy=sourceY+half*.5f;
        for(int i=0;i<int(a.bins.size());++i) {
            const auto& p=a.bins[i];
            const float xx=x+dx*(i+.5f);
            const bool selected=xx>=start && xx<=endX;
            const float height=half*.46f;
            box({xx-dx*.5f,cy-height*p.hi,dx,std::max(1.f,height*(p.hi-p.lo))},
                    selected?sky.withAlpha(190):grey.withAlpha(75));
            // A smoothed RMS guide leaves short transients visible in blue.
            const float next=std::lerp(contour,p.rms,p.rms>contour?.48f:.12f);
            if(i) c.line(xx-dx,cy-height*contour,xx,cy-height*next,gold.withAlpha(200),1.2f);
            contour=next;
        }
        if(!a.dirty && !a.starts.empty()) {
            const int n=int(a.starts.size()),idx=int(std::round(a.cursor*(n-1)/255.f));
            for(int k=0;k<n;k+=std::max(1,(n+63)/64)) {
                const float xx=sampleX(a.starts[k]);
                box({xx,sourceY+half-9,1,9},iris);
            }
            const float x0=sampleX(a.starts[idx]),x1=sampleX(a.starts[idx]+a.window);
            if(a.mode!=SliceMode::Single && x1>x0)
                box({x0,sourceY,std::max(1.f,x1-x0),half},iris.withAlpha(48));
        }
        if(a.first>=a.viewStart && a.first<=a.viewEnd) {
            box({start,sourceY,2,half},mint);
            box({start,sourceY,8,10},mint,2);
        }
        if(a.last>=a.viewStart && a.last<=a.viewEnd) {
            box({endX-2,sourceY,2,half},mint);
            box({endX-8,sourceY,8,10},mint,2);
        }
        if(playing) {
            const int point=a.first+int(progress*std::min(4.*a.rate,double(a.last-a.first)));
            box({sampleX(point)-1,sourceY,2,half},white);
        }
        wtHit(src,WT::SliceTool,int(Op::Selection),"Drag the nearest edge. Shift-drag moves the range. Wheel zooms. Right-click resets.");
        float yy=sourceY+half+pad;
        const float trimW=width*.285f;
        const auto fraction=[&](int point){return (point-a.viewStart)/float(view);};
        slider(x,yy,trimW,"Start    "+ms(a.first),Op::Start,"Drag or wheel by one sample. Shift-wheel by 64.",fraction(a.first),sky);
        slider(x+trimW,yy,trimW,"End    "+ms(a.last),Op::End,"Drag or wheel by one sample. Shift-wheel by 64.",fraction(a.last),sky);
        const float zoomW=(width-2*trimW)/3;
        action(x+trimW*2,yy,zoomW,"Zoom in",Op::Zoom,"Fill the view with the selection");
        action(x+trimW*2+zoomW,yy,zoomW,"Zoom out",Op::ResetZoom,"Show the entire source");
        action(x+trimW*2+zoomW*2,yy,zoomW,"Select all",Op::Whole,"Reset the selection to the whole recording");
        yy+=pitch;
        const float cell=width/7;
        action(x,yy,cell,"Pitch",Op::Pitch,"Follow stable cycles in a monophonic source",mint,a.mode==SliceMode::Pitch);
        action(x+cell,yy,cell,"Fixed",Op::Fixed,"Use complete non-overlapping windows",mint,a.mode==SliceMode::Fixed);
        action(x+cell*2,yy,cell,"Sliding",Op::Sliding,"Slide a window through the selection. Useful for noisy sources.",mint,a.mode==SliceMode::Sliding);
        action(x+cell*3,yy,cell,"Single",Op::Single,"Replace only the selected key with the whole slice",mint,a.mode==SliceMode::Single);
        action(x+cell*4,yy,cell,"Align",Op::Align,"Align at the steepest rising zero crossing",iris,a.align);
        action(x+cell*5,yy,cell,"Fix seam",Op::Seam,"Smooth the ends of each cycle",iris,a.seam);
        action(x+cell*6,yy,cell,"Normalize",Op::Normalize,"Adjust peak level independently per key",iris,a.normalize);
        yy+=pitch;
        if(a.mode==SliceMode::Sliding || a.mode==SliceMode::Fixed) {
            const int length=std::min(a.window,a.limit());
            slider(x,yy,width*.49f,"Window    "+std::to_string(length)+" samples    /    "+decimal(float(a.rate)/length,1)+" Hz",
                Op::Window,"Drag for a coarse period. Wheel by one sample, Shift-wheel by 64.",
                a.limit()>2?std::log(length*.5f)/std::log(a.limit()*.5f):1.f,iris);
        } else center({x,yy,width*.49f,h},a.mode==SliceMode::Single?"Replace frame "+std::to_string(u.frame+1):"Window follows local pitch",13,grey);
        if(a.mode!=SliceMode::Single)
            slider(x+width*.49f,yy,width*.51f,"Key limit    "+std::to_string(a.count),Op::Count,
                "Max keys spaced across this selection. Wheel by one, Shift-wheel by 16.",(a.count-1)/255.f,iris);
        else center({x+width*.49f,yy,width*.51f,h},"1 cycle   /   2048 samples",13,iris);
        yy+=pitch;
        Rect bank{x,yy,width,bottom-2*pitch-yy};
        wtGrid(bank,8,2);
        if(a.dirty || a.candidate.keys.empty()) {
            center(bank,a.dirty?"Release to refresh the preview":a.error,14,a.dirty?grey:rose);
        } else {
            const int n=int(a.candidate.keys.size());
            const int visible=std::min(n,std::clamp(int(width/107),5,12));
            const int active=listening?int(progress*255):a.cursor;
            const int focus=int(std::round(active*(visible-1)/255.f));
            for(int i=0;i<visible;++i) {
                const float step=width/visible;
                const int key=i==focus?active:int(255.f*i/std::max(1,visible-1));
                auto samples=sampleWaveFrame(a.candidate,key);
                Rect cellRect{x+i*step+1,yy,step-2,bank.h};
                plot(cellRect,i==focus?mint:sky.withAlpha(142),[&](float t){return samples[int(2047*t)];});
                if(i==focus) c.strokeRect(cellRect,mint,1);
            }
            box({x+(width-2)*active/255.f,yy+bank.h-7,2,7},gold);
            wtHit(bank,WT::SliceTool,int(Op::Scan),"Drag to inspect a frame and choose the starting position");
        }
        yy=bottom-h-pitch;
        if(!a.error.empty() && !a.candidate.keys.empty()) center({x,yy,width,h},a.error,13,rose);
        else {
            center({x,yy,width*.49f,h},"Blue   /   source      Gold   /   RMS",13,grey,false);
            center({x+width*.49f,yy,width*.51f,h},std::to_string(a.candidate.keys.size())+" keys    /    OSC "+std::to_string(u.osc+1)+
                "    /    Frame "+std::to_string(a.mode==SliceMode::Single?u.frame+1:a.cursor+1),13,mint);
        }
        yy=bottom-h;
        const float quarter=width*.25f;
        action(x,yy,quarter,playing?"Stop":"Hear source",Op::Source,"Preview up to four seconds of the selected audio",gold,playing);
        action(x+quarter,yy,quarter,listening?"Stop":"Hear table",Op::Listen,"Monitor a dry A2 sweep of the staged table",sky,listening);
        action(x+quarter*2,yy,quarter,"Fit ADSR",Op::Fit,"Estimate the envelope from this selection",iris);
        action(x+quarter*3,yy,quarter,a.mode==SliceMode::Single?"Apply frame":"Apply table",Op::Commit,
            "Commit the preview in one undo step",mint,!a.dirty && !a.candidate.keys.empty());
    }
