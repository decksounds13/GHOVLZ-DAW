    void fitPanel(Rect r,WaveEdit& u) {
        auto& ui=u.fit;
        const auto& f=ui.result;
        const float h=r.h<400?24.f:30.f;
        box(r,coal,5);
        wtHit(r,WT::FitTool,int(FitAction::Ignore),"ADSR from a recorded note");
        const float x=r.x+7,y=r.y+6,span=r.w-14,bottom=r.y+r.h-6;
        auto buttonFit=[&](float l,float yy,float width,S name,FitAction key,S help,Color color=grey,bool lit=false) {
            wtBtn({l,yy,width-4,h},name,WT::FitTool,help,int(key),lit,color);
        };
        const auto title=ui.name.empty()?S("ENVELOPE   /   ADSR"):ui.name;
        center({x,y,span*.52f,h},title,14,white);
        buttonFit(x+span*.52f,y,span*.18f,"Open WAV",FitAction::Open,"Choose one sound to measure",mint);
        buttonFit(x+span*.70f,y,span*.15f,"Refit",FitAction::Reset,"Restore the measured curve");
        buttonFit(x+span*.85f,y,span*.15f,"Close",FitAction::Close,"Return to wavetable drawing");
        if(!ui.source.lengthMs()) {
            center({x,r.y+r.h*.34f,span,30},"Drop one note here or choose Open WAV",18,mint);
            center({x,r.y+r.h*.48f,span,26},"Include the attack and release. A full mix can hide the shape of a single sound.",14,grey,false);
            if(!ui.message.empty()) center({x,r.y+r.h*.64f,span,24},ui.message,14,rose);
            return;
        }
        const int n=ui.source.lengthMs();
        const float top=y+h+6,navH=std::clamp(r.h*.12f,31.f,69.f);
        const Rect nav{x+3,top,span-6,navH};
        wtGrid(nav,16,2);
        const auto& src=ui.source.levels[ui.band];
        const float norm=.46f*navH/std::max(.000001f,*std::max_element(src.begin(),src.end()));
        const int pts=std::clamp(int(nav.w*.65f),1,n);
        for(int i=0;i<pts;++i) {
            const int first=int(int64_t(i)*n/pts),last=int(int64_t(i+1)*n/pts);
            const float half=std::max(.5f,norm * *std::max_element(src.begin()+first,src.begin()+last));
            const float xx=nav.x+nav.w*(i+.5f)/pts;
            c.line(xx,nav.y+navH*.5f-half,xx,nav.y+navH*.5f+half,grey.withAlpha(120),1);
        }
        const float left=nav.x+nav.w*ui.first/n,right=nav.x+nav.w*ui.last/n;
        box({left,nav.y,right-left,nav.h},sky.withAlpha(50));
        for(float mark:{left,right}) {
            box({mark-1,nav.y,2,nav.h},sky);
            dot(mark,nav.y+nav.h*.5f,4,sky);
        }
        wtHit(nav,WT::FitTool,int(FitAction::Region),"Drag a blue edge to isolate one note. Release to refit.");
        const float lineY=top+navH+4;
        constexpr const char* bands[]={"Full range","Low","Body","Air","Vowel"};
        buttonFit(x,lineY,span*.18f,bands[ui.band],FitAction::Band,"Full, Low, Body, Air or Vowel. Vowel isolates a narrow band around 700 Hz.",iris);
        buttonFit(x+span*.18f,lineY,span*.13f,"All",FitAction::All,"Use the entire file");
        center({x+span*.31f,lineY,span*.28f,h},std::to_string(ui.first)+" - "+std::to_string(ui.last)+" ms",13,grey);
        center({x+span*.59f,lineY,span*.15f,h},"Measured",13,sky);
        center({x+span*.74f,lineY,span*.1f,h},"ARC",13,mint);
        center({x+span*.84f,lineY,span*.16f,h},ui.valid?"Err "+decimal(f.error*100,1)+"%":"",13,gold);
        const float row=bottom-h,stats=row-h-4;
        const Rect graph{x+8,lineY+h+10,span-16,std::max(18.f,stats-lineY-h-20)};
        wtGrid(graph,8,4);
        if(ui.valid && !ui.selecting) {
            const int count=std::clamp(int(graph.w),2,2048);
            const float length=float(f.measured.size());
            float y0=0,y1=0;
            for(int i=0;i<=count;++i) {
                const float t=float(i)/count,xx=graph.x+t*graph.w;
                const float m=f.measured[std::min(int(t*length),int(length)-1)];
                const float ym=graph.y+(1-m)*graph.h,yf=graph.y+(1-f.level(t*length))*graph.h;
                if(i) {
                    const float last=xx-graph.w/count;
                    box({last,ym,graph.w/count,graph.y+graph.h-ym},sky.withAlpha(37));
                    c.line(last,y0,xx,ym,sky.withAlpha(212),1.3f);
                    c.line(last,y1,xx,yf,mint,2.f);
                }
                y0=ym;y1=yf;
            }
            int i=0;
            for(auto pt:ui.handles()) {
                float xx=graph.x+graph.w*std::clamp(pt[0]/length,0.f,1.f),yy=graph.y+(1-pt[1])*graph.h;
                const Color ink=i==3?gold:mint;
                if(i==3) box({xx,graph.y,1,graph.h},gold.withAlpha(143));
                dot(xx,yy,5.5f,coal);dot(xx,yy,ui.handle==i?5.f:3.7f,ink);
                ++i;
            }
            wtHit({graph.x,graph.y,graph.w,graph.h},WT::FitTool,int(FitAction::Graph),
                "Drag onset, attack, decay / sustain, gold note-off and release. Gate length is a MIDI guide.");
            const S statsText[]={"A  "+decimal(f.attackMs,1)+" ms","D  "+decimal(f.decayMs,1)+" ms",
                "S  "+decimal(f.sustain*100,1)+"%","R  "+decimal(f.releaseMs,1)+" ms","Gate  "+decimal(f.gateMs,0)+" ms"};
            for(int j=0;j<5;++j) center({x+j*span*.2f,stats,span*.2f,h},statsText[j],13,j==4?gold:white);
            buttonFit(x+span*.64f,row,span*.18f,"Apply amp",FitAction::Amp,"Set ARC amplitude ADSR and bends in one edit",mint,true);
            buttonFit(x+span*.82f,row,span*.18f,"Apply mod",FitAction::Mod,"Set the modulation ADSR and bends in one edit",iris,true);
        }
        const bool warn=f.cropped || f.error>.13f;
        const S msg=ui.selecting?"Release to measure this selection":!ui.message.empty()?ui.message:
            f.cropped?"Edges cut the note. Include a short lead and tail.":warn?"Loose fit. Try a single note or another band.":"Drag the nodes to refine the estimate.";
        center({x,row,span*.63f,h},msg,13,warn||!ui.valid?gold:grey,false);
    }
