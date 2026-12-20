    // Keep all band controls aligned with the transfer plots. In a short rack
    // the same hit targets become value strips, so no parameter is paged out.
    void tapeControls(Rect area,Device& d,int slot,Color tint) {

        auto paint=[&](Rect cell,int id,S title,bool strip=false) {
            auto& p=d.params[id];
            const float v=std::clamp(p.effectiveTarget(),p.minV,p.maxV);
            float amount=(v-p.minV)/(p.maxV-p.minV);
            if(p.minV>0 && p.maxV/p.minV>100)
                amount=std::log(v/p.minV)/std::log(p.maxV/p.minV);
            const bool choice=!p.choices.empty();
            S value;
            if(choice) value=p.choices[std::clamp(int(std::round(v)),0,int(p.choices.size())-1)];
            else if(p.maxV==1) value=num(int(std::round(v*100)))+"%";
            else value=num(v,1)+" dB";
            auto fill=effectKnobFill(amount);
            const bool hover=cell.contains(s.mx,s.my);
            if(hover || choice || strip) box(cell,hover?edge:raised,4);
            if(p.automated()) box({cell.x+5,cell.y+1,cell.w-10,2},mint,1);
            const float font=cell.w<94?12.f:14.f;
            if(!strip && cell.h>=64) {
                const float radius=std::clamp(std::min(cell.h-46,cell.w-14)*.5f,9.f,46.f);
                const float cy=cell.y+cell.h*.5f;
                center(title,{cell.x,cy-radius-22,cell.w,19},font,low,false);
                if(choice) {
                    for(int i=0;i<3;++i)
                        box({cell.x+cell.w/2-24+17*i,cell.y+cell.h*.5f-3,14,6},
                            int(std::round(v))==i?gold:muted,2);
                } else {
                    dial(cell.x+cell.w*.5f,cy,radius,amount,fill);
                }
                center(value,{cell.x,cy+radius+2,cell.w,19},font,tint);
            } else {
                const float size=cell.w>=118?13.f:12.f;
                if(c.textWidth(title+"  "+value,size,true)<cell.w-6)
                    center(title+"  "+value,cell,size,text,false);
                else {
                    center(title,{cell.x,cell.y,cell.w,cell.h*.5f},12,low,false);
                    center(value,{cell.x,cell.y+cell.h*.5f-2,cell.w,cell.h*.5f},12,text);
                }
                box({cell.x+3,cell.y+cell.h-3,cell.w-6,2},edge,1);
                if(amount>0) box({cell.x+3,cell.y+cell.h-3,(cell.w-6)*amount,2},fill,1);
            }
            zone(cell,A::Parameter,s.row,slot,id,p.name+"   /   "+value+
                 (choice?"   /   Click to cycle   /   Alt+right-click to automate":
                         "   /   Drag to adjust   /   Right-click to automate"));
        };
        if(area.w>=660 && area.h<410) {
            const float dx=(area.w+4)/6,dy=(area.h+4)/2;
            constexpr const char* names[]={"Speed","Drive","Bias","Memory","Bump","HF loss",
                                           "Wow","Flutter","Wear","Hiss","Output","Mix"};
            for(int i=0;i<12;++i)paint({area.x+i%6*dx,area.y+i/6*dy,dx-4,dy-4},i,names[i]);
            return;
        }
        const float col=(area.w+4)/3;
        auto row=[&](float y,float height,int a,int b,int k,const char* l,const char* m,const char* h,bool strip=false) {
            paint({area.x,y,col-4,height},a,l,strip);
            paint({area.x+col,y,col-4,height},b,m,strip);
            paint({area.x+2*col,y,col-4,height},k,h,strip);
        };
            const float line=(area.h+4)/4;
            for(int i=1;i<4;++i) box({area.x,area.y+i*line-2,area.w,1},edge);
            row(area.y,line-4,0,1,2,"Speed","Drive","Bias");
            row(area.y+line,line-4,3,4,5,"Memory","Bump","HF loss");
            row(area.y+2*line,line-4,6,7,8,"Wow","Flutter","Wear");
            row(area.y+3*line,line-4,9,10,11,"Hiss","Output","Mix");

    }
