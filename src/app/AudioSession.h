#pragma once
#include "audio/InterfaceDetection.h"
#include "ui/Paint.h"
#include <utility>

namespace ghovlz {
// Device notifications and driver callbacks only raise flags. All endpoint
// enumeration, close, recording finalization and retries run on the UI thread.
struct AudioSession {
    bool disconnected=false;
    static bool missing(const AudioSettings& active,const AudioDevices& devices) {
        if(active.backend!="wasapi")return false;
        const auto absent=[](const auto& list,const std::string& id){
            return !id.empty() && id!="off" && std::none_of(list.begin(),list.end(),
                [&](const auto& item){return item.id==id;});
        };
        return absent(devices.inputs,active.inputId) || absent(devices.outputs,active.outputId);
    }
    template<class Audio>
    static void updateAudioState(Studio& s,Frame& frame,const Audio& audio) {
        s.outputAvailable=audio.running();
        s.inputAvailable=audio.hasInput();
        frame.audioBackend=audio.backendName();
        auto& panel=s.audioPanel;
        panel.outputName=audio.playbackName();
        panel.inputName=audio.captureName();
        panel.periodMs=audio.playbackPeriodMs();
        panel.asio=audio.asioState();
    }
    template<class Audio,class Save>
    void service(Studio& s,Frame& frame,Audio& audio,bool hardwareChanged,Save save) {
        auto& panel=s.audioPanel;
        const bool edited=panel.open && (panel.draft!=panel.active || panel.autoDraft!=panel.automatic);
        bool scanned=false;
        if(std::exchange(panel.refresh,false) || hardwareChanged) {
            AudioDevices fresh;
            scanned=audio.enumerate(fresh);
            if(scanned)panel.devices=std::move(fresh);
            else {
                panel.error=true;panel.message="Unable to refresh the device list";
            }
            if(panel.draft.backend=="asio" && panel.draft.device.empty() && !panel.devices.drivers.empty())
                panel.draft.device=panel.devices.drivers.front().id;
            s.targets.clear();
        }
        // A named duplex stream may silently stall on removal. Check it even
        // while playing/recording. An enumeration error is not proof of removal.
        if(audio.running() && (audio.needsReopen() || (scanned && missing(panel.active,panel.devices)))) {
            const bool taking=s.e.recording();
            audio.close(); // no more calls into the engine before finishing the take
            s.release();
            s.stop();
            updateAudioState(s,frame,audio);
            disconnected=true;
            panel.control=panel.apply=s.retryAudio=false;
            panel.error=true;
            panel.message="Audio disconnected   /   Reconnect or restart audio in Settings";
            s.status=taking?s.status+"   /   "+panel.message:panel.message;
            if(s.dirty)s.draftNow=true;
            s.targets.clear();
            return;
        }
        if(std::exchange(panel.control,false)) {
            if(s.e.recording()) {
                panel.error=true;panel.message="Stop recording before opening the driver panel";
            } else {
                s.release();s.stop();
                panel.error=!audio.showAsioPanel();
                panel.message=panel.error?"Driver panel unavailable":"Driver panel closed";
            }
        }
        if(audio.refreshLatency() || hardwareChanged) updateAudioState(s,frame,audio);
        const bool manual=std::exchange(s.retryAudio,false);
        const bool apply=std::exchange(panel.apply,false);
        auto choice=apply?panel.draft:panel.active;
        bool reconnect=false;
        if(disconnected && !apply && !manual) {
            // Never fall back to another microphone, speakers or an unrelated
            // registered ASIO driver. Only reopen an exact named Windows route.
            if(!hardwareChanged || !scanned || edited || s.e.recording() || s.e.playing() ||
               choice.backend!="wasapi" || choice.outputId.empty() || choice.inputId.empty() ||
               missing(choice,panel.devices))return;
            reconnect=true;
        } else if(hardwareChanged && scanned && !apply && !edited && !s.e.playing() && !s.e.recording()) {
            if(panel.automatic && (!audio.running() || panel.active.backend!="asio")) {
                auto detected=detectInterface(panel.devices);
                if(!audio.running() || detected.backend=="asio" || !detected.inputId.empty()) choice=detected;
            }
            reconnect=!audio.running() || choice!=panel.active;
            if(!reconnect && panel.open) panel.message="Audio device list updated";
        }
        if(!apply && !manual && !reconnect) return;
        if(s.e.recording()) {
            s.status="Stop recording before changing audio devices";
            return;
        }
        s.release();
        s.stop();
        const auto previous=panel.active;
        std::string failure;
        const auto result=applyAudioChoice(previous,choice,[&](const AudioSettings& next) {
            bool ok=audio.open(&s.e,next);
            if(!ok && failure.empty()) failure=audio.error();
            return ok;
        });
        if(audio.running())disconnected=false;
        updateAudioState(s,frame,audio);
        panel.error=result!=AudioChange::Applied;
        if(result==AudioChange::Applied) {
            panel.active=choice;
            if(apply) panel.automatic=panel.autoDraft;
            if(reconnect) panel.draft=choice;
            panel.message=s.inputAvailable?"Audio connected":(choice.backend=="asio"?choice.asioInput<0:choice.inputId=="off")?
                "Playback only   /   Input disabled":"Playback only   /   No input available";
            if(reconnect && s.inputAvailable) panel.message="Connected   /   "+panel.outputName;
            if(apply && !save(choice,panel.automatic)) {
                panel.error=true;
                panel.message="Audio connected, but preferences could not be saved";
            }
        } else if(result==AudioChange::Restored) {
            panel.message=(failure.empty()?"Device unavailable":failure)+"   /   Restored previous settings";
        } else {
            panel.message=failure.empty()?"Audio offline   /   Choose another device in Audio setup":failure;
        }
        s.status=panel.message;
        s.targets.clear();
    }
};
}
