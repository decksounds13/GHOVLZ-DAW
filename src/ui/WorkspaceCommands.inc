void Studio::gridCommand(int key) {
    if(pianoFocused()) {
        if(key==5)return;
        if(key==4)pianoSnap=!pianoSnap;
        else {
            pianoSnap=true;
            if(key==3)pianoGrid=pianoGrid==2?0:pianoGrid==3?4:pianoGrid==4||pianoGrid==5?3:2;
            else {
                constexpr int order[]={1,2,0,3,4,5};
                int n=int(std::find(order,order+6,pianoGrid)-order);
                pianoGrid=order[std::clamp(n+(key==1?-1:1),0,5)];
            }
        }
        status=pianoSnap?"Piano grid on":"Piano snap off";
    } else if(view==View::Arrangement)changeArrangeGrid(key);
}

void Studio::changeArrangeGrid(int key) {
    using Grid=ArrangeGrid;
    auto g=arrangeGrid();
    if(key==0) { // G cycles the original presets, Off and Auto.
        if(grid==Grid::off) grid=Grid::automatic;
        else if(grid>=Grid::automatic)grid=0;
        else {lastGrid=grid;++grid;}
    } else if(key==4) {
        if(g.enabled){lastGrid=grid;grid=Grid::off;}
        else grid=lastGrid;
    } else if(key==5) {
        if(g.adaptive)lockedStep=g.base;
        (g.enabled?grid:lastGrid)=g.adaptive?Grid::locked:Grid::automatic;
    } else {
        if(!g.enabled)grid=lastGrid;
        if(key==3)gridTriplet=!gridTriplet;
        else if(g.adaptive)gridDensity=std::clamp(gridDensity+(key==1?1:-1),-2,1);
        else {
            lockedStep=std::clamp(g.base*(key==1?.5:2.),Grid::finest,std::max(4.,g.bar*1024));
            grid=Grid::locked;
        }
    }
    g=arrangeGrid();
    status=std::string(g.adaptive?"Adaptive grid   /   ":"Fixed grid   /   ")+g.label();
}

void Studio::sessionKey(int dx,int dy,bool launch,bool stop) {
    if(view!=View::Session || p.scenes.empty() || e.recording())return;
    std::vector<int> lanes;
    for(int i=0;i<int(p.tracks.size());++i) {
        auto type=track(i)->type;
        if(type==TrackType::Audio || type==TrackType::Midi)lanes.push_back(i);
    }
    if(lanes.empty())return;
    auto it=std::find(lanes.begin(),lanes.end(),focus==Focus::Slot?slotRow:row);
    const int pos=std::clamp((it==lanes.end()?0:int(it-lanes.begin()))+dx,0,int(lanes.size())-1);
    focus=Focus::Slot;slotRow=lanes[pos];
    slotScene=std::clamp(slotScene+dy,0,int(p.scenes.size())-1);
    scenePage=slotScene/8;
    mixerTop=std::clamp(mixerTop,std::max(0,pos-channelsVisible+1),pos);
    if(!launch && !stop)return;
    auto& t=*track(slotRow);
    if(stop || slotScene>=int(t.slots.size()) || !t.slots[slotScene] || t.slots[slotScene]->disabled) {
        e.cancelLaunches(t.id);e.launchSlot(t.id,-1);queuedSlots.erase(slotRow);
        slots.erase(slotRow);scene=queuedScene=-1;
        status="Stopped slot   /   "+t.name;
    } else run(A::Slot,slotRow,slotScene);
}

bool Studio::rackCommand(Action a) {
    if(focus!=Focus::Rack || pianoFocused())return false;
    auto* t=track(row);
    if(!t || e.recording())return true;
    if(a==A::Paste && (focusDeviceId.empty() || t->devices.empty())) {
        deviceCommand(A::PasteDevice,row,int(t->devices.size()));
        return true;
    }
    for(int j=0;j<int(t->devices.size());++j) {
        if(t->devices[j].id!=focusDeviceId)continue;
        if(a==A::Copy || a==A::Paste || a==A::Duplicate) {
            deviceCommand(a==A::Copy?A::CopyDevice:a==A::Paste?A::PasteDevice:A::DuplicateDevice,row,j+int(a==A::Paste));
        } else if(a==A::Delete) {
            run(A::RemoveDevice,row,j);
            focusDeviceId.clear();inspectedDevice.clear();
        } else if(a==A::Bypass)run(a,row,j);
        return true;
    }
    status="Select a device title first";
    return true;
}

