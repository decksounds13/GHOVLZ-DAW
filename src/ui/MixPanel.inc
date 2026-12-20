    void mixPanel() {
        const auto& m=s.analysis;
        const bool busy=bool(m.job);
        const auto r=devicePickerShell(836,570,A::MixClose);
        const float x=r.x+22,y=r.y,field=x+119;
        label(m.output==1?"Split stems":"Mix to MIDI",x,y+12,22,text,true);
        label(num(p.bpm)+" BPM   /   Original timing",x+514,y+16,15,low,true,225);
        auto choice=[&](float left,float top,float width,S title,A a,int i,bool on,Color tint=gold) {
            btn({left,y+top,width,32},title,busy?A::None:a,i,on,tint,{},-1,-1,14);
        };
        choice(x+151,9,83,"MIDI",A::MixOutput,0,m.output==0,mint);
        choice(x+239,9,94,"Stems",A::MixOutput,1,m.output==1,mint);
        choice(x+338,9,128,"MIDI + stems",A::MixOutput,2,m.output==2,mint);
        label("Source",x,y+71,16,text,true);
        choice(field,63,145,"Full mix",A::MixSource,0,m.source==0);
        choice(field+151,63,148,"Audio clip",A::MixSource,1,m.source==1);
        choice(field+305,63,129,"WAV file...",A::MixFile,2,m.source==2);
        label(m.source==0?"Arrangement with FX":m.source==1?
            (s.selected() && !s.selected()->mediaId.empty()?s.selected()->name:"Select an audio clip"):m.fileName,
            field+447,y+72,14,low,false,225);
        label("Detection",x,y+112,16,text,true);
        const char* levels[]={"Strict","Balanced","Sensitive"};
        for(int j=0;j<3;++j) choice(field+110*j,104,104,levels[j],A::MixSensitivity,j,m.sensitivity==j,mint);
        if(m.output==0) {
            choice(field+418,104,137,"Stem assist",A::MixAssist,1,m.assisted,mint);
            choice(field+560,104,113,"Direct",A::MixAssist,0,!m.assisted);
        } else label("Stem assist on   /   Runs locally",field+394,y+113,14,mint,false,278);
        box({x,y+151,792,1},edge);
        const Color inks[]={gold,mint,lilac};
        if(m.output==1) {
            label("STEREO SEPARATION",x,y+167,14,text,true);
            label("Vocals stay with Music. Toggle the stems you want to keep.",x+196,y+166,15,low);
            constexpr const char* titles[]={"Drums","Bass","Music"};
            constexpr const char* desc[]={"Percussion","Low tones","Remainder"};
            for(int j=0;j<3;++j) {
                const auto tint=m.keepStem[j]?inks[j]:muted;
                const float top=y+197+j*90;
                choice(x,top-y+10,109,titles[j],A::MixStem,j,m.keepStem[j],inks[j]);
                center(desc[j],{x,top+45,109,23},13,low);
                box({field,top,673,80},background,5);
                if(m.hasStems()) {
                    const auto& peaks=m.result.peaks[j];
                    const float peak=*std::max_element(peaks.begin(),peaks.end());
                    for(int n=0;n<288;++n) {
                        float v=std::max(.6f,34.f*peaks[n]/std::max(.01f,peak));
                        box({field+7+2.f*n,top+40-v,1.7f,2*v},tint);
                    }
                    center(peak>1.e-6f?num(20*std::log10(peak),1)+" dB":"Silent",{field+586,top+27,86,26},14,tint);
                } else {
                    box({field+8,top+40,657,1},edge);
                }
            }
        } else {
        label("Drum map",x,y+174,16,text,true);
        choice(field,166,211,"Modern & Massive  /  Halpern",A::MixMap,0,m.map==halpernMap);
        choice(field+216,166,112,"M&M  /  GGD",A::MixMap,3,m.map==ggdMap);
        choice(field+333,166,102,"M&M  /  GM",A::MixMap,4,m.map==massiveGmMap);
        choice(field+440,166,105,"M&M 2",A::MixMap,1,m.map==massive2Map);
        choice(field+550,166,123,"General MIDI",A::MixMap,2,m.map==gmMap);
        int focus=-1;
        std::array<int,8> counts{},kept{};
        for(auto& n:m.result.notes[0]) {
            auto iter=std::find(halpernMap.begin(),halpernMap.end(),n.pitch);
            if(iter!=halpernMap.end()) {
                const auto j=iter-halpernMap.begin();
                ++counts[j];
                if(m.keepDrum(n)) ++kept[j];
            }
        }
        for(int j=0;j<8;++j) {
            const float xx=x+j*99.5f;
            Rect key{xx,y+211,95,98};
            if(key.contains(s.mx,s.my)) focus=j;
            bool duplicate=false;
            for(int k=0;k<8;++k) if(k!=j && m.enabled[k] && m.map[k]==m.map[j]) duplicate=true;
            const auto tint=!m.enabled[j]?muted:duplicate?coral:gold;
            box(key,key.contains(s.mx,s.my)?raised:background,4);
            box({xx+3,y+212,89,2},m.enabled[j]?gold.withAlpha(130):muted,1);
            center(S(drumNames[j]),{xx,y+215,95,18},14,m.enabled[j]?text:muted);
            center(num(m.map[j]),{xx,y+233,95,25},19,tint);
            const auto hits=kept[j]==counts[j]?num(counts[j])+" hits":num(kept[j])+" / "+num(counts[j]);
            center(!m.enabled[j]?"Off":m.result.lengthQ>0?hits:"MIDI",{xx,y+258,95,17},12,low);
            const int floor=m.minVelocity[j];
            const auto ink=m.enabled[j] && floor?gold:low;
            center(floor?"Min vel "+num(floor):"Min vel off",{xx,y+277,95,17},12,ink);
            box({xx+5,y+298,85,3},edge,1);
            const float pos=85.f*floor/127;
            if(pos>0) box({xx+5,y+298,pos,3},ink,1);
            box({xx+3+pos,y+295,4,9},ink,1);
            if(!busy) {
                zone({xx,y+211,95,23},A::MixVoice,j);
                zone({xx,y+234,95,26},A::MixKey,j);
                zone({xx,y+260,95,16},A::MixVoice,j);
                zone({xx,y+276,95,33},A::MixMinVelocity,j);
            }
        }
        const bool onKey=focus>=0 && s.my>=y+234 && s.my<y+260;
        S tip=onKey?"Left / right-click to change the note by one. Hold Shift for octaves.":
            focus>=0 && s.my<y+276?"Click the drum name to keep or exclude its hits. The preview highlights this drum.":
            m.result.lengthQ>0 && focus<0?"Drag a note preview to Arrange. The drop follows the active drum map and filters.":
            "Drag a bar to filter softer hits. Use the wheel for fine steps or right-click to reset.";
        label(focus>=0?S(drumNames[focus]):"PREVIEW",x,y+321,14,text,true);
        label(tip,field,y+321,14,low,false,674);
        const char* parts[]={"Drums","Bass","Melody"};
        for(int j=0;j<3;++j) {
            float yy=y+350+j*39;
            const auto& notes=m.result.notes[j];
            auto tint=m.include[j]?inks[j]:muted;
            choice(x,yy-y,110,parts[j],A::MixPart,j,m.include[j],inks[j]);
            box({field,yy,578,32},background,3);
            for(int k=1;k<16;++k) box({field+578*k/16.f,yy,1,32},whiteGlass(k%4?10:26));
            if(m.result.lengthQ>0) {
                int count=0;
                for(auto& n:notes) {
                    if(j==0 && !m.keepDrum(n)) continue;
                    ++count;
                    float px=field+float(578*n.startQ/m.result.lengthQ);
                    const int voice=j==0?int(std::find(halpernMap.begin(),halpernMap.end(),n.pitch)-halpernMap.begin()):-1;
                    const float py=j==0?yy+28-voice*3.8f:
                        yy+27-23*std::clamp((n.pitch-(j==1?21.f:51.f))/(j==1?29.f:41.f),0.f,1.f);
                    const bool dim=j==0 && focus>=0 && focus!=voice;
                    const float width=std::min(field+578-px,std::max(1.5f,float(578*n.lengthQ/m.result.lengthQ)));
                    if(width>0) box({px,py,width,3},tint.withAlpha(dim?28:int(80+175*n.velocity)));
                }
                center(num(count)+(j?" notes":" hits"),{field+581,yy,92,32},14,tint);
                if(!busy && count && m.include[j] && (j || m.validMap())) {
                    const Rect strip{field,yy,578,32};
                    if(strip.contains(s.mx,s.my)) box(strip,mint.withAlpha(20),3);
                    zone(strip,A::MidiFileDrag,-1,j,-1,"Drag this part to Arrange");
                }
            }
        }
        }
        if(busy) {
            const int stage=m.job->stage.load();
            const float ratio=std::clamp((stage+m.job->progress.load())/4,0.f,1.f);
            const char* stages[]={"Preparing audio","Separating drums, bass and music","Detecting drums","Tracing bass and melody"};
            label(m.job->cancel?"Cancelling...":S(stages[stage])+"   /   "+num(int(100*ratio))+"%",x,y+476,15,mint,true);
            box({x,y+505,792,3},edge);box({x,y+505,792*ratio,3},mint);
            btn({x+657,y+519,135,35},"Cancel",A::MixClose);
            return;
        }
        const bool ready=m.canAdd();
        S help=m.message;
        if(help.empty()) help=m.output!=1 && !m.validMap()?"Assign a different MIDI number to each drum.":ready?
            (m.output==1?"New project mutes the source and plays the selected stems. Add here keeps existing tracks.":
             m.output==2?"New project plays Drum Machine and ARC. The source and selected stems start muted.":
             "New project mutes the source and plays the MIDI through Drum Machine and ARC."):
            m.result.lengthQ>0?"Select at least one part.":"Uses project tempo. Full mix follows mutes and ignores solos. Audio clip uses the dry source.";
        label(help,x,y+478,15,m.output!=1 && !m.validMap()?coral:low,false,792);
        box({x,y+505,792,1},edge);
        btn({x,y+519,70,35},"Close",A::MixClose);
        btn({x+76,y+519,100,35},m.result.lengthQ>0?"Reanalyze":"Analyze",A::MixStart,-1,!ready,gold);
        if(m.output!=1 && m.any() && m.validMap()) btn({x+182,y+519,99,35},"Save .mid...",A::MixSave);
        if(m.output!=0 && m.hasStems() && std::any_of(m.keepStem.begin(),m.keepStem.end(),[](bool v){return v;}))
            btn({x+287,y+519,109,35},"Save WAVs...",A::SaveStems);
        if(ready) {
            if(m.output!=1 && m.any() && m.validMap()) btn({x+402,y+519,98,35},"Rebuild",A::MixRebuild,-1,false,gold,
                "Review a new arrangement with Studio Assistant using the selected MIDI parts");
            btn({x+508,y+519,122,35},"Add here",A::MixInsert);
            btn({x+636,y+519,156,35},"New project",A::MixNew,-1,true,mint);
        } else center("Analyze to preview the result",{x+515,y+519,277,35},15,low);
    }
