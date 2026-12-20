// The list is local to this OS user. Never put machine paths in project.json.
void Studio::loadRecents(const std::string& path) {
    recentFile=path;recents.clear();
    try {
        if(path.empty() || fs::file_size(fs::u8path(path))>512*1024) return;
        std::ifstream in(fs::u8path(path));
        auto list=nlohmann::json::parse(in,nullptr,false);
        if(!list.is_array()) return;
        for(auto& entry:list) {
            if(!entry.is_string()) continue;
            auto value=entry.get<std::string>();
            if(value.empty() || value.size()>32768 || value.find('\0')!=std::string::npos ||
               !fs::u8path(value).is_absolute() ||
               std::find(recents.begin(),recents.end(),value)!=recents.end()) continue;
            recents.push_back(std::move(value));
            if(recents.size()==8) break;
        }
    } catch(...) {recents.clear();}
}
bool Studio::saveRecents() const try {
    if(recentFile.empty()) return true;
    const auto path=fs::u8path(recentFile);
    auto temp=path;temp+=".tmp";
    std::ofstream out(temp,std::ios::trunc|std::ios::binary);
    out<<nlohmann::json(recents).dump(2)<<'\n';out.close();
    if(!out) return false;
    fs::rename(temp,path);
    return true;
} catch(...) {return false;}

bool Studio::rememberProject(const std::string& path) try {
    if(path.empty() || path==interruptedDraft) return false;
    auto dir=fs::absolute(fs::u8path(path)).lexically_normal();
    if(!dir.has_filename()) dir=dir.parent_path();
    auto key=pathText(dir);
    std::erase_if(recents,[&](const auto& other) {
#ifdef _WIN32
        return _wcsicmp(fs::u8path(other).c_str(),dir.c_str())==0;
#else
        return key==other;
#endif
    });
    recents.insert(recents.begin(),std::move(key));
    if(recents.size()>8) recents.resize(8);
    return saveRecents();
} catch(...) {return false;}

void Studio::splitOutputs(int trackIndex,int deviceIndex) {
    auto* source=track(trackIndex);
    if(!source || source->type!=TrackType::Midi || unsigned(deviceIndex)>=source->devices.size()) return;
    auto& state=source->devices[deviceIndex];
    auto* instrument=e.device(state.id);
    if(!instrument || instrument->outputBuses()<2) {status="No additional outputs";return;}
    const int buses=std::min(64,instrument->outputBuses());
    bool assigned[64]{};
    for(const auto& t:p.tracks)
        if(t.type==TrackType::Audio && t.pluginSource==state.id && t.pluginBus>=0 && t.pluginBus<buses)
            assigned[t.pluginBus]=true;
    // Bus zero is already audible on the MIDI track. Never create a second
    // strip for it, including when rebuilding deleted auxiliary returns.
    std::vector<Track> strips;
    for(int b=1;b<buses;++b) {
        if(assigned[b]) continue;
        Track strip;
        strip.id=p.newId("track");strip.name=state.name+" "+std::to_string(b+1);
        strip.type=TrackType::Audio;strip.output=source->output;strip.color=source->color;
        strip.pluginSource=state.id;strip.pluginBus=b;strip.monitoring=Monitoring::Off;
        strips.push_back(std::move(strip));
    }
    const std::string main=assigned[0]?"Output 1 has a dedicated return":"Output 1 stays on the instrument track";
    if(strips.empty()) {status=main+"   /   All other outputs already routed";return;}
    checkpoint();
    p.tracks.insert(p.tracks.begin()+trackIndex+1,strips.begin(),strips.end());
    refresh(true);
    status=main+"   /   Added "+std::to_string(strips.size())+(strips.size()==1?" return":" returns");
}
