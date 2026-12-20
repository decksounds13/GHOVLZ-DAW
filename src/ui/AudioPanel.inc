    void audioSettingsPanel() {
        const auto& state=s.audioPanel;
        const auto& draft=state.draft;
        const auto r=devicePickerShell(684,540,A::AudioSetup);
        const float x=r.x+22,y=r.y,field=x+132;
        const bool online=s.outputAvailable && S(f.audioBackend)!="Off";
        label("Audio setup",x,y+12,21,text,true);
        label(online?S(f.audioBackend)+"   /   "+num(e.exportRate())+" Hz   /   "+
              (s.inputAvailable?"Input + output":"Output only"):"Audio offline",
              x+230,y+17,14,online?mint:coral,true,357);
        using AP=Studio::AudioPanel;
        auto drop=[&](Rect b,int menu) {
            bool on=state.menu==menu || b.contains(s.mx,s.my);
            float mid=b.y+b.h*.5f,ax=b.x+b.w-14;
            auto tint=on?gold:low;
            c.line(ax-4,mid-2,ax,mid+2,tint,1.7f);c.line(ax,mid+2,ax+4,mid-2,tint,1.7f);
            box({b.x+6,b.y+b.h-2,b.w-12,1},on?gold:edge);
            zone(b,A::AudioList,menu,-1,-1,"Choose from list   /   Apply when ready");
        };
        auto endpoint=[&](bool input,float dy) {
            const auto& list=input?state.devices.inputs:state.devices.outputs;
            const auto& id=input?draft.inputId:draft.outputId;
            const auto action=input?A::AudioInputStep:A::AudioOutputStep;
            const S name=AudioDevices::label(list,id);
            const bool unavailable=std::none_of(list.begin(),list.end(),[&](const auto& d){return d.id==id;});
            label(input?"Input":"Output",x,y+dy+9,16,text,true);
            btn({field,y+dy,34,34},"<",action,-1,false,gold,"Previous device");
            box({field+39,y+dy,430,34},background,4);
            label(name,field+49,y+dy+9,15,unavailable?coral:text,true,392);
            drop({field+39,y+dy,430,34},input?AP::Input:AP::Output);
            btn({field+474,y+dy,34,34},">",action,1,false,gold,"Next device");
            const auto& active=input?state.inputName:state.outputName;
            label("Active   /   "+(active.empty()?S("None"):active),field,y+dy+40,13,low,false,508);
        };
        const bool asio=draft.backend=="asio";
        const auto& hw=state.asio;
        const bool connected=asio && hw.frames>0 && state.active.device==draft.device;
        if(state.devices.asioAvailable) {
            label("Driver type",x,y+60,16,text,true);
            btn({field,y+52,109,31},"WASAPI",A::AudioBackend,0,!asio,gold,"Use Windows audio");
            btn({field+115,y+52,91,31},"ASIO",A::AudioBackend,1,asio,gold,"Use the interface's ASIO driver");
            if(connected) btn({field+348,y+52,160,31},"Driver panel",A::AudioControl,-1,false,mint,
                "Open the interface control panel and stop playback");
            else if(asio && !state.devices.drivers.empty()) label("Apply to query channels",field+229,y+60,14,low,false,275);
        }
        if(!asio) {
            endpoint(false,state.devices.asioAvailable?91:67);
            endpoint(true,state.devices.asioAvailable?150:136);
        } else {
            const auto& list=state.devices.drivers;
            label("Interface",x,y+101,16,text,true);
            btn({field,y+92,34,34},"<",A::AudioDriverStep,-1,false,gold,"Previous ASIO driver");
            box({field+39,y+92,430,34},background,4);
            label(list.empty()?S("No 64-bit ASIO driver detected"):AudioDevices::label(list,draft.device),
                field+49,y+101,15,list.empty()?coral:text,true,392);
            drop({field+39,y+92,430,34},AP::Driver);
            btn({field+474,y+92,34,34},">",A::AudioDriverStep,1,false,gold,"Next ASIO driver");
            auto pair=[&](bool in,float px) {
                int count=in?hw.inputs:hw.outputs;
                int index=in?draft.asioInput:draft.asioOutput;
                S value=index<0 || (connected && !count)?"Off":num(index*2+1);
                if(index>=0 && (!connected || index*2+1<count)) value+=" / "+num(index*2+2);
                const auto action=in?A::AudioPairIn:A::AudioPairOut;
                label(in?"Input":"Output",px,y+145,16,text,true);
                btn({px+132,y+136,34,31},"<",action,-1,false,gold,"Previous channel pair");
                label(value,px+174,y+145,14,text,true,72);
                drop({px+171,y+136,94,31},in?AP::PairIn:AP::PairOut);
                btn({px+270,y+136,34,31},">",action,1,false,gold,"Next channel pair");
            };
            if(!list.empty()) {
                pair(true,x);pair(false,x+336);
            } else label("Connect your interface, then refresh the list.",field,y+144,15,text,true,508);
            auto ms=[&](int n)->S {return n<0?"Unknown":num(1000.*n/state.active.sampleRate,2)+" ms";};
            S line=connected?"Active   "+num(hw.frames)+" frames     In   "+ms(hw.inputLatency)+
                "     Out   "+ms(hw.outputLatency)+"     Round trip   "+ms(hw.roundTrip()):
                list.empty()?"Install the interface maker's x64 ASIO driver or choose WASAPI.":
                "Apply to see the actual buffer and driver-reported latency.";
            label(line,x,y+180,14,connected?mint:low,false,640);
        }
        box({x,y+207,640,1},edge);
        label("Engine rate",x,y+232,16,text,true);
        for(int i=0;i<int(audioRates.size());++i) {
            const int rate=audioRates[i];
            btn({field+i*128,y+224,124,33},num(rate)+" Hz",A::AudioRate,rate,draft.sampleRate==rate,gold,
                "Choose the engine and export sample rate",-1,-1,14);
        }
        label("Buffer",x,y+279,16,text,true);
        for(int i=0;i<int(audioBuffers.size());++i) {
            const int frames=audioBuffers[i];
            btn({field+i*85.5f,y+271,80.5f,33},num(frames),A::AudioBuffer,frames,draft.frames==frames,gold,
                "Request "+num(frames)+" frames per block",-1,-1,14);
        }
        if(asio) {
            btn({x,y+317,200,32},draft.alignTakes?"Auto-align takes   ON":"Auto-align takes   OFF",
                A::AudioAlign,-1,draft.alignTakes,mint,"Correct dry recording placement using reported latency");
            btn({x+207,y+317,238,32},draft.fastMonitor?"Low latency monitor   ON":"Low latency monitor   OFF",
                A::AudioMonitorFast,-1,draft.fastMonitor,mint,"Skip added mixer delay on live inputs. Inserts stay active.");
            label(num(1000.*draft.frames/draft.sampleRate,2)+" ms requested",x+459,y+326,14,text,true,181);
            label(connected && hw.roundTrip()<0 && draft.asioInput>=0?
                "Round trip unavailable. Check driver settings before recording.":
                "Driver values exclude plug-in processing. The interface may adjust the buffer.",x,y+361,14,low,false,640);
        } else {
        label("Requested block",x,y+324,14,low);
        label(num(1000.*draft.frames/draft.sampleRate,2)+" ms",field,y+324,15,text,true);
        label("Active output period",field+156,y+324,14,low);
        label(online && state.periodMs>0?num(state.periodMs,2)+" ms":"Unknown",field+343,y+324,15,text,true);
        label("The driver may adjust the period. Round-trip latency also includes input and processing.",
              x,y+352,14,low,false,640);
        }
        const bool edited=draft!=state.active || state.autoDraft!=state.automatic;
        const auto tint=state.error?coral:edited?gold:mint;
        box({x,y+386,640,66},tint.withAlpha(14),5);
        box({x,y+394,3,50},tint,1);
        const bool unavailable=asio && state.devices.drivers.empty();
        label(unavailable?"No ASIO interface available":!state.message.empty()?state.message:edited?"Pending changes":state.autoDraft?"Automatic interface detection":"Manual audio preferences",
              x+14,y+397,15,tint,true,610);
        label(unavailable?"Choose WASAPI to use Windows audio devices.":"Applying stops playback. Successful changes are saved for this computer.",
              x+14,y+423,14,low,false,610);
        btn({x,y+479,113,36},"Refresh list",A::AudioRefresh);
        btn({x+120,y+479,106,36},"Defaults",A::AudioDefaults);
        btn({x+232,y+479,139,36},"Auto detect",A::AudioDetect,-1,state.autoDraft,mint,
            "Find a connected interface when idle. Changing a setting pins your choice.");
        btn({x+379,y+479,99,36},edited?"Cancel":"Back",A::AudioSetup);
        if(!asio || !state.devices.drivers.empty()) btn({x+485,y+479,155,36},edited?"Apply":"Restart audio",A::AudioApply,-1,true,mint);
        if(state.menu) {
            auto rows=state.options();
            const int count=int(rows.size());
            const int cursor=std::clamp(state.cursor,0,std::max(0,count-1));
            const int first=std::clamp(cursor-4,0,std::max(0,count-8));
            const bool pair=state.menu>=AP::PairIn;
            const bool in=state.menu==AP::Input;
            const float left=pair?(state.menu==AP::PairIn?x+5:x+339):field;
            const float top=y+(pair?172:in?(state.devices.asioAvailable?188:174):state.devices.asioAvailable?129:105);
            const float width=pair?300:508;
            const int visible=std::min(count,8);
            const float height=12+std::max(1,visible)*33+(count>8?31:0);
            s.targets.clear();
            zone({0,0,w,h},A::AudioList,0);
            box({left-3,top+3,width+6,height+5},black.withAlpha(135),9);
            box({left-1,top-1,width+2,height+2},edge,7);box({left,top,width,height},raised,6);
            if(!count)label("No devices available",left+16,top+13,14,low);
            for(int r=0;r<visible;++r) {
                const int k=first+r;
                const Rect b{left+5,top+6+33*r,width-10,32};
                const bool current=rows[k].id==state.choice();
                const bool hot=b.contains(s.mx,s.my);
                box(b,hot?edge:k==cursor?gold.withAlpha(38):raised,4);
                if(current)c.fillEllipse(b.x+12,b.y+16,3.5f,3.5f,mint);
                label(rows[k].name,b.x+24,b.y+8,14,current?mint:text,current,b.w-32);
                zone(b,A::AudioChoose,k,-1,-1,rows[k].name);
            }
            if(count>8){
                float bottom=top+height-32;
                btn({left+7,bottom,34,26},"<",A::AudioCursor,-8);
                center(num(first+1)+" - "+num(first+visible)+" / "+num(count),{left+44,bottom,width-88,26},13,low);
                btn({left+width-41,bottom,34,26},">",A::AudioCursor,8);
            }
        }
    }
