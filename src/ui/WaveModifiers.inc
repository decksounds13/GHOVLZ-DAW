    void waveModifierPanel(Rect r,WaveEdit& u) {
        const auto& table=u.data();
        const auto& layers=table.modifiers;
        const int count=int(layers.size()),selected=std::clamp(u.modifierIndex,0,std::max(0,count-1));
        const float pad=r.h<400?4:7,h=r.h<400?23:29;
        box(r,coal,5);
        wtHit(r,WT::Modifier,-1,"Layers are applied from top to bottom. Select a stage to edit its range.");
        auto button=[&](Rect b,S label,int cmd,S hint,bool on=false,Color color=grey){
            wtBtn({b.x,b.y,b.w-3,b.h},label,WT::Modifier,hint,cmd,on,color);
        };
        const float left=r.x+pad,width=r.w-2*pad,head=r.y+pad;
        const float x=left+width*.59f,side=r.x+r.w-pad-x;
        const float top=head+h+pad,bottom=r.y+r.h-pad,span=bottom-top;
        const float part=width*.59f-pad,cell=span/6;
        bool picker=u.modifierPicker && count<waveLayerLimit;
        button({left,head,part*.32f,h},picker?"Cancel":count==waveLayerLimit?"Full":"+ Layer",1,
            "Choose a processor to append to this table",picker,mint);
        button({left+part*.32f,head,part*.68f,h},"+ Noise  /  Drive  /  Vowel",2,
            "Append three layers for a gritty moving vowel",false,count<=3?gold:edge);
        button({x,head,side*.47f,h},table.editSource?"Hear result":"Edit source",3,
            "Switch between dry source editing and processed playback",table.editSource,mint);
        button({x+side*.47f,head,side*.29f,h},"Flatten",4,"Bake the result into editable frames and remove all layers",false,rose);
        button({x+side*.76f,head,side*.24f,h},"Close",0,"Return to the wavetable");
        if(picker) {
            for(int i=0;i<int(waveLayerNames.size());++i) {
                button({left+(i%4)*part/4,top+i/4*cell,part/4,cell-pad},waveLayerNames[i],300+i,
                    "Append "+S(waveLayerNames[i]),false,i<8?sky:i<16?iris:grey);
            }
        } else for(int i=0;i<waveLayerLimit;++i) {
            Rect row{left,top+i*cell,part,cell-pad};
            if(i>=count) {
                box(row,deck,3);
                center(row,i==count?"+  Add layer":"",13,grey);
                if(i==count) wtHit(row,WT::Modifier,1,"Choose a layer");
                continue;
            }
            auto& layer=layers[i];
            box(row,i==selected?Color{27,55,52}:deck,4);
            if(i==selected) c.strokeRect(row,mint,1);
            float bh=std::min(row.h-4,h),yy=row.y+(row.h-bh)*.5f;
            float b=std::min(42.f,part*.104f);
            button({left+4,yy,b+8,bh},layer.enabled?"On":"Off",100+i,"Bypass this layer",layer.enabled,mint);
            float a=left+b+17;
            const S name=std::to_string(i+1)+"   "+waveLayerNames[int(layer.type)];
            txt(name,a,row.y+(row.h-14)*.5f,14,layer.enabled?white:grey,true);
            wtHit({a-4,row.y,part-4*b-20,row.h},WT::Modifier,10+i,"Edit this layer");
            float end=left+part-4;
            button({end-3*b,yy,b,bh},"Up",110+i,"Move the layer earlier");
            button({end-2*b,yy,b,bh},"Dn",120+i,"Move the layer later");
            button({end-b,yy,b,bh},"X",130+i,"Remove this layer",false,rose);
        }
        box({x,top,side,span-pad},deck,4);
        if(!count) {
            center({x,top,side,span*.54f},"PROCESSING LAYERS",14,sky);
            center({x,top+span*.39f,side,h},"Add up to six layers.",13,white);
            center({x,top+span*.39f+h,side,h},"Edit the source at any time.",13,grey);
            center({x,top+span*.39f+h*2,side,h},"Flatten to bake the result.",13,grey);
            return;
        }
        const auto& m=layers[selected];
        const float gapY=pad;
        const float dx=x+pad,sw=side-2*pad;
        const float rh=std::min(h,(span-9*gapY)/7);
        const float y0=bottom-pad*2-(rh+gapY)*5;
        const S rangeText="   /   "+std::to_string(m.first+1)+" - "+std::to_string(m.last+1);
        center({x,top,side,rh},S(waveLayerNames[int(m.type)])+rangeText,14,m.enabled?mint:grey);
        Rect screen{dx,top+rh,sw,y0-(top+rh)-gapY};
        if(screen.h>14) {
            scope(screen);
            auto dry=sampleWaveSource(table,u.frame);
            auto wet=sampleWaveFrame(table,u.frame);
            for(const auto* frame:{&dry,&wet}) {
                float prev=0;
                for(int i=0;i<=160;++i) {
                    float xx=screen.x+screen.w*i/160,yy=screen.y+screen.h*(.5f-.46f*(*frame)[2047*i/160]);
                    if(i) c.line(xx-screen.w/160,prev,xx,yy,frame==&dry?iris.withAlpha(160):mint,1.3f);
                    prev=yy;
                }
            }
        }
        auto slider=[&](int row,S name,float amount,Color color) {
            const int cmd=201+row;
            if(u.modifierDrag==cmd) amount=u.modifierValue;
            Rect b{dx,y0+(rh+gapY)*row,sw-3,rh};
            box(b,coal,3);
            box({b.x,b.y,b.w*amount,b.h},color.withAlpha(85),3);
            center(b,name+"    "+decimal(amount*100,0)+"%",13,white);
            wtHit(b,WT::Modifier,cmd,"Drag to set "+name+". Release to hear the change.");
        };
        slider(0,"Start",m.start,sky);slider(1,"End",m.end,sky);slider(2,"Mix",m.mix,iris);
        const float yy=y0+3*(rh+gapY);
        button({dx,yy,sw*.5f,rh},"All frames",204,"Process all 256 positions",!m.first && m.last==255,mint);
        button({dx+sw*.5f,yy,sw*.5f,rh},u.scope==1?"Use range":"This frame",205,"Shift-click a range on the frame strip then assign it",m.first || m.last!=255,iris);
        button({dx,yy+rh+gapY,sw*.5f,rh},"Flip ramp",206,"Swap the start and end amounts");
        button({dx+sw*.5f,yy+rh+gapY,sw*.5f,rh},"Constant",207,"Use the start amount throughout");
    }
