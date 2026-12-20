    // These views use the same immutable catalog as the Studio event handlers.
    void pluginCheck(Rect r,const S& title,A action,bool checked,bool available=true) {
        const auto col=available?text:muted;
        const float x=r.x+5,y=r.y+(r.h-18)*.5f;
        if (available && r.contains(s.mx,s.my)) box(r,raised,4);
        box({x,y,18,18},checked?(available?mint:muted):edge,4);
        if (checked) {
            c.line(x+4,y+9,x+8,y+13,black,2);
            c.line(x+8,y+13,x+14,y+5,black,2);
        } else box({x+1,y+1,16,16},black,3);
        label(title,x+27,y,15,col,true,r.w-34);
        if (available) zone(r,action,-1,-1,-1,title);
    }

    // Keep the folder or file name visible at the end of a long path.
    S pluginPath(const S& path,float width,float size) {
        if (c.textWidth(path,size,false)<=width) return path;
        const auto suffix=[&](size_t pos){
            while (pos<path.size() && (path[pos]&192)==128) ++pos;
            return "..."+path.substr(pos);
        };
        size_t lo=0,hi=path.size();
        while (lo<hi) {
            const auto pos=lo+(hi-lo)/2;
            if (c.textWidth(suffix(pos),size,false)<=width) hi=pos;
            else lo=pos+1;
        }
        return suffix(lo);
    }

    void pluginPager(float right,float y,int first,int count) {
        const int n=s.pluginRows;
        if (first>0) btn({right-210,y,34,30},"<",A::PluginScroll,-n,false,gold,"Previous page");
        else center("<",{right-210,y,34,30},16,muted);
        center(count?num(first+1)+" - "+num(std::min(count,first+n))+" / "+num(count):"0 results",
               {right-176,y,142,30},14,low);
        if (first+n<count) btn({right-34,y,34,30},">",A::PluginScroll,n,false,gold,"Next page");
        else center(">",{right-34,y,34,30},16,muted);
    }

    void pluginFolders(Rect r,bool setup) {
        const auto& catalog=*s.plugins;
        const int custom=int(catalog.folders.size()),standard=int(catalog.defaults.size());
        const int total=custom+standard;
        const bool editable=!catalog.scanning;
        const float x=r.x+20,right=r.x+r.w-20,bottom=r.y+r.h;
        if (setup) {
            label("Set up your plug-ins",x,r.y+11,22,text,true);
            label("VST2  /  VST3",right-115,r.y+16,14,mint,true);
            label("Choose the folders that contain your installed plug-ins.",x,r.y+66,18,text,true);
            label("Scanning opens third-party code. Only add folders you trust.",x,r.y+95,15,gold);
        }
        const float options=r.y+(setup?132:111);
        pluginCheck({x-5,options,306,34},"Also scan standard system folders",A::PluginDefaults,catalog.includeDefaults,editable);
        if (!setup) {
            pluginCheck({x+316,options,215,34},"Auto scan on startup",A::PluginAuto,catalog.autoScan);
            label("Scanning opens third-party code. Only add folders you trust.",x,options+44,14,gold);
        }
        if (editable)
            btn({right-150,options,150,34},"+ Add folder...",A::PluginAddFolder,-1,true,mint,"Add another plug-in directory");
        else center("+ Add folder...",{right-150,options,150,34},15,muted);
        const float top=options+(setup?53:77);
        const float end=bottom-(setup?112:73);
        const float stride=40;
        s.pluginRows=std::max(1,int((end-top)/stride));
        const int first=std::clamp(s.pluginScroll,0,std::max(0,total-s.pluginRows));
        S detail;
        for (int n=0;n<s.pluginRows && first+n<total;++n) {
            const int i=first+n;
            const bool local=i<custom;
            const auto& path=local?catalog.folders[i]:catalog.defaults[i-custom];
            const Rect row{x,top+n*stride,right-x,stride-4};
            const bool hover=row.contains(s.mx,s.my);
            const Color tint=local?mint:catalog.includeDefaults?low:muted;
            box(row,hover?edge:n%2?desk:raised,4);
            box({x+8,row.y+6,88,24},tint.withAlpha(23),4);
            center(local?"Custom":catalog.includeDefaults?"System":"Excluded",{x+8,row.y+6,88,24},13,tint);
            const float limit=row.w-(local?218:124);
            label(pluginPath(path,limit,15),x+108,row.y+8,15,local || catalog.includeDefaults?text:muted);
            if (local && editable)
                btn({right-93,row.y+5,85,26},"Remove",A::PluginRemoveFolder,i,false,coral,"Remove folder from scan list",-1,-1,14);
            if (hover) detail=path;
        }
        if (!total) center("Add a folder to begin.",{x,top,right-x,end-top},17,low);
        if (setup) {
            const int selected=custom+(catalog.includeDefaults?standard:0);
            const auto summary=selected?num(selected)+(selected==1?" folder selected":" folders selected"):
                "Add a folder or include the standard locations.";
            label(detail.empty()?summary:pluginPath(detail,r.w-272,14),x,end+9,14,selected?low:gold,false,r.w-272);
            if (total>s.pluginRows) pluginPager(right,end+2,first,total);
            box({x,bottom-67,right-x,1},edge);
            label("Start scan enables startup scans. Change this in Settings.",x,bottom-42,14,low,false,r.w-330);
            btn({right-280,bottom-50,133,34},"Skip for now",A::PluginSkip);
            if (selected) btn({right-138,bottom-50,138,34},"Start scan",A::PluginStart,-1,true,gold);
            else center("Start scan",{right-138,bottom-50,138,34},15,muted);
        } else pluginStatus(r,first,total,detail);
    }

    void pluginStatus(Rect r,int first,int count,const S& detail) {
        const auto& catalog=*s.plugins;
        const float x=r.x+20,right=r.x+r.w-20,y=r.y+r.h-68;
        const float width=r.w-275;
        box({x,y,right-x,1},edge);
        if (catalog.scanning) {
            const float ratio=catalog.total>0?std::clamp(float(catalog.completed)/catalog.total,0.f,1.f):0.f;
            const S summary=catalog.total>0?"Scanning   "+num(catalog.completed)+" / "+num(catalog.total):"Finding plug-ins...";
            label(summary,x,y+9,15,mint,true);
            label(s.status.empty()?pluginPath(catalog.current,width-200,14):s.status,
                  x+194,y+10,14,s.status.empty()?low:gold,false,width-200);
            box({x,y+39,width,5},edge,2);
            box({x,y+39,width*ratio,5},mint,2);
        } else {
            label(!s.status.empty()?s.status:catalog.status.empty()?"Ready":catalog.status,
                  x,y+8,15,s.status.empty()?text:gold,true,width);
            const auto hint=s.pluginTab==3?"Custom folders can be removed without deleting files.":
                s.pluginTab==2?"Retry a blocked plug-in only if you trust it.":
                "Ctrl+F to search    /    Tab to complete    /    Up and Down to select    /    Enter to insert";
            label(detail.empty()?hint:pluginPath(detail,width,14),x,y+32,14,low,false,width);
        }
        pluginPager(right,y+19,first,count);
    }

    void pluginStar(Rect r,int index,bool favorite) {
        const bool hover=r.contains(s.mx,s.my);
        if (hover) box(r,gold.withAlpha(19),4);
        const float x=r.x+r.w*.5f,y=r.y+r.h*.5f;
        float px=x,py=y-10;
        for (int n=1;n<=10;++n) {
            const float radius=n%2?4.7f:10.f;
            const float xx=x+radius*std::sin(n*.62831853f),yy=y-radius*std::cos(n*.62831853f);
            const Color tint=favorite || hover?gold:muted;
            if (favorite) for (int j=1;j<=7;++j)
                c.line(x,y,px+(xx-px)*j/7.f,py+(yy-py)*j/7.f,tint,1.5f);
            c.line(px,py,xx,yy,tint,1.6f);
            px=xx;py=yy;
        }
        zone(r,A::PluginFavorite,index,-1,-1,favorite?"Remove from favorites":"Add to favorites");
    }

    void pluginFilter(Rect r,const S& name,const S& selected,A action) {
        const bool active=!selected.empty(),hover=r.contains(s.mx,s.my);
        const bool open=s.pluginMenu==(action==A::PluginVendor?1:2);
        box(r,open?mint.withAlpha(40):hover?edge:active?mint.withAlpha(25):raised,4);
        label(active?selected:name,r.x+11,r.y+8,15,active?mint:text,true,r.w-45);
        const float arrow=r.x+r.w-17,mid=r.y+r.h*.5f,offset=open?-2.f:2.f;
        c.line(arrow-5,mid-offset,arrow,mid+offset,open?mint:low,1.6f);
        c.line(arrow,mid+offset,arrow+5,mid-offset,open?mint:low,1.6f);
        zone(r,action,-1,-1,-1,name+"   /   Right-click for previous");
    }

    void pluginCompletions(Rect r,const std::vector<S>& words) {
        float x=r.x;
        const float maxWidth=(r.w-18)/4;
        for(int i=0;i<int(words.size());++i) {
            const auto& word=words[i];
            const float cap=i?0.f:36.f;
            const float width=std::clamp(c.textWidth(word,14,true)+22+cap,66.f+cap,maxWidth);
            const Rect chip{x,r.y,width,r.h};
            const Color tint=word.starts_with("#")?lilac:mint;
            box(chip,tint.withAlpha(chip.contains(s.mx,s.my)?55:24),5);
            center(word,{x+4,r.y,width-cap-8,r.h},14,tint);
            if(!i) {
                const Rect key{x+width-cap,r.y+4,31,r.h-8};
                box(key,black,3);
                center("Tab",key,12,low);
            }
            zone(chip,A::PluginComplete,i,-1,-1,"Complete search with "+word);
            x+=width+6;
        }
    }

    void pluginTagButton(Rect r,int index,const SearchItem& item,S& detail) {
        const auto tags=s.deviceSearch.tags(item.key);
        const bool hover=r.contains(s.mx,s.my);
        const auto tint=tags.empty() && !hover?low:lilac;
        box(r,hover?lilac.withAlpha(53):tags.empty()?background:lilac.withAlpha(24),4);
        if(tags.empty()) center("+ Tags",r,14,tint);
        else {
            const S more=tags.size()>1?"+"+num(tags.size()-1):"";
            const float extra=more.empty()?0.f:c.textWidth(more,13,true)+6;
            label("#"+tags.front(),r.x+8,r.y+5,14,tint,true,r.w-16-extra);
            if(!more.empty()) label(more,r.x+r.w-extra-2,r.y+6,13,low,true);
        }
        S hint="Edit tags for "+item.name;
        for(const auto& tag:tags) hint+="   #"+tag;
        if(hover) detail=hint;
        zone(r,A::PluginTags,index,-1,-1,hint);
    }

    void pluginDropdown(Rect r) {
        const bool vendor=s.pluginMenu==1;
        const auto& selected=vendor?s.pluginVendor:s.pluginCategory;
        const int count=int(s.pluginMenuItems.size())-1;
        const int rows=std::min(count,s.pluginMenuRows);
        const bool pages=count>rows;
        const float right=r.x+r.w-20;
        const Rect menu{right-(vendor?326.f:493.f),r.y+150,326,49.f+32.f*rows+(pages?44.f:0.f)};
        // Remove all list controls while the popup covers them. A click on
        // the dimmed area only dismisses the popup, never inserts a plug-in.
        std::erase_if(s.targets,[&](const Target& t) {
            return t.action!=A::PluginClose && t.box.y>=r.y+146;
        });
        box({r.x+1,menu.y,r.w-2,r.h-151},black.withAlpha(118),6);
        for(Rect area:{Rect{r.x,menu.y,menu.x-r.x,r.h-150},
                       Rect{menu.x+menu.w,menu.y,r.x+r.w-menu.x-menu.w,r.h-150},
                       Rect{menu.x,menu.y+menu.h,menu.w,r.h-150-menu.h}})
            zone(area,A::PluginDismiss,-1,-1,-1,"Dismiss filter");
        c.dropShadow({menu.x,menu.y+4,menu.w,menu.h},6,9,{0,0,0,205});
        box({menu.x-1,menu.y-1,menu.w+2,menu.h+2},edge,7);
        box(menu,desk,6);
        const int first=std::clamp(s.pluginMenuTop,0,count-rows);
        for(int n=0;n<=rows;++n) {
            const int i=n?first+n:0;
            const auto& name=s.pluginMenuItems[i];
            const bool checked=selected==name;
            const Rect option{menu.x+6,menu.y+6+n*32.f+(n?5.f:0.f),menu.w-12,30};
            const bool hover=option.contains(s.mx,s.my);
            if (hover || i==s.pluginMenuIndex || checked)
                box(option,hover?edge:i==s.pluginMenuIndex?mint.withAlpha(30):raised,4);
            if(i==s.pluginMenuIndex) box({option.x+1,option.y+4,3,22},mint,1);
            const S title=i?name:(vendor?"All vendors":"All categories");
            label(title,option.x+12,option.y+5,15,checked?mint:text,checked || !i,option.w-42);
            if(checked) {
                const float mark=option.x+option.w-18,mid=option.y+15;
                c.line(mark-6,mid,mark-2,mid+4,mint,2);
                c.line(mark-2,mid+4,mark+6,mid-5,mint,2);
            }
            zone(option,A::PluginOption,i,-1,-1,title);
        }
        if(count) box({menu.x+11,menu.y+38,menu.w-22,1},edge);
        if(pages) {
            const float y=menu.y+menu.h-40;
            box({menu.x+10,y-7,menu.w-20,1},edge);
            if(first) btn({menu.x+9,y,40,30},"<",A::PluginScroll,-rows,false,mint,"Previous choices");
            else center("<",{menu.x+9,y,40,30},15,muted);
            if(first+rows<count) btn({menu.x+menu.w-49,y,40,30},">",A::PluginScroll,rows,false,mint,"Next choices");
            else center(">",{menu.x+menu.w-49,y,40,30},15,muted);
            center(num(first+1)+" - "+num(first+rows)+" / "+num(count),
                   {menu.x+49,y,menu.w-98,30},14,low);
        }
    }

    void pluginList(Rect r) {
        const auto& catalog=*s.plugins;
        const float x=r.x+20,right=r.x+r.w-20;
        const float y=r.y+110;
        const bool filtered=!s.pluginQuery.empty() || !s.pluginVendor.empty() || !s.pluginCategory.empty();
        const Rect search{x,y,r.w-541,35};
        box(search,s.pluginSearchFocus?gold:edge,5);
        box({x+1,y+1,search.w-2,33},background,4);
        const auto tint=s.pluginSearchFocus?gold:muted;
        c.arc(x+17,y+16,6,0,6.28318f,tint,1.7f);
        c.line(x+21,y+20,x+27,y+26,tint,1.7f);
        const bool blocked=s.pluginTab==2;
        if (s.pluginQuery.empty()) label(blocked?"Search blocked plug-ins":"Search names, vendors, formats or #tags",
                                         x+37,y+8,15,muted,false,search.w-48);
        const S query=pluginPath(s.pluginQuery,search.w-56,15);
        label(query,x+37,y+8,15,text);
        if (s.pluginSearchFocus)
            box({x+35+c.textWidth(query,15,false),y+8,1,19},gold);
        zone(search,A::PluginSearch,-1,-1,-1,blocked?"Search blocked plug-ins":"Combine search terms and #tags   /   Ctrl+F");
        pluginFilter({right-493,y,190,35},"All categories",s.pluginCategory,A::PluginCategory);
        pluginFilter({right-296,y,186,35},"All vendors",s.pluginVendor,A::PluginVendor);
        btn({right-103,y,103,35},"Clear filters",A::PluginClear,-1,false,gold,"Clear search and filters",-1,-1,14);

        const auto results=s.pluginResults();
        const int count=int(results.size());
        const float top=r.y+180,bottom=r.y+r.h-73;
        s.pluginRows=std::max(1,int((bottom-top)/39));
        s.pluginMenuRows=std::clamp(int((r.h-255)/32),1,14);
        const int first=std::clamp(s.pluginScroll,0,std::max(0,count-s.pluginRows));
        const float tagWidth=(right-x)*.13f,tagX=right-100-tagWidth;
        const float formatX=blocked?right-159:tagX-64,nameX=x+43;
        const float vendorX=nameX+(formatX-nameX)*.43f,categoryX=nameX+(formatX-nameX)*.73f;
        const float rowH=(bottom-top)/s.pluginRows;
        // Reuse the heading strip while typing so keyboard navigation and
        // the insert targets stay in place as completions appear or clear.
        const auto words=s.pluginSearchFocus?s.pluginSuggestions():std::vector<S>{};
        if(!words.empty()) pluginCompletions({x,top-31,right-x,26},words);
        else {
            label("PLUG-IN",nameX,top-24,13,muted,true);
            label(blocked?"SCAN ERROR":"VENDOR",vendorX,top-24,13,muted,true);
            if (!blocked) {
                label("CATEGORY",categoryX,top-24,13,muted,true);
                label("TAGS",tagX+8,top-24,13,muted,true);
            }
            label("FORMAT",formatX,top-24,13,muted,true);
        }
        S detail;
        for (int n=0;n<s.pluginRows && first+n<count;++n) {
            const int index=results[first+n];
            const auto& entry=catalog.entries[index];
            const auto& item=s.pluginItems[index]; // Populated by pluginResults for this snapshot.
            const Rect row{x,top+rowH*n,right-x,rowH-3};
            const bool hover=!s.pluginMenu && row.contains(s.mx,s.my);
            const bool selected=s.pluginCursor==first+n;
            if (hover || (selected && detail.empty())) detail=entry.blocked?entry.error+"   /   "+entry.path:entry.path;
            box(row,selected?mint.withAlpha(30):hover?rgb(0x343b47):n%2?rgb(0x1e2129):raised,4);
            if(selected) box({x+1,row.y+4,3,row.h-8},mint,1);
            zone({x+40,row.y,formatX+59-(x+40),row.h},A::PluginSelect,first+n,-1,-1,entry.name);
            const float mid=row.y+row.h*.5f;
            const auto slash=entry.path.find_last_of("/\\");
            const auto filename=entry.path.substr(slash==S::npos?0:slash+1);
            const auto formatColor=item.format=="VST2"?lilac:mint;
            if (entry.blocked) center("!",{x+4,row.y,32,row.h},18,coral);
            else pluginStar({x+4,mid-16,32,32},index,entry.favorite);
            label(entry.name.empty()?filename:entry.name,nameX,mid-9,16,text,true,vendorX-nameX-12);
            if (blocked) {
                label(entry.error.empty()?"Scan failed":entry.error,vendorX,mid-8,14,coral,false,formatX-vendorX-12);
            } else {
                label(item.vendor,vendorX,mid-9,15,low,false,categoryX-vendorX-12);
                label(item.category,categoryX,mid-8,14,low,false,formatX-categoryX-11);
                pluginTagButton({tagX,mid-14,tagWidth,28},index,item,detail);
            }
            box({formatX,mid-11,53,22},formatColor.withAlpha(25),4);
            center(item.format,{formatX,mid-11,53,22},13,formatColor);
            const Rect action{right-92,mid-14,85,28};
            if (entry.blocked) {
                if (!catalog.scanning) btn(action,"Retry",A::PluginRetry,index,false,coral,"Scan this plug-in again",-1,-1,14);
                else center("Retry",action,14,muted);
            } else btn(action,"+ Insert",A::PluginInsert,index,action.contains(s.mx,s.my),mint,
                       "Insert "+entry.name+" on this channel",-1,-1,14);
        }
        if (!count) {
            const float mid=(top+bottom)*.5f;
            const S title=filtered?"No matching plug-ins":blocked?"No blocked plug-ins":s.pluginTab==1?
                "No favorites yet":catalog.scanning?"Looking for plug-ins...":"No plug-ins found";
            const S info=filtered?"Try a different search or clear the filters.":blocked?
                "Plug-ins that fail a scan will appear here.":s.pluginTab==1?
                "Select a star in All plug-ins to save a favorite.":catalog.scanning?
                "You can close this window while scanning continues.":"Check your scan folders, then scan for VST2 and VST3 plug-ins.";
            center(title,{x,mid-48,right-x,32},20,text);
            center(info,{x,mid-10,right-x,25},15,low,false);
            if (!filtered && !blocked && !catalog.scanning) {
                const bool favorites=s.pluginTab==1;
                btn({x+(right-x-176)*.5f,mid+32,176,33},favorites?"All plug-ins":"Manage folders",
                    A::PluginTab,favorites?0:3,true,mint);
            }
        }
        pluginStatus(r,first,count,detail);
        if(s.pluginMenu && !s.pluginMenuItems.empty()) pluginDropdown(r);
    }

    void pluginBrowser() {
        if (s.pluginSetup) {
            pluginFolders(devicePickerShell(814,536,A::None),true);
            return;
        }
        const auto r=devicePickerShell(std::min(w-56,1140.f),std::min(h-52,782.f),A::PluginClose);
        const auto& catalog=*s.plugins;
        const auto* track=s.track(s.pluginRow<0?s.row:s.pluginRow);
        const float x=r.x+20,y=r.y,right=r.x+r.w-20;
        label("Plug-in browser",x,y+12,21,text,true);
        if (track) {
            box({x+179,y+15,3,20},color(s.pluginRow<0?s.row:s.pluginRow),1);
            const S where=s.insertBefore<0?"":s.insertBefore>=int(track->devices.size())?
                "end of chain":"before #"+num(s.insertBefore+1);
            const float extra=where.empty()?0:c.textWidth(where,15,true)+14;
            const float limit=r.w-550-extra;
            const S target="Insert on  /  "+track->name;
            label(target,x+195,y+15,16,low,true,limit);
            if(!where.empty()) label(where,x+207+std::min(limit,c.textWidth(target,16,true)),y+16,15,mint,true);
        }
        if (catalog.scanning) {
            btn({right-177,y+10,128,30},"Cancel scan",A::PluginCancel,-1,false,coral,"Cancel plug-in scanning");
        } else {
            btn({right-279,y+10,109,30},"Scan",A::PluginScan,-1,true,mint,"Scan for new or changed plug-ins");
            btn({right-163,y+10,114,30},"Rescan all",A::PluginScan,1,false,gold,"Recheck all installed plug-ins");
        }
        int available=0,favorites=0,blocked=0;
        for (const auto& entry:catalog.entries) {
            if (entry.blocked) ++blocked;
            else {++available;if (entry.favorite) ++favorites;}
        }
        const S tabs[]={"All plug-ins   "+num(available),"Favorites   "+num(favorites),
                        "Blocked   "+num(blocked),"Folders"};
        float tx=x;
        for (int i=0;i<4;++i) {
            const Rect tab{tx,y+59,i==3?105.f:156.f,36};
            const bool on=i==s.pluginTab;
            if (on || tab.contains(s.mx,s.my)) box(tab,raised,4);
            center(tabs[i],tab,15,on?gold:i==2 && blocked?coral:low);
            if (on) box({tx+8,y+94,tab.w-16,2},gold);
            zone(tab,A::PluginTab,i);
            tx+=tab.w+4;
        }
        label("Ctrl+Shift+P",right-92,y+69,14,muted,true);
        box({x,y+97,right-x,1},edge);
        if (s.pluginTab==3) pluginFolders(r,false);
        else pluginList(r);
    }
