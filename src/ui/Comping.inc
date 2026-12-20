// Source performances are separate from the ordinary arrangement clips that
// form the audible comp. Sharing a media ID keeps audio edits non-destructive.
Clip Studio::takeSlice(const Clip& source,double from,double to) {
    Clip part=source;
    part.id=p.newId("slice");
    const double cut=from-source.startQ;
    part.startQ=from;
    part.lengthQ=to-from;
    if(!part.mediaId.empty()) part.offsetQ+=cut;
    // A note crossing the cut starts again at the boundary. A hidden tail
    // must not reappear when another pass supplies the end of the phrase.
    if(cut>1e-9 || part.lengthQ<source.lengthQ-1e-9) {
        std::erase_if(part.notes,[&](Note& n) {
            const double l=std::max(n.startQ,cut);
            const double r=std::min(n.startQ+source.visibleLength(n),cut+part.lengthQ);
            if(r<=l+1e-9) return true;
            n.startQ=l-cut;n.lengthQ=r-l;
            return false;
        });
        if(!part.automation.empty()) {
            if(cut>1e-9) {Clip head=source;splitAutomation(head,part,cut);}
            if(to<source.startQ+source.lengthQ-1e-9) {
                Clip tail=part;
                splitAutomation(part,tail,part.lengthQ);
            }
        }
    }
    // Tiny edge ramps keep hard edits away from full-level sample jumps.
    const double ramp=part.mediaId.empty()?0.:std::min(part.lengthQ*.25,.002*p.bpm/60.);
    if(cut>1e-9) {part.fadeInQ=ramp;part.powerIn=false;}
    if(to<source.startQ+source.lengthQ-1e-9) {part.fadeOutQ=ramp;part.powerOut=false;}
    part.linkIn={};part.linkOut={};
    part.normalizeFades();
    return part;
}

int Studio::promoteTake(Track& t,int lane,double from,double to) {
    if(lane<0 || lane>=int(t.takes.size())) return -1;
    const auto& source=t.takes[lane];
    from=std::max(from,source.startQ);
    to=std::min(to,source.startQ+source.lengthQ);
    if(!(to>from+1e-9)) return -1;
    auto chosen=takeSlice(source,from,to);
    chosen.takeId=source.id;
    std::vector<Clip> kept;
    kept.reserve(t.clips.size()+2);
    for(auto& old:t.clips) {
        const double end=old.startQ+old.lengthQ;
        // Imported layers, unrelated material and the other type of media
        // on a hybrid instrument/audio track are independent of this comp.
        if(old.takeId.empty() || old.mediaId.empty()!=source.mediaId.empty() ||
           end<=from+1e-9 || old.startQ>=to-1e-9) {
            kept.push_back(old);
            continue;
        }
        const double ramp=chosen.mediaId.empty()?0.:std::min(chosen.lengthQ*.25,.002*p.bpm/60.);
        if(old.startQ<from-1e-9) {
            kept.push_back(takeSlice(old,old.startQ,from));
            if(!chosen.fadeInQ) chosen.fadeInQ=ramp;
        }
        if(end>to+1e-9) {
            kept.push_back(takeSlice(old,to,end));
            if(!chosen.fadeOutQ) chosen.fadeOutQ=ramp;
        }
    }
    chosen.normalizeFades();
    kept.push_back(std::move(chosen));
    t.clips=std::move(kept);
    t.syncCrossfades();
    return int(t.clips.size())-1;
}

static void keepPerformance(Project& project,Track& track,Clip& clip,const std::string& pass) {
    Clip source=clip;
    source.id=project.newId("take");
    source.takeId.clear();source.linkIn={};source.linkOut={};
    source.passId=pass;
    source.name="Take "+std::to_string(track.takes.size()+1);
    clip.takeId=source.id;
    track.takes.push_back(std::move(source));
}

