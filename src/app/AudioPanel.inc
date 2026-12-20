// Per-user preferences are separate from project and window state.
AudioSettings loadAudioSettings(const std::string& path,bool& automatic) {
    automatic=true;
    AudioSettings choice;
    if(path.empty()) return choice;
    if(auto* file=SDL_IOFromFile(path.c_str(),"rb")) {
        char bytes[256];
        const auto size=SDL_GetIOSize(file);
        if(size>0 && size<=Sint64(sizeof(bytes)) && SDL_ReadIO(file,bytes,size_t(size))==size_t(size))
            automatic=!readAudioChoice(std::string(bytes,size_t(size)),choice);
        SDL_CloseIO(file);
    }
    return choice;
}
bool saveAudioSettings(const std::string& path,const AudioSettings& choice,bool automatic) {
    if(path.empty()) return false;
    const auto data=automatic?"GHOVLZ_AUDIO AUTO\n":audioChoiceText(choice);
    const auto temp=path+"."+std::to_string(SDL_GetTicksNS())+".tmp";
    if(SDL_SaveFile(temp.c_str(),data.data(),data.size()) && SDL_RenamePath(temp.c_str(),path.c_str())) return true;
    SDL_RemovePath(temp.c_str());
    return false;
}
