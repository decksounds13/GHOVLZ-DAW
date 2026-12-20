    void guitarPanel() {
        const auto r=s.dock;
        auto& book=s.guitar;
        const double q=e.playhead();
        const float x=r.x+9,y=r.y+5,end=w-9;
        box(r,desk);
        const TabPart empty;
        const auto& part=book.parts.empty()?empty:book.parts[book.part];
        const auto& tuning=book.strings();
        const int strings=int(tuning.size());
        const int setup=book.setup();
        const auto& choices=neckSetups();
        const S rig=setup<0?"Custom tuning":choices[setup].name;
        const int index=part.active(q),section=book.section(q);
        const TabHit* now=index>=0?&part.hits[index]:nullptr;
        const int count=int(book.parts.size());
        const auto tint=book.part%2?mint:gold;
        float hx=x;
        if(!count){label("GUITAR TAB",x+9,y+5,14,gold,true);hx+=118;}
        else if(count<=2){
            for(int k=0;k<count;k++){
                btn({hx,y,89,25},book.parts[k].name,A::GuitarPart,k,k==book.part,k?mint:gold,"Follow "+book.parts[k].name,-1,-1,13);
                hx+=93;
            }
        }else{
            btn({hx,y,25,25},"<",A::GuitarPart,(book.part+count-1)%count,false,tint,"Previous part");
            center(part.name,{hx+26,y,124,25},14,tint);
            btn({hx+152,y,25,25},">",A::GuitarPart,(book.part+1)%count,false,tint,"Next part");
            hx+=183;
        }
        btn({hx,y,55,25},"MIDI",A::GuitarPhrase,0,false,mint,"Map selected MIDI clip to these strings",-1,-1,13);
        hx+=66;
        const bool sections=!book.sections.empty()&&!part.generated;
        if(sections && (!count || end-hx>=476)){
            const auto prev=std::clamp(section-(section>=0 && q<book.sections[section].first+.3?1:0),0,int(book.sections.size())-1);
            btn({hx,y,25,25},"<",A::GuitarSection,prev,false,tint,"Go to start of section, then previous section");
            center(section<0?"Pickup":book.sections[section].second,{hx+26,y,107,25},14,text);
            if(section+1<int(book.sections.size()))btn({hx+135,y,25,25},">",A::GuitarSection,section+1,false,tint,"Next section");
            hx+=170;
        }
        if(count && end-hx>=304) {
            const bool active=e.tabMonitor.active();
            const float room=end-hx-182;
            const float toggle=room>230?84:57;
            btn({hx,y,toggle,25},active?(room>230?"Tab on":"On"):(room>230?"Hear tab":"Hear"),
                A::GuitarSound,0,active,mint,"Play this tab through headphones or speakers. Space stops playback.",-1,-1,13);
            hx+=toggle+4;
            const bool step=room>304;
            const float wide=std::min(213.f,room-toggle-4-(step?58:0));
            if(step){
                btn({hx,y,25,25},"<",A::GuitarSound,4,false,tint,"Previous sound",-1,-1,13);
                hx+=29;
            }
            const S voice=(s.guitarBank?"ARC  /  ":"")+s.guitarSoundName();
            btn({hx,y,wide,25},s.guitarSoundOpen?"Done":wide>=138?voice:"Sound",A::GuitarSound,1,s.guitarSoundOpen,tint,
                "Tab sound   /   Sampler, ARC, preset and monitor level",-1,-1,13);
            hx+=wide+4;
            if(step) {
                btn({hx,y,25,25},">",A::GuitarSound,4,false,tint,"Next sound",1,-1,13);
                hx+=29;
            }
            if(end-hx>241 && !s.guitarSoundOpen) {
                btn({hx,y,54,25},"Solo",A::GuitarSound,6,e.tabMonitor.isolated.load(),mint,
                    "Hear just the tab during audition. Project solos stay unchanged.",-1,-1,13);
                hx+=62;
            }
        }
        if(end-hx>475) label(part.generated?"MIDI fingering":book.title,hx+5,y+5,14,low,true,end-hx-364);
        if(end-hx>344)center(rig,{end-342,y,161,25},13,mint);
        btn({end-176,y,26,25},"-",A::GuitarZoom,-1,false,tint,"Show more beats");
        btn({end-146,y,26,25},"+",A::GuitarZoom,1,false,tint,"Enlarge the tab");
        btn({end-111,y,72,25},s.guitarSettings?"Done":"Neck",A::GuitarNeck,0,s.guitarSettings,tint,
            "Instrument, tuning and appearance",-1,-1,14);
        btn({end-32,y,32,25},"x",A::Panel,4,false,tint,"Close guitar dock");
        const float split=x+(end-x)*.515f,top=y+33,bottom=r.y+r.h-9;
        const float y0=top+26,neckHeight=bottom-19-y0;
        const float step=neckHeight/strings,first=y0+.5f*step;
        const float tx=x+32,te=split-8;
        box({x,top,split-x-2,bottom-top},black,5);
        static constexpr float zooms[]{39,58,78,101};
        const float px=s.guitarPixels=zooms[s.guitarZoom];
        const float cursor=tx+(te-tx)*.27f;
        s.guitarCursor=cursor;
        const double q0=q-(cursor-tx)/px,q1=q+(te-cursor)/px;
        const auto drawX=[&](double t){return cursor+float(t-q)*px;};
        const auto stringY=[&](int string){return first+(strings-1-string)*step;};
        const char* names[]={"C","C#","D","Eb","E","F","F#","G","Ab","A","Bb","B"};
        const float rad=std::min(11.f,step*.44f);
        if(s.guitarSoundOpen && count) {
            const bool list=split-x>538;
            const float col=x+68,avail=list?std::clamp((split-x)*.42f-48,218.f,317.f):split-col-10;
            const float rowH=std::min(46.f,(bottom-top-8)/4.f);
            const float py=top+(bottom-top-rowH*4)*.5f+(rowH-26)*.5f;
            const float half=(avail-4)*.5f;
            label("Voice",x+9,py+5,12,low,true);
            btn({col,py,half,26},"Sampler",A::GuitarSound,2,!s.guitarBank,tint,"Recorded guitars",0,-1,13);
            btn({col+half+4,py,half,26},"ARC",A::GuitarSound,2,s.guitarBank!=0,tint,"Synth presets",1,-1,13);
            auto choose=[&](int row,S caption,int cmd,S value,float space,int change){
                const auto cy=py+rowH*row;
                label(caption,x+9,cy+5,12,low,true);
                btn({col,cy,26,26},change==1?"<":"-",A::GuitarSound,cmd,false,tint,caption+" down",-change,-1,13);
                center(value,{col+28,cy,space-56,26},13,text);
                btn({col+space-26,cy,26,26},change==1?">":"+",A::GuitarSound,cmd,false,tint,caption+" up",change,-1,13);
            };
            if(s.guitarBank) choose(1,"Bank",3,arcBankNames[s.guitarBank-1],avail,1);
            else {
                label("Bank",x+9,py+rowH+5,12,low,true);
                center("Sampled guitars",{col,py+rowH,avail,26},13,mint);
            }
            choose(2,"Preset",4,s.guitarSoundName(),avail,1);
            choose(3,"Level",5,num(s.guitarVolume)+"%",avail-64,5);
            btn({col+avail-58,py+3*rowH,58,26},"Solo",A::GuitarSound,6,e.tabMonitor.isolated.load(),mint,
                "Hear just the tab. No change to track routing.",-1,-1,13);
            if(list) {
                const float firstX=col+avail+27;
                const int slots=s.guitarSoundCount();
                const int cols=slots>4 && split-firstX>380?2:1;
                const int perPage=cols*4,start=s.guitarPatch/perPage*perPage;
                const float cell=(split-firstX-5)/cols;
                box({firstX-14,py-2,1,rowH*3+30},edge);
                for(int n=start;n<std::min(slots,start+perPage);++n) {
                    const int id=n-start;
                    const auto name=s.guitarSoundName(n);
                    const bool pairs=cols==2 && !s.guitarBank;
                    const int column=pairs?id%2:id/4;
                    const float row=pairs?id/2+.5f:float(id%4);
                    btn({firstX+cell*column,py+row*rowH,cell-6,26},name,A::GuitarSound,4,s.guitarPatch==n,tint,
                        name=="DI + Track NAM"?"Copy the linked guitar's amp and cab for tab playback":"Preview sound   /   "+name,n-s.guitarPatch,-1,13);
                }
                if(slots>perPage && py-top>27)
                    label("PRESETS   /   "+num(start+1)+" - "+num(std::min(slots,start+perPage))+" of "+num(slots),
                        firstX,py-23,12,low,true);
            }
        }else if(s.guitarSettings){
            const float col=x+72,avail=split-col-10;
            const float rowH=std::min(45.f,(bottom-top-8)/5.f);
            const float py=top+(bottom-top-5*rowH)*.5f+(rowH-26)*.5f;
            label("Tuning",x+9,py+5,12,low,true);
            btn({col,py,24,26},"<",A::GuitarNeck,1,false,tint,"Previous tuning",
                setup<=0?int(choices.size())-1:setup-1,-1,13);
            center(rig,{col+25,py,avail-111,26},13,text);
            btn({col+avail-85,py,24,26},">",A::GuitarNeck,1,false,tint,"Next tuning",
                (setup+1)%int(choices.size()),-1,13);
            btn({col+avail-56,py,56,26},"Reset",A::GuitarNeck,1,false,tint,"Restore original tuning and grips",-1,-1,12);
            auto group=[&](int row,int option,S caption,std::initializer_list<const char*> options,int value){
                float by=py+rowH*row,cw=(avail+4)/float(options.size());
                label(caption,x+9,by+5,12,low,true);
                int k=0;
                for(auto title:options){
                    btn({col+cw*k,by,cw-4,26},title,A::GuitarNeck,option,value==k,tint,title,k,-1,cw<70?11:13);
                    k++;
                }
            };
            group(1,5,"Style",{"Modern","Realistic"},s.guitarRealistic?1:0);
            if(s.guitarRealistic)group(2,2,"Finish",{"Rosewood","Maple","Ebony"},s.guitarWood);
            else label("Choose Realistic to show wood finishes.",col,py+2*rowH+6,12,muted,false,avail);
            group(3,3,"Dots",{"Fingers","Notes","Frets"},s.guitarLegend);
            group(4,4,"Frets",{"8","12","16","24"},s.guitarSpan);
        }else if(!count){
            center("Drop a .ghtab.json file here",{x,top+20,split-x,30},16,text);
            center("Or select a MIDI clip and map its notes.",{x,top+55,split-x,25},13,low);
            btn({x+(split-x)*.5f-83,top+96,166,30},"Map selected MIDI",A::GuitarPhrase,0,true,gold);
        }else{
        const double beat=4./std::max(p.denominator,1);
        for(int k=std::max(0,int(std::ceil(q0/beat)));k*beat<=q1;k++){
            const auto xx=drawX(k*beat);
            const bool bar=k%std::max(1,p.numerator)==0;
            box({xx,y0,1,neckHeight},bar?muted.withAlpha(125):edge.withAlpha(135));
            if(bar&&xx<te-28) label(num(1+k/std::max(1,p.numerator)),xx+3,top+5,12,low,true);
        }
        for(int string=0;string<strings;string++){
            float sy=stringY(string);
            center(names[tuning[string]%12],{x+2,sy-9,25,18},12,low);
            c.line(tx,sy,te,sy,edge,.9f+float(strings-1-string)*.09f);
        }
        box({cursor-10,top+1,20,bottom-top-2},tint.withAlpha(16),4);
        box({cursor-.7f,top,1.4f,bottom-top},tint);
        auto it=std::lower_bound(part.hits.begin(),part.hits.end(),q0,[](const TabHit& a,double t){return a.q+a.length<t;});
        for(;it!=part.hits.end()&&it->q<q1;++it){
            float at=drawX(it->q),tail=std::min(te,drawX(it->q+it->length));
            bool live=now==&*it;
            for(int string=0;string<strings;string++) if(it->frets[string]>=0){
                const float sy=stringY(string);
                if(tail>std::max(tx,at+3))box({std::max(tx,at+3),sy-1,tail-std::max(tx,at+3),2},tint.withAlpha(live?195:73));
            }
            if(at<tx+8 || at>te-8) continue;
            if(!it->touch.empty() && at>tx+14 && at<te-14 && (it==part.hits.begin() || it->touch!=(it-1)->touch || it->touch==">" || (it->q-(it-1)->q)*px>=42))
                center(it->touch,{at-17,bottom-17,34,16},11,live?tint:muted);
            for(int string=0;string<strings;string++) if(it->frets[string]>=0){
                const float sy=stringY(string),dw=it->frets[string]>9?19:16;
                box({at-dw*.5f,sy-rad,dw,rad*2},live?tint:black,4);
                center(num(it->frets[string]),{at-dw*.5f-1,sy-rad,dw+2,rad*2},rad>8?13:11,live?black:it->q<q?muted:text);
            }
        }
        zone({tx,top,te-tx,bottom-top},A::GuitarSeek,-1,-1,-1,"Click a fret to seek   /   Wheel to zoom");
        }
        const float nx=split+6,ns=nx+49,nw=end-ns-9;
        box({nx,top,end-nx,bottom-top},background,5);
        label("FRETBOARD",nx+10,top+5,12,low,true);
        const TabHit* hint=now;
        if(!hint){
            auto upcoming=std::lower_bound(part.hits.begin(),part.hits.end(),q,[](const TabHit& a,double t){return a.q<t;});
            if(upcoming!=part.hits.end())hint=&*upcoming;
        }
        if(hint) {
            S chord=hint->chord;
            if(chord.empty())for(int n=0;n<strings;n++) if(hint->frets[n]>=0){
                if(!chord.empty())chord+=" ";
                chord+=names[(tuning[n]+hint->frets[n])%12];
            }
            label((now?"":"Next  ")+chord,nx+100,top+3,15,tint,true,end-nx-(nw>445?298:115));
        }
        if(nw>445)label(s.guitarLegend==0?"1 index   2 middle   3 ring   4 little":s.guitarLegend==1?"Pitch names":"Fret numbers",end-190,top+5,11,muted,true,185);
        static constexpr int widths[]{44,51,58,40,47,55,63},tapers[]{11,11,11,15,16,17,18};
        int model=setup>=0?choices[setup].model:strings<=5?strings-1:strings-6;
        int countF=std::array{8,12,16,24}[s.guitarSpan];
        int last=hint?*std::max_element(hint->frets.begin(),hint->frets.end()):0;
        int lo=last>countF?std::min(24-countF,4*((last-countF+3)/4)):0;
        if(hint)for(int fret:hint->frets)if(fret>0&&fret<=lo){
            countF=std::max(countF,last-fret+1);lo=last-countF;break;
        }
        const auto mm=[&](int f){return s.guitarRealistic?640.f*(1.f-std::exp2(-f/12.f)):20.f*f;};
        const float left=mm(lo)-(lo?1.5f:6.f),right=mm(lo+countF)+2;
        const float span=right-left;
        const auto xFor=[&](float p){return ns+nw*(p-left)/span;};
        const float body=widths[model]+tapers[model]*right/480.f+2;
        // Crop the orthographic studio render to the same absolute fret coordinates.
        const float imageH=std::min(neckHeight,nw*body/span*1.64f);
        const float cy=y0+neckHeight*.5f;
        const float displayH=s.guitarRealistic?std::max(imageH,std::min(neckHeight,strings*18.f)):neckHeight;
        const auto syFor=[&](float x,int str){
            if(!s.guitarRealistic)return stringY(str);
            const float spread=widths[model]-8+tapers[model]*x/480.f;
            return cy+(.5f-float(str)/(strings-1))*spread*displayH/body;
        };
        bool studio=false;
        if(s.guitarRealistic&&s.guitarWood>=0&&s.guitarWood<3) {
            static std::array<Image,3> art;
            static std::array<bool,3> attempted{};
            static const char* finish[]={"Rosewood","Maple","Ebony"};
            auto& image=art[s.guitarWood];
            if(!attempted[s.guitarWood]){
                attempted[s.guitarWood]=true;
                image=loadImageRgba(assetDirectory()+"/Necks-"+finish[s.guitarWood]+".png");
            }
            if(image.w==2400&&image.h==3024){
                studio=true;
                const float ht=std::round(body*2.4f)*2;
                const Rect src{std::round((10+left)*4.8f),model*432.f+216-ht*.5f,std::round(span*4.8f),ht};
                c.drawImage(image,src,{ns,cy-displayH*.5f,nw,displayH});
            }
        }
        if(!studio) {
            box({ns,cy-displayH*.5f,nw,displayH},desk,3);
            for(int i=lo+1;i<=lo+countF;i++) {
                float cx=xFor(.5f*(mm(i)+mm(i-1)));
                if(i%12==0)for(float j:{-.21f,.21f})c.fillEllipse(cx,cy+displayH*j,3,3,muted);
                else if(i%12==3||i%12==5||i%12==7||i%12==9)c.fillEllipse(cx,cy,3,3,muted);
                box({xFor(mm(i)),cy-displayH*.5f,1.4f,displayH},muted.withAlpha(150));
            }
            if(!lo)box({xFor(0)-2,cy-displayH*.5f,3,displayH},low);
            for(int j=0;j<strings;j++)
                c.line(ns,syFor(left,j),ns+nw,syFor(right,j),muted,.85f+(strings-1-j)*.23f);
        }
        for(int i=lo+1;i<=lo+countF;i++){
            float fx=xFor(.5f*(mm(i)+mm(i-1)));
            bool dense=nw*(mm(i)-mm(i-1))/span<19;
            if(!dense||i%2==0)center(num(i),{fx-11,cy+displayH*.5f+1,22,17},11,i%12==0?tint:low);
        }
        const auto fingers=hint?hint->fingers():Grip{};
        for(int j=0;j<strings;j++){
            int fret=hint?hint->frets[j]:-1;
            float sy=syFor(left,j);
            center(names[tuning[j]%12],{nx+1,sy-9,24,18},11,low);
            if(fret<0){if(hint)center("x",{ns-23,sy-9,21,18},11,muted);continue;}
            float at=.5f*(mm(fret)+mm(fret-1));
            float cx=fret==0?ns-13:xFor(at);
            if(fret)sy=syFor(at,j);
            S name=s.guitarLegend==1?names[(tuning[j]+fret)%12]:num(s.guitarLegend==2?fret:fingers[j]);
            const float dot=!s.guitarRealistic?rad:std::clamp((widths[model]-8)*displayH/body/(strings-1)*.47f,6.5f,11.f);
            c.fillEllipse(cx,sy,dot+1.4f,dot+1.4f,black);
            c.fillEllipse(cx,sy,dot,dot,now?tint:edge);
            center(name,{cx-11,sy-9,22,18},name.size()>1?10:dot<8?11:13,now?black:tint);
        }
    }

