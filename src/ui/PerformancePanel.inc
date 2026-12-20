    static S memoryText(uint64_t bytes) {
        if(bytes==0) return "0 B";
        static constexpr const char* suffix[]={" B"," KiB"," MiB"," GiB"," TiB"};
        double n=double(bytes);
        int u=0;
        while(n>=1024 && u<4) {n/=1024;++u;}
        return num(n,u && n<100?1:0)+suffix[u];
    }
    static Color loadColor(float value) {return value>=90?coral:value>=70?gold:mint;}
    void performancePanel() {
        auto& m=s.monitor;
        const float line=35;
        const float available=std::min(h-34,std::max(410.f,h-(head-96)-24));
        const auto r=devicePickerShell(std::min(w-36,1160.f),std::min({available,780.f,309+line*std::max(4,int(p.tracks.size())+1)}),A::Performance);
        m.visible=std::max(1,int((r.h-303)/line));
        m.refresh(s,f.usage);
        m.first=std::clamp(m.first,0,m.limit());
        const float x=r.x+18,y=r.y,end=r.x+r.w-18,width=end-x;
        const auto& t=m.audio;
        const auto& usage=m.usage;
        const auto bytes=m.memory.total.total+t.bufferBytes;
        const auto percent=[](double v){return num(v,v>=100?0:1)+"%";};
        label("Performance",x,y+12,21,text,true);
        label("Ctrl+Shift+F10   /   "+num(e.exportRate())+" Hz   /   "+num(e.renderBlockSize())+" frames",x+144,y+17,13,muted,true,width-611);
        label(m.frozen?"FROZEN":t.callbacks?"LIVE":"WAITING FOR AUDIO",end-455,y+17,13,m.frozen?gold:mint,true);
        btn({end-289,y+10,106,30},m.frozen?"Resume":"Freeze",A::PerfFreeze,-1,m.frozen,gold,"Hold all readings",-1,-1,14);
        btn({end-176,y+10,129,30},"Reset peaks",A::PerfReset,-1,false,low,"Clear peaks and late buffers",-1,-1,14);

        const float col=(width+10)/4,top=y+66;
        auto metric=[&](int n,const S& title,const S& value,const S& detail,Color color) {
            const float left=x+n*col;
            box({left,top,col-10,103},background,6);
            label(title,left+13,top+10,13,low,true);
            label(value,left+13,top+30,26,color,true,col-30);
            label(detail,left+13,top+74,14,low,false,col-30);
        };
        metric(0,"AUDIO LOAD",percent(t.load),"Peak   "+percent(t.peak),loadColor(t.load));
        metric(1,"LAST BUFFER",num(t.lastMs,2)+" ms",t.budgetMs>0?"Budget   "+num(t.budgetMs,2)+" ms":"Waiting for audio",t.lastMs>t.budgetMs?coral:text);
        metric(2,"PROJECT ESTIMATE",memoryText(bytes),"Audio   "+memoryText(m.memory.total.media),lilac);
        metric(3,"APP IN RAM",usage.residentBytes?memoryText(usage.residentBytes):"Unavailable",
               usage.privateBytes?"Private   "+memoryText(usage.privateBytes):"Working set",text);
        const float plotRight=x+col-23,plotWidth=col-132;
        for(size_t i=0;i<m.history.size();++i) {
            const auto v=m.history[m.history.size()-1-i];
            const float high=std::clamp(v*.50f,2.f,50.f);
            box({plotRight-(i+1)*plotWidth/80,top+62-high,std::max(1.f,plotWidth/80-.25f),high},loadColor(v).withAlpha(190));
        }
        label("App CPU   "+(usage.cpuPercent<0?"...":percent(usage.cpuPercent)),x+3,y+181,14,low,true);
        label("Late buffers   "+std::to_string(t.late),x+col+3,y+181,14,t.late?coral:low,true,col-10);
        label("Shared audio   "+memoryText(m.memory.total.shared),x+col*2+3,y+181,14,low,true,col-10);
        label("DSP buffers   "+memoryText(t.bufferBytes),x+col*3+3,y+181,14,low,true,col-10);

        const float headY=y+211,base=headY+35;
        const float offsets[]={0,.25f,.50f,.61f,.73f,.86f,1};
        const char* columns[]={"Track","Audio load","Peak","Last ms","Audio data","Est. total"};
        box({x,headY,width,31},raised,4);
        for(int k=0;k<6;++k) {
            const Rect cell{x+width*offsets[k],headY,width*(offsets[k+1]-offsets[k]),31};
            const bool active=m.sort==k;
            if(active || cell.contains(s.mx,s.my)) box(cell,active?gold.withAlpha(21):edge,4);
            if(k==0) label("Track order",x+13,headY+6,14,active?gold:low,true);
            else center(columns[k]+S(active?"  v":""),cell,14,active?gold:low);
            zone(cell,A::PerfSort,k);
        }
        const int last=std::min(int(m.rows.size()),m.first+m.visible);
        S note="Shared audio is split between tracks. Estimates exclude undo history and plug-in private memory.";
        for(int j=m.first;j<last;++j) {
            const auto& row=m.rows[j];
            const auto& a=row.audio;
            const float ry=base+line*(j-m.first);
            const Rect strip{x,ry,width,line-2};
            const bool over=strip.contains(s.mx,s.my);
            const bool master=row.index==int(p.tracks.size());
            const Color accent=master?gold:color(row.index);
            box(strip,over?edge:s.row==row.index?accent.withAlpha(22):j%2?desk:background,3);
            box({x+1,ry+5,3,line-12},accent,1);
            label(master?"M":num(row.index+1),x+13,ry+8,14,accent,true,32);
            label(row.name,x+48,ry+7,15,text,true,width*.25f-58);
            const auto cell=[&](int k){return Rect{x+width*offsets[k],ry,width*(offsets[k+1]-offsets[k]),line-2};};
            const auto bar=cell(1);
            const float len=bar.w-85;
            box({bar.x+8,ry+13,len,7},edge,3);
            if(a.load>0) box({bar.x+8,ry+13,std::clamp(len*a.load/100,1.f,len),7},loadColor(a.load),3);
            if(a.peak>0) box({bar.x+8+std::min(a.peak/100,1.f)*len,ry+11,1,11},loadColor(a.peak));
            center(percent(a.load),{bar.x+bar.w-76,ry,76,line-2},14,loadColor(a.load));
            center(percent(a.peak),cell(2),14,a.peak>=90?coral:low,false);
            center(num(a.lastMs,3),cell(3),14,low,false);
            center(row.data.media?memoryText(row.data.media):"-",cell(4),14,low,false);
            center(memoryText(row.bytes()),cell(5),14,lilac);
            if(over) note="Open devices    /    DSP   "+memoryText(a.bufferBytes)+"    /    Shared audio   "+memoryText(row.data.shared)+"    /    Late buffers   "+std::to_string(a.late);
            zone(strip,A::PerfTrack,row.index);
        }
        const float by=y+r.h-42;
        box({x,by-8,width,1},edge);
        const bool page=m.limit()>0;
        label(note,x+1,by+6,13,low,false,width-(page?200:0));
        if(page) {
            center(num(m.first+1)+" - "+num(last)+" / "+num(m.rows.size()),{end-199,by,115,28},13,low);
            btn({end-78,by,36,28},"<",A::PerfScroll,-m.visible);
            btn({end-38,by,36,28},">",A::PerfScroll,m.visible);
        }
    }
