    void layerPanel(Rect r,int slot,DeviceState& ds,Device& device,bool wide) {
        const bool synth=ds.type=="instrumentrack";
        auto stageTitle=[](const S& type)->const S& {
            static const auto labels=[] {
                std::map<S,S> names;
                for(auto& type:nativeDeviceTypes()) names[type]=deviceDisplayName(type);
                return names;
            }();
            return labels.at(type);
        };
        const auto tone=synth?lilac:mint;
        auto& ui=s.layerEdit;
        if(wide && ui.id!=ds.id) {ui={};ui.id=ds.id;}
        auto& params=device.params;
        if(params.size()<8) {center("Rack unavailable",r,14,coral);return;}
        // Only the expanded editor needs the routing model. Never construct
        // child devices on every paint to validate a saved macro assignment.
        struct LayoutCache {S json,type;RackLayout layout;};
        static thread_local LayoutCache cache;
        if(wide && (cache.type!=ds.type || cache.json!=ds.state)) {
            S error;
            if(ds.state.empty()) cache.layout=defaultRack(synth);
            else if(!decodeRack(ds.state,synth,cache.layout,error)) {center(error,r,14,coral);return;}
            cache.type=ds.type;cache.json=ds.state;
        }
        const auto& layout=cache.layout;
        auto control=[&](Rect cell,int i,const S& name,bool macro,const RackMapping* link=nullptr) {
            auto& p=params[i];
            float value=p.effectiveTarget();
            if(link && !p.automated()) {
                float t=link->low+(link->high-link->low)*params[link->macro].effectiveTarget();
                value=p.minV+(p.maxV-p.minV)*std::pow(std::clamp(t,0.f,1.f),1.f/std::max(.001f,p.skew));
                if(p.steps()) value=std::round(value);
            }
            float ratio=std::clamp((value-p.minV)/std::max(.0001f,p.maxV-p.minV),0.f,1.f);
            if(p.skew>0 && p.skew!=1) ratio=std::pow(ratio,p.skew);
            const S v=macro?num(100*ratio)+"%":p.choices.empty()?val(value):
                p.choices[std::clamp(int(value),0,int(p.choices.size())-1)];
            const bool assigning=!macro && ui.macro>=0 && p.id.starts_with("d");
            const auto tint=link?color(link->macro):gold;
            const bool hot=cell.contains(s.mx,s.my);
            box(cell,hot?edge:link?color(link->macro).withAlpha(24):background,5);
            if(link || p.automated()) box({cell.x+4,cell.y,cell.w-8,2},link?tint:mint);
            if(cell.h>=60) {
                center(name,{cell.x,cell.y+1,cell.w,17},cell.w<76?11.5f:13,low);
                const float rad=std::clamp((cell.h-40)*.5f,8.f,25.f);
                dial(cell.x+cell.w*.5f,cell.y+cell.h*.5f,rad,ratio,effectKnobFill(ratio));
                center(v,{cell.x,cell.y+cell.h-19,cell.w,17},13,tint);
            } else {
                center(name,{cell.x,cell.y,cell.w,cell.h*.5f},11.5f,low);
                center(v,{cell.x,cell.y+cell.h*.5f-2,cell.w,cell.h*.5f},12,tint);
                box({cell.x+3,cell.y+cell.h-3,(cell.w-6)*ratio,2},effectKnobFill(ratio));
            }
            if(assigning)
                zone(cell,A::LayerAssign,slot,i,-1,link && link->macro==ui.macro?"Click to unmap "+p.name:"Map "+p.name+" to macro "+num(ui.macro+1));
            else if(link)
                zone(cell,A::LayerMap,slot,link->macro,i,"Controlled by macro "+num(link->macro+1)+"   /   Click to edit mapping");
            else zone(cell,A::Parameter,s.row,slot,i,p.name+"   /   "+v+"   /   Drag to adjust or right-click to automate");
        };
        if(!wide || r.h<230 || r.w<456) {
            const float line=std::min(r.h<70?22.f:28.f,r.h);
            btn({r.x,r.y,r.w-64,line},wide?"Expand window":"Build rack",A::EditDevice,s.row,false,tone,"Open layers, zones and macro assignments",slot,-1,13);
            btn({r.x+r.w-60,r.y,60,line},"Save",A::LayerSave,slot,false,gold,"Save to a .ghrack preset",-1,-1,13);
            if(r.h<line+27) return;
            const int rows=r.h>=line+59?2:1;
            float cw=r.w/4,dh=std::min(92.f,(r.h-line-4)/rows);
            for(int m=0;m<rows*4;++m)
                control({r.x+m%4*cw,r.y+line+4+m/4*dh,cw-3,dh-3},m,"M"+num(m+1),true);
            float y=r.y+line+4+rows*dh;
            for(const auto& p:params) {
                if(y+27>r.y+r.h) break;
                if(p.id.starts_with("l") && p.id.ends_with(".gain")) {
                    box({r.x,y,r.w,24},background,4);
                    label(p.name.substr(0,p.name.find(" / ")),r.x+6,y+4,13,low,true,r.w-76);
                    label(num(p.effectiveTarget(),1)+" dB",r.x+r.w-66,y+4,13,tone);
                    zone({r.x,y,r.w,24},A::EditDevice,s.row,slot,-1,"Edit rack");
                    y+=27;
                }
            }
            return;
        }
        auto& layers=layout.layers;
        ui.layer=std::clamp(ui.layer,0,int(layers.size())-1);
        const auto& layer=layers[ui.layer];
        auto& stages=layer.stages;
        ui.stage=std::clamp(ui.stage,0,std::max(0,int(stages.size())-1));
        const float x=r.x,y=r.y,wid=r.w,bottom=y+r.h;
        const bool small=r.h<388 || wid<710;
        const float sideW=std::clamp(wid*.255f,145.f,253.f);
        const float body=x+sideW+8,bw=wid-sideW-8;
        const float macros=std::clamp(r.h*.17f,40.f,94.f);
        float top=y+macros+30;
        const float mw=wid/8;
        for(int m=0;m<8;++m) {
            int n=0;S labelName;
            for(const auto& map:layout.mappings) if(map.macro==m) {
                ++n;
                if(labelName.empty()) if(auto* p=device.find(map.target)) {
                    auto split=p->name.rfind(" / ");
                    labelName=split==S::npos?p->name:p->name.substr(split+3);
                }
            }
            control({x+m*mw,y,mw-4,macros},m,n && !small?num(m+1)+"  "+labelName:(small?"M":"Macro ")+num(m+1),true);
            btn({x+m*mw,y+macros+2,mw-4,21},ui.macro==m?"Done":n?"Map "+num(n):"Map",
                A::LayerMap,slot,ui.macro==m,color(m),"Assign any number of device controls to macro "+num(m+1),m,-1,12);
        }
        const float leftW=sideW-3;
        box({x,top,sideW,bottom-top},background,5);
        const float aw=(leftW-6)/3;
        btn({x+3,top+3,aw-2,23},"+ Layer",A::LayerAdd,slot,false,mint,"Create a parallel layer",-1,-1,12);
        btn({x+3+aw,top+3,aw-2,23},"Copy",A::LayerCopy,slot,false,low,"Duplicate this layer and its macro assignments",-1,-1,12);
        btn({x+3+2*aw,top+3,aw,23},"Delete",A::LayerDelete,slot,false,coral,"Delete the selected layer",-1,-1,12);
        const float line=std::min(49.f,(bottom-top-60)/layers.size());
        auto parameter=[&](S key) {auto* p=device.find(key);return p?int(p-params.data()):-1;};
        for(int n=0;n<int(layers.size());++n) {
            const auto& a=layers[n];
            const bool selected=ui.layer==n,over=s.libraryDrag && s.movingDevice;
            Rect cell{x+3,top+30+n*line,leftW-3,line-2};
            const bool h=cell.contains(s.mx,s.my);
            box(cell,over && h?mint:h?edge:selected?raised:desk,4);
            box({cell.x,cell.y,3,cell.h},selected?tone:edge,2);
            const float toggleW=std::min(24.f,cell.h);
            const float nameW=cell.w-2*toggleW-14;
            const S desc=num(n+1)+"  "+a.name;
            const float firstH=line>=39?20:cell.h;
            center(over && h?"Drop here":desc,{cell.x+4,cell.y,nameW,firstH},small?12:14,over && h?black:selected?text:low);
            zone(cell,A::LayerSelect,slot,n,-1,"Select layer   /   Drop native devices, presets or an FX chain here");
            if(line>=39) {
                auto get=[&](const char* k){auto* p=device.find(layerKey(a.uid,k));return p?p->effectiveTarget():0.f;};
                S detail=synth?"Keys "+num(get("keyLow"))+" - "+num(get("keyHigh")):
                    num(a.stages.size())+" FX   /   "+num(get("gain"),1)+" dB";
                center(detail,{cell.x+3,cell.y+20,nameW,cell.h-21},12,over && h?black:muted,false);
            }
            for(int k=0;k<2 && toggleW>=14;++k) {
                int id=parameter(layerKey(a.uid,k?"solo":"mute"));
                if(id>=0) btn({cell.x+cell.w-(2-k)*(toggleW+2),cell.y+(cell.h-toggleW)/2,toggleW,toggleW},
                    k?"S":"M",A::Parameter,s.row,params[id].effectiveTarget()>.5f,k?gold:coral,k?"Solo layer":"Mute layer",slot,id,12);
            }
        }
        if(line*layers.size()+113<bottom-top)
            center("Drop from Library onto a layer",{x+3,top+34+line*layers.size(),leftW,24},12,muted,false);
        const bool ungroup=layers.size()==1 && layout.mappings.empty() && !stages.empty();
        const float saveWidth=ungroup?leftW*.5f:leftW;
        btn({x+3,bottom-27,saveWidth-4,24},"Save rack",A::LayerSave,slot,false,tone,"Save all layers, zones, macros and devices as one preset",-1,-1,12.5f);
        if(ungroup) btn({x+saveWidth+2,bottom-27,saveWidth-4,24},"Ungroup",A::LayerExtract,slot,false,low,"Return a neutral single layer to the channel chain",-1,-1,12);
        const int cells=synth?6:2;
        const float sz=std::min(131.f,bw/cells);
        const char* keys[]={"gain","pan","keyLow","keyHigh","velLow","velHigh"};
        const char* captions[]={"Gain dB","Pan","Key min","Key max","Vel min","Vel max"};
        const float high=small?34.f:46.f;
        for(int i=0;i<cells;++i) {
            int id=parameter(layerKey(layer.uid,keys[i]));
            if(id>=0) control({body+i*sz,top,sz-4,high},id,captions[i],false);
        }
        if(bw-cells*sz>135) {
            label(synth?"KEY & VELOCITY":"PARALLEL MIX",body+cells*sz+9,top+6,13,tone,true);
            label(layer.name,body+cells*sz+9,top+22,13,low,false,bw-cells*sz-15);
        }
        top+=high+5;
        const float addW=small?62:90;
        const int cols=std::max(1,std::min(8,int((bw-addW)/63)));
        const int count=int(stages.size()),first=std::clamp(ui.stage-cols/2,0,std::max(0,count-cols));
        float step=std::min(132.f,(bw-addW)/std::max(1,std::min(cols,count)));
        if(!count) label(synth?"Add an instrument":"Dry signal",body+6,top+5,14,muted);
        for(int n=first;n<std::min(count,first+cols);++n)
            btn({body+(n-first)*step,top,step-3,25},stageTitle(stages[n].type),A::StageSelect,slot,n==ui.stage && !ui.browse,tone,
                "Edit device "+num(n+1)+" in this layer",n,-1,12.5f);
        btn({body+bw-addW,top,addW-3,25},ui.browse?"Close":small?"+ Add":"+ Device",A::StageBrowse,slot,ui.browse,mint,"Add a device to this layer",-1,-1,13);
        top+=30;
        auto pages=[&](int count,int per,float pos) {
            int last=std::max(0,(count-1)/per);
            ui.page=std::clamp(ui.page,0,last);
            if(last) {
                if(ui.page) btn({body+bw-89,pos,20,22},"<",A::StagePage,slot,false,gold,"Previous page",-1);
                center(num(ui.page+1)+"/"+num(last+1),{body+bw-68,pos,44,22},12,low);
                if(ui.page<last) btn({body+bw-23,pos,20,22},">",A::StagePage,slot,false,gold,"Next page",1);
            }
        };
        if(ui.browse || !count) {
            static const auto types=nativeDeviceTypes();
            std::vector<int> available;
            for(int i=0;i<int(types.size());++i)
                if(allowedRackStage(types[i],synth && (stages.empty() || allowedRackStage(stages.front().type,false)))) available.push_back(i);
            int across=std::max(2,int(bw/109));
            const int rows=std::max(1,int((bottom-top-25)/29));
            const int per=across*rows;
            pages(int(available.size()),per,top);
            label("ADD TO LAYER "+num(ui.layer+1),body+5,top+4,12,muted,true);
            top+=25;
            for(int k=0;k<per && k+per*ui.page<int(available.size());++k) {
                int id=available[k+per*ui.page];
                btn({body+k%across*bw/across,top+k/across*29,bw/across-4,25},stageTitle(types[id]),A::StageAdd,slot,false,
                    allowedRackStage(types[id],false)?mint:lilac,"Add "+stageTitle(types[id]),id,-1,13);
            }
            return;
        }
        const auto& stage=stages[ui.stage];
        const auto prefix=stageKey(stage.uid,"");
        std::vector<int> ids;
        for(int i=8;i<int(params.size());++i) if(params[i].id.starts_with(prefix)) ids.push_back(i);
        const float head=top;
        btn({body,head,24,22},"<",A::StageMove,slot,false,gold,"Move earlier in this layer",-1);
        btn({body+26,head,24,22},">",A::StageMove,slot,false,gold,"Move later in this layer",1);
        btn({body+52,head,24,22},"x",A::StageRemove,slot,false,coral,"Remove this device from the layer");
        if(!factoryPresets(stage.type).empty()) {
            btn({body+85,head,24,22},"<",A::StagePreset,slot,false,tone,"Previous device preset",-1);
            center("Preset",{body+109,head,48,22},12,low);
            btn({body+157,head,24,22},">",A::StagePreset,slot,false,tone,"Next device preset",1);
        }
        if(bw>404) label(stageTitle(stage.type),body+194,head+4,13,tone,true,bw-290);
        top+=26;
        if(ui.macro>=0 && bottom-top>=69) {
            auto it=std::find_if(layout.mappings.begin(),layout.mappings.end(),[&](auto& m){return m.macro==ui.macro && m.target==ui.lastTarget;});
            if(it!=layout.mappings.end()) {
                for(int k=0;k<2;++k) {
                    float left=body+104*k;
                    btn({left,top,21,21},"-",A::LayerRange,slot,false,gold,"Lower endpoint",k,-1);
                    center((k?"Hi ":"Lo ")+num(100*(k?it->high:it->low))+"%",{left+22,top,58,21},12,text);
                    btn({left+80,top,21,21},"+",A::LayerRange,slot,false,gold,"Raise endpoint",k,1);
                }
                btn({body+212,top,54,21},"Invert",A::LayerRange,slot,false,mint,"Reverse the mapping",2,-1,12);
                btn({body+269,top,48,21},"Reset",A::LayerRange,slot,false,low,"Restore the full range",3,-1,12);
                if(auto* p=device.find(it->target);p && bw>410) label(p->name,body+328,top+3,12,low,false,bw-332);
            } else label("Macro "+num(ui.macro+1)+"   /   Click a control to map or unmap",body+6,top+3,13,color(ui.macro),true,bw-14);
            top+=25;
        }
        int across=std::clamp(int(bw/90),3,9);
        const float graphSpace=std::min(232.f,(bottom-top)*.48f);
        const bool showGraph=bw>=420 && graphSpace>=std::max(92.f,38.f+layers.size()*21.f);
        if(showGraph) {
            const float start=bottom-graphSpace+6;
            const float left=body+8,right=body+bw-12,span=right-left;
            const float names=span*.22f,meter=span*.18f;
            const float route=left+names,stepsW=span-names-meter-12;
            const float zoneW=stepsW*.46f;
            const float lineH=std::min(56.f,(bottom-start-35)/layers.size());
            box({body,start,bw-3,bottom-start},background,5);
            label(synth?"LAYER ZONES":"PARALLEL PATHS",left+3,start+7,12,tone,true,names-5);
            label(synth?"KEYS   0 - 127":"SIGNAL FLOW",route,start+7,12,muted,true);
            if(synth) label("VELOCITY   1 - 127",route+zoneW+8,start+7,12,muted,true);
            label("OUTPUT",right-meter,start+7,12,muted,true);
            for(int n=0;n<int(layers.size());++n) {
                const auto& spec=layers[n];
                const float y0=start+28+lineH*n;
                Rect lineBox{left,y0,span,lineH-3};
                const float cy=y0+lineBox.h*.5f;
                const auto shade=n==ui.layer?tone:color(n+1);
                box(lineBox,n==ui.layer?raised:desk,4);
                center(spec.name,{left,y0,names-6,lineBox.h},12.5f,shade);
                zone(lineBox,A::LayerSelect,slot,n,-1,"Select "+spec.name+"   /   Drop a native device here");
                if(synth) {
                    for(int k=0;k<2;++k) {
                        const float begin=route+k*(zoneW+8);
                        auto* lo=device.find(layerKey(spec.uid,k?"velLow":"keyLow"));
                        auto* hi=device.find(layerKey(spec.uid,k?"velHigh":"keyHigh"));
                        if(!lo || !hi) continue;
                        float a=std::round(lo->effectiveTarget()),b=std::round(hi->effectiveTarget());
                        const float unit=zoneW/(128-k);
                        box({begin,cy-5,zoneW,10},black,3);
                        if(b>=a) box({begin+(a-k)*unit,cy-5,(b-a+1)*unit,10},shade,2);
                        for(int j=k?16:12;j<128;j+=k?16:12)
                            box({begin+(j-k)*unit,cy-6,1,12},background.withAlpha(146));
                        if(lineBox.h>=34) center(num(a)+" - "+num(b),{begin,y0,zoneW,lineBox.h*.5f-3},11,low,false);
                    }
                } else {
                    box({route,cy-1,stepsW,2},shade.withAlpha(123));
                    if(spec.stages.empty()) center("Dry",{route,cy-14,stepsW,13},11,low,false);
                    const float cell=std::min(136.f,stepsW/std::max(1,int(spec.stages.size())));
                    for(int j=0;j<int(spec.stages.size());++j) {
                        float height=std::min(24.f,lineBox.h-2);
                        Rect tile{route+cell*j+3,cy-height/2,cell-10,height};
                        auto* off=device.find(stageKey(spec.stages[j].uid,"@bypass"));
                        box(tile,edge,4);
                        center(stageTitle(spec.stages[j].type),tile,12,off && off->effectiveTarget()>.5f?muted:text);
                    }
                }
                for(int ch=0;ch<2;++ch) {
                    float db=gainToDb(rackLayerPeak(device,n,ch));
                    const float amt=std::clamp((db+54)/54,0.f,1.f);
                    const Rect bar{right-meter,cy-6+ch*7,meter-6,5};
                    box(bar,black,1);
                    if(amt>0) box({bar.x,bar.y,bar.w*amt,bar.h},db>0?coral:db>-6?gold:mint,1);
                }
            }
        }
        int rows=std::max(1,int((bottom-top-(showGraph?graphSpace:0))/72));
        int per=rows*across;
        pages(int(ids.size()),per,head);
        float dw=bw/across,dh=std::min(109.f,(bottom-top-(showGraph?graphSpace:0))/rows);
        for(int i=0;i<per && i+per*ui.page<int(ids.size());++i) {
            int id=ids[i+per*ui.page];
            auto& p=params[id];
            const auto split=p.name.rfind(" / ");
            auto it=std::find_if(layout.mappings.begin(),layout.mappings.end(),[&](auto& m){return m.target==p.id;});
            control({body+(i%across)*dw,top+(i/across)*dh,dw-4,dh-4},id,split==S::npos?p.name:p.name.substr(split+3),
                false,it==layout.mappings.end()?nullptr:&*it);
        }
    }