void Studio::toggleActive() {
    if(e.recording() || pianoFocused() || automationFocus || rackCommand(A::Bypass))return;
    if(view==View::Session && focus==Focus::Slot) {
        auto* t=track(slotRow);
        if(!t || unsigned(slotScene)>=t->slots.size() || !t->slots[slotScene])return;
        checkpoint();auto& slot=*t->slots[slotScene];slot.disabled=!slot.disabled;
        if(slot.disabled && (e.activeSlot(t->id)==slotScene || e.queuedSlot(t->id)==slotScene))
            sessionKey(0,0,false,true);
        refresh(true);return;
    }
    if(focus==Focus::Track || view==View::Mixer) {
        if(track(row) && row<int(p.tracks.size()))run(A::Mute,row);
    } else if(view==View::Arrangement && focus==Focus::Timeline && !clipSelection.empty()) {
        if(timeDragged && timeSelection.active()){status="Split the range before toggling clips";return;}
        auto [r,j]=*clipSelection.begin();
        bool value=!track(r)->clips[j].disabled;
        checkpoint();
        for(auto [i,k]:clipSelection)track(i)->clips[k].disabled=value;
        refresh(true);
    }
}

void Studio::nudge(int dx,int dy,bool shift,bool ctrl) {
    if(e.recording() || automationFocus)return;
    if(view==View::Session) {sessionKey(dx,dy,false,false);return;}
    if(pianoFocused()) {
        auto* c=selected();
        if(!c || !c->mediaId.empty() || noteSelection.empty())return;
        double delta=dx*(pianoSnap?pianoStep():1./64.);
        int pitch=ctrl?0:-dy*(shift?12:1);
        for(int i:noteSelection) {
            const auto& n=c->notes[i];
            pitch=std::clamp(pitch,-n.pitch,127-n.pitch);
            if(shift)delta=std::clamp(delta,std::min(0.,1./64.-n.lengthQ),std::max(0.,c->lengthQ-n.startQ-n.lengthQ));
            else delta=std::clamp(delta,-n.startQ,std::max(0.,c->lengthQ-n.startQ-c->visibleLength(n)));
        }
        if(!delta && !pitch && !(ctrl&&dy))return;
        checkpoint();
        for(int i:noteSelection) {
            auto& n=c->notes[i];
            if(shift)n.lengthQ+=delta;else n.startQ+=delta;
            n.pitch+=pitch;
            if(ctrl)n.velocity=std::clamp(n.velocity-dy/127.f,1.f/127,1.f);
        }
        refresh(true);return;
    }
    if(focus==Focus::Rack) {
        auto* t=track(row);if(!t || !dx || t->devices.empty())return;
        auto it=std::find_if(t->devices.begin(),t->devices.end(),[&](const auto& d){return d.id==focusDeviceId;});
        int j=it==t->devices.end()?0:std::clamp(int(it-t->devices.begin())+dx,0,int(t->devices.size())-1);
        focusDeviceId=inspectedDevice=t->devices[j].id;
        rack=std::clamp(rack,std::max(0,j-std::max(1,rackSlots)+1),j);return;
    }
    if(view==View::Mixer || (view==View::Arrangement && focus==Focus::Track)) {
        auto rows=arrangeRows(true);
        if(view==View::Mixer) {
            rows.clear();for(int i=0;i<=int(p.tracks.size());++i)rows.push_back(i);
        }
        if(rows.empty())return;
        auto pos=std::find(rows.begin(),rows.end(),row);
        int i=std::clamp(int(pos-rows.begin())+(view==View::Mixer?dx:dy),0,int(rows.size())-1);
        select(rows[i]);focus=Focus::Track;
        if(view==View::Mixer)mixerTop=std::clamp(mixerTop,std::max(0,row-channelsVisible+1),row);
        return;
    }
    if(view!=View::Arrangement || focus!=Focus::Timeline || !dx)return;
    double q=dx*(step()?step():1./64.);
    if(clipSelection.empty() || timeSelection.active()) {
        timeSelection={};timeDragged=false;select(row);
        e.seek(std::max(0.,e.playhead()+q));return;
    }
    expandLinked(clipSelection);
    for(auto [r,j]:clipSelection)q=std::max(q,-track(r)->clips[j].startQ);
    if(std::abs(q)<1e-9)return;
    checkpoint();
    for(auto [r,j]:clipSelection) {
        auto& c=track(r)->clips[j];c.startQ+=q;c.takeId.clear();
        if(!p.fixedLoop)p.loopEnd=std::max(p.loopEnd,c.startQ+c.lengthQ);
    }
    ClipKey primary{row,clip};resolveDrops(clipSelection,primary);
    row=primary.first;clip=primary.second;
    refresh(true);
}

