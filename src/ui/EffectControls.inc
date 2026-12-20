    S fxValue(Device& d,const Param& param,float v) {
        const auto& key=param.id;
        if(key=="reference") return num(v,1)+" Hz";
        if(!param.choices.empty()) return param.choices[std::clamp(int(std::round(v)),0,int(param.choices.size())-1)];
        if(key=="mono" || key=="side" || (d.type=="eq" && key.starts_with("on"))) return v>=.5f?"On":"Off";
        if(key=="timeMs") {
            const DelayTime time(v,d.find("sync")->effectiveTarget()>=.5f,p.bpm);
            return *time.division?S(time.division):num(time.ms)+" ms";
        }
        if(key=="balance") return std::abs(v)<.005f?"Center":S(v<0?"L ":"R ")+num(std::abs(v)*100);
        if(key=="phase" || (key=="offset" && d.type=="autopan")) return num(v)+" deg";
        if(key=="bits") return num(v)+" bit";
        if(key=="hold") return num(v)+" smp";
        if(key=="octaves") return num(int(v));
        if(key=="bands") return num(v);
        if(key=="scale" || key.ends_with("Attack") || key.ends_with("Release")) return val(v)+"x";
        if(key=="ratio" || key=="upRatio") return val(v)+":1";
        if(key.starts_with("q") || key=="reso") return val(v);
        if(key=="rate" && d.type=="arpeggiator") return num(240000./std::max(1.,double(p.bpm))/std::max(1.f,v))+" ms";
        if(key=="lfoRate" || key=="rate") return num(v,2)+" Hz";
        if(key=="bass" && v<.5f) return "Off";
        if(key=="freq" || key=="cutoff" || key=="hpf" || key=="bass" || key=="sideHp" || key=="sideLp" ||
           (d.type=="eq" && key.starts_with("freq")) || (d.type=="dyn" && key.size()==2 && key[0]=='f'))
            return v<1000?num(v)+" Hz":num(v/1000,2)+" kHz";
        if(key=="attack" && d.type!="transient") return val(v)+" ms";
        if(key=="length" || key=="release" || key=="lookahead") return val(v)+" ms";
        if(key=="knee" && d.type=="clipper") return num(v*100)+"%";
        if(key=="gain" || key.starts_with("gain") || key=="drive" || key=="output" || key=="makeup" ||
           key=="ceiling" || key=="range" || key=="threshold" || key=="upThreshold" || key=="floor" ||
           key=="maxBoost" || key=="knee" || key=="body" || key=="attack" ||
           key.ends_with("Gain") || key.ends_with("Down") || key.ends_with("Up"))
            return num(v,1)+" dB";
        if(param.minV>=0 && param.maxV<=2) return num(100*v)+"%";
        return val(v);
    }
    void fxGrid(Rect r,Device& d,int slot,Color tint) {
        const bool eq=d.type=="eq",dyn=d.type=="dyn";
        std::array<int,12> order{};
        int count=std::min(12,int(d.params.size()));
        for(int j=0;j<count;++j) order[j]=j;
        int page=0;
        if(eq || dyn) {
            const int tabs=eq?9:6;
            auto& pos=s.pages.try_emplace(d.id,eq?2:0).first->second;
            page=pos=std::clamp(pos,0,tabs-1);
            const float lastW=eq?43.f:0,step=(r.w-lastW)/(eq?8:6);
            constexpr const char* dynTabs[]={"Main","Curve","Split","Low","Mid","High"};
            for(int i=0;i<tabs;++i) {
                const bool last=eq && i==8;
                Rect tab{r.x+i*step,r.y,last?lastW:step-2,25};
                const S title=eq?(last?"More":num(i+1)):dynTabs[i];
                btn(tab,title,A::Page,s.row,i==page,gold,
                    eq?(last?"Phase, side monitoring and modulation":"Edit EQ band "+title):"MB Dynamics   /   "+title,
                    slot,i-page,step<46?11.5f:13.f);
                if(eq && !last && d.params[i*5].effectiveTarget()>=.5f)
                    box({tab.x+4,tab.y+21,tab.w-8,2},i==page?black:mint,1);
            }
            r.y+=30;r.h-=30;
            if(eq) {
                count=page<8?5:7;
                for(int i=0;i<count;++i) order[i]=page*5+i;
            } else {
                count=6;
                if(page==0) order={13,6,14,12,11,16};
                else if(page==1) order={7,15,10,8,9,17};
                else for(int i=0;i<6;++i) order[i]=page==2?i:18+(page-3)*6+i;
            }
        }
        // A band's switches and filters read left-to-right. Keep Glue's
        // timing controls together and avoid an orphaned full-width Mix row.
        const int cols=std::min(count,r.w>=count*114 && (eq || count<=5 || r.h<206)?count:
            count>=7 && r.w>=322?4:count==4 || count==2?2:3);
        if(cols==0) return;
        const int rows=(count+cols-1)/cols;
        const float height=(r.h-3*(rows-1))/rows;
        const float top=r.y;
        for(int j=0;j<count;++j) {
            const int i=order[j];
            auto& control=d.params[i];
            const int n=std::min(cols,count-(j/cols)*cols);
            const float dx=(r.w+4)/n;
            Rect cell{r.x+(j%cols)*dx,top+(j/cols)*(height+3),dx-4,height};
            const auto& key=control.id;
            S title=control.name;
            if(eq && page<8 && j==0) title="Band "+num(page+1);
            if(key=="side") title="Side check";
            if(dyn && i>=18) {
                constexpr const char* labels[]={"Down","Up","Gain","Atk time","Rel time","Depth"};
                title=labels[(i-18)%6];
            }
            if(key=="upThreshold") title="Up thresh";
            if(key=="threshold" && cell.w<82) title="Thresh";
            if(key=="sensitivity" && cell.w<85) title="Sense";
            if(key=="lookahead" && cell.w<85) title="Ahead";
            const bool toggle=key=="mono" || key=="side" || (eq && key.starts_with("on"));
            const bool select=!control.choices.empty() || toggle;
            const float v=std::clamp(control.effectiveTarget(),control.minV,control.maxV);
            const float value=control.minV>0 && control.maxV/control.minV>100?
                std::log(v/control.minV)/std::log(control.maxV/control.minV):
                (v-control.minV)/(control.maxV-control.minV);
            auto display=fxValue(d,control,v);
            const bool hot=cell.contains(s.mx,s.my);
            const auto col=effectKnobFill(value);
            const float size=dx<95?12.5f:height>=120?15.f:14.f;
            box(cell,hot?edge:raised.withAlpha(select?175:88),4);
            if(control.automated()) box({cell.x+4,cell.y,cell.w-8,2},mint,1);
            if(height<63) {
                center(title,{cell.x,cell.y+1,cell.w,height*.48f},size,low,false);
                center(display,{cell.x,cell.y+height*.48f-2,cell.w,height*.52f},size,select?gold:text);
                if(!select) box({cell.x+3,cell.y+height-4,(cell.w-6)*value,2},col,1);
            } else {
                const float radius=std::clamp(std::min(height-46,cell.w-12)*.5f,9.f,52.f);
                const float cy=cell.y+height*.5f;
                center(title,{cell.x,cy-radius-22,cell.w,19},size,low,false);
                if(select) {
                    const float bw=std::min(148.f,cell.w-8);
                    Rect b{cell.x+(cell.w-bw)*.5f,cy-8,bw,25};
                    box(b,toggle && v>=.5f?mint:background,4);
                    center(display,b,size,toggle && v>=.5f?black:gold);
                    if(!toggle && b.w>c.textWidth(display,size,true)+25)
                        center(">",{b.x+b.w-16,b.y,14,b.h},12,low);
                } else {
                    dial(cell.x+cell.w*.5f,cy,radius,value,col);
                    center(display,{cell.x,cy+radius+2,cell.w,19},size,hot?text:tint);
                }
            }
            S tip=control.name+"   /   "+display;
            if(!control.choices.empty()) tip+="   /   Click to cycle, Alt + right-click to automate";
            else if(toggle) tip+="   /   Click to toggle, right-click to automate";
            else tip+="   /   Shift for fine control, double-click to reset, right-click to automate";
            zone(cell,A::Parameter,s.row,slot,i,tip);
        }
    }
