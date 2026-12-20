// Arrange keeps a separate popup from the full mixer routing dialog.
// The actions at the end of each menu use the same Studio commands as Mixer.
bool Studio::canArrangeClick(float x,float y) const {
    return view==View::Arrangement && !picking && !fileMenu && !monitor.open &&
           !analysis.open && !exportOpen && !pluginBrowserOpen && !tagOpen &&
           !midiBindingsOpen && !e.recording() &&
           (timeline.contains(x,y) || (headers.contains(x,y) && y>=timeline.y));
}
// Used by the SDL mouse filter as well as the Studio dispatch. Limit new
// right clicks to actual hit rectangles so unrelated controls cannot fire.
bool Studio::contextClick(const Target& h,float x,float y) const {
    if(picking || fileMenu || monitor.open || analysis.open || exportOpen || timeSelection.menu ||
       pluginBrowserOpen || tagOpen || midiBindingsOpen || e.recording())return false;
    if(h.action==A::EditDevice || (h.action==A::BrowseInsert && h.row>=0) ||
       (h.action==A::None && rackArea.contains(x,y)))return true;
    if(view==View::Arrangement) return h.action==A::TakeMenu || h.action==A::TakeSwipe ||
        h.action==A::TakeListen || h.action==A::TakeTrim || h.action==A::TakeUse;
    if(view!=View::Mixer || midiLearn || h.action==A::Bypass || h.action==A::Send)return false;
    return std::any_of(targets.begin(),targets.end(),[&](const auto& area){
        return area.action==A::Track && area.box.contains(x,y);
    });
}
bool Studio::headerPress(const Target& h,float x,float y,bool right) {
    if(headerPopup.open()) {
        const auto menu=headerPopup;
        headerPopup={};targets.clear();
        if(right || e.recording() || h.action==A::None)return true;
        if(h.action==A::HeaderPage) {
            headerPopup=menu;headerPopup.page=std::max(0,menu.page+h.index);return true;
        }
        run(h.action,h.row,h.index,h.sub);
        return true;
    }
    if(right && contextClick(h,x,y)) {
        auto open=[&](A kind,int r,int item=-1) {
            headerPopup={kind,x,y,r,0,item};targets.clear();return true;
        };
        if(h.action==A::EditDevice && track(h.row))return open(A::DeviceMenu,h.row,h.index);
        if(h.action==A::BrowseInsert && track(h.row))return open(A::DeviceMenu,h.row,-1);
        if(h.action==A::None && rackArea.contains(x,y) && track(row))return open(A::DeviceMenu,row);
        if(view==View::Arrangement)return open(A::TakeMenu,h.row,h.index);
        if(view==View::Mixer) {
            for(const auto& area:targets)if(area.action==A::Track && area.box.contains(x,y)) {
                const int r=area.row;
                if(auto* t=track(r); t && (t->type==TrackType::Audio || t->type==TrackType::Midi))
                    return open(A::HeaderMenu,r);
                return true;
            }
        }
    }
    if(!canArrangeClick(x,y) || timeSelection.menu || !headers.contains(x,y))return false;
    if(right) {
        // Resolve the enclosing row even on its meter, buttons or resize handle.
        int r=-1;
        for(const auto& target:targets) if(target.action==A::Track && target.box.contains(x,y)) {
            r=target.row;break;
        }
        if(r<0 && (h.action==A::TakeListen || h.action==A::TakeUse || h.action==A::TakeStore))r=row;
        if(r>=0 && track(r) && !trackSelection.contains(track(r)->id))select(r);
        headerPopup={A::HeaderMenu,x,y,r};targets.clear();return true;
    }
    if(h.action==A::HeaderInput || h.action==A::HeaderOutput) {
        headerPopup={h.action,h.box.x,h.box.y+h.box.h+3,h.row};targets.clear();return true;
    }
    return false;
}

// Arrange places a bus at the earliest index of its subtree. Insert after
// that representative so a collapsed or nested group stays together.
int Studio::insertAfter(int anchor) {
    auto end=std::find_if(p.tracks.begin(),p.tracks.end(),[](const Track& t){return t.type==TrackType::Return;});
    auto* clicked=track(anchor);
    if(!clicked || clicked->type==TrackType::Return || clicked==&p.master)return int(end-p.tracks.begin());
    if(clicked->type==TrackType::Group) {
        for(int i=0;i<anchor;++i) {
            auto* at=track(i);
            for(int n=0;at && n<16 && !at->output.empty() && at->output!="master";++n) {
                if(at->output==clicked->id)return i+1;
                at=p.findTrack(at->output);
            }
        }
    }
    return anchor+1;
}

void Studio::headerCommand(Action a,int i,int j) {
    if(e.recording() || view!=View::Arrangement)return;
    auto* t=track(i);
    if(a==A::HeaderInsert) {
        if(j==2)run(A::NewReturn,i,1);
        else addTrack(j==1,{}, {},false,nullptr,i);
        revealTrack=true;
    } else if(t && a==A::HeaderTakes && (t->type==TrackType::Audio || t->type==TrackType::Midi)) {
        checkpoint();
        t->takeLanesEnabled=!t->takeLanesEnabled;
        if(row!=i)select(i);
        status=t->takeLanesEnabled?"New recordings will create takes   /   Show Take Lanes to comp":
            "Direct recording   /   Existing takes and comp kept";
    } else if(t && a==A::HeaderRename) {
        select(i);renameText=t->name;renaming=true;status.clear();
    } else if(t && a==A::MidiChannel && t->type==TrackType::Midi && j>=0 && j<=16 && j!=t->midiChannel) {
        checkpoint();
        t->midiChannel=j;
        refresh();
        status=j?"MIDI input channel "+std::to_string(j):"MIDI input   /   All channels";
    }
    targets.clear();
}

bool Studio::setPanText(int r,std::string value) {
    auto* t=track(r);
    if(!t || e.recording() || value.empty() || value.size()>6)return false;
    for(auto& ch:value)ch=char(std::toupper(static_cast<unsigned char>(ch)));
    if(value=="C")value="0";
    const int sign=(value.front()=='L' || value.front()=='-')?-1:1;
    if(value.find_first_of("LR+-")==0)value.erase(0,1);
    if(value.empty() || value.size()>3 || value.find_first_not_of("0123456789")!=std::string::npos)return false;
    const int n=std::stoi(value);
    if(n>100)return false;
    const float pan=sign*n/100.f;
    if(std::abs(t->pan-pan)>1e-6f){checkpoint();changeMixer(r,true,pan);}
    return true;
}

