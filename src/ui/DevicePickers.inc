    // Shared shell for the device browsers. Only the dimmed
    // area dismisses the picker, so gaps between rows are safe to click.
    Rect devicePickerShell(float width,float height,A close) {
        const float strip=close==A::Performance?std::max(0.f,head-96):0.f;
        const float top=std::min(strip,std::max(0.f,h-height-24));
        const Rect r{std::floor((w-width)*.5f),std::floor((h-height+top)*.5f),width,height};
        s.targets.clear();
        box({0,strip,w,h-strip},black.withAlpha(close==A::Performance?96:158));
        for (Rect outside : {Rect{0,0,w,r.y},Rect{0,r.y+r.h,w,h-r.y-r.h},
                             Rect{0,r.y,r.x,r.h},Rect{r.x+r.w,r.y,w-r.x-r.w,r.h}})
            zone(outside,close,-1,-1,-1,"Close picker");
        c.dropShadow({r.x,r.y+6,r.w,r.h},9,14,{0,0,0,205});
        box({r.x-1,r.y-1,r.w+2,r.h+2},rgb(0x535e6d),9);
        box(r,rgb(0x1b1e25),8);
        box({r.x+1,r.y+1,r.w-2,50},whiteGlass(12),7);
        box({r.x+7,r.y,r.w-14,1},whiteGlass(72));
        if (close!=A::None) btn({r.x+r.w-51,r.y+10,34,30},"x",close,-1,false,low,"Close   /   Esc");
        return r;
    }
    Rect devicePickerFrame(const S& title,const Track& track,int row) {
        const auto r=devicePickerShell(900,566,A::BrowseInsert);
        label(title,r.x+19,r.y+12,20,text,true,255);
        box({r.x+280,r.y+16,3,20},color(row),1);
        label(track.name,r.x+294,r.y+14,17,color(row),true,530);
        return r;
    }

    void chainPicker() {
        const auto* track=s.track(s.chainRow);
        if (!track) {s.picking=s.chainPicking=false; return;}
        const auto r=devicePickerFrame("Effect chains",*track,s.chainRow);
        const float x=r.x,y=r.y;
        const bool append=s.chainAppend;
        const auto count=std::count_if(track->devices.begin(),track->devices.end(),
                                       [](const auto& d){return isChainEffect(d.type);});
        btn({x+18,y+64,98,32},"Append",A::ChainMode,1,append,mint,"Add effects after the current chain");
        btn({x+120,y+64,98,32},"Replace",A::ChainMode,0,!append,coral,"Remove native effects and their automation");
        label(append?"Adds effects after existing devices and keeps all automation.":
                     "Replaces native effects and removes their track and clip automation.",
              x+236,y+71,15,append?low:coral,!append,646);
        const auto& bank=factoryChains();
        const int rows=std::max(1,(int(bank.size())+1)/2);
        const float step=std::min(79.f,398.f/rows);
        for (int i=0;i<int(bank.size());++i) {
            const auto& chain=bank[i];
            const Rect card{x+18+(i%2)*437.f,y+109+(i/2)*step,427,step-4};
            const bool hover=card.contains(s.mx,s.my);
            const auto tint=color(i);
            box(card,hover?edge:raised,5);
            box({card.x+1,card.y+6,3,card.h-12},tint,1);
            label(chain.name,card.x+14,card.y+3,16,hover?tint:text,true,300);
            label(hover?(append?"Append +":"Replace"):num(chain.devices.size())+" FX",
                  card.x+346,card.y+5,13,hover?(append?mint:coral):low,true,74);
            S path;
            for (const auto& d:chain.devices) {
                if(!path.empty()) path+="   >   ";
                if(d.type=="dyn") path+=chain.name=="OTT Lead"?"OTT":"MB Dynamics";
                else path+=d.name;
            }
            label(path,card.x+14,card.y+23,13,hover?text:low,false,405);
            zone(card,A::ApplyChain,-1,-1,i,append?"Append "+chain.name:"Replace native effects with "+chain.name);
        }
        box({x+18,y+510,864,1},edge);
        label(num(count)+" native effect"+(count==1?"":"s")+" on this track",x+18,y+527,15,low);
        btn({x+516,y+521,177,33},"Load chain...",A::LoadChain,-1,false,gold,
            append?"Append a saved chain":"Replace native effects with a saved chain");
        if (count)
            btn({x+703,y+521,179,33},"Save chain...",A::SaveChain,-1,false,gold,
                "Save native effects, trims and bypass settings");
        else center("Save chain...",{x+703,y+521,179,33},15,muted);
    }

    void automationPicker() {
        const auto* track=s.track(s.row);
        if (!track || track->devices.empty()) {s.picking=s.automationPicking=false; return;}
        const int slots=int(track->devices.size());
        const int slot=std::clamp(s.automationSlot,0,slots-1);
        const auto& state=track->devices[slot];
        auto* device=e.device(state.id);
        const auto r=devicePickerFrame(s.automationAdding?"Add lane":"Device automation",*track,s.row);
        const float x=r.x,y=r.y;
        const int count=device?int(device->params.size())+3:0;
        const int pages=std::max(1,(count+15)/16);
        const int page=std::clamp(s.automationPage,0,pages-1);
        auto arrow=[&](float left,int dir,bool changeDevice,bool enabled) {
            const Rect b{x+left,y+64,36,33};
            const S symbol=dir<0?"<":">";
            if (enabled) btn(b,symbol,A::AutomationPage,dir,false,gold,
                             S(dir<0?"Previous ":"Next ")+(changeDevice?"device":"parameter page"),
                             changeDevice?1:-1);
            else center(symbol,b,16,muted);
        };
        arrow(18,-1,true,slots>1);
        arrow(454,1,true,slots>1);
        label(num(slot+1)+" / "+num(slots),x+66,y+72,14,mint,true,69);
        label(state.name.empty()?state.type:state.name,x+140,y+69,17,text,true,303);
        arrow(666,-1,false,page>0);
        center("Page "+num(page+1)+" of "+num(pages),{x+703,y+64,142,33},15,text);
        arrow(846,1,false,page+1<pages);
        if (!device) center("Device unavailable",{x+18,y+194,864,50},17,low);
        const auto* selected=s.selected();
        const S prefix="device:"+state.id+":";
        for (int i=0;device && i<16 && page*16+i<count;++i) {
            const int index=page*16+i;
            const int control=index<3?-1-index:index-3;
            const Param* param=control>=0?&device->params[control]:nullptr;
            const S key=param?param->id:control==-1?"@input":control==-2?"@output":"@bypass";
            const S title=param?param->name:control==-1?"Input trim":control==-2?"Output trim":"Bypass";
            const S id=prefix+key;
            const auto hasLane=[&](const auto& lanes){
                return std::any_of(lanes.begin(),lanes.end(),[&](const Lane& lane){
                    return lane.id==id && !lane.points.empty();
                });
            };
            const bool onTrack=hasLane(p.automation);
            const bool onClip=selected && hasLane(selected->automation);
            const bool active=state.id==s.automationDevice && key==s.automationKey;
            const Rect cell{x+18+(i/8)*437.f,y+108+(i%8)*51.f,427,46};
            const bool hover=cell.contains(s.mx,s.my);
            box(cell,active?gold.withAlpha(36):hover?edge:raised,4);
            if (active || hover) box({cell.x+1,cell.y+4,3,38},active?gold:mint,1);
            label(title,cell.x+12,cell.y+3,16,active?gold:text,true,225);
            label(param?key:"Device",cell.x+12,cell.y+24,13,low,false,218);
            S value;
            if (param) {
                const float v=param->target.load();
                if (!param->choices.empty() && v>=0 && v<float(param->choices.size()))
                    value=param->choices[int(v)];
                else value=val(v);
            } else if (control==-3) value=state.bypass?"On":"Off";
            else value=val(control==-1?state.inputTrim:state.outputTrim)+" dB";
            center(value,{cell.x+236,cell.y,94,46},14,low,false);
            if (onTrack || onClip) {
                const Rect badge{cell.x+332,cell.y+11,84,24};
                const auto tint=onClip?gold:mint;
                box(badge,tint.withAlpha(24),4);
                center(onTrack && onClip?"Both":onClip?"Clip":"Track",badge,13,tint);
            }
            zone(cell,A::SelectAutomation,s.row,slot,control,"Automate "+title+"   /   "+key);
        }
        box({x+18,y+522,864,1},edge);
        if(s.automationAdding) {
            btn({x+18,y+529,110,28},"+ Gain",A::AddStripLane,0);
            btn({x+136,y+529,110,28},"+ Pan",A::AddStripLane,1);
            label("Choose a control to add its lane.",x+264,y+535,14,low);
        } else label("Badges show automation on the track or selected clip.",x+18,y+534,14,low);
        label("Previous / next page    PgUp   PgDn",x+641,y+534,14,low,false,243);
    }
