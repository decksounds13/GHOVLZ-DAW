    void arrangeStrip(int i,float x,float y,float width,float rh,Color tint) {
        const auto& t=*s.track(i);
        const bool midi=t.type==TrackType::Midi,hw=t.type==TrackType::Audio && t.pluginSource.empty();
        const bool bus=t.type==TrackType::Return || t.type==TrackType::Group || t.type==TrackType::Master;
        const float by=y+rh-24;
        const float left=x+7,area=width-25;
        const float bw=width<204?17:21;
        stripButtons(i,left,by,bw);
        const float dbX=left+3*bw+10;
        const float panW=width<204?36:43;
        Rect pan{x+width-18-panW,by,panW,20};
        Rect gain{dbX,by,pan.x-4-dbX,20};
        box(gain,black,3);
        box({gain.x,by+18,gain.w*std::clamp((e.stripValue(t,false)+60)/66,0.f,1.f),2},tint);
        center(num(e.stripValue(t,false),1)+(gain.w>=60?" dB":""),gain,12,low);
        zone(gain,A::Volume,i,-1,-1,"Drag gain   /   Double-click for unity");
        const int v=int(std::lround(e.stripValue(t,true)*100));
        S value=v?(v<0?"L":"R")+num(std::abs(v)):"C";
        const bool typing=s.editingPan && s.row==i;
        box(pan,pan.contains(s.mx,s.my)?edge:black,3);
        center(typing?s.renameText+"|":value,pan,12,typing?gold:v?text:low);
        const float mid=pan.x+pan.w*.5f;
        box({mid+std::min(v,0)*pan.w/200.f,by+18,std::max(1.f,std::abs(v)*pan.w/200.f),2},tint);
        zone(pan,A::Pan,i,-1,-1,"Pan   /   Drag or Ctrl-click to type L50, C, R50   /   Double-click to center");
        auto field=[&](float from,float size,S title,A action,Color ink){
            const float height=std::clamp(rh-48.f,13.f,19.f);
            Rect r{from,by-height-2,size,height};
            box(r,r.contains(s.mx,s.my)?edge:black.withAlpha(155),3);
            label(title,r.x+4,r.y+(height-12)*.5f-1,12,ink,false,r.w-18);
            if(action==A::None)return;
            const float u=r.x+r.w-8,v=r.y+r.h*.51f;
            c.line(u-3,v-1,u,v+2,low,1);c.line(u,v+2,u+3,v-1,low,1);
            zone(r,action,i,-1,-1,title+"   /   "+t.name);
        };
        S in;
        if(bus)in="Sources";
        else if(midi)in=t.midiChannel?"MIDI "+num(t.midiChannel):"MIDI All";
        else if(!hw)in="Bus "+num(t.pluginBus+1);
        else {
            const auto pair=inputChannels();
            const int channel=firstInput();
            in=pair=="Off"?"In Off":t.inputSource==InputSource::Sum?"In Mix":
                "In "+(t.inputSource==InputSource::Stereo?pair:num(channel+int(t.inputSource==InputSource::Right)));
            if(t.monitoring!=Monitoring::Auto)in+=t.monitoring==Monitoring::In?" / In":" / Off";
        }
        const auto* dest=p.findTrack(t.output);
        field(left,area*.46f-2,in,bus?A::BrowseSources:A::HeaderInput,mint);
        field(left+area*.46f+2,area*.54f-2,t.type==TrackType::Master?"Main":"Out "+(dest?dest->name:S("Master")),
              t.type==TrackType::Return || t.type==TrackType::Master?A::None:A::HeaderOutput,low);
    }

    void arrangePopup() {
        const auto& m=s.headerPopup;
        const auto* t=s.track(m.row);
        struct Item {S title; A a;int index;bool checked;};
        std::vector<Item> items;
        auto option=[&](S title,A a,int j=-1,bool checked=false){items.push_back({title,a,j,checked});};
        S heading=t?t->name:"Arrange";
        if(m.kind==A::DeviceMenu && t) {
            if(m.item>=0 && m.item<int(t->devices.size())) {
                heading=t->devices[m.item].name;
                option("Copy Device",A::CopyDevice,m.item);
                option("Duplicate Device",A::DuplicateDevice,m.item);
            }
            option("Paste Device",A::PasteDevice,m.item<0?int(t->devices.size()):m.item+1);
        } else if(m.kind==A::TakeMenu && t && m.item>=0 && m.item<int(t->takes.size())) {
            heading=t->takes[m.item].name;
            option("Delete Take",A::DeleteTake,m.item);
        } else if(m.kind==A::HeaderMenu && s.view==View::Mixer && t) {
            option("Duplicate Track",A::DuplicateTrack);
            if(!t->takes.empty())option("Delete Unused Takes",A::DeleteUnusedTakes);
        } else if(m.kind==A::HeaderMenu) {
            option("Insert Audio Track",A::HeaderInsert,0);
            option("Insert MIDI Track",A::HeaderInsert,1);
            option("Insert Return Track",A::HeaderInsert,2);
            if(t && t->type!=TrackType::Master) {
                if(t->type==TrackType::Audio || t->type==TrackType::Midi) {
                    option("Duplicate Track",A::DuplicateTrack);
                    option("Record New Takes",A::HeaderTakes,-1,t->takeLanesEnabled);
                    option(s.row==m.row && s.takesOpen?"Hide Take Lanes":"Show Take Lanes",A::ToggleTakes);
                    if(!t->takes.empty())option("Delete Unused Takes",A::DeleteUnusedTakes);
                }
                option("Rename Track",A::HeaderRename);
                if(t->type==TrackType::Group) {
                    option(t->folded?"Expand Group":"Fold Group",A::FoldGroup);
                    option("Ungroup Tracks",A::UngroupTracks);
                }else if(t->type!=TrackType::Return) {
                    option("Group Tracks",A::GroupTracks);
                    if(!t->editLink.empty())option("Unlink Tracks",A::UnlinkTracks);
                    else if(s.trackSelection.size()>1)option("Link Tracks",A::LinkTracks);
                }
                option(t->mute?"Unmute Track":"Mute Track",A::Mute);
                if(t->type!=TrackType::Return)option(t->solo?"Unsolo Track":"Solo Track",A::Solo);
                if(s.row==m.row)option("Delete Track",A::RemoveTrack);
            }
        } else if(t && m.kind==A::HeaderInput) {
            heading="Input   /   "+t->name;
            if(t->type==TrackType::Midi){
                for(int k=0;k<=16;++k)option(k?"MIDI Channel "+num(k):"All MIDI Channels",A::MidiChannel,k,t->midiChannel==k);
                option("Instrument channels...",A::BrowseOutput);
            } else {
                const bool hw=t->pluginSource.empty();
                int first=hw?firstInput():1;
                const bool mono=hw && s.audioPanel.active.backend=="asio" && first==s.audioPanel.asio.inputs;
                if(!mono)option("Stereo   "+num(first)+" + "+num(first+1),A::AudioSource,0,t->inputSource==InputSource::Stereo);
                option("Mono   "+num(first),A::AudioSource,1,mono || t->inputSource==InputSource::Left);
                if(!mono) {
                    option("Mono   "+num(first+1),A::AudioSource,2,t->inputSource==InputSource::Right);
                    option("Mono   L + R",A::AudioSource,3,t->inputSource==InputSource::Sum);
                }
                if(hw) {
                    constexpr const char* modes[]={"Monitor Auto","Monitor In","Monitor Off"};
                    for(int k=0;k<3;++k)option(modes[k],A::MonitorMode,k,int(t->monitoring)==k);
                }
            }
        } else if(t && m.kind==A::HeaderOutput) {
            heading="Output   /   "+t->name;
            option("Master",A::RouteOutput,int(p.tracks.size()),t->output.empty() || t->output=="master");
            for(int j=0;j<int(p.tracks.size());++j){
                const auto& dest=p.tracks[j];
                if(dest.type==TrackType::Group && p.canRoute(*t,dest.id))option(dest.name,A::RouteOutput,j,dest.id==t->output);
            }
            if(p.canRoute(*t,t->output,true))option("New group...",A::NewGroup);
        }
        s.targets.clear();
        const int pageSize=m.kind==A::HeaderMenu?std::clamp(int((h-80)/26),5,16):10;
        const int pages=std::max(1,(int(items.size())+pageSize-1)/pageSize);
        const int page=std::min(m.page,pages-1),start=page*pageSize,count=std::min(pageSize,int(items.size())-start);
        const float width=230,height=38+count*26+(pages>1?30:0);
        const float x=std::clamp(m.x,5.f,w-width-6),y=std::clamp(m.y,5.f,h-height-6);
        box({x-2,y+4,width+5,height+3},black.withAlpha(154),8);
        box({x,y,width,height},edge,7);
        box({x+1,y+1,width-2,height-2},desk,6);
        label(heading,x+13,y+8,13,gold,true,width-22);
        box({x+9,y+29,width-18,1},edge);
        for(int k=0;k<count;++k){
            const auto& item=items[start+k];
            Rect r{x+5,y+32+k*26,width-10,25};
            if(r.contains(s.mx,s.my))box(r,raised,4);
            if(item.checked) {
                c.line(r.x+6,r.y+12,r.x+10,r.y+16,mint,2);
                c.line(r.x+10,r.y+16,r.x+16,r.y+8,mint,2);
            }
            label(item.title,r.x+23,r.y+4,14,(item.a==A::RemoveTrack || item.a==A::DeleteTake || item.a==A::DeleteUnusedTakes)?coral:item.checked?mint:text,false,r.w-30);
            zone(r,item.a,m.row,item.index,-1,item.title);
        }
        if(pages>1) {
            if(page>0)btn({x+6,y+height-31,43,25},"<",A::HeaderPage,m.row,false,mint,"Previous",-1);
            if(page+1<pages)btn({x+width-49,y+height-31,43,25},">",A::HeaderPage,m.row,false,mint,"Next",1);
            center(num(page+1)+" / "+num(pages),{x+52,y+height-30,width-104,22},12,low);
        }
    }

