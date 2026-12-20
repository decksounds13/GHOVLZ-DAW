    // The mixer and its dock share the same reverse view of the routing graph.
    // Only direct paths are shown. A child's contribution through a group is
    // already included in the group strip when inspecting Master.
    static bool possibleSource(const Track& from,const Track& bus) {
        return &from!=&bus && from.type!=TrackType::Master &&
            (from.type!=TrackType::Return || bus.type==TrackType::Master);
    }
    static int sendIndex(const Track& from,const Track& bus) {
        for(int k=0;k<int(from.sends.size());++k)
            if(from.sends[k].target==bus.id) return k;
        return -1;
    }
    static bool feedsBus(const Track& from,const Track& bus) {
        if(bus.type==TrackType::Return) return sendIndex(from,bus)>=0;
        return from.output==bus.id ||
            (bus.type==TrackType::Master && (from.output.empty() || from.type==TrackType::Return));
    }
    void sourceButton(int i,const Track& bus,Rect r) {
        const int count=int(std::count_if(p.tracks.begin(),p.tracks.end(),[&](const Track& src) {
            return possibleSource(src,bus) && feedsBus(src,bus);
        }));
        const Color tint=bus.type==TrackType::Master?gold:bus.type==TrackType::Return?lilac:mint;
        box(r,r.contains(s.mx,s.my)?edge:count?tint.withAlpha(26):raised,3);
        center((r.w<78?"In  ":"Sources  ")+num(count),r,12,count?tint:low);
        zone(r,A::BrowseSources,i,-1,-1,bus.type==TrackType::Return?
            "View and adjust sends to "+bus.name:"Inspect and route channels into "+bus.name);
    }
    void sourcePicker(const Track& bus) {
        const bool sends=bus.type==TrackType::Return,master=bus.type==TrackType::Master;
        const Color tint=master?gold:sends?lilac:mint;
        std::vector<int> channels;
        int connected=0,available=0;
        for(int i=0;i<int(p.tracks.size());++i) {
            const auto& src=p.tracks[i];
            if(!possibleSource(src,bus)) continue;
            ++available;
            const bool linked=feedsBus(src,bus);
            connected+=int(linked);
            if(linked || !s.routeConnected) channels.push_back(i);
        }
        const int perPage=std::clamp(int((h-200)/44),4,11);
        const int count=int(channels.size()),pages=std::max(1,(count+perPage-1)/perPage);
        s.routePage=std::clamp(s.routePage,0,pages-1);
        const int first=perPage*s.routePage;
        // Keep the filter buttons fixed while disconnecting or filtering sources.
        const auto shell=devicePickerShell(648,172+44.f*std::clamp(available,2,perPage),A::BrowseInsert);
        const float x=shell.x+18,y=shell.y;
        const auto* parent=bus.output.empty()?&p.master:p.findTrack(bus.output);
        label(sends?"SENDS TO":"SOURCES",x,y+17,13,tint,true);
        label(bus.name,x+87,y+13,19,text,true,334);
        if(master || sends)
            label(master?"Main output":"Out   Master",x+457,y+17,14,low,true,100);
        else if(parent)
            btn({x+428,y+11,136,28},"Out   "+parent->name,A::BrowseOutput,s.routeRow,
                false,mint,"Choose the output for "+bus.name,-1,-1,13);
        btn({x,y+61,110,28},"All channels",A::BrowseSources,s.routeRow,!s.routeConnected,tint,"Show all sources",0,-1,14);
        btn({x+116,y+61,138,28},"Connected   "+num(connected),A::BrowseSources,s.routeRow,s.routeConnected,tint,
            "Show direct connections only",1,-1,14);
        label(sends?"Send level    /    Tap":"Current output",x+274,y+69,13,low,true,178);
        if(pages>1) {
            if(first>0) btn({x+471,y+61,30,28},"<",A::RoutePage,-1,false,tint,"Previous sources");
            center(num(s.routePage+1)+" / "+num(pages),{x+502,y+61,79,28},13,low);
            if(first+perPage<count) btn({x+582,y+61,30,28},">",A::RoutePage,1,false,tint,"Next sources");
        }
        if(!count) {
            center(s.routeConnected?"No direct connections":"No available source channels",
                {x,y+111,612,26},16,low);
            center(s.routeConnected?"Choose All channels to add a source.":"Create an audio or MIDI track to get started.",
                {x,y+140,612,22},14,muted,false);
        }
        for(int a=0;a<perPage && first+a<count;++a) {
            const int i=channels[first+a];
            const auto& src=p.tracks[i];
            const float top=y+101+44*a;
            const bool linked=feedsBus(src,bus);
            const Rect name{x,top,195,40};
            const bool hover=name.contains(s.mx,s.my);
            box({x,top,612,40},linked?tint.withAlpha(19):desk,4);
            if(hover) box(name,edge,4);
            box({x,top+4,3,32},color(i),1);
            label(src.name,x+12,top+4,15,hover?color(i):text,true,179);
            label(trackTypeName(src.type),x+12,top+23,12,low,true,64);
            const auto levels=e.stripMeter(src.id);
            box({x+80,top+27,107,4},black,1);
            const float peak=std::max(levels.left,levels.right);
            box({x+80,top+27,107*level(peak),4},peak>=1?coral:peak>.7f?gold:mint,1);
            zone(name,A::JumpSource,i,-1,-1,"Show "+src.name+" in the mixer");
            btn({x+199,top+7,28,26},"M",A::Mute,i,src.mute,coral,"Mute "+src.name,-1,-1,13);
            btn({x+231,top+7,28,26},"S",A::Solo,i,src.solo,gold,"Solo "+src.name,-1,-1,13);
            const Rect path{x+273,top+6,175,28};
            const Rect connect{x+462,top+6,143,28};
            if(sends) {
                if(linked) {
                    const int k=sendIndex(src,bus);
                    const auto& send=src.sends[k];
                    Rect db=path;
                    db.w-=58;
                    box(db,black,3);
                    box({db.x,db.y,db.w*std::clamp((send.levelDb+60)/66,0.f,1.f),db.h},tint.withAlpha(77),3);
                    center(num(send.levelDb,1)+" dB",db,14,text);
                    zone(db,A::Send,i,k,-1,"Drag level   /   Shift for fine gain   /   Right-click removes send");
                    btn({db.x+db.w+4,db.y,54,28},send.pre?"Pre":"Post",A::TapSend,i,send.pre,
                        gold,"Switch pre/post fader",k,-1,13);
                } else center("No send",path,13,muted,false);
                btn(connect,linked?"Remove send":"+ Send   -18 dB",A::LinkSource,i,false,tint,
                    linked?"Remove this send only":"Create a post-fader send",s.routeRow,int(!linked),13);
                continue;
            }
            const auto* output=src.output.empty()?&p.master:p.findTrack(src.output);
            if(src.type==TrackType::Return)
                center("Master",path,14,low);
            else if(output)
                btn(path,output->name+"   >",A::BrowseOutput,i,false,mint,"Choose output for "+src.name,-1,-1,14);
            if(master && linked) {
                center("Direct",connect,14,tint);
            } else if(linked && parent && p.canRoute(src,parent->id)) {
                btn(connect,"To "+parent->name,A::LinkSource,i,false,tint,
                    "Bypass "+bus.name+" and route to "+parent->name,s.routeRow,0,13);
            } else if(!linked && p.canRoute(src,bus.id)) {
                btn(connect,"Route here",A::LinkSource,i,false,tint,"Move output to "+bus.name,s.routeRow,1,13);
            } else center("Unavailable",connect,13,muted,false);
        }
        const float bottom=y+shell.h-51;
        box({x,bottom-9,612,1},edge);
        label("Click a channel name to jump to its strip.",x,bottom,14,text,true);
        label(sends?"Drag a level to adjust the send. Hold Shift for fine control.":
            "Only direct inputs are counted. Route here moves the channel output.",
            x,bottom+20,13,low,false,493);
        btn({x+514,bottom+3,98,30},"Done",A::BrowseInsert,-1,false,tint,"Close   /   Esc");
    }
