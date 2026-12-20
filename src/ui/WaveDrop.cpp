#include "ui/Studio.h"
#include "io/WavFile.h"
#include <algorithm>
#include <chrono>
#include <filesystem>

namespace ghovlz {
void Studio::resetFilePreview() {
    stopLibraryAudition(true);
    std::erase_if(audition.cache,[](const auto& clip){return !clip.path.empty();});
}
void Studio::addWaveFolder(const std::string& path) {
    resetFilePreview();
    waveFiles.addFolder(path);
    midiFilesDirty=waveFilesOpen=true;midiFilesOpen=false;
    nativeQuery.clear();nativeFavoritesOnly=nativeSearchFocus=false;
    nativeCursor=-1;libraryTop=0;targets.clear();
    status=std::to_string(waveFiles.files.size())+" samples   /   Click to hear or drag onto audio tracks";
}

bool Studio::importWavePath(const std::string& path,float x,float y) {
    if(e.recording() || picking || exportOpen || analysis.open || monitor.open ||
       pluginBrowserOpen || tagOpen || midiBindingsOpen) return false;
    WavData info;int frames=0;
    if(!readWavPrefix(path,info,0,frames)) {
        status="Choose a mono or stereo PCM or float WAV";return false;
    }
    if(showLibrary && library.contains(x,y)) {
        resetFilePreview();
        waveFiles.remember(path);
        waveFilesOpen=midiFilesDirty=true;midiFilesOpen=false;
        nativeQuery.clear();nativeFavoritesOnly=nativeSearchFocus=false;libraryTop=0;nativeCursor=-1;
        targets.clear();status="Sample added   /   Preview or drag to an audio track";return true;
    }
    MidiSite site;
    if(view==View::Arrangement && x>=headers.x && y>=timeline.y-37 && y<timeline.y+timeline.h)
        site=midiSite(x,y,double(frames)/info.sampleRate*p.bpm/60,true);
    else {site.track=-1;site.at=snap(e.playhead());}
    return queueWaveDrop(path,site);
}

bool Studio::queueWaveDrop(const std::string& path,const MidiSite& site) {
    if(!site.valid()) {status=site.reason;return false;}
    if(e.recording()) return false;
    auto& job=waveDrop;
    if(job.task.valid()) {status="A WAV is still loading";return false;}
    stopLibraryAudition(true);
    job.track=site.track;job.start=site.at;job.path=path;
    job.generation=documentGeneration;job.revision=editRevision;job.cancel=false;
    job.target=site.track>=0?track(site.track)->id:"";
    try {
        job.task=std::async(std::launch::async,[path]() -> std::shared_ptr<Media> {
            WavData wav;
            if(!readWav(path,wav) || wav.interleaved.size()>500000000/3) return {};
            auto m=std::make_shared<Media>();
            m->channels=wav.channels;m->sampleRate=wav.sampleRate;
            m->interleaved=std::move(wav.interleaved);
            return m;
        });
        status="Loading WAV   /   Esc cancels";return true;
    } catch(...) {status="Could not start WAV import";return false;}
}

void Studio::pollWaveDrop() {
    auto& job=waveDrop;
    if(!job.task.valid()) return;
    if(e.recording()) job.cancel=true;
    if(job.task.wait_for(std::chrono::seconds(0))!=std::future_status::ready ||
       drag.action!=Action::None || writing()) return;
    std::shared_ptr<Media> media;
    try {media=job.task.get();} catch(...) {}
    if(job.cancel) return;
    if(!media) {status="Cannot load WAV   /   Check format and 500 MB project media limit";return;}
    auto* target=job.track>=0?track(job.track):nullptr;
    if(documentGeneration!=job.generation || editRevision!=job.revision ||
       (job.track>=0 && (!target || target->type!=TrackType::Audio || target->id!=job.target))) {
        status="Session changed   /   Drop the sample again";return;
    }
    const double length=double(media->interleaved.size()/media->channels)/media->sampleRate*p.bpm/60;
    if(target) for(const auto& c:target->clips) {
        if(job.start<c.startQ+c.lengthQ && c.startQ<job.start+length) {
            status="Overlaps another clip   /   Choose an empty space";return;
        }
    }
    const auto name=std::filesystem::path(std::u8string(job.path.begin(),job.path.end())).stem().u8string();
    checkpoint();
    Clip c;c.name={name.begin(),name.end()};c.startQ=job.start;c.lengthQ=length;
    c.id=p.newId("clip");media->id=c.mediaId=p.newId("media");
    p.media[c.mediaId]=std::move(media);
    if(!target) {
        Track t;t.name=c.name;t.type=TrackType::Audio;t.volumeDb=-6;t.output="master";t.id=p.newId("track");
        auto before=std::find_if(p.tracks.begin(),p.tracks.end(),[](const auto& tr){return tr.type==TrackType::Return;});
        job.track=int(before-p.tracks.begin());
        target=&*p.tracks.insert(before,std::move(t));
    }
    target->clips.push_back(std::move(c));
    if(!p.fixedLoop) p.loopEnd=std::max(p.loopEnd,job.start+length);
    select(job.track,int(target->clips.size())-1);
    refresh();navigate(View::Arrangement);revealTrack=true;
    if(job.start<left || job.start>=left+span) left=std::max(0.,job.start-step());
    waveFiles.remember(job.path);midiFilesDirty=true;nativeCursor=-1;
    status="WAV inserted   /   Ctrl+Z to undo";
}
} // namespace ghovlz
