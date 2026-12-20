    void wtHit(Rect r,WT op,int arg,const S& hint) {
        s.targets.push_back({r,Action::WaveEdit,int(op),arg,0,hint});
    }
    void wtBtn(Rect r,S title,WT op,const S& hint,int arg=0,bool on=false,Color tone=grey) {
        box(r,on?tone:hover(r)?edge:plate,4);
        center(r,title,r.h<27?12:14,on?coal:tone);
        wtHit(r,op,arg,hint);
    }
    void wtGrid(Rect r,int nx,int ny) {
        box(r,Color{15,17,21},4);
        for(int i=1;i<nx;++i) box({r.x+std::floor(r.w*i/nx),r.y,1,r.h},i*2==nx?edge:line);
        for(int j=1;j<ny;++j) box({r.x,r.y+std::floor(r.h*j/ny),r.w,1},j*2==ny?Color{71,78,92}:line);
    }
    void waveBank(Rect r,WaveEdit& u,float live,const WaveFrame& scan) {
        if(u.ghost) u.ghostPlot(c,r,live,scan);
        else wtGrid(r,u.snap?std::max(2,u.snap/u.zoom):8,u.gridY?u.gridY:4);
        auto trace=[&](Rect area,const WaveFrame& frame,Color a,float thick,int res,bool zoom) {
            float px=0,py=0;
            for(int j=0;j<=res;++j) {
                float f=float(j)/res;
                int ix=std::clamp(int((zoom?(u.pan+f)/u.zoom:f)*2047+.5f),0,2047);
                float x=area.x+area.w*f,y=area.y+area.h*(.5f-.485f*frame[ix]);
                if(j) c.line(px,py,x,y,a,thick);
                px=x;py=y;
            }
        };
        if(u.view) {
            auto slice=[&](float f,const WaveFrame& frame,bool active) {
                const Rect dst{r.x+r.w*(.03f+.18f*f),r.y+r.h*(.59f-.58f*f),r.w*.76f,r.h*.39f};
                trace(dst,frame,active?mint:sky.withAlpha(int(194-65*f)),active?2.3f:1.f,active?540:172,false);
            };
            if(!u.ghost) for(int i=int(u.slices.size())-1;i>=0;--i) slice(float(i)/(u.slices.size()-1),u.slices[i],false);
            slice(u.frame/255.f,u.frameData,true);
            wtHit(r,WT::Stack,0,"Drag vertically to scan frames. Switch to Wave to draw.");
        } else {
            if(s.drag.action==Action::WaveEdit && u.drawn) trace(r,u.before,grey.withAlpha(110),1,320,true);
            trace(r,u.frameData,mint,2.f,std::clamp(int(r.w*1.5f),512,2048),true);
            if(hover(r)) {
                c.line(s.mx,r.y,s.mx,r.y+r.h,white.withAlpha(80),1);
                c.line(r.x,s.my,r.x+r.w,s.my,white.withAlpha(62),1);
                dot(s.mx,s.my,3.5f,gold);
            }
            wtHit(r,WT::Draw,0,"Paint the waveform. Right-drag erases. Release to update the instrument.");
        }
    }
    void wtBands(Rect r,WaveEdit& u,bool phase) {
        wtGrid(r,8,phase?2:4);
        const float step=r.w/u.harmonics;
        for(int i=0;i<u.harmonics;++i) {
            int bin=i+u.firstBin;
            float v=phase?u.spectrum.phase[bin]/6.2831853f:std::sqrt(std::clamp(u.spectrum.amplitude[bin],0.f,1.f));
            if(std::abs(v)<.00001f) continue;
            const float origin=r.y+r.h*(phase?.5f:1.f);
            const float a=origin-v*(r.h-2);
            auto tone=phase?iris:sky;
            box({r.x+i*step,std::min(a,origin),std::max(.5f,step-1.4f),std::max(std::abs(a-origin),1.f)},
                phase && u.spectrum.amplitude[bin]<.0001f?tone.withAlpha(55):tone);
        }
        if(hover(r)) {
            auto bin=u.firstBin+std::clamp(int((s.mx-r.x)/step),0,u.harmonics-1);
            S value=phase?decimal(u.spectrum.phase[bin]*57.29578f,1)+" deg":decimal(u.spectrum.amplitude[bin],3);
            Rect tag{std::clamp(s.mx-61,r.x,r.x+r.w-122),r.y+2,122,19};
            box(tag,plate,3);center(tag,"H"+std::to_string(bin)+"   "+value,12,white);
        }
        wtHit(r,phase?WT::Phase:WT::Amplitude,0,phase?"Drag to change harmonic phase. Right-drag resets to zero.":"Draw harmonic strengths. Right-drag removes harmonics.");
    }
    void tableEditor(float top,float height) {
        auto& u=waveEdit(s);
        auto& data=u.data();
        const auto id="osc"+std::to_string(u.osc+1);
        const bool mini=height<535;
        const float h=mini?23:29, pad=mini?5:8, y=top+h+pad, bottom=top+height;
        const float side=std::clamp(w*.213f,214.f,327.f);
        const float x=gap,tw=w-3*gap-side,rx=x+tw+gap;
        auto btn=[&](float x1,float y1,float width,S name,WT cmd,S hint,int arg=0,bool on=false,Color a=grey) {
            wtBtn({x1,y1,width-3,h},name,cmd,hint,arg,on,a);
        };
        auto strip=[&](float x1,float y1,float width,int i,int count,S name,WT cmd,S hint,int arg=0,bool on=false,Color a=grey) {
            float dx=width/count;
            btn(x1+i*dx,y1,dx,name,cmd,hint,arg,on,a);
        };
        // Oscillator tabs and source selection always stay beside the file controls.
        const float q=std::min(65.f,tw*.072f), file=tw*.49f;
        for(int i=0;i<3;++i) btn(x+i*q,top,q,"OSC "+std::to_string(i+1),WT::Select,
            "Enable wavetable on this oscillator and edit its own table",i,u.osc==i,accents[i]);
        float a=x+3*q+4,b=x+tw-file;
        btn(a,top,28,"<",WT::Factory,"Previous table",-1);
        btn(a+28,top,b-a-56,arcTableNames()[u.table],WT::Browse,"Browse all factory and custom waves.",1,false,white);
        btn(b-28,top,28,">",WT::Factory,"Next table",1);
        constexpr const char* modes[]={"Table","Auto pitch","Cycle","Single"};
        const int n=u.mode==2?5:4;
        strip(b+4,top,file-4,0,n,modes[u.mode],WT::ImportMode,"WAV import mode. Table uses 2048 samples per frame. Auto pitch tracks the source. Cycle uses a fixed period. Single replaces one key.");
        if(n==5) strip(b+4,top,file-4,1,n,std::to_string(u.period),WT::Period,"Samples per cycle");
        strip(b+4,top,file-4,n-3,n,"Import",WT::Import,"Import a WAV or drop it here using the selected mode",0,false,mint);
        strip(b+4,top,file-4,n-2,n,"Export",WT::Export,"Save a 256 x 2048 wavetable WAV");
        strip(b+4,top,file-4,n-1,n,"1 cycle",WT::Single,"Export just this frame as a WAV");
        btn(rx,top,side*.55f,"Hollow BP",WT::Wobble,"Load Hollow Wobble on this ARC insert. Undo restores the entire patch.",0,false,gold);
        btn(rx+side*.55f,top,side*.225f,"Undo",WT::Undo,"Undo in project   /   Ctrl+Z");
        btn(rx+side*.775f,top,side*.225f,"Redo",WT::Redo,"Redo in project   /   Ctrl+Shift+Z");
        constexpr const char* tools[]={"Pen","Line","Brush","Curve","Step"};
        float pen=tw*.37f;
        for(int i=0;i<5;++i) strip(x,y,pen,i,5,tools[i],WT::Tool,"Draw a "+S(tools[i])+" stroke",i,!u.view && u.tool==i,mint);
        const float ghostW=tw*.086f;
        strip(x+pen,y,ghostW,0,1,"Ghost",WT::Ghost,"Shade the other frames behind this wave. The gold trace follows playback.",0,u.ghost,sky);
        float toolsX=x+pen+ghostW+3,rest=tw-pen-ghostW-3;
        strip(toolsX,y,rest,0,6,"3D",WT::View,"Switch between drawing a cycle and the 3D table view",0,u.view,sky);
        if(u.view) {
            const float x0=toolsX+rest/6,span=rest*5/6;
            constexpr const char* amounts[]={"Soft","Medium","Strong"};
            btn(x0,y,span*.37f,u.expanded?"Harmonics":"Expand",WT::Expand,
                "Toggle the harmonic editors below the stack",0,!u.expanded,sky);
            btn(x0+span*.37f,y,span*.38f,S("Shade  ")+(u.ghost?amounts[u.shade]:"Off"),WT::Shade,
                "Adjust the translucent layers in both displays",0,false,iris);
            btn(x0+span*.75f,y,span*.25f,"Wave",WT::View,"Return to the drawing tools",0,false,mint);
        } else {
            strip(toolsX,y,rest,1,6,u.snap?"X "+std::to_string(u.snap):"X free",WT::Snap,"Horizontal snap divisions");
            strip(toolsX,y,rest,2,6,u.gridY?"Y "+std::to_string(u.gridY):"Y free",WT::GridY,"Vertical snap divisions");
            strip(toolsX,y,rest,3,6,std::to_string(u.zoom)+"x",WT::Zoom,"Time zoom from 1x to 16x");
            strip(toolsX,y,rest,4,6,"<",WT::Pan,"Previous zoom window",-1);
            strip(toolsX,y,rest,5,6,">",WT::Pan,"Next zoom window",1);
        }

        float base=bottom-h, stripY=base-pad-(mini?32.f:46.f), row=stripY-pad-h;
        const float plotY=y+h+pad,avail=row-plotY-pad;
        const bool big=u.view && u.expanded;
        const float chart=big?avail:std::floor((avail-h-3*pad)*.57f);
        const float live=arcScanPosition(synth,u.osc);
        const auto scan=live>=0?sampleWaveFrame(data,int(live*255+.5f)):u.frameData;
        waveBank({x,plotY,tw,chart},u,live,scan);
        if(!big) {
            const float hist=plotY+chart+pad;
            txt("HARMONICS",x+2,hist+(h-13)*.5f,13,sky,true);
            txt("Magnitude",x+104,hist+(h-13)*.5f,13,grey);
            txt("/   Phase",x+184,hist+(h-13)*.5f,13,iris);
            btn(x+tw-208,hist,35,"<",WT::Scroll,"Previous frequency range",-1);
            btn(x+tw-173,hist,138,"H "+std::to_string(u.firstBin)+" - "+std::to_string(u.firstBin+u.harmonics-1),WT::Harmonics,"Change visible harmonics from 16 to 1024");
            btn(x+tw-35,hist,35,">",WT::Scroll,"Next frequency range",1);
            auto h0=hist+h+pad,bins=row-pad-h0-pad;
            wtBands({x,h0,tw,bins*.58f},u,false);
            wtBands({x,h0+bins*.58f+pad,tw,bins*.42f},u,true);
        }
        constexpr const char* morphs[]={"Hold","Crossfade","Spectral","Phase lock"};
        constexpr const char* scopes[]={"Frame","Range","All keys"};
        btn(x,row,tw*.17f,morphs[data.morph],WT::Morph,"Interpolate keys using hold, amplitude crossfade, spectral or locked phase",0,false,sky);
        btn(x+tw*.17f,row,tw*.115f,scopes[u.scope],WT::Scope,"Set the process scope. Shift-click the frame strip to set a range.",0,false,iris);
        const float keysX=x+tw*.29f,keysW=tw*.71f;
        struct Menu {const char* title;WT cmd;const char* help;};
        const Menu menu[]={{"<",WT::Prev,"Previous key"},{">",WT::Next,"Next key"},{"+ Key",WT::Key,"Capture interpolated frame as key"},
            {"Copy",WT::Copy,"Copy frame"},{"Paste",WT::Paste,"Paste at current frame"},{"Dup",WT::Duplicate,"Duplicate into next free slot"},
            {"Move",WT::Move,"Shift-click a new slot then Move to relocate a key"},{"Delete",WT::Remove,"Remove keys in the selection"}};
        for(int i=0;i<8;++i) strip(keysX,row,keysW,i,8,menu[i].title,menu[i].cmd,menu[i].help);
        Rect frames{x,stripY,tw,base-stripY-pad};
        box(frames,deck,4);
        for(int i=0;i<256;i+=8) box({x+i*tw/255,frames.y+3,1,frames.h-6},i%32==0?grey.withAlpha(96):edge);
        if(u.scope) {
            float left=u.scope==2?0:std::min(u.frame,u.anchor)/255.f;
            float right=u.scope==2?1:std::max(u.frame,u.anchor)/255.f;
            box({x+tw*left,frames.y,tw*(right-left),frames.h},iris.withAlpha(45));
        }
        for(auto& [k,_]:data.keys) {
            float xx=x+tw*k/255.f;
            box({xx-1,frames.y+6,2,frames.h-12},sky.withAlpha(167));
            if(data.keys.size()<100) dot(xx,frames.y+frames.h*.5f,3,sky);
        }
        float seek=x+u.frame*tw/255.f;
        box({seek-1,frames.y,2,frames.h},mint);
        if(live>=0) {
            const float xx=x+tw*live;
            box({xx-1,frames.y,2,frames.h},gold);
            dot(xx,frames.y+3,3,gold);
        }
        Rect marker{std::clamp(seek-30,x,x+tw-60),frames.y+frames.h*.5f-10,60,20};
        box(marker,mint,4);center(marker,std::to_string(u.frame+1)+(data.keys.contains(u.frame)?" KEY":""),12,coal);
        wtHit(frames,WT::Timeline,0,"Scan 256 frames live. Shift-click to select a range.");
        const float form=tw*.61f;
        Rect fr{x,base,form-4,h};
        box(fr,deck,4);
        if(u.typing) c.strokeRect(fr,mint,1);
        txt("f(x,t)",x+8,base+(h-14)*.5f,13,gold,true);
        auto text=u.formula+(u.typing?"|":"");
        while(!text.empty() && c.textWidth(text,14,false)>form-64) text.erase(text.begin());
        txt(text,x+53,base+(h-14)*.5f,14,u.replace && u.typing?mint:white);
        wtHit(fr,WT::Formula,0,"Formula uses x = phase, t = frame. Type or paste, then Enter. Example sin(tau*x+5*t*sin(tau*x*3))");
        btn(x+form,base,tw*.135f,"Generate",WT::Generate,"Generate 17 keys from the formula across the table or selected range",0,false,gold);
        btn(x+tw*.745f,base,tw*.13f,"Bake",WT::Render,"Bake interpolated frames into editable keys");
        btn(x+tw*.875f,base,tw*.125f,"Reverse",WT::ReverseKeys,"Reverse the frame order");

        box({rx,y,side,bottom-y},deck,5);
        const float inset=rx+8,inner=side-16;
        const float dy=mini?4.f:7.f;
        const float lower=bottom-(6*h+6*dy+5);
        const auto layers=data.modifiers.size();
        strip(inset,y+dy,inner,0,3,layers?S(data.editSource?"Dry ":"Layers ")+std::to_string(layers):S("Layers"),
              WT::Modifiers,"Build a non-destructive processor stack",0,u.menu==3,iris);
        strip(inset,y+dy,inner,1,3,"Slice",WT::Slice,"Trim a sample, audition windows and build a wavetable",0,u.menu==4,sky);
        strip(inset,y+dy,inner,2,3,"ADSR",WT::Analyze,"Measure a WAV and apply its envelope to amplitude or modulation",0,u.menu==5,mint);
        const float knobH=std::min(126.f,(lower-y-2*h-6*dy)/2);
        const float ky=y+h+2*dy;
        knobs({inset,ky,inner,knobH},{{id+"pos","Position"},{id+"wtEnv","Env"},{id+"wtLfo","LFO"}},gold);
        choice({inset,ky+knobH+dy,inner,h},id+"warp",sky,"Warp   /   ");
        knobs({inset,ky+knobH+h+dy*2,inner,knobH},{{id+"amount","Warp"},{id+"semi","Tune",Pitch},{id+"level","Level"}},gold);
        const float below=ky+knobH*2+h+dy*3;
        if(lower-below>42) {
            const float wh=lower-below;
            Rect view{inset,below,inner,wh-7};
            wtGrid(view,8,2);
            float old=0;
            for(int i=0;i<=192;++i) {
                float curr=view.y+view.h*.56f-scan[2047*i/192]*view.h*.36f;
                if(i) c.line(view.x+view.w*(i-1)/192,old,view.x+view.w*i/192,curr,live>=0?gold:mint,1.3f);
                old=curr;
            }
            txt(live>=0?"LIVE   /   "+decimal(live*255+1,0):"FRAME   /   "+std::to_string(u.frame+1),inset+5,below+2,12,grey,true);
        }
        auto slider=[&](float yy,WT cmd,float val,S name,Color a) {
            Rect rr{inset,yy,inner,h};
            box(rr,coal,4);
            box({rr.x,rr.y,rr.w*val,rr.h},a.withAlpha(61),3);
            center(rr,name+"    "+decimal(val*100,0)+"%",13,white);
            wtHit(rr,cmd,0,"Drag horizontally to adjust "+name);
        };
        slider(lower,WT::Brush,(u.brush-.001f)/.124f,"Brush size",mint);
        auto yy=lower+h+dy;
        constexpr const char* init[]={"Sine","Tri","Saw","Sqr","Noise"};
        for(int i=0;i<5;++i) strip(inset,yy,inner,i,5,init[i],WT::Shape,"Replace the current key with a basic waveform",i,false,sky);
        yy+=h+dy;
        constexpr const char* fx[]={"Normalize","Remove DC","Align phase","Fix seam","Smooth","Invert","Reverse cycle","Fold","Low pass","High pass","Odd only","Even only","Bit crush","Rotate","Drive","Mirror","Sync"};
        btn(inset,yy,inner*.65f,fx[u.effect],WT::ChooseFX,"Choose a frame processor",0,false,iris);
        btn(inset+inner*.65f,yy,inner*.35f,"Ramp",WT::Sweep,"Interpolate processing amount across a range or the entire table",0,u.sweep,iris);
        yy+=h+dy;slider(yy,WT::Amount,u.amount,u.sweep?"Start":"Amount",iris);
        yy+=h+dy;
        if(u.sweep) slider(yy,WT::FadeEnd,u.endAmount,"End",iris);
        else center({inset,yy,inner,h},std::to_string(data.keys.size())+" keys    /    256 frames",13,grey,false);
        yy+=h+dy;
        btn(inset,yy,inner*.35f,"Clear",WT::Clear,"Clear current frame",0,false,rose);
        btn(inset+inner*.35f,yy,inner*.65f,"Apply "+S(scopes[u.scope]),WT::Apply,"Apply processing to the selection",0,false,mint);
        if(u.menu==3) {waveModifierPanel({x,y,tw,row-y},u);return;}
        if(u.menu==4) {samplePanel({x,y,tw,bottom-y},u);return;}
        if(u.menu==5) {fitPanel({x,y,tw,row-y},u);return;}
        if(u.menu) {
            const bool picking=u.menu==1;
            const int count=picking?int(arcTableNames().size())-u.custom[u.osc].keys.empty():int(std::size(fx));
            int cols=picking?4:5;
            auto cellW=tw/cols,cellH=(row-y-pad)/((count+cols-1)/cols);
            Rect overlay{x,y,tw,row-y};
            box(overlay,coal);
            wtHit(overlay,picking?WT::Browse:WT::ChooseFX,0,"Close chooser");
            for(int i=0;i<count;++i) {
                Rect cell{x+(i%cols)*cellW,y+(i/cols)*cellH,cellW-5,cellH-5};
                const int which=picking && i>=arcCustomTable && u.custom[u.osc].keys.empty()?i+1:i;
                const bool current=which==(picking?u.table:u.effect);
                box(cell,current?Color{34,64,59}:hover(cell)?edge:deck,5);
                if(current) c.strokeRect(cell,mint,1);
                if(picking) {
                    auto& src=which==arcCustomTable?u.custom[u.osc]:arcFactoryTable(which);
                    const auto& sample=src.keys.lower_bound(u.frame)==src.keys.end()?src.keys.rbegin()->second:src.keys.lower_bound(u.frame)->second;
                    plot({cell.x+5,cell.y+5,cell.w-10,cell.h-29},current?mint:sky,[&](float t){return sample[int(2047*t)];});
                }
                const S name=picking?arcTableNames()[which]:fx[i];
                center(picking?Rect{cell.x,cell.y+cell.h-25,cell.w,24}:cell,name,14,current?mint:white);
                wtHit(cell,picking?WT::Pick:WT::SetFX,which,(picking?"Load ":"Select ")+name);
            }
        }
    }
