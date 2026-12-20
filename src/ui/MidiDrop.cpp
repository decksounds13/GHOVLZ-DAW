#include "ui/Studio.h"
#include "ui/MidiAudition.h"
#include "ui/FilePreview.h"
#include "io/WavFile.h"
#include "engine/Transcribe.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>

namespace ghovlz {
namespace {
using A=Action;
namespace fs=std::filesystem;
fs::path localPath(const std::string& path) {
    return fs::path(std::u8string(path.begin(),path.end()));
}
bool usableMidi(const MidiFileData& file,std::string& message) {
    size_t notes=0;
    for(const auto& part:file.parts) notes+=part.notes.size();
    if(!notes || file.lengthQ<=0) message="No playable notes in this file";
    else if(file.parts.size()>32 || notes>200000) message="Split this MIDI file into smaller sections first (32 parts, 200k notes)";
    else return true;
    return false;
}
}
DeviceState fileInstrument(const MidiPart& part) {
    auto d=midiPreviewInstrument(part.channel==9);
    if(part.channel!=9) return d;
    // Never transpose imported notes. Match a stock kit to the pitches used.
    DrumMap best=gmMap;
    const auto hits=[&](const DrumMap& map) {
        return std::count_if(part.notes.begin(),part.notes.end(),[&](const Note& n){
            return std::find(map.begin(),map.end(),n.pitch)!=map.end();
        });
    };
    auto score=hits(best);
    for(const auto& map:drumMaps) {
        const auto count=hits(map);
        if(count>score) {score=count;best=map;}
    }
    for(size_t i=0;i<best.size();++i) d.params["note"+std::to_string(i)]=float(best[i]);
    return d;
}

void Studio::readMidiLibrary(const std::string& path) {
    if(path.empty()) return;
    try {
        const auto local=localPath(path);
        if(!fs::exists(local) || fs::file_size(local)>16*1024*1024) return;
        std::ifstream in(local,std::ios::binary);
        if(in) {
            const auto data=nlohmann::json::parse(in);
            midiFiles.load(data);
            if(data.contains("samples")) waveFiles.load(data.at("samples"));
        }
    } catch(const std::exception&) {status="Could not read the local MIDI library";}
}
bool Studio::writeMidiLibrary(const std::string& path) {
    if(path.empty()) return false;
    try {
        const auto location=localPath(path);
        if(location.has_parent_path()) fs::create_directories(location.parent_path());
        auto tmp=location;
        tmp+="."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".tmp";
        auto listing=midiFiles.save();
        listing["samples"]=waveFiles.save();
        const auto data=listing.dump();
        if(data.size()>16*1024*1024) return false;
        std::ofstream out(tmp,std::ios::binary);
        if(!out) return false;
        out<<data;out.close();
        std::error_code ec;
        if(out) {fs::rename(tmp,location,ec);if(!ec) return true;}
        fs::remove(tmp,ec);
    } catch(const std::exception&) {}
    return false;
}
void Studio::rememberMidi(const std::string& path) {
    if(midiFilesOpen) resetFilePreview();
    midiFiles.remember(path);
    midiFilesDirty=true;
    if(midiFilesOpen) {libraryTop=0;nativeCursor=-1;targets.clear();}
}
void Studio::addMidiFolder(const std::string& path) {
    resetFilePreview();waveFilesOpen=false;
    midiFiles.addFolder(path);
    midiFilesDirty=midiFilesOpen=true;
    nativeQuery.clear();nativeFavoritesOnly=nativeSearchFocus=false;
    nativeCursor=-1;libraryTop=0;targets.clear();
    status=std::to_string(midiFiles.files.size())+" MIDI files in Library   /   Drag to Arrange";
}
void Studio::midiBrowserCommand(A a,int index) {
    nativeSearchFocus=false;
    if(a==A::MidiFiles || a==A::WaveFiles) {
        resetFilePreview();
        midiFilesOpen=a==A::MidiFiles && !midiFilesOpen;
        waveFilesOpen=a==A::WaveFiles && !waveFilesOpen;
        nativeQuery.clear();nativeFavoritesOnly=false;libraryTop=0;
        audition.focused=fileBrowser();
    } else if(a==A::MidiFolder || a==A::WaveFolder) request=a;
    else if(a==A::MidiRescan) {
        resetFilePreview();
        activeFiles().refresh();midiFilesDirty=true;libraryTop=0;
        status="Refreshed folders   /   "+std::to_string(activeFiles().files.size())+" files";
    } else if(a==A::MidiStar && index>=0 && index<int(activeFiles().files.size())) {
        auto& item=activeFiles().files[index];item.favorite=!item.favorite;midiFilesDirty=true;
        if(nativeFavoritesOnly) stopLibraryAudition(true);
    }
    nativeCursor=-1;targets.clear();
}

bool Studio::canSaveDraggedMidi() {
    if(drag.action!=A::MoveClip || !preview.active || clipSelection.size()>1 || !showLibrary ||
       !library.contains(mx,my) || e.recording()) return false;
    const auto* t=track(drag.row);
    return t && drag.index>=0 && drag.index<int(t->clips.size()) && !t->clips[drag.index].notes.empty();
}
bool Studio::saveClipMidi(const std::string& path) {
    const auto* c=selected();
    const auto* t=track(row);
    if(!c || !t || e.recording()) {status="Select a MIDI clip first";return false;}
    const bool drums=std::any_of(t->devices.begin(),t->devices.end(),[](auto& d){return d.type=="beatbox";});
    MidiPart part{c->name,drums?9:0,{}};
    for(auto n:c->notes) if((n.lengthQ=c->visibleLength(n))>0) part.notes.push_back(n);
    if(part.notes.empty()) {status="No visible MIDI notes to save";return false;}
    std::string error;
    if(!writeMidiFile(path,p.bpm,{part},error,c->lengthQ,p.numerator,p.denominator)) {status=error;return false;}
    if(!midiFilesOpen) midiBrowserCommand(A::MidiFiles,-1);
    nativeQuery.clear();nativeFavoritesOnly=false;
    rememberMidi(path);
    status="Saved MIDI in Library   /   Original clip unchanged";
    return true;
}

void Studio::moveMidiDrag() {
    auto& d=midiTransfer;
    if(d.active || std::abs(mx-startX)+std::abs(my-startY)<5) return;
    if(drag.action==A::MidiFileDrag && d.wave) {
        WavData info;int frames=0;
        if(!readWavPrefix(d.path,info,0,frames)) {
            status="Cannot open WAV   /   Check the sample folder";
            finishMidiDrag(true);return;
        }
        d.length=double(frames)/info.sampleRate*p.bpm/60;
    } else if(drag.action==A::MidiFileDrag) {
        if((!d.path.empty() && !readMidiFile(d.path,d.file,status)) || !usableMidi(d.file,status)) {finishMidiDrag(true);return;}
        if(d.path.empty()) {analysis.open=false;targets.clear();}
        d.length=d.file.lengthQ;
    } else {
        if(!soundCurrent() || !validMidiPlan(sound.midi,sound.spec) || sound.busy) {
            status="Refresh the MIDI preview before dragging";finishMidiDrag(true);return;
        }
        d.length=sound.midi.lengthQ;
    }
    stopLibraryAudition(true);
    d.active=true;
    if(view!=View::Arrangement) {
        // Temporary view while the pointer is held. navigate() ends gestures.
        if(view==View::Assistant) {sound.stopListen();e.stopPreview();}
        view=View::Arrangement;
        targets.clear();
    }
}

Studio::MidiSite Studio::midiSite(float x,float y,double length,bool wave) {
    MidiSite site;
    site.reason=wave?"Drop on an audio lane or the + New track strip":"Drop on a MIDI lane or the + New track strip";
    if(e.recording()) {site.reason="Stop recording before inserting clips";return site;}
    if(view!=View::Arrangement || timeline.w<=0 || x<headers.x || x>=timeline.x+timeline.w) return site;
    site.at=x<timeline.x?snap(e.playhead()):snap(left+(x-timeline.x)/timeline.w*span);
    if(y>=timeline.y-37 && y<timeline.y) {
        site.track=-1;site.reason.clear();
        site.bounds={timeline.x,timeline.y-37,timeline.w,36};return site;
    }
    float end=timeline.y;
    if(automationOpen && automationArea.h>0) end=std::max(end,automationArea.y+automationArea.h);
    for(const auto& lane:targets) {
        if(lane.action!=A::Lane) continue;
        end=std::max(end,lane.box.y+lane.box.h);
        if(y<lane.box.y || y>=lane.box.y+lane.box.h) continue;
        const auto* t=track(lane.row);
        if(!t) return site;
        site.bounds=lane.box;
        if(wave?t->type!=TrackType::Audio:!noteLane(*t)) {site.reason=wave?"Choose an audio track or + New track":"Choose a MIDI track or + New track";return site;}
        for(const auto& c:t->clips) if(site.at<c.startQ+c.lengthQ && c.startQ<site.at+length) {
            site.reason="Overlaps another clip   /   Choose an empty space";return site;
        }
        site.track=lane.row;site.reason.clear();return site;
    }
    if(y>=end && y<timeline.y+timeline.h && timeline.y+timeline.h-end>24) {
        site.track=-1;site.reason.clear();
        site.bounds={timeline.x,end,timeline.w,std::min(74.f,timeline.y+timeline.h-end)};
    }
    return site;
}

bool Studio::placeMidiFile(MidiFileData& file,const MidiSite& site) {
    if(!site.valid() || e.recording() || !usableMidi(file,status)) return false;
    int target=site.track,selectedClip=-1;
    checkpoint();
    for(auto& part:file.parts) {
        Clip c;c.id=p.newId("clip");c.name=part.name;c.startQ=site.at;c.lengthQ=file.lengthQ;
        if(&part==&file.parts.front() && target>=0) {
            c.notes=std::move(part.notes);
            auto& dest=p.tracks[target];
            selectedClip=int(dest.clips.size());
            dest.clips.push_back(std::move(c));
            continue;
        }
        Track t;t.id=p.newId("track");t.name=c.name;t.type=TrackType::Midi;t.output="master";t.volumeDb=-6;
        auto instrument=fileInstrument(part);instrument.id=p.newId("device");
        if(analysis.open && part.channel==9) for(size_t i=0;i<analysis.map.size();++i)
            instrument.params["note"+std::to_string(i)]=float(analysis.map[i]);
        t.devices.push_back(std::move(instrument));
        c.notes=std::move(part.notes);t.clips.push_back(std::move(c));
        const auto before=std::find_if(p.tracks.begin(),p.tracks.end(),[](const Track& t){return t.type==TrackType::Return;});
        int pos=int(before-p.tracks.begin());
        if(target<0) {target=pos;selectedClip=0;}
        else if(pos<=target) ++target;
        p.tracks.insert(before,std::move(t));
    }
    if(!p.fixedLoop) p.loopEnd=std::max(p.loopEnd,site.at+file.lengthQ);
    select(target,selectedClip);refresh();navigate(View::Arrangement);revealTrack=true;
    status="Inserted "+std::to_string(file.parts.size())+" MIDI clip"+(file.parts.size()==1?"":"s")+"   /   Ctrl+Z to undo";
    return true;
}

void Studio::finishMidiDrag(bool cancel) {
    const bool fromAssistant=drag.action==A::AgentMidiDrag;
    const int index=drag.row;
    const bool clicked=drag.box.contains(mx,my);
    auto d=std::move(midiTransfer);midiTransfer={};drag={};
    if(!d.active) {
        if(!cancel && clicked && !fromAssistant && !d.path.empty() && fileBrowser()) {
            if(audition.automatic) listenPreset(fileBase+index);
            else if(d.wave) importWavePath(d.path,-1,-1);
            else importMidiPath(d.path,-1,-1);
        }
        return;
    }
    const auto site=midiSite(mx,my,d.length,d.wave);
    view=d.origin;targets.clear();
    const bool fromMix=!fromAssistant && d.path.empty();
    if(fromMix) analysis.open=true;
    if(cancel) return;
    if(!site.valid()) {status=site.reason;return;}
    if(d.wave) {queueWaveDrop(d.path,site);return;}
    if(fromAssistant) {
        if(!soundCurrent() || sound.busy || !validMidiPlan(sound.midi,sound.spec)) {status="MIDI preview changed";return;}
        sound.onTrack=site.track>=0;
        if(sound.onTrack) {select(site.track);sound.target=p.tracks[site.track].id;}
        sound.startQ=site.at;
        insertGeneratedMidi();
        if(!sound.hasPreview()) {navigate(View::Arrangement);revealTrack=true;}
    } else if(placeMidiFile(d.file,site) && fromMix) analysis.open=false;
}

bool Studio::importMidiPath(const std::string& path,float x,float y) {
    if(e.recording() || picking || exportOpen || analysis.open || monitor.open || pluginBrowserOpen || tagOpen || midiBindingsOpen) return false;
    MidiFileData data;
    if(!readMidiFile(path,data,status) || !usableMidi(data,status)) return false;
    if(showLibrary && library.contains(x,y)) {
        if(!midiFilesOpen) midiBrowserCommand(A::MidiFiles,-1);
        nativeQuery.clear();nativeFavoritesOnly=false;
        rememberMidi(path);
        status="Added MIDI file to Library   /   Drag it onto a track";return true;
    }
    MidiSite site;
    if(view==View::Arrangement && y>=timeline.y-37 && y<timeline.y+timeline.h) site=midiSite(x,y,data.lengthQ);
    else {site.track=-1;site.at=snap(e.playhead());}
    if(!site.valid()) {status=site.reason;return false;}
    if(!placeMidiFile(data,site)) return false;
    rememberMidi(path);
    return true;
}
} // namespace ghovlz