void Studio::keyNotes(Action a) {
    auto* c=selected();
    if(!pianoFocused() || !c || !c->mediaId.empty() || e.recording())return;
    auto& notes=c->notes;
    if(a==A::SelectAll){
        std::set<int> indices;
        for(int j=0;j<int(notes.size());++j)if(!selectedNote(j) && c->visibleLength(notes[j])>0)indices.insert(j);
        noteSelection=std::move(indices);note=noteSelection.empty()?-1:*noteSelection.begin();return;
    }
    if(noteSelection.empty())return;
    std::set<int> selection;
    std::map<int,int> heads;
    std::vector<Note> result;
    bool edited=false;
    for(int j=0;j<int(notes.size());++j){
        const auto& n=notes[j];
        if(!selectedNote(j) || c->visibleLength(n)<=0){result.push_back(n);continue;}
        if(a==A::Split){
            double start=n.startQ,end=start+c->visibleLength(n),step=pianoStep();
            if((end-start)/step>65536 || result.size()>262144){status="Select fewer notes to chop";return;}
            for(double q=(std::floor(start/step+1e-7)+1)*step;q<end-1e-8;q+=step) {
                if(q<=start)return;
                selection.insert(int(result.size()));
                result.push_back({start,q-start,n.pitch,n.velocity});start=q;edited=true;
            }
            selection.insert(int(result.size()));
            if(start==n.startQ)result.push_back(n);
            else result.push_back({start,n.startQ+n.lengthQ-start,n.pitch,n.velocity});
        }else if(auto it=heads.find(n.pitch);it!=heads.end()){
            auto& head=result[it->second];
            const double end=std::max(head.startQ+head.lengthQ,n.startQ+n.lengthQ);
            head.startQ=std::min(head.startQ,n.startQ);head.lengthQ=end-head.startQ;
            head.hiddenHeadQ=head.hiddenLengthQ=0;edited=true;
        }else {
            heads[n.pitch]=int(result.size());selection.insert(int(result.size()));result.push_back(n);
        }
    }
    if(!edited)return;
    checkpoint();notes=std::move(result);noteSelection=std::move(selection);note=*noteSelection.begin();
    refresh(true);
}

void Studio::frameNotes(bool back){
    auto* c=selected();if(!c || !c->mediaId.empty() || c->lengthQ<=0)return;
    if(pianoFrameId!=c->id){pianoFrameId=c->id;pianoFrames.clear();}
    if(back){
        if(pianoFrames.empty()){run(A::PianoZoom,0);return;}
        auto [start,size]=pianoFrames.back();pianoFrames.pop_back();
        pianoSpan=std::min(c->lengthQ,size);pianoLeft=std::clamp(start,0.,c->lengthQ-pianoSpan);return;
    }
    double a=c->lengthQ,b=0;
    for(int j:noteSelection)if(unsigned(j)<c->notes.size()){
        auto& n=c->notes[j];a=std::min(a,n.startQ);b=std::max(b,n.startQ+c->visibleLength(n));
    }
    if(b<=a)return;
    if(pianoFrames.size()>=32)pianoFrames.erase(pianoFrames.begin());
    pianoFrames.emplace_back(pianoLeft,pianoSpan>0?pianoSpan:c->lengthQ);
    pianoSpan=std::min(c->lengthQ,std::max(.25,(b-a)*1.1));
    pianoLeft=std::clamp((a+b-pianoSpan)*.5,0.,c->lengthQ-pianoSpan);
}