int Studio::stackRecording(Track& t) {
    Clip raw=std::move(t.clips.back());
    t.clips.pop_back();
    // Explicit punches also replace imported material in the target range.
    // Save the complete pre-punch performance first. Ordinary loop recording
    // continues to leave independent backing layers alone.
    if(p.punchIn || p.punchOut) {
        auto& pass=recordingPasses[0];
        if(pass.empty()) pass=p.newId("pass");
        for(auto& before:t.clips) {
            if(!before.takeId.empty() || before.mediaId.empty()!=raw.mediaId.empty() ||
               before.startQ>=raw.startQ+raw.lengthQ-1e-9 ||
               before.startQ+before.lengthQ<=raw.startQ+1e-9) continue;
            const auto id=pass+"/old/"+std::to_string(before.startQ)+"/"+std::to_string(before.lengthQ);
            keepPerformance(p,t,before,id);
        }
    }
    const int firstLane=int(t.takes.size());
    const double spq=e.exportRate()*60./p.bpm;
    const double cycle=p.loopEnd-p.loopStart;
    const double end=raw.startQ+raw.lengthQ;
    // Match the transport's rounded sample count per wrap, even at
    // fractional tempos. An extreme sub-beat loop stays one linear take.
    const bool loop=p.loop && !p.punchIn && !p.punchOut && cycle>0 && raw.startQ<p.loopEnd &&
        end>p.loopEnd+.5/spq && (end-p.loopEnd)/cycle<2047;
    int iteration=0;
    const auto add=[&](Clip pass) {
        auto& id=recordingPasses[iteration];
        if(id.empty()) id=p.newId("pass");
        pass.passId=id;
        pass.id=p.newId("take");
        pass.name="Take "+std::to_string(t.takes.size()+1);
        t.takes.push_back(std::move(pass));
    };
    if(!loop) add(std::move(raw));
    else {
        double pos=raw.startQ;
        double where=pos;
        // Split on the corrected audio timeline. Never duplicate samples
        // at an edge or count the final unfinished pass as a full one.
        while(pos<end-.5/spq) {
            const double duration=std::max(1.,std::round((p.loopEnd-where)*spq))/spq;
            const double next=std::min(end,pos+duration);
            auto pass=takeSlice(raw,pos,next);
            // Wrap boundaries delimit original performances. Apply ramps
            // only at edits in the comp, keeping raw passes sample exact.
            pass.fadeInQ=pass.fadeOutQ=0;
            pass.startQ=where;
            if(!pass.mediaId.empty() || !pass.notes.empty()) add(std::move(pass));
            ++iteration;pos=next;where=p.loopStart;
        }
    }
    if(firstLane==int(t.takes.size())) {
        t.clips.push_back(std::move(raw));
        return int(t.clips.size())-1;
    }
    int active=int(t.takes.size())-1;
    if(active>firstLane) {
        // Stopping a little late should not replace the last complete pass
        // with a tiny punch. Keep the unfinished pass available in its lane.
        const auto& tail=t.takes[active];
        if(tail.startQ+tail.lengthQ<p.loopEnd-.5/spq) --active;
        const auto& first=t.takes[firstLane];
        if(first.startQ<p.loopStart && active>firstLane)
            promoteTake(t,firstLane,first.startQ,p.loopStart);
    }
    const auto& chosen=t.takes[active];
    return promoteTake(t,active,chosen.startQ,chosen.startQ+chosen.lengthQ);
}

void Studio::takeCommand(Action a,int i,int j) {
    if(view!=View::Arrangement || e.recording()) return;
    if(a==A::TakePage) {
        if(auto* t=track(row))
            takeFirst=std::clamp(takeFirst+i,0,std::max(0,int(t->takes.size())-takeVisible));
        targets.clear();return;
    }
    if(i<0) i=row;
    auto* t=track(i);
    if(!t || (t->type!=TrackType::Audio && t->type!=TrackType::Midi)) return;
    if(a==A::ToggleTakes) {
        const bool open=!takesOpen || i!=row || automationOpen;
        if(i!=row) select(i);
        takesOpen=open;
        if(open) {
            automationOpen=noteFocus=automationFocus=false;
            status=t->takes.empty()?"Select a clip and click + Take, or enable Record New Takes":
                "Drag across a take to comp   /   Shift for free timing   /   Hold Listen to compare";
        }
        takeFirst=0;revealTrack=true;targets.clear();return;
    }
    if(i!=row) return;
    if(a==A::TakeStore) {
        auto* c=selected();
        if(!c || !(c->lengthQ>0)) {status="Select a clip on this track first";return;}
        std::set<ClipKey> linked{{row,clip}};
        expandLinked(linked);
        if(!t->editLink.empty() && size_t(std::count_if(p.tracks.begin(),p.tracks.end(),
              [&](const auto& member){return member.editLink==t->editLink;}))!=linked.size()) {
            status="Select aligned clips on the linked tracks before storing a take";return;
        }
        checkpoint();
        const auto id=p.newId("pass");
        for(auto [r,k]:linked) keepPerformance(p,*track(r),track(r)->clips[k],id);
        takesOpen=revealTrack=true; automationOpen=false; takeFirst=0;
        status="Saved "+t->takes.back().name+"   /   Select another clip or drag to comp";
        targets.clear();return;
    }
    if(j<0 || j>=int(t->takes.size())) return;
    const auto& source=t->takes[j];
    const double from=a==A::TakeUse?source.startQ:swipeStart;
    const double to=a==A::TakeUse?source.startQ+source.lengthQ:swipeEnd;
    if(!(to>from+1e-9)) {status="Drag a range across a take, or click Use for the whole pass";return;}
    if(linkedComp(j,from,to)) return;
    checkpoint();
    const int selectedIndex=promoteTake(*t,j,from,to);
    select(i,selectedIndex);noteFocus=false;
    e.publishComp(*t);
    status="Comp   /   "+source.name+"   /   Ctrl+Z to undo";
    targets.clear();
}

