        case A::BrowseSources:
            if(t && (t->type==TrackType::Group || t->type==TrackType::Return || t==&p.master)) {
                routeRow=i;
                routePage=0;
                routeSources=picking=true;
                routeConnected=j==1;
                nativeSearchFocus=settingsOpen=automationPicking=chainPicking=false;
                presetDevice.clear();
                targets.clear();
            }
            break;
        case A::JumpSource:
            if(t && picking && routeSources && routeRow>=0 && t!=&p.master) {
                // Show the corresponding send page when following a return upstream.
                if(const auto* bus=track(routeRow);bus && bus->type==TrackType::Return)
                    sendPage=int(std::count_if(p.tracks.begin(),p.tracks.begin()+routeRow,
                        [](const Track& ch){return ch.type==TrackType::Return;}))/2;
                routeRow=-1;
                routeSources=picking=false;
                select(i);
                mixerTop=std::clamp(mixerTop,std::max(0,i-channelsVisible+1),i);
                status="Selected source   /   "+t->name;
                targets.clear();
            }
            break;
        case A::LinkSource: {
            // Source i to bus j. Recheck the requested state to keep stale
            // clicks, forbidden loops and duplicate sends out of history.
            const auto* bus=track(j);
            if(!picking || !routeSources || routeRow!=j || !t || !bus || t==bus ||
               (k!=0 && k!=1) || !p.canRoute(*t,"master")) break;
            if(bus->type==TrackType::Return) {
                auto send=std::find_if(t->sends.begin(),t->sends.end(),
                    [&](const SendState& item){return item.target==bus->id;});
                if((send!=t->sends.end())==bool(k)) break;
                checkpoint();
                if(k) t->sends.push_back({bus->id,-18.f,false});
                else t->sends.erase(send);
                status=t->name+(k?"   /   Send added to ":"   /   Send removed from ")+bus->name;
            } else if(bus->type==TrackType::Group || bus==&p.master) {
                // Removing a member bypasses just this group, retaining its parent.
                const bool connected=t->output==bus->id || (bus==&p.master && t->output.empty());
                if(connected==bool(k) || (!k && bus==&p.master)) break;
                const auto* dest=k?bus:bus->output.empty()?&p.master:p.findTrack(bus->output);
                if(!dest || (dest==bus && !k) || !p.canRoute(*t,dest->id)) break;
                checkpoint();
                t->output=dest->id;
                status=t->name+"   >   "+dest->name;
            } else break;
            refresh(true);
            break;
        }
