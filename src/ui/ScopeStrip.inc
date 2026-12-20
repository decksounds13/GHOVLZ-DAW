    static S scopeDb(float v) {
        return v<.00001f?"-inf":num(20*std::log10(v),1);
    }
    static S scopeHz(float hz) {
        return hz>=1000?num(hz/1000,hz>9999?1:2)+"k":num(hz);
    }
    using M=ScopeStrip;
    float meterX=s.mx,meterY=s.my;
    Color scopeRamp(const unsigned* colors,int count,float t) {
        const float q=std::clamp(t,0.f,1.f)*(count-1);
        int k=std::min(int(q),count-2);
        auto a=rgb(colors[k]),b=rgb(colors[k+1]);
        auto mix=[&](int l,int r){return uint8_t(l+(r-l)*(q-k));};
        return {mix(a.r,b.r),mix(a.g,b.g),mix(a.b,b.b),255};
    }
    void scopeLevel(Rect r,const ScopeAnalysis::Levels& m) {
        const float x=r.x+7,width=r.w-14;
        const auto gain=[](float a){return a<=.001f?0.f:std::clamp(1+std::log10(a)/3.f,0.f,1.f);};
        const bool tall=r.h>68;
        const float dy=(r.h-(tall?18:0))*.5f;
        const float depth=std::min(23.f,dy*.54f);
        for(int ch=0;ch<2;++ch) {
            const float y=r.y+ch*dy+(dy-depth)*.5f;
            const float w=width-16;
            label(ch?"R":"L",x,y+(depth-12)*.5f-2,12,muted,true);
            const float a=x+15;
            box({a,y,w,depth},rgb(0x27282e),2);
            const float loud=gain(m.peak[ch])*w,rms=gain(std::sqrt(m.rms[ch]))*w;
            const float cut=.8f*w;
            for(int layer=0;layer<2;++layer) {
                auto len=layer?rms:loud;
                const auto opacity=layer?228:105;
                if(s.scope.values[M::Palette]) {
                    constexpr unsigned peaks[]={0x222428,0x393c41,0x53555a,0x6e6f73,0x8c8c8c};
                    constexpr unsigned rmsColors[]={0x473440,0x534254,0x595062,0x605f6f,0x6f747c,0x81888a,0x939796};
                    for(float dx=0;dx<len;dx+=3)
                        box({a+dx,y,std::min(3.f,len-dx),depth},scopeRamp(layer?rmsColors:peaks,layer?7:5,dx/w));
                    continue;
                }
                box({a,y,std::min(cut,len),depth},mint.withAlpha(opacity),1);
                if(len>cut) box({a+cut,y,len-cut,depth},gold.withAlpha(opacity));
            }
            for(int step=1;step<10;++step) box({a+step*w/10,y,1,depth},black.withAlpha(130));
            if(m.peak[ch]>.001f) box({a+loud-1,y,2,depth},m.peak[ch]>=1?coral:text);
            if(m.held[ch]>=1) box({a+w-3,y-1,4,depth+2},coral);
            else if(m.held[ch]>.001f) box({a+w*gain(m.held[ch])-1,y-1,1,depth+2},gold);
        }
        if(tall && r.w>85) {
            label("-60",x+10,r.y+r.h-17,11,muted);
            center("-24",{x+width*.50f,r.y+r.h-18,26,15},11,muted,false);
            label("0",x+width-8,r.y+r.h-17,11,muted);
        }
    }

    void scopeSpectrum(Rect r,const ScopeAnalysis& data,bool heat) {
        const float bottom=r.y+r.h;
        const float top=r.y;
        if(heat) {
            c.drawLiveImage(data.heat,r);
            if(r.h>60) {
                for(float hz:{100.f,1000.f,10000.f}) {
                    float y=bottom-r.h*std::log10(hz/20)/3;
                    box({r.x,y,r.w,1},whiteGlass(28));
                    label(scopeHz(hz),r.x+4,y-7,11,text,true);
                }
            }
            return;
        }
        const float floor=bottom-15,height=floor-top;
        for(int i=1;i<4;++i) box({r.x,top+height*i*.25f,r.w,1},whiteGlass(15));
        for(int hz:{20,100,500,1000,5000,20000}) {
            if(r.w<92 && (hz==100 || hz==1000)) continue;
            if(r.w<245 && (hz==500 || hz==5000)) continue;
            float cx=r.x+r.w*std::log10(hz/20.f)/3;
            box({cx,top,1,height},whiteGlass(21));
            const auto title=scopeHz(float(hz));
            label(title,std::clamp(cx-c.textWidth(title,11,false)*.5f,r.x+2,r.x+r.w-c.textWidth(title,11,false)-2),
                  floor+1,11,muted);
        }
        float last=0,peak=0;
        constexpr auto bins=ScopeAnalysis::bins;
        const float dx=r.w/(bins-1);
        for(int j=0;j<bins;++j) {
            const float x=r.x+j*dx,y=floor-height*data.spectrum[j],z=floor-height*data.ridge[j];
            constexpr unsigned shades[]={0x5f8765,0x8bbfb5,0xbadbf7};
            const auto curve=s.scope.values[M::Palette]?scopeRamp(shades,3,data.spectrum[j]):gold;
            if(y<floor && s.scope.values[M::Fill]) box({x,y,dx+.1f,floor-y},curve.withAlpha(49));
            if(j) {
                if(z<floor-.5f && s.scope.values[M::Ridge]) c.line(x-dx,peak,x,z,gold.withAlpha(111),1);
                c.line(x-dx,last,x,y,curve,1.5f);
            }
            last=y;peak=z;
        }
        if(r.contains(meterX,meterY)) {
            const float frac=std::clamp((meterX-r.x)/r.w,0.f,1.f);
            const float hz=20*std::pow(1000.f,frac);
            const float level=(60+24*s.scope.values[M::Range])*(data.spectrum[int(frac*(bins-1))]-1);
            box({meterX,top,1,height},low);
            const auto title=scopeHz(hz)+(r.w>=150?" Hz   "+num(level,1)+" dB":r.w>=95?" Hz":"");
            const float width=c.textWidth(title,12,true)+14;
            const float x=std::clamp(meterX-width*.5f,r.x,r.x+std::max(0.f,r.w-width));
            box({x,top+2,width,20},black.withAlpha(229),3);
            label(title,x+7,top+4,12,text,true);
        }
    }

    void scopePhase(Rect r,const ScopeAnalysis& data) {
        const float radius=std::min(r.w-14,r.h-12)*.46f;
        const float x=r.x+r.w*.5f,y=r.y+(r.h-10)*.5f;
        const auto grid=whiteGlass(43);
        for(int k:{-1,1}) {
            c.line(x-radius,y,x,y+k*radius,grid,1);
            c.line(x,y+k*radius,x+radius,y,grid,1);
            c.line(x-radius*.66f,y+k*radius*.66f,x+radius*.66f,y-k*radius*.66f,grid,1);
        }
        c.line(x-radius,y,x+radius,y,grid,1);
        c.line(x,y-radius,x,y+radius,grid,1);
        // Analyzer Suite rotates the two channels by 45 degrees. Vertical is
        // mono and horizontal indicates opposing polarity.
        float maxValue=.06f;
        for(int j=0;j<1024;++j) {
            auto lr=data.recent(j);
            maxValue=std::max(maxValue,std::max(std::abs(lr.real()),std::abs(lr.imag())));
        }
        const float scale=radius*.5f/maxValue;
        for(int j=0;j<1024;j+=2) {
            const auto lr=data.recent(j);
            const float l=lr.real(),rr=lr.imag();
            if(std::abs(l)+std::abs(rr)<.00001f) continue;
            box({x+(rr-l)*scale-1,y-(l+rr)*scale-1,1.65f,1.65f},mint.withAlpha(185-j/7));
        }
        const float cy=r.y+r.h-5;
        box({r.x+8,cy,r.w-16,3},edge,1);
        box({x,cy-2,1,7},muted);
        const float corr=data.correlation;
        box({x+corr*(r.w-16)*.5f-2,cy-2,4,7},corr<-.1f?coral:mint,1);
    }
    void scopeWave(Rect r,const ScopeAnalysis& data) {
        constexpr double span[]={.005,.015,.030};
        const int window=std::clamp(int(data.rate*span[s.scope.values[M::Wave]]),64,7800);
        int start=window;
        const auto mid=[&](int j){auto x=data.recent(j);return x.real()+x.imag();};
        for(int j=window;j<ScopeAnalysis::capacity-1;++j) if(mid(j)<=0 && mid(j-1)>0) {start=j;break;}
        const auto extent=r.h*.22f;
        for(int ch=0;ch<2;++ch) {
            float x0=r.x,y0=0;
            const float zero=r.y+r.h*(ch?.75f:.25f);
            box({r.x,zero,r.w,1},edge);
            const int segments=std::min(window,int(r.w*1.5f));
            for(int i=0;i<=segments;++i) {
                auto lr=data.recent(start-i*window/segments);
                const auto v=ch?lr.imag():lr.real();
                const float x=r.x+r.w*i/segments,y=zero-extent*std::clamp(v,-1.f,1.f);
                if(i) c.line(x0,y0,x,y,ch?lilac:mint,1.3f);
                x0=x;y0=y;
            }
        }
    }
    void scopeLoudness(Rect r,const ScopeAnalysis& data) {
        const float values[]={data.moment,data.shortTerm,data.integrated};
        const char* names[]={"M","S","I"};
        const float dy=r.h/3;
        for(int i=0;i<3;++i) {
            const float value=values[i],top=r.y+dy*i;
            const auto tint=i==2?gold:i?lilac:mint;
            const float font=std::clamp(dy*.61f,11.f,r.w<80?12.f:19.f);
            const float track=r.w-83;
            center(names[i],{r.x,top,22,dy},13,low);
            if(track>2) {
                const float high=std::min(10.f,dy*.4f);
                const float y=top+(dy-high)*.5f;
                box({r.x+23,y,track,high},edge,2);
                box({r.x+23,y,track*std::clamp(1+value/48,0.f,1.f),high},tint,2);
                constexpr float targets[]={-23,-14,-9};
                box({r.x+23+track*(1+targets[s.scope.values[M::Target]]/48),y-2,1,high+4},text.withAlpha(170));
            }
            const S v=value< -99?"--":num(value,r.w<65?0:1);
            label(v,r.x+r.w-5-c.textWidth(v,font,true),top+(dy-font)*.5f-2,font,tint,true);
        }
    }



    void scopeStereo(Rect r,const ScopeAnalysis& data) {
        float height=r.h-15;
        const float mid=r.x+.5f*r.w;
        for(int i=1;i<=3;++i) box({r.x+i*r.w/4,r.y,1,height},whiteGlass(i==2?60:20));
        for(int k=0;k<3;++k) {
            float y=r.y+height*(k+.3f)/3;
            box({r.x,y,r.w,1},whiteGlass(27));
            if(r.w>150) label(k==0?"10k":k==1?"1k":"100",r.x+3,y-8,11,muted);
        }
        for(int j=0;j<ScopeAnalysis::bins;++j) {
            float v=data.spectrum[j];
            if(v<.02f) continue;
            const float y=r.y+height*(1-(j+.5f)/ScopeAnalysis::bins);
            const float x=mid+data.balance[j]*r.w*.47f;
            const auto hue=data.balance[j]<0?mint:lilac;
            c.line(mid,y,x,y,hue.withAlpha(uint8_t(26+v*100)),1.4f);
            box({x-1.5f,y,3,1+height/ScopeAnalysis::bins},hue.withAlpha(uint8_t(65+190*v)));
        }
        label("L",r.x+2,r.y+height,11,mint,true);
        label("R",r.x+r.w-10,r.y+height,11,lilac,true);
        center("C",{mid-8,r.y+height,16,15},11,low);
    }
    void scopeHistory(Rect r,const ScopeAnalysis& data) {
        const int count=100*(1+s.scope.values[M::HistorySpan]);
        const float dx=r.w/(count-1),height=r.h-15;
        const Color hues[]={lilac,mint,gold};
        for(int i=1;i<4;++i) box({r.x,r.y+height*i*.25f,r.w,1},whiteGlass(22));
        for(int channel=0;channel<3;++channel) {
            const char* keys[]={"LUFS","RMS",s.scope.values[M::Peak]?"TP":"PK"};
            if(r.w>90) center(keys[channel],{r.x+channel*r.w/3,r.y+height,r.w/3,15},11,hues[channel]);
            float prev=0;
            for(int i=0;i<count;++i) {
                const auto& v=data.history[300-count+i];
                const float level=channel==0?v.lufs:channel==1?v.rms:v.peak;
                const float y=r.y+height*std::clamp((3-level)/48.f,0.f,1.f);
                if(i && (y<r.y+height || prev<r.y+height))
                    c.line(r.x+(i-1)*dx,prev,r.x+i*dx,y,level>0?coral:hues[channel],1.4f);
                prev=y;
            }
        }
    }
