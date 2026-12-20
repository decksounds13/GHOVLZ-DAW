    void phraseGraph(Rect r,const MidiPlan& midi,const MidiSpec& spec,float progress) {
        const int bars=std::max(1,spec.bars);
        const float pad=spec.drums?66:43;
        const float left=r.x+pad,width=r.w-pad-4;
        const float top=r.y+19,height=r.h-23;
        int lo=127,hi=0;
        for(const auto& note:midi.notes) {lo=std::min(lo,note.pitch);hi=std::max(hi,note.pitch);}
        if(hi-lo<8) {hi+=4;lo-=4;}
        const int rows=spec.drums?8:hi-lo+1;
        const float gap=height/rows;
        box(r,background,4);
        constexpr const char* pitches[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        for(int i=0;i<rows;++i) {
            float yy=top+i*gap;
            const int key=hi-i;
            auto ink=spec.drums?color(7-i):low;
            if(spec.drums || (key>=0 && key<=127 && key%12==0)) {
                S name=spec.drums?S(drumNames[7-i]):S(pitches[key%12])+num(key/12-1);
                if(spec.drums && name=="Closed hat") name="Cl. hat";
                if(gap>=12 || !spec.drums)
                    label(name,r.x+6,yy+(gap-13)*.5f,12,ink,true,pad-7);
            }
            if(spec.drums?i%2==0:key>=0 && key<=127 && S(pitches[key%12]).size()==2)
                box({left,yy,width,gap},whiteGlass(9));
            box({left,yy,width,1},whiteGlass(13));
        }
        for(int bar=0;bar<bars;++bar) {
            const float x=left+width*bar/bars;
            label(num(bar+1),x+3,r.y+2,12,low,true);
            for(int beat=0;beat<std::max(1,spec.numerator);++beat) {
                if(beat && width/(bars*spec.numerator)<5) continue;
                const float xx=x+beat*width/(bars*std::max(1,spec.numerator));
                box({xx,top,1,height},whiteGlass(beat?18:58));
            }
        }
        for(const auto& n:midi.notes) {
            const int key=spec.drums?int(std::find(gmMap.begin(),gmMap.end(),n.pitch)-gmMap.begin()):n.pitch;
            const int index=spec.drums?7-key:hi-key;
            const float x=left+float(n.startQ/midi.lengthQ)*width;
            float noteW=std::min(left+width-x,std::max(2.f,float(n.lengthQ/midi.lengthQ)*width-1));
            float noteH=std::clamp(gap-2,1.5f,12.f);
            const float y=top+(index+.5f)*gap-noteH*.5f;
            auto ink=(spec.drums?color(key):mint).withAlpha(int(88+167*n.velocity));
            box({x,y,noteW,noteH},ink,1.4f);
        }
        if(progress>=0) {
            const double length=midi.lengthQ*60./spec.bpm;
            float fraction=float(std::min(1.,progress*(std::min(32.,length)+.75)/length));
            box({left+width*fraction,r.y+3,1.5f,r.h-6},text);
        }
    }

    void assistant() {
        auto& a=s.sound;
        auto* t=s.track(s.row);
        const bool editing=a.mode==EditRack, midi=a.mode==WriteMidi, synth=a.mode==NewPatch, rebuilding=a.mode==RebuildMix;
        const bool ready=a.hasPreview(),follow=ready || !a.history.empty() || !a.seed.notes.empty();
        const bool compact=foot-head<585;
        const float width=std::min(1350.f,w-side-30),x=side+(w-side-width)*.5f;
        const float top=head+(compact?9:19);
        label("Studio Assistant",x,top,22,text,true);
        label("LOCAL AUDIO",x+width-363,top+6,13,mint,true);
        btn({x+width-253,top-1,118,31},"Split stems",A::MixMidi,1,false,gold,"Separate drums, bass and other music");
        btn({x+width-129,top-1,129,31},"Mix to MIDI",A::MixMidi,-1,false,mint,"Transcribe a mix");
        const float bar=top+(compact?38:52),tab=std::min(183.f,(width-146)/5);
        constexpr const char* titles[]={"Effect chain","ARC preset","Tweak rack","Generate MIDI","Rebuild"};
        constexpr const char* tips[]={"Append new effects","Add a new ARC patch","Edit the current channel's native devices","Create a new MIDI clip",
            "Analyze a mix, then choose Rebuild to arrange the detected MIDI parts"};
        box({x,bar,width,38},desk,6);
        constexpr const char* shortTitles[]={"Chain","ARC","Tweak","MIDI","Rebuild"};
        for(int i=0;i<5;++i) btn({x+3+i*tab,bar+3,tab-4,32},tab<116?shortTitles[i]:titles[i],a.busy?A::None:A::AgentMode,i,
            a.mode==i,gold,tips[i],-1,-1,tab<145?13:15);
        if(a.studio) center("Codex  /  ChatGPT",{x+width-143,bar+3,140,32},13,mint);
        else {
            const bool canForget=a.keySource=="Session" || a.keySource=="Windows";
            btn({x+width-143,bar+3,canForget?75.f:140.f,32},canForget?"Key set":a.configured?"Replace API key":"Add API key",
                a.busy?A::None:A::AgentKey,-1,false,a.configured?mint:low,
                a.configured?"Replace OpenAI key   /   Source: "+a.keySource:"Enter a personal OpenAI API key for prompt requests",-1,-1,13);
            if(canForget) btn({x+width-65,bar+3,62,32},"Forget",a.busy?A::None:A::AgentForget,-1,false,low,
                "Remove the GHOVLZ session key and saved Windows credential",-1,-1,13);
        }
        const float y=bar+(compact?45:50),height=std::min(590.f,foot-y-11),bottom=y+height;
        const float split=std::floor(width*.485f);
        const Rect left{x,y,split-5,height},right{x+split+5,y,width-split-5,height};
        box(left,desk,7);box(right,desk,7);
        const float lx=left.x+13,rx=right.x+13,lw=left.w-26,rw=right.w-26;
        const float font=lw<390?13:15;
        const bool fixed=a.busy || ready;
        const bool locked=fixed && !(midi && a.onTrack && !a.busy);
        auto choice=[&](float yy,const S& value,A action,const S& tip) {
            box({lx,yy,lw,29},background,4);
            if(!locked) {
                btn({lx,yy,31,29},"<",action,-1,false,low,"Previous "+tip);
                btn({lx+lw-31,yy,31,29},">",action,1,false,low,"Next "+tip);
            }
            center(value,{lx+(locked?0:33),yy,lw-(locked?0:66),29},font,text);
        };
        label(rebuilding?"MIX TO MIDI":midi?"DESTINATION":synth?"INSTRUMENT":editing?"EDIT TARGET":"APPEND TO",lx,y+11,13,gold,true);
        if(midi && !a.busy) btn({lx+lw-141,y+5,141,25},a.onTrack?"Selected track":"New track",A::AgentDestination,0,a.onTrack,mint,
            "Switch between a new MIDI track and an empty space on the selected MIDI track",-1,-1,13);
        if(rebuilding && a.source) {
            const auto& in=a.source->input;
            label(a.sourceName,lx,y+36,17,text,true,lw);
            label(num(in.bpm)+" BPM   /   "+num(in.notes[0].size()+in.notes[1].size()+in.notes[2].size())+
                " notes   /   "+num(int(std::ceil(in.lengthQ*60/in.bpm)))+" sec",lx,y+65,14,low,false,lw);
        } else if(synth) {
            label("ARC   /   New MIDI track",lx,y+40,17,text,true,lw);
        } else if(midi && !a.onTrack) {
            label(a.spec.drums?"Drum Machine   /   909":"ARC   /   Glass Keys",lx,y+38,16,text,true,lw-68);
            if(!fixed) label(num(p.numerator)+"/"+num(p.denominator),lx+lw-38,y+39,14,low);
        } else choice(y+33,t?t->name:S("No selected channel"),A::AgentTrack,"channel");
        if(editing) {
            auto slots=s.soundSlots();
            S name=a.scope<0?"Last added":a.scope?"Device "+num(a.scope):"All native";
            if(slots.size()==1 && t) name+="   /   "+t->devices[slots.front()].name;
            else name+="   /   "+num(slots.size())+" devices";
            choice(y+67,name,A::AgentScope,"native device");
        } else if(midi) {
            const float step=lw/3;
            btn({lx,y+67,step-3,29},a.spec.drums?"Drums":"Melodic",fixed?A::None:A::AgentPart,0,a.spec.drums,lilac,
                "Switch between a melodic phrase and drum hits",-1,-1,font);
            btn({lx+step,y+67,step-3,29},num(a.spec.bars)+(a.spec.bars==1?" bar":" bars"),fixed?A::None:A::AgentBars,0,false,low,
                "Cycle 1, 2, 4 or 8 bars",-1,-1,font);
            if(a.spec.drums) {
                const char* maps[]={"Halpern","M&M 2","GM","GGD","M&M GM"};
                const bool kit=a.onTrack && t && std::any_of(t->devices.begin(),t->devices.end(),[](const auto& d){return d.type=="beatbox";});
                btn({lx+step*2,y+67,step,29},kit?"Pad map":maps[a.drumMap],kit || a.busy?A::None:A::AgentMap,1,false,gold,
                    kit?"Use this drum machine's current note assignments":"Change the note map for the inserted drum clip",-1,-1,font);
            } else center(num(p.bpm)+" BPM",{lx+step*2,y+67,step,29},font,low);
        } else if(!rebuilding) label(synth?"Your current instrument stays in place.":"New effects go after existing inserts.",lx,y+74,13,low,false,lw);
        const float promptY=y+110;
        label(follow?"FOLLOW-UP":"DESCRIBE THE SOUND",lx,promptY,13,gold,true);
        if(!a.history.empty()) label(a.history.back(),lx+98,promptY,13,low,false,lw-98);
        Rect input{lx,promptY+23,lw,bottom-132-(promptY+23)};
        box(input,background,5);
        if(a.typing) c.strokeRect(input,a.replace?mint:gold,1.3f);
        if(!a.busy) zone(input,A::AgentPrompt,-1,-1,-1,"Type a request   /   Ctrl+A to replace   /   Enter finishes typing");
        const bool empty=a.prompt.empty();
        S edit=a.prompt;
        if(empty) {
            if(rebuilding) edit=follow?"Keep the groove. Lower the lead 3 dB and add more bass movement.":
                "Rebuild the drop with a 909, four-on-the-floor kicks, a heavy FM bass and a clean sub.";
            else if(midi) edit=a.spec.drums?(follow?"Keep the kicks. Add ghost notes before the last fill.":"Half-time rock groove with a floor tom fill in the last bar."):
                                  (follow?"Keep the rhythm. Make the ending climb.":"A syncopated D minor bassline with a pickup before the last bar.");
            else if(follow) edit=synth?"Slow the attack and soften the filter.":"Keep that balance, but back off the brightness.";
            else if(editing) edit="Reduce the drive on the second Tape and move it before the compressor.";
            else if(synth) edit="A dark, wide pad with a slow attack and a gently drifting filter.";
            else edit="Tighten the rhythm guitar after my amp. Soften harsh pick noise.";
        }
        if(empty && input.h<78) {
            if(rebuilding) edit=follow?"Lower the lead by 3 dB.":"Add a 909 kick and a clean sub.";
            else if(input.h<58) edit=follow?"Describe a change...":"Describe a sound...";
        }
        if(a.typing && !empty) edit+="|";
        std::vector<S> lines;
        for(size_t i=0;i<edit.size();) {
            const auto start=i;
            size_t wrap=0;
            while(i<edit.size()) {
                size_t next=i+1;
                while(next<edit.size() && (static_cast<unsigned char>(edit[next])&192)==128) ++next;
                if(c.textWidth(edit.substr(start,next-start),16,false)>lw-25 && i>start) {if(wrap>start)i=wrap;break;}
                if(edit[i]==' ') wrap=next;
                i=next;
            }
            lines.push_back(edit.substr(start,i-start));
        }
        const int visible=std::max(1,int((input.h-32)/21));
        const int firstLine=std::max(0,int(lines.size())-visible);
        for(int i=firstLine;i<int(lines.size());++i)
            label(lines[i],lx+11,input.y+8+21*(i-firstLine),16,empty?low:a.replace?mint:text,false,lw-22);
        if(!a.busy && !empty && input.h>=58) btn({lx+lw-62,input.y+input.h-25,56,22},"Clear",A::AgentClear,-1,false,low,"Clear just the text",-1,-1,12);
        if(empty && input.h>=58) label("Click to type",lx+11,input.y+input.h-23,13,muted);

        const float info=bottom-123;
        if(!a.message.empty()) {
            const auto wrap=a.message.find_last_of(' ',std::min<size_t>(a.message.size(),size_t(lw/7.7f)));
            if(wrap!=S::npos && c.textWidth(a.message,13,true)>lw) {
                label(a.message.substr(0,wrap),lx,info,13,coral,true,lw);
                label(a.message.substr(wrap+1),lx,info+18,13,coral,true,lw);
            } else label(a.message,lx,info,13,coral,true,lw);
        } else if(a.configured) {
            label(rebuilding?"Sends prompts and up to 256 notes per part.":midi?"Sends prompts, timing and preview notes.":"Sends prompts and native settings only.",lx,info,13,low,false,lw);
            label(a.studio?"Audio stays local. Uses your Codex allowance.":"Audio stays local. API charges may apply.",lx,info+18,13,low,false,lw);
        } else {
            label(rebuilding?"Local rebuild ignores typed requests.":"Offline examples ignore typed requests.",lx,info,13,low,false,lw);
            label("Add an OpenAI key to send a prompt.",lx,info+18,13,low,false,lw);
        }
        if(!a.busy) {
            const Rect demo{lx,bottom-75,lw*.5f-3,36},send{lx+lw*.5f+3,bottom-75,lw*.5f-3,36};
            btn(demo,rebuilding?(ready?"Local variation":"Local rebuild"):ready?"Try variation":"Try example",A::AgentDemo,-1,!a.configured,gold,"Local example using fixed changes. Nothing is sent.",-1,-1,font);
            if(a.configured) btn(send,a.studio?"Send to Codex":"Send to OpenAI",A::AgentRequest,-1,true,mint,"Request a proposal for review",-1,-1,font);
            else btn(send,"Add API key",A::AgentKey,-1,false,mint,"Enter your OpenAI key in a masked field",-1,-1,font);
        } else btn({lx,bottom-75,lw,36},"Discard request",A::AgentDismiss,-1,false,coral,"Ignore the response. Submitted requests may be billed.");
        label(a.history.empty()?(rebuilding?"Local rebuild uses fixed settings.":"Review the preview before applying."):num(a.history.size())+" prior prompts in context   /   Discard to reset",lx,bottom-30,13,low,false,lw);
        label(a.busy?"WORKING":ready?(a.demo?(rebuilding?"LOCAL REBUILD":"OFFLINE EXAMPLE"):"PREVIEW"):editing?"NATIVE DEVICES":"PREVIEW",rx,y+11,13,mint,true);
        if(ready && !a.busy) {
            if(!a.previous.empty())
                btn({rx+rw-119,y+4,119,24},"< Previous",A::AgentRevert,0,false,low,
                    "Restore the previous preview without changing your project",-1,-1,13);
            const float controls=bottom-54;
            label(rebuilding?"New arrangement":midi?a.midi.name:a.plan.name,rx,y+38,18,text,true,rw-90);
            if(rebuilding && a.take) {
                auto& take=*a.take;
                const auto progress=s.audition.active()?-1.f:e.previewProgress();
                const bool running=progress>=0;
                btn({rx+rw-88,y+31,88,31},running?"Stop":a.previewBusy?"Cancel":"Listen",A::AgentListen,0,running,mint,
                    "Preview the first 30 seconds through the proposed native instruments",-1,-1,14);
                const auto& tracks=take.plan.tracks;
                const float rowH=std::min(78.f,(height-210)/std::max(1,int(tracks.size())));
                for(int i=0;i<int(tracks.size());++i) {
                    auto& track=tracks[i];auto& clip=track.clips.front();
                    const float yy=y+75+i*rowH;
                    box({rx,yy,rw,rowH-4},background,5);
                    box({rx,yy,3,rowH-4},color(i+1),1);
                    label(track.name,rx+11,yy+6,14,text,true,rw-110);
                    label(num(int(track.volumeDb))+" dB",rx+rw-57,yy+6,13,low,true,54);
                    if(rowH>50) {
                        int lo=127,hi=0;
                        for(auto& n:clip.notes) {lo=std::min(lo,n.pitch);hi=std::max(hi,n.pitch);}
                        const float span=rw-23;
                        for(auto& n:clip.notes) {
                            float xx=rx+12+float(n.startQ/clip.lengthQ)*span;
                            float len=std::max(1.5f,float(n.lengthQ/clip.lengthQ)*span-1);
                            float ny=yy+27+(hi-n.pitch)*(rowH-42)/std::max(1,hi-lo);
                            box({xx,ny,len,3},color(i+1).withAlpha(int(95+155*n.velocity)),1);
                        }
                        if(running) box({rx+12+progress*span*float(std::min(1.,30*take.input.bpm/(60*take.input.lengthQ))),yy+23,1,rowH-32},text);
                    }
                }
                auto& r=take.recipe;
                label(num(int(std::round(r.quantize*100)))+"% grid    /    "+num(int(std::round(r.movement*100)))+
                    "% movement    /    "+num(take.edits)+" note edits",rx,bottom-126,13,low,true,rw);
                label(S(r.fourFloor?"Quarter kicks":"Original kicks")+"    /    "+(r.backbeat?"Backbeat":"Original snare"),
                    rx,bottom-106,13,low,false,rw);
            } else if(midi) {
                const float progress=s.audition.active()?-1.f:e.previewProgress();
                const bool running=progress>=0;
                btn({rx+rw-88,y+31,88,31},running?"Stop":a.previewBusy?"Cancel":"Listen",A::AgentListen,0,running,mint,
                    "Hear the first 32 seconds using the stock instrument. Project playback continues.",-1,-1,14);
                const Rect phrase{rx,y+75,rw,height-203};
                phraseGraph(phrase,a.midi,a.spec,progress);
                if(!a.busy && !e.recording()) {
                    const bool hot=phrase.contains(s.mx,s.my);
                    if(hot) box(phrase,mint.withAlpha(18),4);
                    zone(phrase,A::AgentMidiDrag,-1,-1,-1,"Drag this phrase onto a track in Arrange");
                }
                if(!a.spec.drums)btn({rx,bottom-123,84,28},"Guitar tab",A::GuitarPhrase,1,false,mint,
                    "Show fret positions for this phrase without adding a track",-1,-1,13);
                if(rw>342) label("Drag to Arrange",rx+(a.spec.drums?0:91),bottom-118,13,low,true,rw-221);
                btn({rx+rw-125,bottom-123,125,28},position(a.startQ,p),A::AgentMap,-1,false,gold,
                    "Use the current playhead as the insert point",-1,-1,13);
            } else {
                const float rowH=std::min(58.f,(height-165)/6);
                if(a.inspect>=0 && a.inspect<int(a.plan.edits.size())) {
                    const auto& edits=a.plan.edits[a.inspect];
                    btn({rx,y+71,63,27},"< List",A::AgentInspect,-1,false,gold,"All devices");
                    label(a.plan.devices[a.inspect].name,rx+71,y+75,14,text,true,rw-148);
                    if(a.offset>0) btn({rx+rw-68,y+71,31,27},"<",A::AgentInspect,100,false,gold,"Previous values");
                    if(a.offset+5<int(edits.size())) btn({rx+rw-33,y+71,31,27},">",A::AgentInspect,101,false,gold,"More values");
                    for(int i=a.offset;i<std::min(a.offset+5,int(edits.size()));++i) {
                        float yy=y+103+(i-a.offset)*rowH;
                        box({rx,yy,rw,rowH-3},raised,4);
                        label(edits[i],rx+9,yy+(rowH-20)*.5f,14,text,false,rw-17);
                    }
                } else {
                    if(a.first>0) btn({rx+rw-68,y+32,31,27},"<",A::AgentPage,-1,false,gold,"Previous devices");
                    if(a.first+6<int(a.plan.devices.size())) btn({rx+rw-33,y+32,31,27},">",A::AgentPage,1,false,gold,"More devices");
                    for(int i=a.first;i<std::min(a.first+6,int(a.plan.devices.size()));++i) {
                        auto& device=a.plan.devices[i];
                        auto detail=i<int(a.plan.details.size())?a.plan.details[i]:device.name;
                        float yy=y+72+(i-a.first)*rowH;
                        const bool custom=i<int(a.plan.edits.size()) && !a.plan.edits[i].empty();
                        Rect card{rx,yy,rw,rowH-4};
                        box(card,custom && card.contains(s.mx,s.my)?edge:raised,4);
                        box({rx,yy+4,3,rowH-12},custom?mint:color(i),1);
                        center(num(i+1),{rx,yy,34,rowH-4},14,gold);
                        if(custom && rowH>48) {
                            label(detail,rx+34,yy+6,14,text,true,rw-64);
                            label(a.plan.edits[i][0],rx+34,yy+27,13,low,false,rw-64);
                        } else label(detail,rx+34,yy+(rowH-21)*.5f,14,text,false,rw-(custom?60:39));
                        if(custom) {
                            center(">",{rx+rw-24,yy,23,rowH-4},16,mint);
                            zone(card,A::AgentInspect,i,-1,-1,"Compare original and proposed parameter values");
                        }
                    }
                }
            }
            // Apply re-checks the full rack snapshot including manual values.
            const bool matched=rebuilding?s.soundCurrent():synth || (midi?!a.onTrack || (t && a.target==t->id):t && a.target==t->id);
            const S hint=rebuilding?"New project with a muted reference.":editing?"Automation stays active. Review edits with >.":midi?(a.spec.drums?"Listen uses the stock 909 kit.":"Listen uses ARC Glass Keys."):"One undo restores the previous setup.";
            if(midi) btn({rx+rw-125,bottom-91,125,28},"Save MIDI...",A::AgentSave,0,false,gold,
                "Save the current phrase as a MIDI file with the selected note map",-1,-1,13);
            label(matched?hint:"Channel changed. Return to the original track.",rx,bottom-84,13,matched?low:coral,false,rw-(midi?130:0));
            btn({rx,controls,87,36},"Discard",A::AgentDismiss,-1,false,low,"Clear this proposal and its conversation",-1,-1,14);
            if(matched) btn({rx+95,controls,rw-95,36},rebuilding?"Create project":midi?(a.onTrack?"Insert clip":"Create MIDI track"):editing?"Apply edits":synth?"Create MIDI track":"Append chain",
                   A::AgentApply,-1,true,mint,rebuilding?"Open a new project with these instruments and a muted source":"Apply this preview as one undoable change",-1,-1,14);
        } else {
            label(a.busy?(a.studio?"Waiting for Codex...":"Waiting for OpenAI..."):rebuilding?"Revoice the mix":editing?"Current signal order":midi?"Compose a phrase":"Review before applying",rx,y+41,18,text,true,rw);
            if(rebuilding && a.source) {
                auto& in=a.source->input;
                const char* parts[]={"Drums","Bass","Melody"};
                for(int i=0;i<3;++i) {
                    const float yy=y+78+i*39;
                    box({rx,yy,rw,35},raised,4);
                    label(parts[i],rx+12,yy+8,15,color(i+1),true);
                    label(in.notes[i].empty()?S("Off"):num(in.notes[i].size())+" notes",rx+rw-100,yy+8,14,low,false,99);
                }
                label("Preview the parts together before creating",rx,y+212,14,low,false,rw);
                label("a new project. Your source starts muted.",rx,y+233,14,low,false,rw);
            } else if(editing && !a.busy) {
                const auto slots=s.soundSlots();
                const int limit=std::max(1,int((height-147)/35));
                if(slots.empty()) label("Choose a channel with native devices.",rx,y+83,14,low,false,rw);
                for(int i=0;i<std::min(limit,int(slots.size()));++i) {
                    auto& d=t->devices[slots[i]];
                    const float yy=y+78+i*35;
                    box({rx,yy,rw,32},raised,4);
                    center(num(i+1),{rx,yy,32,32},14,gold);
                    label(d.name,rx+35,yy+7,14,d.bypass?muted:text,true,rw-112);
                    if(d.bypass) label("Bypassed",rx+rw-75,yy+7,13,low);
                    else center(a.scope==0?">":"All",{rx+rw-47,yy,47,32},13,mint);
                    zone({rx,yy,rw,32},A::AgentScope,a.scope==0?101+i:100,-1,-1,
                         a.scope==0?"Edit this instance only":"Select the full native rack");
                }
                if(int(slots.size())>limit) label("+ "+num(slots.size()-limit)+" more devices",rx,bottom-66,13,low);
                if(follow) btn({rx,bottom-46,155,32},"New conversation",A::AgentDismiss,-1,false,low,"Clear previous prompt context",-1,-1,13);
                else label("Third-party plug-ins stay in place.",rx,bottom-39,13,low,false,rw);
            } else {
                label(a.busy?"Your project stays editable while you wait.":midi?"Listen before inserting at the playhead.":synth?"ARC will go on a new MIDI track.":"Effects will follow existing inserts.",rx,y+88,14,low,false,rw);
                label("Ask for changes before or after applying.",rx,y+112,14,low,false,rw);
                label("Ctrl+Z undoes an applied change.",rx,y+136,14,low,false,rw);
            }
            if(!a.busy && follow && !editing)
                btn({rx,bottom-54,148,34},"New conversation",A::AgentDismiss,-1,false,low,"Forget earlier requests and previews",-1,-1,13);
        }
    }