// Takes are source records. A promoted slice owns its media reference,
// timing, notes, processing and fades even after detaching its provenance.
void Studio::deleteTakes(int r,int index) {
    auto* t=track(r);
    if(!t || e.recording() || (t->type!=TrackType::Audio && t->type!=TrackType::Midi) ||
       index>=int(t->takes.size()))return;
    std::set<std::string> remove;
    auto used=[](const Track& owner,const Clip& source) {
        for(const auto& c:owner.clips)if(c.takeId==source.id)return true;
        for(const auto& c:owner.slots)if(c && c->takeId==source.id)return true;
        return false;
    };
    if(index>=0) remove.insert(t->takes[index].id);
    else {
        // This menu affects one track only. Keep a corresponding pass if it
        // is used by another linked comp, even if this mic has no slice yet.
        for(const auto& take:t->takes) {
            if(used(*t,take)) continue;
            bool needed=false;
            if(!t->editLink.empty())for(const auto& other:p.tracks) {
                if(&other==t || other.editLink!=t->editLink)continue;
                for(const auto& pass:other.takes) {
                    const bool same=take.passId.empty()?(!take.mediaId.empty() && pass.mediaId==take.mediaId &&
                        std::abs(take.offsetQ-pass.offsetQ)<.51*p.bpm/(60.*std::max(1.,e.exportRate()))):
                        pass.passId==take.passId;
                    if(same && used(other,pass)) {needed=true;break;}
                }
                if(needed)break;
            }
            if(!needed)remove.insert(take.id);
        }
    }
    if(remove.empty()) {status="No unused takes on "+t->name;return;}
    checkpoint();
    for(auto& c:t->clips) if(remove.contains(c.takeId)) c.takeId.clear();
    for(auto& c:t->slots) if(c && remove.contains(c->takeId)) c->takeId.clear();
    std::erase_if(t->takes,[&](const auto& take){return remove.contains(take.id);});
    e.publishRack();
    if(r==row) takeFirst=std::min(takeFirst,std::max(0,int(t->takes.size())-1));
    targets.clear();
    status="Removed "+std::to_string(remove.size())+(remove.size()==1?" take":" takes")+
        "   /   Comp and media kept   /   Ctrl+Z to undo";
}

