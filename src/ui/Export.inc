    void exportDialog() {
        const auto r=devicePickerShell(742,492,A::ExportCancel);
        const auto& options=s.exportOptions;
        const float x=r.x+22,y=r.y,right=r.x+r.w-22,field=x+118;
        label("Export WAV",x,y+11,21,text,true);
        label("Stereo   /   24-bit PCM   /   "+num(e.exportRate())+" Hz",right-382,y+15,15,mint,true,324);

        int solos=0,mutes=0;
        S soloNames,muteNames;
        auto listStrip=[&](const Track& t) {
            if(t.solo) {if(solos++) soloNames+=", ";soloNames+=t.name;}
            if(t.mute) {if(mutes++) muteNames+=", ";muteNames+=t.name;}
        };
        for(const auto& t:p.tracks) listStrip(t);
        listStrip(p.master);
        label("Mix",x,y+75,17,text,true);
        btn({field,y+68,136,35},"Full mix",A::ExportMix,0,!options.audition,gold,"Ignore solo buttons and keep mutes");
        btn({field+142,y+68,151,35},"Audition mix",A::ExportMix,1,options.audition,gold,"Keep solos and mutes");
        label(options.audition?"Honors solos and mutes":"Ignores solos, keeps mutes",
              field+311,y+76,15,low,false,right-field-311);
        label("Solo   "+num(solos),x,y+118,14,solos?gold:muted,true);
        label(solos?soloNames:"None",field,y+118,14,solos?text:muted,false,right-field);
        label("Muted   "+num(mutes),x,y+142,14,mutes?coral:muted,true);
        label(mutes?muteNames:"None",field,y+142,14,mutes?text:muted,false,right-field);
        box({x,y+175,right-x,1},edge);

        const double start=options.loopRange?p.loopStart:0,finish=options.loopRange?p.loopEnd:s.end();
        auto time=[](double seconds) {
            seconds=std::clamp(seconds,0.,5999999.);
            const int cs=int(std::round(seconds*100));
            char value[32];
            std::snprintf(value,sizeof value,"%d:%02d.%02d",cs/6000,(cs/100)%60,cs%100);
            return S(value);
        };
        const double seconds=60./std::max(1.,p.bpm);
        label("Range",x,y+200,17,text,true);
        btn({field,y+193,136,35},"Arrangement",A::ExportRange,0,!options.loopRange,gold);
        btn({field+142,y+193,151,35},"Loop region",A::ExportRange,1,options.loopRange,gold);
        label(time(start*seconds)+"   -   "+time(finish*seconds),field+311,y+201,15,text,true,right-field-311);
        label(options.loopRange?"One pass between the loop markers.":"From the start of the timeline through the final clip.",
              field,y+237,14,low);
        label("FX tail",x,y+283,17,text,true);
        constexpr int times[]={0,250,500,1000,2000,4000,8000,15000,30000};
        const float step=(right-field+5)/9;
        for(int n=0;n<9;++n) {
            const int ms=times[n];
            const S value=ms==0?"Off":ms==250?"0.25 s":ms==500?"0.5 s":num(ms/1000)+" s";
            btn({field+n*step,y+276,step-5,33},value,A::ExportTail,ms,
                int(std::round(options.tailSeconds*1000))==ms,mint,"Additional release time",-1,-1,14);
        }
        label("Let notes, echoes and reverb decay after the range ends.",field,y+319,14,low);
        const bool ready=s.exportReady();
        bool clips=false;
        for(const auto& t:p.tracks) if(!t.mute) {
            const double offset=t.playbackOffsetQ(p.bpm);
            for(const auto& clip:t.clips)
                clips|=clip.startQ+offset<finish && clip.startQ+offset+clip.lengthQ>start;
        }
        S warning;
        if(s.end()<=0) warning="Add clips to the arrangement before exporting.";
        else if(!ready) warning="Choose a valid range within the export length limit.";
        else if(p.master.mute) warning="Master is muted. This WAV will be silent.";
        else if(!clips) warning="No unmuted clips in this range. The WAV may be silent.";
        else if(solos && options.audition) warning="Solo is active. Only the audition mix will be rendered.";
        const Color tint=warning.empty()?mint:gold;
        box({x,y+354,right-x,61},tint.withAlpha(15),5);
        box({x,y+361,3,47},tint,1);
        label(ready?"Duration   "+time((finish-start)*seconds+options.tailSeconds):"Check export settings",
              x+14,y+362,16,tint,true);
        label(warning.empty()?"Arrangement playback only. The metronome and live inputs are excluded.":warning,
              x+14,y+387,14,warning.empty()?low:gold,false,right-x-22);
        label("Esc to cancel    /    Enter to continue",x,y+445,14,muted);
        btn({right-274,y+435,98,36},"Cancel",A::ExportCancel);
        const Rect save{right-168,y+435,168,36};
        if(ready) btn(save,"Choose file...",A::ExportConfirm,-1,true,gold,"Choose a destination and render");
        else center("Choose file...",save,15,muted);
    }