#include "ui/Scope3D.inc"
    void scopeHarmonics(Rect r,const ScopeAnalysis& data) {
        const bool multiband=s.scope.values[M::Thd];
        if(!multiband && data.thd<0) {center("No lock",r,12,muted);return;}
        const int n=multiband?6:7;
        const float dx=r.w/n,high=r.h-16;
        const char* keys[]={"20","63","200","630","2k","6k"};
        for(int i=0;i<n;++i) {
            const float x=r.x+dx*i;
            float value=multiband?data.residual[i]:std::clamp(1+std::log10(data.harmonics[i]+1.e-6f)/5,0.f,1.f);
            box({x+2,r.y,dx-4,high},edge,2);
            box({x+2,r.y+high*(1-value),dx-4,high*value},multiband?lilac:gold,2);
            if(dx>=16) center(multiband?keys[i]:"H"+num(i+2),{x,r.y+high,dx,16},11,low);
            if(dx>=66) center(multiband?num(100*value)+"%":scopeDb(data.harmonics[i])+" dB",
                              {x,r.y,dx,19},12,text);
        }
    }
    void scopePane(int module,Rect pane,int slot=-1) {
        auto& strip=s.scope;
        auto& d=*strip.analysis;
        const bool detached=slot<0,hot=!detached && pane.contains(s.mx,s.my);
        const bool dragging=s.drag.action==A::ScopePane && !s.drag.box.contains(s.mx,s.my);
        const bool level=module==M::Input || module==M::Output;
        const auto& m=module==M::Input?d.input:d.output;
        const float margin=pane.y,area=pane.h;
        c.clip(pane);
        box(pane,hot?raised:rgb(0x191b20),5);
        const float titleH=area<88?17.f:24.f;
        const Rect graph{pane.x+5,pane.y+titleH,pane.w-10,area-titleH-5};
        const auto held=std::max(m.held[0],m.held[1]);
        const auto accent=level?(held>=1?coral:mint):module==M::Phase?mint:
            module==M::Spectrum?gold:module==M::Loudness?lilac:rgb(0xf79078);
        const float labelY=margin+(titleH-12)*.5f-2;
        S title,detail,hint;
        if(level) {
            title=module==M::Input?"IN":"OUT";
            detail=scopeDb(held)+(pane.w>124?(strip.values[M::Peak]?" dBTP":" dB"):"");
            hint=module==M::Input?"Before FX   /   After the source on MIDI tracks   /   Stereo peak and RMS":"Post-fader   /   Stereo peak and RMS";
            scopeLevel(graph,m);
        } else if(module==M::Spectrum) {
            title="SPECTRUM";
            detail=d.frequency>0?scopeHz(d.frequency)+" Hz":"FFT";
            hint="Stereo spectrum   /   Move across the graph for frequency and dBFS";
            scopeSpectrum(graph,d,false);
        } else if(module==M::Spectrogram) {
            title="SPECTROGRAM";detail=M::choices[M::Duration].values[strip.values[M::Duration]];
            hint="Stereo energy   /   20 Hz to 20 kHz   /   Newest at right";
            scopeSpectrum(graph,d,true);
        } else if(module==M::Phase) {
            title="PHASE";detail=(d.correlation>0?"+":S{})+num(d.correlation,2);
            hint="Goniometer   /   Vertical is mono   /   Negative correlation warns of cancellation";
            scopePhase(graph,d);
        } else if(module==M::Loudness) {
            title=pane.w>=166?"LOUDNESS":"LUFS";detail=pane.w>=166?"LUFS":"M / S / I";
            hint=S("Momentary   /   Short-term   /   Integrated   /   Tick at ")+M::choices[M::Target].values[strip.values[M::Target]]+" LUFS";
            scopeLoudness(graph,d);
        } else if(module==M::Stereo) {
            title="STEREOGRAM";detail="L / R";hint="Left and right balance by frequency";
            scopeStereo(graph,d);
        } else if(module==M::History) {
            title="HISTORY";detail=M::choices[M::HistorySpan].values[strip.values[M::HistorySpan]];
            hint="Integrated loudness, 3-second RMS and peak history";
            scopeHistory(graph,d);
        } else if(module==M::Waterfall) {
            title=pane.w>158?"3D SPECTROGRAM":"3D SPEC";
            detail=num((64+64*strip.values[M::Span])*(.0125*(1<<strip.values[M::Duration])),1)+" s";
            hint="Time x frequency   /   Drag to orbit   /   Scroll to zoom";
            scopeWaterfall(graph,d);
            spectrumProbe(graph,d);
        } else if(module==M::Harmonics) {
            title=strip.values[M::Thd]?"RESIDUAL":"THD";
            if(!strip.values[M::Thd] && d.thd>=0) detail=(pane.w>185?scopeHz(d.fundamental)+" Hz   /   ":"")+num(d.thd,2)+"%";
            hint=strip.values[M::Thd]?"Non-peak energy by band":"Harmonic estimate for isolated test tones";
            scopeHarmonics(graph,d);
        } else {
            title="WAVEFORM";detail=M::choices[M::Wave].values[strip.values[M::Wave]];hint="Stereo oscilloscope   /   Left above right";
            scopeWave(graph,d);
        }
        if(!detached && strip.focus>=0) detail+="    /    Back";
        const float font=pane.w<112?11.f:12.f;
        label(title,pane.x+6,labelY,font,hot?text:low,true,pane.w-(hot?32:10));
        const auto right=pane.x+pane.w-c.textWidth(detail,font,true)-8;
        if(!hot && right>pane.x+12+c.textWidth(title,font,true))
            label(detail,right,labelY,font,module==M::Phase && d.correlation<-.1f?coral:accent,true);
        displayGlass(c,pane);
        if(hot || (!detached && dragging && s.drag.row==slot)) box({pane.x+5,margin,pane.w-10,2},dragging?gold:accent);
        c.resetClip();
        if(detached) return;
        Rect handle=pane;
        if(module==M::Waterfall) handle.h=titleH;
        zone(handle,A::ScopePane,slot,-1,-1,hint+"   /   Focus   /   Double-click fullscreen   /   Drag to swap   /   Right-click settings");
        if(module==M::Waterfall)
            zone(graph,A::ScopeOrbit,slot,-1,-1,"Drag to orbit   /   Shift-drag to pan   /   Scroll to zoom   /   Right-click to reset");
        if(hot) {
            Rect r{pane.x+pane.w-24,pane.y+1,23,titleH};
            auto tint=r.contains(s.mx,s.my)?gold:low;
            float x=r.x+5,y=r.y+titleH*.5f-5;
            box({x,y+2,11,9},tint,1);box({x+1,y+3,9,7},raised);
            box({x+3,y,10,8},tint,1);box({x+4,y+2,8,5},raised);
            zone(r,A::ScopeFloat,module,-1,-1,strip.hosts[module].open?"Close floating meter":"Open in a resizable window");
        }
    }
    void scopeWindow(int module,float mx,float my,bool full) {
        meterX=mx;meterY=my;
        c.begin();c.clear(background);
        const auto& sc=s.scope;
        const auto* target=sc.follow?s.track(s.row):&p.master;
        const S source=target && sc.follow?target->name:"Master";
        label(source+(sc.pre?"    /    Pre FX":"    /    Post"),12,10,14,mint,true,w-254);
        const char* titles[]={sc.frozen?"Live":"Hold","Reset",full?"Restore":"Full","Dock"};
        for(int k=0;k<4;++k) {
            Rect b{w-240+59*k,5,55,27};
            box(b,b.contains(mx,my)?edge:raised,4);center(titles[k],b,12,k==2?gold:low);
        }
        if(sc.analysis) {
            Rect r{5,37,w-10,h-42};
            if(module==M::Tiled) {
                const ScopeTiles tiles(w,h,sc);
                for(int i=0;i<M::Tiled;++i) {
                    auto t=tiles.panes[i];
                    if(t.w>10 && t.h>12) scopePane(i,{t.x+2,t.y+2,t.w-4,t.h-4});
                }
                int hit=tiles.divider(mx,my);
                if(hit>=0) {
                    auto line=tiles.splits[hit].grip;
                    if(tiles.splits[hit].vertical) {line.x+=2;line.w=2;}
                    else {line.y+=2;line.h=2;}
                    box(line,gold);
                }
            } else scopePane(module,r);
        }
        c.end();
    }

    void scopeStrip() {
        auto& strip=s.scope;
        const auto* target=strip.follow?s.track(s.row):&p.master;
        if(!target) target=&p.master;
        strip.update(e,target->id);
        if(!strip.visible || !strip.analysis) return;
        auto& d=*strip.analysis;
        const float height=strip.extent(h),margin=5;
        const float controls=w<1130?128.f:158.f;
        const float area=height-12;
        box({0,0,w,height},rgb(0x0e1014));
        const float step=std::min(34.f,(area-6)/3),bw=(controls-16)*.5f;
        const float gap=std::min(9.f,(area-3*step)/2);
        const auto small=step<23?11.f:13.f;
        const float row1=margin+step+gap,row2=row1+step+gap;
        const float space=height-7-row2-step;
        if(space>19) {
            const bool interrupted=e.scopeFeed.gaps()!=d.gaps;
            center(strip.frozen?"HELD":interrupted?"GAPS   /   RESET":strip.follow?"SELECTED TRACK":"MASTER BUS",
                   {5,row2+step,controls-8,space},12,interrupted?coral:muted);
        }
        const auto source=strip.follow?target->name:"Master";
        const float tap=controls<150?43:53;
        btn({7,margin,controls-16-tap,step},source,A::ScopeSource,-1,true,strip.follow?color(s.row):mint,
            "Switch between master and the selected track",-1,-1,small);
        btn({controls-tap-5,margin,tap,step},strip.pre?"Pre FX":"Post",A::ScopeTap,-1,strip.pre,lilac,
            "Analyze before inserts or after the fader",-1,-1,small);
        const bool wave=strip.enabled(M::Waveform);
        const bool swap=wave!=strip.enabled(M::Spectrogram);
        btn({7,row1,bw,step},M::layouts[strip.preset],A::ScopeLayout,-1,false,gold,
            "Cycle Mix, Compact, Detail and ROG layouts",-1,-1,small);
        btn({11+bw,row1,bw,step},swap?(wave?"Heat":"Wave"):"Setup",swap?A::ScopeSwap:A::ScopeSettings,-1,swap && wave,mint,
            swap?"Switch between spectrogram and oscilloscope":"Open metering settings",-1,-1,small);
        btn({7,row2,bw,step},strip.frozen?"Live":"Hold",A::ScopeHold,-1,strip.frozen,gold,
            "Freeze the meters without stopping audio",-1,-1,small);
        btn({11+bw,row2,bw,step},e.scopeFeed.gaps()!=d.gaps?"Gap":"Reset",A::ScopeReset,-1,e.scopeFeed.gaps()!=d.gaps,coral,
            e.scopeFeed.gaps()!=d.gaps?"Meter data missed   /   Click to reset the loudness history":
            "Reset readings   /   Double-click to restore default modules",-1,-1,small);

        const float total=w-controls-6;
        float x=controls;
        const auto gapCount=e.scopeFeed.gaps()-d.gaps;
        const int count=int(strip.order.size());
        // Ensure every slot is reachable after resizing on a larger screen.
        const float minimum=std::min(68.f,total/count);
        float spare=0;
        for(float f:strip.widths) spare+=std::max(0.f,total*f-minimum);
        float share=0;
        for(int slot=0;slot<count;++slot) {
            if(strip.focus>=0 && strip.focus!=slot) continue;
            share+=minimum+(spare>0?std::max(0.f,total*strip.widths[slot]-minimum)*(total-count*minimum)/spare:0);
            const float next=strip.focus>=0 || slot==count-1?controls+total:controls+std::round(share);
            scopePane(strip.order[slot],{x+2,margin,next-x-4,area},slot);
            if(strip.focus<0 && slot+1<count) {
                Rect separator{next-3,margin,6,area};
                const bool active=separator.contains(s.mx,s.my) || (s.drag.action==A::ScopeDivider && s.drag.row==slot);
                box({next-1,margin+area*.32f,2,area*.36f},active?gold:edge,1);
                zone(separator,A::ScopeDivider,slot,-1,-1,"Resize adjacent panes   /   Double-click to balance widths");
                s.targets.back().plot.w=total;
            }
            x=next;
        }
        if(gapCount>0) box({controls-10,row2+2,4,step-4},coral,1);
        const Rect grip{0,height-7,w,7};
        box({0,height-2,w,1},edge);
        box({w*.5f-29,height-5,58,3},grip.contains(s.mx,s.my)||s.drag.action==A::ScopeSize?gold:muted.withAlpha(110),1);
        zone(grip,A::ScopeSize,-1,-1,-1,"Drag to resize the meter strip   /   Double-click for default height");
    }



    void meteringSettings() {
        auto& sc=s.scope;
        constexpr float width=804,height=576;
        float x=std::floor((w-width)*.5f),y=std::floor((h-height)*.5f);
        s.targets.clear();
        box({0,0,w,h},black.withAlpha(148));
        for(Rect outside:{Rect{0,0,w,y},Rect{0,y+height,w,h-y-height},Rect{0,y,x,height},Rect{x+width,y,x,height}})
            zone(outside,A::Settings);
        c.dropShadow({x,y+6,width,height},10,15,{0,0,0,215});
        box({x-1,y-1,width+2,height+2},rgb(0x50596a),9);
        box({x,y,width,height},desk,8);
        box({x+1,y+1,width-2,47},whiteGlass(12),7);
        btn({x+14,y+10,102,28},"<  Settings",A::ScopeSettings,0,false,gold,{},-1,-1,14);
        label("Metering",x+131,y+11,20,text,true);
        btn({x+437,y+10,115,28},sc.visible?"Meters on":"Meters off",A::Scope,-1,sc.visible,mint,"Toggle all meters   /   Ctrl+Shift+F8",-1,-1,13);
        btn({x+559,y+10,107,28},sc.follow?"Selected":"Master",A::ScopeSource,-1,sc.follow,mint,{},-1,-1,13);
        btn({x+673,y+10,73,28},sc.pre?"Pre FX":"Post",A::ScopeTap,-1,sc.pre,lilac,{},-1,-1,13);
        btn({x+759,y+10,31,28},"x",A::Settings);
        label("Strip layout",x+19,y+66,15,text,true);
        for(int i=0;i<4;++i)
            btn({x+128+108*i,y+60,101,31},M::layouts[i],A::ScopeLayout,i,i==sc.preset,gold,"Load factory layout",-1,-1,14);
        btn({x+567,y+60,106,31},sc.frozen?"Resume":"Hold",A::ScopeHold,-1,sc.frozen,gold,{},-1,-1,14);
        btn({x+680,y+60,106,31},"Reset levels",A::ScopeReset,-1,false,gold,{},-1,-1,13);
        box({x+18,y+103,width-36,1},edge);
        label("DISPLAYS",x+21,y+114,12,mint,true);
        label("STRIP",x+181,y+114,12,muted,true);
        label("WINDOW",x+274,y+114,12,muted,true);
        label(sc.settings3D?"3D SPECTROGRAM":"ANALYSIS & DISPLAY",x+409,y+114,12,mint,true);
        btn({x+625,y+106,160,26},sc.settings3D?"<  Analysis":"3D controls  >",A::Scope3D,-1,sc.settings3D,lilac,{},-1,-1,13);
        box({x+389,y+116,1,397},edge);
        for(int i=0;i<=M::Tiled;++i) {
            const float top=y+137+i*31;
            const bool tiled=i==M::Tiled;
            if(i%2==0) box({x+16,top,358,30},whiteGlass(6),3);
            label(M::names[i],x+22,top+6,14,tiled?gold:sc.enabled(i)?text:low,true);
            if(!tiled) btn({x+168,top+2,60,26},sc.enabled(i)?"On":"Off",A::ScopeModule,i,sc.enabled(i),mint,{},-1,-1,13);
            btn({x+239,top+2,64,26},sc.hosts[i].open?"Dock":"Float",A::ScopeFloat,i,sc.hosts[i].open,lilac,{},-1,-1,13);
            btn({x+309,top+2,61,26},sc.hosts[i].full?"Back":"Full",A::ScopeFull,i,sc.hosts[i].full,gold,{},-1,-1,13);
        }
        if(sc.settings3D) cameraSettings(x,y);
        else for(int i=0;i<M::Style;++i) {
            const auto& spec=M::choices[i];
            const float top=y+135+i*27;
            label(spec.label,x+409,top+4,14,low);
            btn({x+575,top,210,24},spec.values[sc.values[i]],A::ScopeOption,i,false,gold,"Click to cycle   /   Right-click for previous",-1,-1,13);
            label(">",x+764,top+4,13,muted,true);
        }
        box({x+18,y+521,width-36,1},edge);
        label("Drag dividers to resize. Double-click a graph for fullscreen. Esc returns.",x+18,y+540,13,low);
        btn({x+621,y+533,164,30},"Restore defaults",A::ScopeDefaults,-1,false,gold,{},-1,-1,14);
    }