void Studio::beginTakeGesture(const Target& h,bool free) {
    const auto* t=track(h.row);
    if(e.recording() || !t || h.row!=row || h.index<0 || h.index>=int(t->takes.size())) return;
    const auto& source=t->takes[h.index];
    if(h.action==A::TakeListen) {
        if(scene>=0 || !slots.empty() || !queuedSlots.empty()) {
            status="Return to Arrangement to audition a take";return;
        }
        listenCursor=e.playhead();listenStarted=!e.playing();
        e.publishComp(*t,&source);
        if(listenStarted) {e.seek(source.startQ);e.play();}
        status="Listening to "+source.name+"   /   Release to return to comp";
    } else {
        startX=mx;swipeFree=free;
        status="Drag to choose a phrase   /   Esc to cancel";
    }
    drag=h;
    if(h.action==A::TakeSwipe) updateSwipe();
}
void Studio::updateSwipe() {
    if(drag.action==A::Seek) {
        const float dx=std::abs(mx-startX),dy=std::abs(my-startY);
        // On the beat ruler the two axes remain available throughout the
        // gesture. Crossing the horizontal threshold first cannot lock out zoom.
        const bool beat=drag.sub==1 && startY<timeline.y;
        if(beat && (rulerMode==RulerMode::Waiting || rulerMode==RulerMode::Pan)){
            if(dy>=4)rulerMode=RulerMode::Zoom;
            else if(dx>=5)rulerMode=RulerMode::Pan;
        } else if(rulerMode==RulerMode::Waiting && (dx>=4 || dy>=5))
            rulerMode=dy>dx && dy>=5?RulerMode::Zoom:
                startY<timeline.y-21?RulerMode::Loop:RulerMode::Pan;
        if(rulerMode==RulerMode::Pan) {
            left=std::max(0.,rulerLeft-(mx-startX)*rulerSpan/std::max(1.f,timeline.w));
            if(startY>=timeline.y)first=std::max(0,int(base+std::round((startY-my)/std::max(1.f,currentRowHeight))));
            revealTrack=false;swipeEnd=swipeStart;
            return;
        }
        if(rulerMode==RulerMode::Zoom) {
            span=rulerSpan;left=rulerLeft;
            zoom(std::exp2(std::clamp((startY-my)/105.f,-12.f,12.f)),startX);
            if(beat && dx>=5) {
                const double w=std::max(1.f,timeline.w);
                // Clamp after both transforms so zooming out near zero never
                // pushes the first bar away from the edge of the viewport.
                left=std::max(0.,rulerLeft+((startX-timeline.x)*(rulerSpan-span)-(mx-startX)*span)/w);
            }
            swipeEnd=swipeStart;
            status="Ruler zoom   /   Drag sideways to scroll   /   Esc to cancel";
            return;
        }
        const auto time=[&](float x) {
            const double q=left+std::clamp((x-timeline.x)/std::max(1.f,timeline.w),0.f,1.f)*span;
            return swipeFree?q:snap(q);
        };
        if(rulerMode==RulerMode::Loop) {
            swipeStart=time(std::min(mx,startX));
            swipeEnd=time(std::max(mx,startX));
        } else swipeStart=swipeEnd=time(startX);
        return;
    }
    const auto& source=track(drag.row)->takes[drag.index];
    auto point=[&](float x) {
        const double q=left+(x-timeline.x)*span/std::max(1.f,timeline.w);
        const double end=source.startQ+source.lengthQ;
        const double edge=span/std::max(1.f,timeline.w)*2;
        if(q<=source.startQ+edge) return source.startQ;
        if(q>=end-edge) return end;
        return std::clamp(swipeFree?q:snap(q),source.startQ,end);
    };
    swipeStart=point(std::min(mx,startX));
    swipeEnd=point(std::max(mx,startX));
}
void Studio::cancelTakeGesture() {
    if(drag.action==A::TakeListen || drag.action==A::TakeSwipe || drag.action==A::Seek) finishTakeGesture(false);
}
void Studio::finishTakeGesture(bool commit) {
    const auto h=drag;
    drag={};
    if(h.action==A::Seek) {
        if(rulerMode==RulerMode::Zoom || rulerMode==RulerMode::Pan) {
            if(!commit){left=rulerLeft;span=rulerSpan;first=int(base);}
            else if(rulerMode==RulerMode::Zoom && span!=rulerSpan) {
                if(zoomHistory.size()>=16)zoomHistory.pop_front();
                zoomHistory.emplace_back(rulerLeft,rulerSpan);
            }
            status.clear();targets.clear();rulerMode=RulerMode::Waiting;return;
        }
        const bool loopDrag=rulerMode==RulerMode::Loop;
        rulerMode=RulerMode::Waiting;
        if(commit && !e.recording()) {
            if(loopDrag && std::abs(mx-startX)>=4 && swipeEnd-swipeStart+1e-9>=std::min(1./64.,arrangeGrid().unit())) {
                timeSelection={};
                checkpoint();
                p.loopStart=swipeStart;p.loopEnd=swipeEnd;p.fixedLoop=p.loop=true;
                playAnchor=p.loopStart;e.seek(p.loopStart);refresh(true);
                status="Loop set   /   F9 to record   /   L to toggle looping";
            } else {timeSelection={};timeDragged=false;playAnchor=swipeStart;e.seek(swipeStart);}
        }
    } else if(h.action==A::TakeListen) {
        if(listenStarted) {e.stop();e.seek(listenCursor);}
        if(auto* t=track(h.row)) e.publishComp(*t);
        status="Comp restored";
    } else if(commit && std::abs(mx-startX)>=2) takeCommand(A::TakeSwipe,h.row,h.index);
    else status=commit?"Drag a range to comp   /   Use selects the whole take":"Comp selection canceled";
    swipeStart=swipeEnd=0;
}
