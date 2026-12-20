#include "ui/Studio.h"
#include "ui/PresetAudition.h"
#include "ui/FilePreview.h"
#include "host/AuditionWorker.h"
#include "dsp/Devices.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace ghovlz {
namespace {
LibraryAudition::Clip render(int id,int rate,double bpm,std::stop_token token,
                            PreviewBank::Entry entry,std::string scanner,std::string path,bool wave) {
    LibraryAudition::Clip result;
    result.id=id; result.rate=rate; result.bpm=bpm;
    bool compare=false;
    if(!path.empty()) {
        result.path=path;
        result.audio=previewFile(path,wave,rate,bpm,token,result.error);
    } else if(entry.devices.empty()) {
        result.audio=renderPresetAudition(id,rate,bpm,token);
        compare=presetAuditionCompare(id);
    } else if(!entry.devices.front().pluginPath.empty()) {
        result.resolved=entry.devices.front();
        result.audio=auditionPlugin(scanner,result.resolved,entry.instrument,rate,bpm,token,result.error);
        compare=!entry.instrument;
    } else {
        result.audio=renderBankAudition(entry.devices,rate,bpm,token);
        compare=bankAuditionCompare(entry.devices);
    }
    if(!result.audio || token.stop_requested()) return result;
    if(compare) result.wetStart=presetAuditionWetStart(rate,bpm);
    const auto& data=result.audio->interleaved;
    const size_t frames=data.size()/2;
    for(size_t i=0;i<result.peaks.size();++i) {
        const auto end=(i+1)*frames/result.peaks.size();
        for(size_t f=i*frames/result.peaks.size();f<end;++f)
            result.peaks[i]=std::max({result.peaks[i],std::abs(data[f*2]),std::abs(data[f*2+1])});
    }
    return result;
}
}

void Studio::stopLibraryAudition(bool clear) {
    auto& a=audition;
    a.cancel.request_stop();
    if(a.playing) {
        e.stopPreview();
        e.setPreviewGain(1);
    }
    if(a.active() && status.starts_with("Preview   /   ")) status.clear();
    a.pending=a.playing=false;
    if(clear) {a.id=-1; a.focused=false;a.path.clear();}
}

void Studio::listenPreset(int id,bool toggle) {
    auto& a=audition;
    const bool file=fileBrowser();
    if(file) {
        if(id<fileBase || id-fileBase>=int(activeFiles().files.size())) return;
    } else if(!canAudition(id)) return;
    if(const auto* entry=bank.find(id);entry && !entry->devices.empty() &&
       !entry->devices.front().pluginPath.empty() && !approvedPlugin(entry->devices.front().pluginPath)) {
        stopLibraryAudition(true);
        status="Plug-in unavailable or blocked";
        return;
    }
    if(toggle && a.id==id && a.active()) {
        stopLibraryAudition();
        status="Preview stopped";
        return;
    }
    stopLibraryAudition();
    if(e.recording()) {status="Stop recording to preview presets";return;}
    if(!outputAvailable) {status="Audio offline   /   Open Audio setup to preview";return;}
    // Retire an Assistant render before it can claim the same monitor.
    sound.stopListen();
    e.stopPreview();
    a.id=id; a.rate=int(e.exportRate()); a.bpm=p.bpm;
    a.picker=picking; a.query=nativeQuery; a.focused=true;
    a.wave=file && waveFilesOpen;
    a.path=file?activeFiles().files[id-fileBase].path:"";
    const auto matches=file?activeFiles().search(nativeQuery,nativeFavoritesOnly):std::vector<int>{};
    const auto& results=file?matches:libraryResults();
    const auto pos=std::find(results.begin(),results.end(),file?id-fileBase:id);
    if(pos!=results.end()) nativeCursor=int(pos-results.begin());
    a.pending=true;
    status="Preview   /   "+(file?activeFiles().files[id-fileBase].name:browserItem(id).name);
    if(const auto* item=bank.find(id);item && item->item.format=="Chain") {
        bool first=true;
        for(const auto& stage:item->devices) {
            status+=first?"   /   ":" > ";
            status+=deviceDisplayName(stage.type);
            if(stage.bypass) status+=" (off)";
            first=false;
        }
    }
    pollLibraryAudition();
}

void Studio::pollLibraryAudition() {
    pollBank();
    pollWaveDrop();
    auto& a=audition;
    const bool changed=a.path.empty()?(fileBrowser() || libraryFilter!=3):
        (!fileBrowser() || a.wave!=waveFilesOpen || a.id<fileBase ||
         a.id-fileBase>=int(activeFiles().files.size()) || a.path!=activeFiles().files[a.id-fileBase].path);
    if(a.id>=0 && (!outputAvailable || e.recording() || a.rate!=int(e.exportRate()) ||
            a.picker!=picking || (!picking && !showLibrary) ||
            changed || a.query!=nativeQuery || settingsOpen || pluginBrowserOpen ||
            exportOpen || analysis.open || monitor.open || tagOpen || sound.previewBusy))
        stopLibraryAudition(true);
    if(a.active()) {
        const auto* item=bank.find(a.id);
        if(item && !item->devices.empty() && !item->devices.front().pluginPath.empty() &&
           !approvedPlugin(item->devices.front().pluginPath)) {
            stopLibraryAudition(true);status="Plug-in unavailable or blocked";
        }
    }
    if(a.playing && e.previewProgress()<0) stopLibraryAudition();
    if(!a.pending) return;
    auto failed=[&] {
        stopLibraryAudition();
        status=a.path.empty()?"Could not preview this preset   /   Check audio settings":
            "Could not preview this file   /   Refresh the folder or check its format";
    };
    try {
        if(a.worker.valid()) {
            if(a.worker.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
            auto clip=a.worker.get();
            if(!a.cancel.stop_requested()) {
                if(!clip.audio) {failed();if(!clip.error.empty()) status=clip.error;return;}
                a.cache.push_front(std::move(clip));
                // Bound memory even at high output rates.
                size_t bytes=0;
                for(const auto& item:a.cache) bytes+=item.audio->interleaved.size()*sizeof(float)+item.resolved.state.size();
                while(a.cache.size()>1 && (a.cache.size()>8 || bytes>16*1024*1024)) {
                    bytes-=a.cache.back().audio->interleaved.size()*sizeof(float)+a.cache.back().resolved.state.size();
                    a.cache.pop_back();
                }
            }
        }
        const auto hit=std::find_if(a.cache.begin(),a.cache.end(),[&](const auto& clip){
            return clip.id==a.id && clip.path==a.path && clip.rate==a.rate && clip.bpm==a.bpm;
        });
        if(hit!=a.cache.end()) {
            std::rotate(a.cache.begin(),hit,std::next(hit));
            e.setPreviewGain(a.level*.01f);
            a.pending=false;
            a.playing=e.playPreview(a.cache.front().audio);
            if(!a.playing) {e.setPreviewGain(1);failed();}
            return;
        }
        a.cancel=std::stop_source{};
        const auto* entry=bank.find(a.id);
        a.worker=std::async(std::launch::async,render,a.id,a.rate,a.bpm,a.cancel.get_token(),
                            entry?*entry:PreviewBank::Entry{},bank.scanner,a.path,a.wave);
    } catch(...) {
        e.setPreviewGain(1);
        failed();
    }
}
} // namespace ghovlz
