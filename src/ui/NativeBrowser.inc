    void nativeStar(Rect r,bool on,A action,int index,const S& hint) {
        const bool hot=r.contains(s.mx,s.my);
        if(hot || (on && action==A::NativeFavorites)) box(r,gold.withAlpha(29),4);
        const auto ink=on || hot?gold:muted;
        const float x=r.x+r.w*.5f,y=r.y+r.h*.5f;
        float px=x,py=y-8;
        for(int n=1;n<=10;++n) {
            const float radius=n%2?3.9f:8.f;
            const float xx=x+radius*std::sin(.62831853f*n),yy=y-radius*std::cos(.62831853f*n);
            if(on) for(int j=1;j<6;++j)
                c.line(x,y,px+(xx-px)*j/6,py+(yy-py)*j/6,ink,1.4f);
            c.line(px,py,xx,yy,ink,1.25f);
            px=xx;
            py=yy;
        }
        zone(r,action,index,-1,-1,hint);
    }

    void nativeSearchBox(Rect r,bool focus,bool midi=false) {
        const auto stroke=focus?gold:edge;
        box(r,stroke,5);
        box({r.x+1,r.y+1,r.w-2,r.h-2},background,4);
        const float mid=r.y+r.h*.5f;
        c.arc(r.x+14,mid-2,5,0,6.28318f,focus?gold:muted,1.6f);
        c.line(r.x+18,mid+2,r.x+23,mid+7,focus?gold:muted,1.6f);
        const bool clear=!s.nativeQuery.empty();
        const S query=pluginPath(s.nativeQuery,r.w-59,14);
        const S placeholder=midi?(s.waveFilesOpen?"Find WAV files":"Search MIDI"):s.libraryFilter==3?"Find preset":r.w>230?"Search devices or #tags":"Search or #tag";
        label(clear?query:placeholder,r.x+29,mid-8,14,clear?text:muted,false,r.w-(clear?56:34));
        if(focus) box({r.x+28+c.textWidth(query,14,false),mid-8,1,17},gold);
        zone({r.x,r.y,r.w-(clear?25:0),r.h},A::NativeSearch,-1,-1,-1,
             midi?"Search files and folders":"Search instruments, effects, vendors and tags");
        if(clear) {
            const Rect b{r.x+r.w-25,r.y,25,r.h};
            center("x",b,15,b.contains(s.mx,s.my)?gold:low);
            zone(b,A::NativeClear,-1,-1,-1,"Clear search");
        }
    }

    float nativeCompletions(float x,float y,float width,bool picker) {
        if(!s.nativeSearchFocus || s.picking!=picker) return 0;
        const auto hints=s.librarySuggestions();
        // Keep one full row above the player even with the meter strip expanded.
        const int maxHints=!picker && s.libraryFilter==3?
            std::clamp(int((foot-head-361-(bankTools()?30:0))/26),0,4):4;
        const int n=std::min(maxHints,int(hints.size()));
        if(!n) return 0;
        const int cols=std::min(n,picker?4:width>=246?2:1);
        const float stride=(width+4)/cols;
        for(int j=0;j<n;++j) {
            const Rect b{x+(j%cols)*stride,y+(j/cols)*26.f,stride-4,23};
            const auto tint=hints[j].starts_with("#")?lilac:mint;
            box(b,tint.withAlpha(b.contains(s.mx,s.my)?45:19),4);
            label(hints[j],b.x+8,b.y+3,13,tint,true,b.w-16);
            zone(b,A::NativeComplete,j,-1,-1,"Complete "+hints[j]+(j==0?"   /   Tab":""));
        }
        return ((n+cols-1)/cols)*26.f;
    }

    // All browser actions keep the original registry or catalog index.
    void libraryFilters(Rect r,bool midi=false) {
        const bool wide=r.w>235;
        const float step=(r.w-(wide?39:31))/3;
        const float adjustment=wide?0.f:7.f;
        auto tab=[&](float x,float width,S name,int id) {
            btn({x,r.y,width,r.h},name,A::LibraryFilter,id,!midi && s.libraryFilter==id,
                gold,"Show "+name+" devices",-1,-1,wide?14:13);
        };
        tab(r.x,step-3-adjustment,"All",0);
        tab(r.x+step-adjustment,step+2*adjustment-3,"Native",1);
        tab(r.x+2*step+adjustment,step-adjustment-3,"VST",2);
        nativeStar({r.x+3*step,r.y,r.w-3*step,r.h},s.nativeFavoritesOnly,A::NativeFavorites,-1,
                   midi?(s.nativeFavoritesOnly?"Show all files":"Show favorites"):
                        (s.nativeFavoritesOnly?"Show all devices":"Show favorites"));
    }

    bool bankTools() const {
        return s.bank.source!=PreviewBank::Stock && !s.bank.listingPlugins();
    }
    void bankTabs(Rect r) {
        struct Tab {int id;const char* name;const char* help;};
        constexpr Tab tabs[]{
            {PreviewBank::Stock,"Stock","Factory instruments and effects"},
            {PreviewBank::User,"User","Saved device presets and ARC patches"},
            {PreviewBank::Chains,"Chains","Factory and saved effect chains"},
            {PreviewBank::Racks,"Racks","Factory and saved instrument and effect racks"},
            {PreviewBank::Vst,"VST","Browse programs of a scanned plug-in"}
        };
        // Give longer names their actual text width even at the narrowest sidebar size.
        const float gap=r.w<205?2.f:3.f;
        float font=r.w>=213?13.f:r.w>=189?12.f:r.w>=170?11.f:10.f,spare;
        for(;;) {
            spare=r.w-4*gap;
            for(const auto& tab:tabs) spare-=c.textWidth(tab.name,font,true);
            if(spare>=30 || font<=9) break;
            font-=.5f;
        }
        float start=r.x;
        for(const auto& tab:tabs) {
            const float width=c.textWidth(tab.name,font,true)+spare/5;
            btn({start,r.y,width,r.h},tab.name,A::BankSource,tab.id,s.bank.source==tab.id,mint,tab.help,-1,-1,font);
            start+=width+gap;
        }
    }
    void bankActions(Rect r) {
        const bool vst=s.bank.source==PreviewBank::Vst;
        if(vst) {
            const float w=std::clamp(r.w*.39f,48.f,120.f);
            btn({r.x,r.y,w,r.h},r.w<235?"< VST":"< "+s.bank.provider.name,A::BankBack,-1,false,mint,
                "Back to scanned plug-ins",-1,-1,12);
            r.x+=w+3;r.w-=w+3;
        }
        const float split=(r.w-3)*.52f;
        btn({r.x,r.y,split,r.h},r.w<125?"+ Dir":"+ Folder",A::BankFolder,-1,false,gold,
            vst?"Choose a folder of .vstpreset or .fxp files for this plug-in":
                "Choose a folder containing ARC patches, presets, chains or racks",-1,-1,12);
        btn({r.x+split+3,r.y,r.w-split-3,r.h},r.w<125?"Scan":"Refresh",A::BankRefresh,-1,false,mint,
            "Refresh this bank from disk",-1,-1,12);
    }
    S bankMessage() const {
        if(s.bank.pending) return s.bank.source==PreviewBank::Vst?"Reading programs...":"Reading files...";
        if(s.nativeFavoritesOnly) return "No favorites here";
        if(s.nativeQuery.empty()) {
            if(s.bank.listingPlugins()) return "No plug-ins scanned";
            if(s.bank.source==PreviewBank::User) return "Drop a saved preset here";
        }
        return "No matches";
    }

    void auditionButton(Rect r,int id) {
        const auto& a=s.audition;
        const bool on=a.id==id && a.active(),hot=r.contains(s.mx,s.my);
        const float x=r.x+r.w*.5f,y=r.y+r.h*.5f;
        box(r,on?mint:mint.withAlpha(hot?55:18),5);
        if(on) box({x-4.5f,y-4.5f,9,9},desk,1);
        else for(int i=0;i<10;++i) {
            const float half=(10-i)*.6f;
            c.line(x-4+i,y-half,x-4+i,y+half,hot?text:mint,1.4f);
        }
        zone(r,A::ListenPreset,id,-1,-1,on?"Stop preview   /   Esc":"Play preview   /   Ctrl+Enter");
    }

    void auditionStrip(Rect r,bool inlineWave) {
        const auto& a=s.audition;
        const float controls=inlineWave?190.f:r.w;
        auditionButton({r.x,r.y,25,25},a.id);
        btn({r.x+29,r.y,47,25},"Auto",A::AutoListen,-1,a.automatic,mint,
            "Auto preview   /   Click or use arrows to listen   /   Double-click to insert",-1,-1,13);
        const Rect level{r.x+80,r.y,controls-80,25};
        box(level,raised,4);
        const float fill=level.w*a.level*.01f;
        if(fill>1) box({level.x,level.y,fill,level.h},gold.withAlpha(45),3);
        box({level.x+1,level.y+23,std::max(1.f,fill-2),2},gold,1);
        center((level.w>=98?"Preview ":"Vol ")+num(a.level)+"%",level,12,text);
        zone(level,A::PreviewLevel,-1,-1,-1,"Preview volume   /   Drag to adjust   /   Double-click for 75%");
        const Rect wave=inlineWave?Rect{r.x+controls+7,r.y,r.w-controls-7,25}:Rect{r.x,r.y+30,r.w,25};
        box(wave,background,4);
        if(a.pending || a.id<0 || a.cache.empty() || a.cache.front().id!=a.id) {
            center(a.pending?"Rendering...":inlineWave?"Preview":a.automatic?"Click to hear   /   Drag to add":"Play to hear   /   Click to add",
                   wave,12,low,false);
            return;
        }
        const auto& clip=a.cache.front();
        const float progress=a.playing?std::clamp(s.e.previewProgress(),0.f,1.f):0;
        const bool compare=clip.wetStart>0;
        const bool file=!clip.path.empty();
        const float badge=compare?34.f:file?44.f:0.f,left=wave.x+badge+3,span=wave.w-badge-6;
        if(file) center(num(float(clip.audio->interleaved.size())/(2*clip.rate),1)+"s",
                        {wave.x,wave.y,badge,25},12,low);
        const bool dry=compare && progress<clip.wetStart;
        if(compare) center(dry?"DRY":"FX",{wave.x,wave.y,badge,25},12,dry?low:gold);
        const float mid=wave.y+12.5f;
        const int bars=std::clamp(int(span/2),1,int(clip.peaks.size()));
        const auto maxPeak=*std::max_element(clip.peaks.begin(),clip.peaks.end());
        const float scale=10.f/std::max(.001f,maxPeak);
        for(int i=0;i<bars;++i) {
            const float f=(i+.5f)/bars,x=left+f*span;
            const auto start=clip.peaks.begin()+i*clip.peaks.size()/bars;
            const auto end=clip.peaks.begin()+(i+1)*clip.peaks.size()/bars;
            const float half=std::max(.7f,*std::max_element(start,end)*scale);
            const auto ink=compare && f>=clip.wetStart?gold:mint;
            c.line(x,mid-half,x,mid+half,f<=progress?ink:ink.withAlpha(108),1.35f);
        }
        if(compare) box({left+span*clip.wetStart,wave.y+2,1,21},low);
        if(a.playing) box({left+span*progress,wave.y+1,1.6f,23},text);
        zone(wave,A::ListenPreset,a.id,-1,-1,compare?"Dry first, then the same phrase through the preset":"Play or stop this preset");
    }

    void libraryRow(Rect r,int id,int position,bool picker) {
        const bool external=id>=1000 && id<bankBase;
        const int index=external?id-1000:id;
        if(index<0 || (external && index>=int(s.pluginItems.size()))) return;
        // libraryResults has already normalized this snapshot's plug-in metadata.
        const auto item=external?s.pluginItems[index]:s.browserItem(index);
        if(item.key.empty()) return;
        const bool patch=s.canAudition(id);
        const bool open=external && s.libraryFilter==3 && s.bank.listingPlugins();
        const bool star=external?s.plugins->entries[index].favorite:s.deviceSearch.favorites.contains(item.key);
        const auto tags=s.deviceSearch.tags(item.key);
        const bool selected=s.picking==picker && s.nativeCursor==position;
        const bool hot=r.contains(s.mx,s.my);
        const float mid=r.y+r.h*.5f,right=r.x+r.w;
        if(selected || hot || picker) box(r,selected?mint.withAlpha(30):hot?edge:raised,4);
        if(selected) box({r.x,r.y+4,3,r.h-8},mint,1);
        nativeStar({r.x+1,mid-13,25,26},star,external?A::PluginFavorite:A::NativeFavorite,index,
                   (star?"Remove from favorites   /   ":"Add to favorites   /   ")+item.name);
        const Rect tag{right-26,mid-13,25,26};
        if(tag.contains(s.mx,s.my) || !tags.empty()) box(tag,lilac.withAlpha(25),4);
        center("#",tag,16,tag.contains(s.mx,s.my) || !tags.empty()?lilac:muted);
        zone(tag,external?A::PluginTags:A::NativeTags,index,-1,-1,"Edit tags for "+item.name);
        const auto tint=patch?mint:external?(item.format=="VST3"?mint:lilac):gold;
        const auto nameColor=hot || selected || picker?text:rgb(0xd2d6df);
        if(patch) auditionButton({right-53,mid-13,25,26},id);
        if(picker) {
            label(item.name,r.x+32,mid-9,15,nameColor,true,198);
            box({r.x+239,mid-11,63,22},tint.withAlpha(20),4);
            center(item.format,{r.x+239,mid-11,63,22},13,tint);
            label(item.vendor,r.x+319,mid-8,14,low,false,124);
            label(item.category,r.x+457,mid-8,14,low,false,113);
            float start=r.x+586;
            auto chips=[&](const auto& list,auto col) {
                for(const auto& word:list) {
                    const float space=right-60-start;
                    if(space<44) break;
                    const float bw=std::min(c.textWidth("#"+word,13,true)+16,space);
                    box({start,mid-11,bw,22},col.withAlpha(17),4);
                    label("#"+word,start+8,mid-8,13,col,true,bw-13);
                    start+=bw+5;
                }
            };
            chips(tags,lilac);
            chips(s.deviceSearch.factoryTags(item),mint);
            if(!patch) center(open?">":"+",{right-53,mid-13,25,26},17,hot?gold:muted);
        } else {
            const float space=r.w-56-(patch?27:0);
            label(item.name,r.x+28,mid-18,space<132?14:15,nameColor,true,space);
            const bool rackRow=item.format=="Rack";
            const auto kind=open?item.format+"   /   Programs >":rackRow && space<140?
                (item.category=="Instrument Rack"?"Instrument":"Effect"):patch?item.category:item.format;
            label(kind,r.x+28,mid+1,12,patch || external?tint:muted,true,space);
            const float offset=c.textWidth(kind,12,true)+8;
            const S detail=tags.empty()?(patch?(item.format=="Chain" || (rackRow && item.vendor=="User")?item.vendor:""):external?item.vendor:item.category):"#"+tags.front();
            if(!detail.empty() && space-offset>15)
                label(detail,r.x+28+offset,mid+1,12,tags.empty()?muted:lilac,false,space-offset);
        }
        const bool hear=patch && s.audition.automatic;
        zone({r.x+26,r.y,r.w-52-(patch?27:0),r.h},A::LibraryItem,id,-1,-1,
             open?"Browse programs   /   "+item.name:
             hear?"Preview "+item.name+"   /   Double-click or drag to insert":
             "Add "+item.name+"   /   "+item.format+"   /   "+item.vendor+"   /   "+item.category);
    }

    void libraryScrollThumb(float x,float y,float height,int count,int top,int visible) {
        if(count<=visible) return;
        const float length=std::max(16.f,height*visible/count);
        box({x,y,3,height},edge,1);
        box({x,y+(height-length)*top/(count-visible),3,length},low.withAlpha(175),1);
    }

    void midiFileRow(Rect r,int index,int position) {
        const auto& file=s.activeFiles().files[index];
        const bool hot=r.contains(s.mx,s.my),selected=!s.picking && position==s.nativeCursor;
        const float mid=r.y+r.h*.5f,space=r.w-60;
        if(hot || selected) box(r,selected?mint.withAlpha(30):edge,4);
        if(selected) box({r.x,r.y+4,3,r.h-8},mint,1);
        nativeStar({r.x+1,mid-13,25,26},file.favorite,A::MidiStar,index,
                   (file.favorite?"Unfavorite   /   ":"Favorite   /   ")+file.name);
        label(file.name,r.x+28,mid-18,space<132?14:15,hot || selected?text:rgb(0xd2d6df),true,space);
        // Keep the source folder visible to distinguish identically named files.
        const auto slash=file.path.find_last_of("/\\");
        const S folder=slash==S::npos?"":file.path.substr(0,slash);
        if(hot || selected) label(s.waveFilesOpen?"Drag to audio":"Drag to MIDI",r.x+28,mid+1,12,mint,true,space);
        else {
            label(s.waveFilesOpen?"WAV":"MIDI",r.x+28,mid+1,12,mint,true);
            if(!folder.empty()) label(pluginPath(folder,space-36,12),r.x+64,mid+1,12,muted);
        }
        auditionButton({r.x+r.w-27,mid-13,25,26},Studio::fileBase+index);
        zone({r.x+26,r.y,r.w-54,r.h},A::MidiFileDrag,index,-1,-1,
             (s.audition.automatic?"Click to hear   /   Drag to insert   /   ":"Click or drag to insert   /   ")+file.path);
    }

    void library(float width) {
        s.library={0,head,width,foot-head};
        box(s.library,desk);
        box({width-1,head,1,foot-head},edge);
        const float inside=width-18;
        const bool midi=s.midiFilesOpen || s.waveFilesOpen;
        nativeSearchBox({8,head+35,inside,31},s.nativeSearchFocus && !s.picking,midi);
        const float y=head+73+(midi?0:nativeCompletions(8,head+71,inside,false));
        libraryFilters({8,y,inside,27},midi);
        const auto& catalog=*s.plugins;
        const float presetW=std::min(80.f,inside*.30f),midiW=std::min(66.f,inside*.201f);
        const float tabFont=inside<184?11.f:13.f;
        btn({8,y+33,presetW,26},"Presets",A::LibraryFilter,3,!midi && s.libraryFilter==3,gold,
            "Preview factory presets   /   Drag one onto a channel",-1,-1,tabFont);
        btn({11+presetW,y+33,midiW,26},"MIDI",A::MidiFiles,-1,s.midiFilesOpen,mint,
            "Audition MIDI at project tempo and drag onto tracks",-1,-1,tabFont);
        btn({14+presetW+midiW,y+33,midiW,26},"WAV",A::WaveFiles,-1,s.waveFilesOpen,mint,
            "Preview samples and drag onto audio tracks",-1,-1,tabFont);
        const Rect manage{17+presetW+2*midiW,y+33,inside-presetW-2*midiW-9,26};
        const S manageTitle=catalog.scanning?(manage.w<75?"Scan":"Scanning"):manage.w<50?"Scan":manage.w<130?"Plug-ins":"Manage plug-ins";
        btn(manage,manageTitle,A::PluginBrowser,s.row,false,mint,
            "Manage VST2 and VST3 plug-ins   /   Ctrl+Shift+P",-1,-1,tabFont);
        if(catalog.scanning && catalog.total>0)
            box({manage.x+3,manage.y+24,(manage.w-6)*std::clamp(float(catalog.completed)/catalog.total,0.f,1.f),2},mint);
        if(midi) {
            const float half=(inside-4)*.5f;
            btn({8,y+65,half,26},"+ Folder",s.waveFilesOpen?A::WaveFolder:A::MidiFolder,-1,false,mint,
                s.waveFilesOpen?"Choose a folder of WAV files":"Choose a folder of MIDI files",-1,-1,13);
            btn({12+half,y+65,half,26},"Refresh",A::MidiRescan,-1,false,mint,
                "Update this file list from disk",-1,-1,13);
        }
        const auto midiMatches=midi?s.activeFiles().search(s.nativeQuery,s.nativeFavoritesOnly):std::vector<int>{};
        const auto& matches=midi?midiMatches:s.libraryResults();
        const int count=int(matches.size());
        const bool presets=!midi && s.libraryFilter==3;
        const bool preview=midi || (presets && !s.bank.listingPlugins());
        float top=y+(midi?97:65);
        if(presets) {
            bankTabs({8,top,inside,25});
            top+=31;
            if(bankTools()) {bankActions({8,top,inside,24});top+=30;}
        }
        const float listEnd=foot-86-(preview?63:0);
        const int visible=std::max(1,int((listEnd-top)/43));
        s.libraryCount=std::max(0,count-visible);
        s.libraryTop=std::clamp(s.libraryTop,0,s.libraryCount);
        label("LIBRARY",10,head+9,14,gold,true);
        label(num(count),79,head+9,13,low,true,width-143);
        if(s.libraryCount>0) {
            for(int dir:{-1,1}) {
                const Rect b{width-(dir<0?62:35),head+5,24,24};
                const bool enabled=dir<0?s.libraryTop>0:s.libraryTop<s.libraryCount;
                const auto ink=enabled?text:muted;
                box(b,enabled && b.contains(s.mx,s.my)?edge:raised,4);
                c.line(b.x+7,b.y+12-2*dir,b.x+12,b.y+12+2*dir,ink,1.6f);
                c.line(b.x+12,b.y+12+2*dir,b.x+17,b.y+12-2*dir,ink,1.6f);
                zone(b,A::LibraryScroll,dir,-1,-1,dir<0?"Scroll up":"Scroll down");
            }
        }
        for(int j=0;j<visible && j+s.libraryTop<count;++j) {
            const int pos=j+s.libraryTop;
            const Rect r{4,top+j*43,width-13,41};
            if(midi) midiFileRow(r,matches[pos],pos);
            else libraryRow(r,matches[pos],pos,false);
        }
        libraryScrollThumb(width-8,top,visible*43-2,count,s.libraryTop,visible);
        if(!count && midi && s.activeFiles().files.empty()) {
            const float cy=top+std::max(8.f,(listEnd-top-94)*.35f);
            box({8,cy,inside,94},mint.withAlpha(12),6);
            center(s.waveFilesOpen?"Drop WAV files here":"Drop .mid files here",{8,cy+9,inside,23},14,mint);
            center(s.waveFilesOpen?"or use + Folder":"Choose + Folder or",{8,cy+36,inside,20},13,low,false);
            center(s.waveFilesOpen?"to browse samples":"save MIDI in Assistant",{8,cy+57,inside,20},13,low,false);
        } else if(!count) {
            center(presets?bankMessage():s.nativeFavoritesOnly?"No favorites here":"No matches",
                   {8,top,width-16,29},width<212?12:14,low);
            if(top+58<listEnd && (!presets || (!s.bank.pending && (s.nativeFavoritesOnly || !s.nativeQuery.empty())))) btn({10,top+30,width-22,26},"Clear filters",A::NativeClear,1,false,mint,
                midi?"Clear file search and favorites":"Clear search, category and favorites filters",-1,-1,14);
        }
        if(preview) auditionStrip({8,foot-141,inside,55},false);
        else if(presets && top+visible*43+24<foot-80)
            center("Select a plug-in",{8,foot-108,inside,23},12,mint);
        const float bw=(width-23)*.5f;
        box({8,foot-79,inside,1},edge);
        const float tw=(inside-8)/3;
        btn({8,foot-70,tw,28},"+ Audio",A::AudioTrack,-1,false,gold,"Add an audio track",-1,-1,13);
        btn({12+tw,foot-70,tw,28},"+ MIDI",A::MidiTrack,-1,false,gold,"Add a MIDI track with ARC",-1,-1,13);
        btn({16+2*tw,foot-70,tw,28},"+ Drums",A::DrumTrack,-1,false,gold,"Add a Drum Machine track",-1,-1,13);
        btn({8,foot-37,bw,28},bw<100?"Import":"Import WAV",A::Import,-1,false,gold,"Import WAV",-1,-1,14);
        btn({13+bw,foot-37,bw,28},"Mix to MIDI",A::MixMidi,-1,false,mint,"Analyze a full mix, audio clip or WAV",-1,-1,13);
    }

    void nativePicker() {
        const int rows=std::clamp(int((h-269)/40),8,15);
        const float height=225+rows*40.f;
        const auto shell=devicePickerShell(894,height,A::BrowseInsert);
        const float x=shell.x,y=shell.y;
        auto& target=*s.track(s.row);
        const int count=int(target.devices.size()),slot=s.insertBefore;
        label("Add device",x+18,y+12,20,text,true);
        label(target.name,x+161,y+14,17,color(s.row),true,s.libraryFilter==3?133:470);
        if(s.libraryFilter==3) {
            if(s.bank.listingPlugins()) label("Choose a plug-in to browse programs",x+320,y+18,14,mint);
            else auditionStrip({x+300,y+13,341,25},true);
        }
        btn({x+653,y+10,175,31},"Manage plug-ins",A::PluginBrowser,s.row,false,mint,
            "Manage VST2 and VST3 plug-ins",-1,-1,14);
        nativeSearchBox({x+18,y+63,455,34},s.nativeSearchFocus);
        btn({x+481,y+63,97,34},"Presets",A::LibraryFilter,3,s.libraryFilter==3,gold,
            "Search instruments, effects, chains, racks and plug-in presets",-1,-1,14);
        libraryFilters({x+586,y+63,290,34});
        const auto& matches=s.libraryResults();
        const int total=int(matches.size());
        s.pickerRows=rows;
        s.pickerCount=std::max(0,total-rows);
        s.pickerTop=std::clamp(s.pickerTop,0,s.pickerCount);
        const int first=s.pickerTop;
        const int end=std::min(total,first+rows);
        if(s.libraryFilter==3) {
            bankTabs({x+18,y+103,304,26});
            if(bankTools()) bankActions({x+331,y+103,300,26});
            else if(!nativeCompletions(x+332,y+104,298,true))
                label(s.bank.listingPlugins()?"Select a plug-in to see its programs":"Arrows to browse    /    Enter to insert",x+337,y+108,13,low);
        } else if(!nativeCompletions(x+18,y+104,621,true))
            label("Tab completes    /    Arrows select    /    Enter inserts",x+21,y+108,14,low);
        const S range=total?num(first+1)+" - "+num(end)+" of "+num(total):"0 results";
        center(range,{x+639,y+102,165,27},14,low);
        if(first>0) btn({x+804,y+102,33,27},"<",A::PickerScroll,-rows,false,gold,"Previous page");
        if(end<total) btn({x+843,y+102,33,27},">",A::PickerScroll,rows,false,gold,"Next page");
        label(s.libraryFilter==3?"PRESET":"DEVICE",x+50,y+138,13,gold,true);
        label("FORMAT",x+261,y+138,13,low,true);
        label("VENDOR",x+337,y+138,13,low,true);
        label(s.libraryFilter==3?"DEVICE":"TYPE",x+475,y+138,13,low,true);
        label("TAGS",x+604,y+138,13,low,true);
        if(!total) {
            const bool favorites=s.nativeFavoritesOnly;
            center(s.libraryFilter==3?bankMessage():favorites?"No favorites in this view":"No matching devices",{x+18,y+height*.5f,858,42},20,text);
            center(s.libraryFilter==3 && bankTools()?"Use + Folder to add files, then Refresh to check for changes.":favorites?"Turn off the star filter to see other devices.":
                "Try another search or use Manage plug-ins to check your scan folders.",
                {x+18,y+height*.5f+44,858,32},15,low,false);
        }
        for(int pos=first;pos<end;++pos)
            libraryRow({x+18,y+161+(pos-first)*40.f,858,36},matches[pos],pos,true);
        libraryScrollThumb(x+881,y+161,rows*40-4,total,first,rows);
        const float footer=y+height-59;
        box({x+18,footer,858,1},edge);
        label("Position",x+18,footer+20,15,low,true);
        btn({x+102,footer+12,82,33},"Auto",A::BrowseInsert,s.row,slot<0,gold,
            "MIDI tools first, other devices last",-1,-1,14);
        if(slot<0) label("MIDI tools first, other devices last",x+202,footer+20,15,low);
        else if(slot<count) label("Before  "+num(slot+1)+"  /  "+target.devices[slot].name,
                                  x+202,footer+20,15,gold,true,430);
        else label("End of chain",x+202,footer+20,15,gold,true);
        if(count>0) {
            if(slot!=0) btn({x+688,footer+12,35,33},"<",A::BrowseInsert,s.row,false,gold,
                            "Insert earlier",slot<0?count-1:slot-1);
            center(slot<0?"Auto":num(slot+1)+" / "+num(count+1),{x+724,footer+12,116,33},14,low);
            if(slot<count) btn({x+841,footer+12,35,33},">",A::BrowseInsert,s.row,false,gold,
                               "Insert later",slot+1);
        }
    }
