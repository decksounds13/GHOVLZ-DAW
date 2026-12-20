    // Keep circuit, stereo and movement controls in frequency order. The first
    // 17 parameter IDs and slots also belong to the original three-band device.
    void analogControls(Rect area,Device& device,int slot,Color tint) {
        const bool four=device.find("bands")->effectiveTarget()>=.5f;
        const int count=four?4:3;
        const bool narrowCard=area.w<350;
        const float gap=area.h<300?2.f:4.f;
        const float rowTitle=narrowCard?49.f:64.f;
        const float column=(area.w-rowTitle+gap)/count;
        const float size=narrowCard?11.5f:13.f;
        // Keep drive controls in frequency order under the transfer plots.
        const bool pairs=four && column>=166 && area.h>=444;
        const bool oneRow=area.w>=592;
        const int rows=(four?7:4)+(oneRow?1:2)-(pairs?2:0);
        const float available=area.h-(rows-1)*gap;
        const float headroom=available>std::max(350.f,rows*30.f+55)?23.f:0.f;
        const float budget=available-headroom;
        const float line=std::min(budget/rows,std::clamp(budget/(pairs?14.f:13.5f),22.f,42.f));
        const float extra=std::max(0.f,budget-rows*line);
        const float globalHeight=line+extra/(pairs?4.2f:oneRow?2.1f:3.1f);
        const float driveHeight=budget-(rows-1)*line-(globalHeight-line)*((oneRow?1:2)+(pairs?2:0));
        float y=area.y;
        auto step=[&](float height){y+=height+gap;};
        auto rowName=[&](const char* name,float height,Color ink) {
            label(name,area.x+1,y+(height-size)*.5f-1,size,ink,true,rowTitle-2);
        };
        auto bandBox=[&](int i,float height) {
            return Rect{area.x+rowTitle+i*column,y,column-gap,height};
        };
        const char* keys[]={"low","mid","upper","high"};
        const char* heads[]={"Low","Low mid","High mid","High"};
        const Color bands[]={rgb(0xe8ab72),rgb(0xe4c480),rgb(0x80cdbd),rgb(0x7db9e6)};
        const auto index=[&](int i){return four || i<2?i:3;};
        const auto percent=[](float value){return num(std::round(100*value))+"%";};
        auto control=[&](Rect r,const S& id,S caption,S help,bool knob=false) {
            auto* p=device.find(id);
            if(!p) return;
            const int param=int(p-device.params.data());
            const bool choice=!p->choices.empty(),lean=id.ends_with("Lean");
            const bool active=s.drag.action==A::Parameter && s.drag.row==s.row &&
                              s.drag.index==slot && s.drag.sub==param;
            const bool hover=active || r.contains(s.mx,s.my);
            const float target=std::clamp(p->effectiveTarget(),p->minV,p->maxV);
            float v=target;
            if(id=="midX") v=std::clamp(target,device.find("lowX")->effectiveTarget()*1.1f,
                                             device.find("highX")->effectiveTarget()/1.1f);
            float amount=(v-p->minV)/(p->maxV-p->minV);
            if(p->minV>0 && p->maxV/p->minV>100)
                amount=std::log(v/p->minV)/std::log(p->maxV/p->minV);
            S value;
            if(choice) {
                value=p->choices[std::clamp(int(std::round(v)),0,int(p->choices.size())-1)];
                if(id=="bands") value=four?"4 bands":r.w<81?"3 bands":"Classic 3";
                else if(value=="Transformer" && r.w<102) value="Iron";
                else if(value=="Console" && r.w<64) value="Desk";
            } else if(lean) value=std::abs(v)<.005f?"C":S(v<0?"L ":"R ")+num(std::round(std::abs(v)*100));
            else if(id.ends_with("Rate")) value=num(v,2)+"x";
            else if(id.ends_with("X")) value=v>=1000?num(v/1000,r.w<90?1:2)+" kHz":num(v)+" Hz";
            else if(id=="speed") value=num(v,2)+(r.w>=112 || r.h>=60?" Hz":"");
            else if(p->maxV==1) value=percent(v);
            else value=num(v,1)+(r.w>=80?" dB":"");
            const auto track=effectKnobFill(amount);
            const auto ink=hover?text:choice?gold:lean && value!="C"?(v<0?rgb(0x5ed2f4):gold):text;
            const float font=r.w<80?11.5f:r.w<105?12.5f:r.h>92?15.f:14.f;
            const bool round=knob && r.h>=62;
            box(r,hover?edge:choice?raised:round?raised.withAlpha(104):background,4);
            if(round && !caption.empty() && r.h<94 && r.w>=134) {
                const float radius=std::min(28.f,(r.h-12)*.5f);
                const float cy=r.y+r.h*.5f,field=r.x+2*radius+10;
                dial(r.x+radius+7,cy,radius,amount,track);
                center(caption,{field,cy-21,r.x+r.w-field,20},13,low,false);
                center(value,{field,cy,r.x+r.w-field,19},14,hover?text:tint);
            } else if(round) {
                const bool title=!caption.empty();
                const float radius=std::clamp(std::min(r.w-14,r.h-(title?47.f:27.f))*.5f,9.f,
                                              title?43.f:54.f);
                const float cy=r.y+r.h*.5f-(title?0.f:10.f);
                if(title) center(caption,{r.x,cy-radius-22,r.w,19},font,low,false);
                dial(r.x+r.w*.5f,cy,radius,amount,track);
                center(value,{r.x,cy+radius+2,r.w,19},font,hover?text:lean?ink:tint);
            } else {
                if(!caption.empty() && r.h>=33 && c.textWidth(caption+"  "+value,font,true)>r.w-8) {
                    center(caption,{r.x,r.y,r.w,r.h*.5f},12,low,false);
                    center(value,{r.x,r.y+r.h*.5f-1,r.w,r.h*.5f},12,ink);
                } else if(!caption.empty()) {
                    if(r.w<108 && caption=="Tolerance") caption="Tol";
                    if(r.w<108 && caption=="Output") caption="Out";
                    if(r.w<94 && caption=="Speed") caption="Rate";
                    center(caption+"  "+value,r,r.w<105?11.5f:font,ink,false);
                } else center(value,r,font,ink);
                if(choice && r.w>=63) {
                    float x=r.x+r.w-8,h=r.y+r.h*.5f;
                    c.line(x-2,h-1,x,h+1,low,1.3f);
                    c.line(x,h+1,x+2,h-1,low,1.3f);
                }
                if(!choice) {
                    const float span=r.w-6,origin=lean?.5f:0;
                    box({r.x+3,r.y+r.h-3,span,2},edge,1);
                    box({r.x+3+std::min(origin,amount)*span,r.y+r.h-3,std::abs(amount-origin)*span,2},
                        lean?(amount<.5f?rgb(0x5ed2f4):gold):track,1);
                    if(lean) box({r.x+r.w*.5f-.5f,r.y+r.h-5,1,4},muted);
                }
            }
            if(p->automated()) box({r.x+4,r.y,r.w-8,2},mint,1);
            if(active) c.strokeRect(r,gold,1);
            S hint=p->name+"   "+value+"   /   "+help;
            if(id=="midX" && v!=target) hint+="   /   Limited by outer splits";
            zone(r,A::Parameter,s.row,slot,param,hint);
        };

        if(headroom>0) {
            rowName("BAND",headroom,muted);
            for(int i=0;i<count;++i) {
                int k=index(i);
                center(!four && i==1?"Mid":heads[k],bandBox(i,headroom),size,bands[k]);
            }
            y+=headroom;
        }
        rowName("Circuit",line,low);
        for(int i=0;i<count;++i) {
            const int k=index(i);
            auto r=bandBox(i,line);
            control(r,S(keys[k])+"Flavor","","Click to cycle, right-click for previous");
            box({r.x+4,r.y+r.h-2,r.w-8,2},bands[k].withAlpha(160),1);
        }
        step(line);
        auto bandRow=[&](const char* name,const char* suffix,const char* help,float height,bool dial=false) {
            rowName(name,height,low);
            for(int i=0;i<count;++i)
                control(bandBox(i,height),S(keys[index(i)])+suffix,"",help,dial);
            step(height);
        };
        bandRow("Drive","Drive","Push this band into saturation. Zero keeps it clean.",driveHeight,true);
        if(pairs) {
            auto pair=[&](const char* title,const char* a,const char* b,const char* hintA,const char* hintB){
                rowName(title,globalHeight,low);
                for(int i=0;i<count;++i) {
                    auto l=bandBox(i,globalHeight);
                    l.w=(l.w-2)*.5f;
                    auto r=l;r.x+=l.w+2;
                    control(l,S(keys[i])+a,a,hintA,true);
                    control(r,S(keys[i])+b,b,hintB,true);
                }
                step(globalHeight);
            };
            pair("Stereo","Spread","Lean","Separate the left and right curves","Favor left or right saturation");
            pair("Drift","Motion","Rate","Set the depth of movement","Multiply the global movement speed");
        } else {
            if(four) {
                bandRow("Spread","Spread","Separate the left and right curves without changing motion",line);
                bandRow("Lean","Lean","Favor left or right saturation. Double-click to center.",line);
            }
            bandRow("Motion","Motion",four?"Set the depth of movement for this band":"Classic motion couples drift and stereo variation",line);
            if(four) bandRow("Rate","Rate","Multiply the global movement speed for this band",line);
        }
        const float split=(area.w+gap)/count;
        control({area.x,y,split-gap,line},"bands","","Switch between four bands and the original three-band sound");
        for(int i=1;i<count;++i)
            control({area.x+i*split,y,split-gap,line},i==1?"lowX":i==2 && four?"midX":"highX","",
                    "Crossover frequency in Hz. Hold Shift while dragging for fine changes.");
        step(line);
        const int columns=oneRow?6:3;
        const float span=(area.w+gap)/columns;
        auto macro=[&](int i,const char* key,const char* title,const char* tip){
            control({area.x+(i%columns)*span,y+(i/columns)*(globalHeight+gap),span-gap,globalHeight},key,title,tip,true);
        };
        macro(0,"tolerance","Tolerance","Scale all left/right differences. Zero matches both sides.");
        macro(1,"drift","Drift","Scale movement across all bands. Zero freezes drift.");
        macro(2,"speed","Speed","Base drift speed in Hz before band rate multipliers");
        macro(3,"react","React","Change saturation with signal level");
        macro(4,"mix","Mix","Blend the aligned dry and processed signals");
        macro(5,"output","Output","Adjust the final level in dB");
    }