void Studio::followPlayback() {
    if(!followPlayhead || !e.playing() || drag.action!=A::None || picking)return;
    double q=e.playhead();
    if(view==View::Arrangement && (q<left || q>=left+span))left=std::max(0.,q-.15*span);
    if(auto* c=selected();pianoFocused() && c && pianoSpan>0 && pianoSpan<c->lengthQ){
        q-=c->startQ;
        if(q>=0 && q<c->lengthQ && (q<pianoLeft || q>=pianoLeft+pianoSpan))
            pianoLeft=std::clamp(q-.15*pianoSpan,0.,c->lengthQ-pianoSpan);
    }
}

void Studio::selectLoop(){
    if(p.loopEnd<=p.loopStart || p.tracks.empty() || e.recording())return;
    select(row);focus=Focus::Timeline;automationFocus=noteFocus=false;
    timeSelection={p.loopStart,p.loopEnd,0,int(p.tracks.size())-1};timeDragged=true;playAnchor=p.loopStart;
    for(int r=0;r<int(p.tracks.size());++r)for(int j=0;j<int(track(r)->clips.size());++j){
        auto& c=track(r)->clips[j];if(c.startQ<p.loopEnd && c.startQ+c.lengthQ>p.loopStart)clipSelection.emplace(r,j);
    }
}

void Studio::clearSelectionFades(){
    if(e.recording() || timeDragged || clipSelection.empty())return;
    std::vector<int> rows;
    for(auto [r,j]:clipSelection){
        auto& t=*track(r);auto& c=t.clips[j];if(c.mediaId.empty())continue;
        if(!(c.fadeInQ || c.fadeOutQ))continue;
        if(rows.empty())checkpoint();
        if(rows.empty() || rows.back()!=r)rows.push_back(r);
        for(bool in:{true,false}){
            const double q=in?c.fadeInQ:c.fadeOutQ;
            if(!(in?c.linkIn:c.linkOut).peer.empty()){
                if(!(q>0 && q<c.lengthQ))continue;
                t.unlinkFade(c,in);
                if(in){auto old=c;trimStart(c,old,c.startQ+q);}else c.lengthQ-=q;
            }
            (in?c.fadeInQ:c.fadeOutQ)=0;(in?c.bendIn:c.bendOut)=0;(in?c.powerIn:c.powerOut)=false;
        }
        c.normalizeFades();
    }
    if(rows.empty())return;
    for(int r:rows)track(r)->syncCrossfades();
    e.publishClipEdges(rows);targets.clear();fadeFocus=A::None;status="Removed fades";
}

float Studio::laneWeight(const std::string& id) const {
    auto it=p.laneWeights.find(id);return it==p.laneWeights.end()?1.f:it->second;
}
void Studio::resetHeights(){
    p.laneWeights.clear();trackHeight=p.arrangeHeight=0;evenHeights=false;
    revealTrack=true;markEdited();targets.clear();status="All lanes reset to automatic heights";
}
void Studio::resizeLane(const Target& grip,float height,bool reset){
    if(grip.laneId.empty() || grip.plot.w<=0)return;
    if(reset)p.laneWeights.erase(grip.laneId);
    else {
        const float value=std::clamp(height,grip.plot.x,grip.plot.y);
        p.laneWeights[grip.laneId]=std::clamp(value/grip.plot.w,.01f,64.f);
        if(!trackHeight)trackHeight=std::max(53.f,layoutBase);
    }
    evenHeights=false;p.arrangeHeight=trackHeight;markEdited();revealTrack=false;
}
void Studio::adjustHeight(int direction){
    auto rows=arrangeRows(true);if(!automationOpen)rows.pop_back();
    if(trackHeight<=0)trackHeight=std::max(53.f,layoutBase);
    for(int r:rows)if(auto* t=track(r);t && (r==row || trackSelection.contains(t->id))){
        auto key="track/"+t->id;
        const auto height=std::clamp(trackHeight*laneWeight(key),53.f,640.f);
        p.laneWeights[key]=std::clamp(height*(direction>0?1.15f:1/1.15f),53.f,640.f)/trackHeight;
    }
    evenHeights=false;p.arrangeHeight=trackHeight;markEdited();revealTrack=true;
}
