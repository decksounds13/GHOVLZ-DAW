#include "model/LoadProgress.h"
#include "model/Portable.h"
#include "ui/Studio.h"
#include "audio/InterfaceDetection.h"
#include "ui/ArcEditor.h"
#include "ui/WaveEdit.h"
#include "dsp/ArcTables.h"
#include "ui/Automation.h"
#include "dsp/Arc.h"
#include "dsp/Devices.h"
#include "dsp/LayerRack.h"
#include "dsp/Presets.h"
#include "dsp/Chains.h"
#include "ui/Envelope.h"
#include "io/WavFile.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <utility>
#include <stdexcept>

namespace ghovlz {
using A = Action;
namespace fs = std::filesystem;
static std::string pathText(const fs::path& p) {
    auto u=p.u8string();
    return std::string(u.begin(),u.end());
}

#include "ui/RecentProjects.inc"
#include "ui/ArrangeHeader.inc"
Studio::Studio(Engine& engine) : e(engine), p(*engine.project()) {
    for (int i = 0; i < int(p.tracks.size()); ++i)
        if (p.tracks[i].type == TrackType::Midi) { row = i; break; }
    trackHeight=p.arrangeHeight;
    select(row, 0);
    fit();
}
Track* Studio::track(int i) {
    if (i == int(p.tracks.size())) return &p.master;
    return i >= 0 && i < int(p.tracks.size()) ? &p.tracks[i] : nullptr;
}
Clip* Studio::selected() {
    auto* t = track(row);
    return t && clip >= 0 && clip < int(t->clips.size()) ? &t->clips[clip] : nullptr;
}
void Studio::select(int i, int j) {
    timeSelection={};timeDragged=false;fadeFocus=A::None;
    if (!track(i)) return;
    const bool switchRow=i!=row;
    if(switchRow)rememberLanes();
    trackSelection.clear();headerAnchor.clear();
    automationFocus=false;
    if (i != row) {takesOpen=false;takeFirst=0;inspectedDevice.clear();wideDevice.clear();automationPins.clear();automationFirst=0;rack=0; if (automationParam==2) automationParam=0;}
    automationPoint=-1;
    const bool different=i!=row || j!=clip;
    row = i;
    const int oldPart=guitar.part;
    guitar.follow(*track(i));
    if(oldPart!=guitar.part && e.tabMonitor.active()) listenTab();
    clip = j;
    note = -1;
    if (!selected()) {clip = -1;clipAutomation=false;}
    noteSelection.clear(); clipSelection.clear();
    if (clip>=0) {
        clipSelection.emplace(row,clip);
        expandLinked(clipSelection);
    }
    if(switchRow)restoreLanes();
    if(different && (!selected() || selected()->mediaId.empty()))voice.active=false;
    if (different) {
        centerNotes();
        revealTrack=true;
    }
}
void Studio::centerNotes() {
    auto* c=selected();
    centerPitch=64;
    if(!c || c->notes.empty()) return;
    int low=127,upper=0;
    for (const auto& n:c->notes) if (c->visibleLength(n)>0) {
        low=std::min(low,n.pitch);
        upper=std::max(upper,n.pitch);
    }
    if (low<=upper) centerPitch=(low+upper)/2;
}
int Studio::editorRow() {
    if (!arcId.empty()) for (int i=0;i<=int(p.tracks.size());++i)
        for (auto& d:track(i)->devices)
            if (d.id==arcId && d.type=="arc") return i;
    return -1;
}
int Studio::editorSlot() {
    if (auto* t=track(editorRow()))
        for (int j=0;j<int(t->devices.size());++j)
            if (t->devices[j].id==arcId) return j;
    return -1;
}
void Studio::closeEditor() {
    release();
    if(wt && wt->sample.playing!=SliceOp::None) e.stopPreview();
    arcId.clear();wt.reset();wtOsc=0;
    editorTargets.clear();
    focusEditor=false;
    arcPage=0;
    arcPitchView=false;
    editorX=editorY=-1;
}
bool Studio::noteLane(const Track& t) {
    return t.type==TrackType::Midi;
}
void Studio::navigate(View v) {
    stopLibraryAudition(true);
    monitor.open=false;
    insertBefore=-1;
    release();
    picking=settingsOpen=false;
    routeRow=-1;
    if(view==View::Assistant && v!=view) {sound.stopListen();e.stopPreview();}
    if(v==View::Assistant && sound.mode==EditRack && !sound.hasPreview() && !sound.busy &&
       !sound.linkedTrack.empty() && (!track(row) || track(row)->id!=sound.linkedTrack))
        sound.resetConversation();
    if(v==View::Device && view!=View::Device) deviceReturn=view;
    sound.typing=false;
    if(v!=View::Arrangement) e.tabMonitor.stop();
    view = v;
    focus=v==View::Device?Focus::Rack:v==View::Mixer?Focus::Track:v==View::Session?Focus::Slot:Focus::Timeline;
    focusDeviceId.clear();
    if(v==View::Session){slotRow=row;slotScene=std::max(0,scene);}
    automationFocus=false;
    noteFocus = v==View::Piano;
    revealTrack=true;
    if (v == View::Piano) {
        if (!noteLane(*track(row))) {
            for (int i = 0; i < int(p.tracks.size()); ++i)
                if (p.tracks[i].type == TrackType::Midi) { select(i, 0); break; }
        }
        if (noteLane(*track(row)) && (!selected() || !selected()->mediaId.empty())) {
            auto& list=track(row)->clips;
            auto pos=std::find_if(list.begin(),list.end(),[](const Clip& c){return c.mediaId.empty();});
            if(pos!=list.end()) select(row,int(pos-list.begin()));
        }
        centerNotes();
    }
    if(v!=View::Arrangement)fadeFocus=A::None;
    if (v == View::Mixer) mixerTop = std::max(0, row - channelsVisible + 1);
    if (v == View::Arrangement) revealTrack=true;
    targets.clear();
}
ArrangeGrid Studio::arrangeGrid() const {
    const double beat=4./std::max(1,p.denominator);
    const int beats=std::max(1,p.numerator);
    const double bar=beat*beats, pixels=timeline.w/std::max(ArrangeGrid::minimumSpan,span);
    const int mode=grid==ArrangeGrid::off?lastGrid:grid;
    const double fixed[]={bar,1,.5,.25,.125};
    const double base=mode==ArrangeGrid::automatic?ArrangeGrid::choose(beat,beats,pixels,gridDensity):
                      mode==ArrangeGrid::locked?lockedStep:fixed[std::clamp(mode,0,4)];
    return {beat,bar,pixels,base,gridTriplet,grid!=ArrangeGrid::off,mode==ArrangeGrid::automatic};
}
double Studio::step() const {return arrangeGrid().step();}
double Studio::snap(double q) const {
    const double u=altDown?0:step();
    return std::max(0.,u?std::round(q/u)*u:q);
}
double Studio::end() const {
    double q = 0;
    for (const auto& t : p.tracks) {
        const double tail=std::max(0.,t.playbackOffsetQ(p.bpm));
        for (const auto& c : t.clips) q = std::max(q, c.startQ + c.lengthQ + tail);
    }
    return q;
}
#include "ui/ArrangeZoom.inc"
float Studio::overviewHeight(float height) const {
    if(!showOverview || !overviewView()) return 0;
    // Preserve room for the rack, automation lanes and faders on small displays.
    return height-scope.extent(height)>=682?54.f:28.f;
}
double Studio::overviewRange() const {
    // Keep the song scale fixed while dragging and when zooming the timeline.
    if(drag.action==A::Overview) return overviewDrag.range;
    double extent=std::max(end(),p.loopEnd);
    const double bar=4.*std::max(1,p.numerator)/std::max(1,p.denominator);
    for(const auto& m:p.markers) extent=std::max(extent,m.quarter+bar);
    if(e.recording()) extent=std::max(extent,e.playhead());
    return std::max(16.,std::ceil(extent/bar)*bar);
}
void Studio::fit() {
    left = 0;
    span = std::max({16., p.loopEnd, std::ceil(end()/4)*4});
}
void Studio::zoom(double factor, float anchor) {
    const double rel = std::clamp((anchor - timeline.x) / std::max(1.f,timeline.w), 0.f, 1.f);
    const auto old = span;
    span = std::clamp(span * factor, ArrangeGrid::minimumSpan, std::max(512., end()*2));
    left = std::max(0., left + rel * (old - span));
}
void Studio::checkpoint() {
    if (past.size() >= 48) past.pop_front();
    past.push_back(p);
    future.clear();
    markEdited();
}
void Studio::refresh(bool rackOnly) {
    stopLibraryAudition(true);
    p.playhead = e.playhead();
    if(rackOnly) e.publishRack();
    else e.setProject(e.project());
    if(scene>=0 || !slots.empty() || !queuedSlots.empty()) {
        slots.clear();
        queuedSlots.clear();
        bool active=false;
        for(int i=0;i<int(p.tracks.size());++i) {
            const int pending=e.queuedSlot(p.tracks[i].id);
            if(pending>=0) queuedSlots[i]=pending;
            const int j=e.activeSlot(p.tracks[i].id);
            if(j>=0) {slots[i]=j;active|=j==scene;}
        }
        if(!active) scene=-1;
        if(queuedSlots.empty() && queuedScene>=0) {
            for(const auto& [r,j]:slots) if(j==queuedScene) {scene=j;break;}
            queuedScene=-1;
        }
    }
    targets.clear();
    editorTargets.clear();
    if (!arcId.empty() && editorRow()<0) closeEditor();
}
void Studio::history(bool redo) {
    auto& from = redo ? future : past;
    auto& to = redo ? past : future;
    if (from.empty()) return;
    sound.resetConversation();
    to.push_back(p);
    // Layout changes must not consume a musical undo step or revert with one.
    from.back().arrangeHeight=p.arrangeHeight;
    from.back().laneWeights=p.laneWeights;
    p = std::move(from.back());
    from.pop_back();
    markEdited();
    select(std::min(row, int(p.tracks.size())), clip);
    rack = 0;
    refresh();
    if(wt) wavePatchChanged(*this,true);
    status = redo ? "Redone" : "Undone";
}
void Studio::stop() {
    stopLibraryAudition();
    endAudition();
    flushControls();
    const bool taking = e.recording();
    e.stop();
    pollLaunches();
    if(taking) {
        if(recordingBase && (e.lastTakeCount() || takeEdited)) {
            if(e.lastTakeCount()) {
                draftNow=true;
                int focus=-1,focusClip=-1;
                recordingPasses.clear();
                // Engine capture remains a single uninterrupted source. Build
                // editable lanes only on Stop, outside the callback.
                for(int i=0;i<int(p.tracks.size()) && i<int(recordingBase->tracks.size());++i) {
                    if(track(i)->clips.size()<=recordingBase->tracks[i].clips.size()) continue;
                    const int promoted=track(i)->takeLanesEnabled ? stackRecording(*track(i)) :
                        directRecording(i,int(recordingBase->tracks[i].clips.size()));
                    if(focus<0 || i==row) {focus=i;focusClip=promoted;}
                }
                if(focus>=0) {
                    select(focus,focusClip);
                    if(track(focus)->takeLanesEnabled && track(focus)->takes.size()>1 && !automationOpen) {
                        takesOpen=revealTrack=true;
                        takeFirst=0;
                    }
                    e.publishRack();
                }
            }
            if(past.size()>=48) past.pop_front();
            past.push_back(std::move(*recordingBase));
            future.clear();markEdited();
        }
        recordingBase.reset();
        status=e.takeStatus();
        if(e.lastTakeCount() && track(row) && track(row)->takeLanesEnabled && track(row)->takes.size()>1)
            status+="   /   "+std::to_string(track(row)->takes.size())+" takes   /   Drag across a lane to comp";
        targets.clear();
    }
}
void Studio::finishPendingTake() {
    if(e.recording() && e.recordingStopPending()) { release();stop(); }
}
void Studio::endAudition() {
    if(auditionId.empty()) return;
    e.endAutomationTouch(auditionId);
    auditionId.clear();
    status="Automation resumed";
}
void Studio::auditionMixer(const Target& h) {
    if(!e.playing() || writing()) return;
    const auto* t=track(h.row);
    if(!t) return;
    const auto level=e.stripMeter(t->id);
    const bool pan=h.action==A::Pan;
    const int owner=pan?level.panOwner:level.gainOwner;
    if(!owner) return;
    auditionId="track:"+t->id+(pan?":pan":":gain");
    status=std::string(owner==2?"Clip":"Track")+" automation   /   Auditioning until release";
}
void Studio::reset(Project project) {
    automationListen=false;listenDisplays.clear();
    playAnchor=-1;renameClip=false;pianoFrames.clear();fadeFocus=A::None;fadeDraft.clear();focus=Focus::Timeline;focusDeviceId.clear();
    timeSelection={};headerPopup={};voice.active=false;
    monitor={};
    scope.clear(e);
    sound.resetConversation();deviceReturn=View::Arrangement;
    flushControls();
    closePlugins();
    midiLearn=midiBindingsOpen=false;
    learnTarget.clear(); midiStatus.clear(); driveStages.clear();
    closeEditor();
    stop();
    e.returnToArrangement();
    clipboard={};deviceClipboard={};waveDrop.cancel=true;
    p = std::move(project);
    evenHeights=fitWidth=false;trackHeight=p.arrangeHeight;
    automationParam=0; clipAutomation=automationDraw=automationFocus=false;
    automationPins.clear();automationFirst=0;automationArm=automationAdding=false;
    past.clear(); future.clear(); pages.clear(); slots.clear();
    zoomHistory.clear();takesOpen=false;takeFirst=0;
    queuedSlots.clear();queuedScene=-1;
    scene = -1;
    folder.clear(); guitar={};guitarSettings=guitarSoundOpen=false;
    first = mixerTop = rack = scenePage = 0;
    markClean();
    select(0,0);
    e.seek(p.playhead);
    e.setProject(e.project());
    navigate(View::Arrangement);
    fit();
}
void Studio::addTrack(bool midi, std::shared_ptr<Media> media, std::string name, bool drums, const DeviceState* patch,int after) {
    checkpoint();
    Track t;
    t.type = midi ? TrackType::Midi : TrackType::Audio;
    t.id = p.newId("track");
    t.output = "master";
    t.name = name.empty() ? (midi ? "MIDI " : "Audio ") + std::to_string(p.tracks.size()+1) : name;
    t.volumeDb = -6;
    if (midi) {
        DeviceState d;
        d.id=p.newId("device");
        if(drums) {
            d.type="beatbox"; d.name="Drum Machine";
            const auto& bank=factoryPresets(d.type);
            for(auto& kit:bank) if(kit.name=="Warehouse 909") d.params=kit.params;
        } else {
            d.type="arc";d.name="ARC";
            d.params=patch?patch->params:arcPresets()[0].params;
        }
        t.devices.push_back(d);
    }
    if (midi || media) {
        Clip c;
        c.id = p.newId("clip"); c.name = t.name; c.startQ = snap(e.playhead());
        c.lengthQ = 16;
        if (media) {
            media->id = p.newId("media");
            p.media[media->id] = media;
            c.mediaId = media->id;
            c.lengthQ = double(media->interleaved.size()/media->channels) / media->sampleRate * p.bpm / 60;
        }
        t.clips.push_back(c);
        if(!p.fixedLoop) p.loopEnd = std::max(p.loopEnd, c.startQ + c.lengthQ);
    }
    auto pos = std::find_if(p.tracks.begin(),p.tracks.end(),[](const Track& a){ return a.type == TrackType::Return; });
    if(after>=0) {
        if(auto* sibling=track(after);sibling && sibling->type!=TrackType::Return &&
             sibling!=&p.master && !sibling->output.empty() && p.canRoute(t,sibling->output))
            t.output=sibling->output;
        pos=p.tracks.begin()+insertAfter(after);
    }
    const int index = int(pos - p.tracks.begin());
    p.tracks.insert(pos,std::move(t));
    select(index,0);
    refresh();
    if(after==-2 && view==View::Arrangement && p.tracks.size()==1 && midi) navigate(View::Piano);
    if(view==View::Mixer || view==View::Session)
        mixerTop=std::clamp(mixerTop,std::max(0,index-channelsVisible+1),index);
    status = midi && view==View::Piano ? "Click the grid to draw notes" : "Added " + track(row)->name;
}
bool Studio::exportReady() const {
    const double last=end();
    const double start=exportOptions.loopRange?p.loopStart:0;
    const double finish=exportOptions.loopRange?p.loopEnd:last;
    const double spq=e.exportRate()*60./p.bpm;
    return !e.recording() && last>0 && p.bpm>=1 && start>=0 && finish>start &&
        std::round(finish*spq)>std::round(start*spq) &&
        finish*spq+exportOptions.tailSeconds*e.exportRate()<=125000000;
}

bool Studio::file(A action, std::string path,const std::string& alternateAudio) {
    flushControls();
    if (e.recording()) { status = "Stop recording first"; return false; }
    try {
        if(action==A::PortableCopy){
            auto result=savePortable(e.portableSnapshot(),path,folder,guitar.sourceFile);
            status=result.message;
            return result.ok;
        }
        if(action==A::MidiClipSave) return saveClipMidi(path);
        if(action==A::MidiFolder) {addMidiFolder(path);return true;}
        if(action==A::WaveFolder) {addWaveFolder(path);return true;}
        if(action==A::AgentSave) return saveGeneratedMidi(path);
        if(action==A::MixFile || action==A::MixSave || action==A::SaveStems) return mixFile(action,path);
        if(action==A::WaveImport || action==A::WaveExport || action==A::WaveCycle) return waveFile(*this,action,path);
        if (action == A::SavePatch || action == A::LoadPatch) return arcFile(*this,action,path);
        if (action == A::PluginDrop) {
            auto backup=p;
            std::string error;
            if (!e.addPlugin(track(row)->id,path,error)) { status="Plug-in unavailable: "+error; return false; }
            if (past.size()>=48) past.pop_front();
            past.push_back(std::move(backup));
            future.clear(); markEdited();
            rack=int(track(row)->devices.size())-1;
            navigate(View::Device);
            status="Inserted "+track(row)->devices.back().name;
        } else if (action == A::Open || action == A::OpenPlugins ||
                   action == A::PreviousSave || action == A::PreviousPlugins) {
            const bool previous=action==A::PreviousSave || action==A::PreviousPlugins;
            Project next;
            if (fs::is_regular_file(fs::u8path(path))) path = pathText(fs::u8path(path).parent_path());
            if (!next.loadFromFolder(path,previous,alternateAudio,&missingWavs) || next.format != 1 || next.bpm <= 0 ||
                next.numerator < 1 || next.denominator < 1 || next.master.id != "master") {
                if(!missingWavs.empty()) {
                    status="Missing or incompatible files   /   "+std::to_string(missingWavs.size())+"   /   "+missingWavs.front();
                    return false;
                }
                status = previous?"Previous save unavailable or media missing":"Open failed   /   File > Previous save"; return false;
            }
            auto usesPlugins=[](const Track& t){
                return std::any_of(t.devices.begin(),t.devices.end(),[](auto& d){return d.type=="vst3" || d.type=="vst2";});
            };
            if ((action==A::Open || action==A::PreviousSave) && (usesPlugins(next.master) || std::any_of(next.tracks.begin(),next.tracks.end(),usesPlugins))) {
                request=previous?A::PreviousPlugins:A::OpenPlugins;
                return false;
            }
            LoadProgress::report("Restoring arrangement",next.name);
            reset(std::move(next));
            LoadProgress::report("Preparing workspace",p.name);
            if(!alternateAudio.empty()) {markEdited();status="Relinked audio   /   Save As to keep a new copy";}
            else if(previous) {markEdited();status="Previous save opened   /   Save As to keep a new copy";}
            else {folder = path; status = "Project opened";if(path!=interruptedDraft) rememberProject(path);}
            std::error_code tabError;
            const auto chart=fs::u8path(path)/"guitar.ghtab.json";
            if(fs::is_regular_file(chart,tabError))openTab(pathText(chart));
            if(auto count=e.inactiveCount()) status+="   /   "+std::to_string(count)+" inactive on audio tracks. Device state kept.";
        } else if (action == A::Save || action == A::SaveAs) {
            if (path != folder && (fs::exists(fs::u8path(path)/"project.json") || fs::exists(fs::u8path(path)/"audio"))) {
                status = "Choose a new folder to avoid replacing another project"; return false;
            }
            if (!e.saveProject(path)) { status = "Save failed"; return false; }
            folder = path; markClean(); status = "Saved to " + path;rememberProject(path);
        } else if (action == A::Export) {
            if(path.empty() || !exportReady()) {status="Check the export range and destination";return false;}
            auto suffix=path.substr(path.size()>4?path.size()-4:0);
            for(char& c:suffix) c=char(std::tolower(static_cast<unsigned char>(c)));
            if(suffix!=".wav") path+=".wav";
            if(!e.renderToWav(path,exportOptions,exportReport)) {
                status="Export failed. Check disk space and the destination.";
                return false;
            }
            if(exportReport.silent()) status="Silent WAV exported. Check mutes, solos and range.";
            else {
                char peak[48];
                std::snprintf(peak,sizeof peak,"%.2f dBFS",20.*std::log10(exportReport.peak));
                status=std::string(exportReport.peak>1?"Clipped WAV   /   Peak ":"WAV exported   /   Peak ")+peak;
            }
            status+="   /   "+path;
        } else if (action == A::Import) {
            WavData wave;
            if (!readWav(path, wave) || wave.channels > 2 || wave.interleaved.empty() || wave.sampleRate < 1) {
                status = "Choose a mono or stereo PCM or float WAV"; return false;
            }
            auto media = std::make_shared<Media>();
            media->channels = wave.channels; media->sampleRate = wave.sampleRate;
            media->interleaved = std::move(wave.interleaved);
            addTrack(false, media, pathText(fs::u8path(path).stem()));
        } else return false;
        return true;
    } catch (const std::exception&) {
        status = "File operation failed. Check the path and file format.";
        return false;
    }
}
void Studio::splitAt(double q) {
    auto targets=clipSelection;
    expandLinked(targets);
    std::erase_if(targets,[&](auto key) {
        auto [r,j]=key;
        auto* t=track(r);
        if(!t || j<0 || j>=int(t->clips.size())) return true;
        const auto& item=t->clips[j];
        return q<=item.startQ || q>=item.startQ+item.lengthQ;
    });
    if(targets.empty()) {status="Place the playhead inside a selected clip";return;}
    checkpoint();
    std::set<ClipKey> tails;
    ClipKey primary{-1,-1};
    for(auto [r,j]:targets) {
        ClipKey key{r,splitOne(r,j,q)};
        if(primary.first<0 || (row==r && clip==j)) primary=key;
        tails.insert(key);
    }
    select(primary.first,primary.second);clipSelection=std::move(tails);
    status="Split "+std::to_string(clipSelection.size())+(clipSelection.size()==1?" clip":" clips");
    refresh(true);
}

int Studio::splitOne(int r,int index,double q) {
    auto* c=&track(r)->clips[index];
    const double cut = q - c->startQ;
    Clip tail = *c;
    tail.id = p.newId("clip");
    tail.startQ = q;
    tail.lengthQ -= cut;
    if (!tail.mediaId.empty()) tail.offsetQ += cut;
    splitAutomation(*c,tail,cut);
    c->lengthQ = cut;
    c->fadeOutQ=0; tail.fadeInQ=0;c->bendOut=0;tail.bendIn=0;
    c->linkOut={}; tail.linkIn={};
    if(!tail.linkOut.peer.empty()) {
        for(auto& other:track(r)->clips)
            if(other.id==tail.linkOut.peer && other.linkIn.peer==c->id)
                other.linkIn.peer=tail.id;
    }
    c->powerOut=false; tail.powerIn=false;
    c->normalizeFades(); tail.normalizeFades();
    // The left half is a shorter window on its original notes. A crossing
    // note retriggers at zero in the right half, with its full remaining tail.
    std::erase_if(tail.notes, [cut](const Note& n){return n.startQ + n.lengthQ <= cut;});
    for (auto& n : tail.notes) {
        n.lengthQ -= std::max(0.,cut - n.startQ);
        n.startQ = std::max(0.,n.startQ - cut);
    }
    auto& list = track(r)->clips;
    list.push_back(std::move(tail));
    track(r)->syncCrossfades();
    return int(list.size())-1;
}

void Studio::showArcPatch(int index) {
    arcPreset=index;
    arcBank=arcBankFor(index);
    // Change only the audition range. Leave recorded notes and hardware alone.
    if(arcAutoOctave) arcOctave=arcBank==int(ArcBank::EightOhEight)?1:3;
    if(auto* live=e.device(arcId))
        if(auto* sweep=live->find("pitchEnv")) arcPitchView=sweep->target.load()!=0;
}

void Studio::applyPresetValues(const std::string& id,const std::map<std::string,float>& values,const std::string& tables) {
    auto* d=e.device(id);
    auto* state=p.findDevice(id);
    if (!d || !state || e.recording() || factoryPresets(state->type).empty()) {
        status="Cannot apply preset now"; return;
    }
    if(state->type=="arc" && !loadArcTables(*d,tables)) {status="Invalid wavetable data";return;}
    checkpoint();
    if(state->type=="arc") state->state=tables;
    for (const auto& [key,value]:values) e.setDeviceParam(id,key,value);
    const int match=matchingPreset(*d);
    const auto name=match<0?"Custom":factoryPresets(d->type)[match].name;
    if (state->type=="arc") {
        state->name="ARC / "+name;
        if (id==arcId) {wavePatchChanged(*this);showArcPatch(match);}
    }
    pages[id]=0;
    status="Loaded "+name+"   /   "+deviceDisplayName(d->type);
}
#include "ui/Session.inc"
#include "ui/TrackGroups.inc"
#include "ui/LinkedEditing.inc"
#include "ui/RollEdges.inc"
#include "ui/FadeDrag.inc"
#include "ui/WorkspaceCommands.inc"
#include "ui/Comping.inc"
bool Studio::openTab(const std::string& path) {
    if(e.recording()){status="Stop recording to load another chart";return false;}
    if(!guitar.load(path,status)) return false;
    e.tabMonitor.stop();e.tabMonitor.isolated.store(false);guitarSoundOpen=false;
    guitarSettings=false;
    if(auto* active=track(row))guitar.follow(*active);
    panel=4;noteFocus=false;automationFocus=false;
    navigate(View::Arrangement);
    status=guitar.title+"   /   Guitar tab";
    return true;
}

namespace {
// The fourth choice sends the same raw DI preset through the part's NAM.
constexpr int withTrackNam=3;
constexpr std::array guitarPatches{"Clean Electric Guitar","Spanish Nylon Guitar",
    "Clean DI Guitar","Clean DI Guitar","Muted Electric Guitar","Nylon Swell"};
const FactoryPreset& tabPreset(int bank,int patch) {
    if(!bank) {
        const auto& library=factoryPresets("sampler");
        for(const auto& preset:library) if(preset.name==guitarPatches.at(patch)) return preset;
        throw std::logic_error("Missing bundled guitar preset");
    }
    return factoryPresets("arc").at(arcBankSlots(bank-1).at(patch));
}
}
int Studio::guitarSoundCount() const {
    return guitarBank?int(arcBankSlots(guitarBank-1).size()):int(guitarPatches.size());
}
std::string Studio::guitarSoundName(int patch) const {
    if(patch<0) patch=guitarPatch;
    if(!guitarBank && patch==withTrackNam) return "DI + Track NAM";
    return tabPreset(guitarBank,patch).name;
}
void Studio::listenTab(){
    const auto strokes=guitar.strokes();
    if(e.recording() || strokes.empty()){
        e.tabMonitor.stop();
        status=e.recording()?"Stop recording to hear the tab":"Choose a part with playable notes";
        return;
    }
    stopLibraryAudition(true);
    std::shared_ptr<Device> amp;
    std::string ampTrack;
    if(!guitarBank && guitarPatch==withTrackNam) {
        const auto& part=guitar.parts[guitar.part];
        const Track* source=nullptr;
        for(const auto& t:p.tracks) if(part.matches(t)){source=&t;break;}
        if(!source && part.generated) source=track(row);
        if(!source) {
            status="Select a guitar part linked to a track with NAM.";
            e.tabMonitor.stop();return;
        }
        amp=e.tabAmp(*source,status);
        if(!amp){e.tabMonitor.stop();return;}
        ampTrack=source->name+"   /   ";
    }
    const auto& preset=tabPreset(guitarBank,guitarPatch);
    auto voice=createDevice(guitarBank?"arc":"sampler");
    for(auto& [key,value]:preset.params) voice->set(key,value);
    setEffectBpm(*voice,p.bpm);
    e.tabMonitor.gain.store(guitarVolume*.01f);
    if(!e.tabMonitor.start(std::move(voice),strokes,e.exportRate(),e.renderBlockSize(),std::move(amp))) {
        e.tabMonitor.stop();status="Could not start tab playback";return;
    }
    if(!e.playing()){
        if(e.playhead()<strokes.front().q || e.playhead()>=strokes.back().end) e.seek(strokes.front().q);
        e.play();
    }
    status="Tab monitor   /   "+ampTrack+guitarSoundName()+"   /   Space to stop";
}
void Studio::guitarSound(int command,int delta) {
    auto& monitor=e.tabMonitor;
    if(command==0){
        if(monitor.active()){monitor.stop();status="Tab monitor off";}
        else listenTab();
        return;
    }
    if(command==1){guitarSettings=false;guitarSoundOpen=!guitarSoundOpen;return;}
    if(command==2){
        if(bool(guitarBank)==bool(delta))return;
        guitarBank=delta?1:0;guitarPatch=0;
        if(guitarBank){
            const auto& slots=arcBankSlots(0);
            for(int n=0;n<int(slots.size());++n)
                if(arcPresets()[slots[n]].name=="Pluck Wire") guitarPatch=n;
        }
    } else if(command==3){
        const int count=int(arcBankNames.size());
        guitarBank=1+(guitarBank-1+count+delta)%count;guitarPatch=0;
    } else if(command==4){
        const int count=guitarSoundCount();
        guitarPatch=(guitarPatch+count+delta%count)%count;
    } else if(command==5){
        guitarVolume=std::clamp(guitarVolume+delta,0,100);
        monitor.gain.store(guitarVolume*.01f);return;
    } else if(command==6){
        monitor.isolated.store(!monitor.isolated.load());return;
    } else return;
    if(monitor.active()) listenTab();
}
void Studio::run(A a, int i, int j, int k) {
    if (a == A::None) return;
    timeSelection.menu=false;headerPopup={};
    if(fileMenu && a!=A::FileMenu && a!=A::ForgetRecent) {fileMenu=false;targets.clear();}
    if(a==A::Record || a==A::MidiFiles || a==A::WaveFiles || a==A::ToggleLibrary || a==A::BrowseInsert ||
       a==A::AgentListen || a==A::AgentApply || a==A::AgentDismiss || a==A::Settings ||
       a==A::Open || a==A::NewProject || a==A::Export || a==A::PluginBrowser)
        stopLibraryAudition(true);
    if(a!=A::RackScroll && a!=A::TrackScroll && a!=A::ScrollLanes && a!=A::LibraryScroll)
        flushControls();
    release();
    status.clear();
    if(a>=A::LayerSelect && a<=A::LayerExtract) {layerCommand(a,i,j,k);return;}
    if(a>=A::MixMidi && a<=A::MixClose) {
        if(e.recording()) {status="Stop recording before analyzing";return;}
        mixCommand(a,i,j);return;
    }
    if(analysis.open) return;
    if(a>=A::NativeTags && a<=A::TagClose) { tagCommand(a,i);return; }
    if(tagOpen) return;
    if(a==A::ToggleOverview) {
        if(!overviewView() || picking || exportOpen || pluginBrowserOpen || midiBindingsOpen || renaming || monitor.open) return;
        showOverview=!showOverview;
        revealTrack=true;
        targets.clear();
        return;
    }
    if(a>=A::Scope && a<=A::ScopeSize) {
        if((picking && !settingsOpen) || exportOpen || pluginBrowserOpen || midiBindingsOpen || renaming || monitor.open) return;
        auto& sc=scope;
        using M=ScopeStrip;
        if(a==A::Scope) {
            sc.visible=!sc.visible;
            if(!sc.visible) {sc.hosts={};sc.clear(e);}
            revealTrack=true;
        } else if(a==A::ScopeSource) {sc.follow=!sc.follow;sc.clear(e);}
        else if(a==A::ScopeTap) {sc.pre=!sc.pre;sc.clear(e);}
        else if(a==A::ScopeHold) {
            sc.frozen=!sc.frozen;
            e.scopeFeed.listen(sc.frozen?0:sc.source);
        } else if(a==A::ScopeReset) sc.clear(e);
        else if(a==A::ScopeSettings) {
            if(!settingsOpen) run(A::Settings);
            sc.settings=i!=0;sc.settings3D=false;
        } else if(a==A::ScopeDefaults) {
            sc.choose(0);sc.values=M::initialValues();sc.splits=M::defaultSplits;sc.camera={};
            sc.pre=sc.follow=false;sc.clear(e);
        } else if(a==A::Scope3D) sc.settings3D=!sc.settings3D;
        else if(a==A::ScopeCamera) {
            if(i==0) sc.camera={};
            else if(i==1 || i==2) sc.camera.dolly(i==1?-1:1);
            else if(i==3 || i==4) sc.camera.drag(i==3?-.1f:.1f,0,false);
            else if(i==5 || i==6) sc.camera.drag(0,i==5?-.1f:.1f,false);
        } else if(a==A::ScopeLayout) sc.choose(i<0?(sc.preset+1)%4:i);
        else if(a==A::ScopeModule) sc.enable(i);
        else if(a==A::ScopeOption && unsigned(i)<M::OptionCount) {
            int count=M::choices[i].values[2]?3:2;
            sc.values[i]=(sc.values[i]+(j<0?count-1:1))%count;
        } else if((a==A::ScopeFloat || a==A::ScopeFull) && unsigned(i)<=M::Tiled) {
            auto& host=sc.hosts[i];
            sc.visible=true;
            if(a==A::ScopeFloat) {if(host.open) host={};else host.open=true;}
            else if(host.full) host.restore();
            else host.expand();
        } else if(a==A::ScopeSwap && sc.enabled(M::Spectrogram)!=sc.enabled(M::Waveform)) {
            for(auto& m:sc.order) if(m==ScopeStrip::Spectrogram || m==ScopeStrip::Waveform)
                m=m==ScopeStrip::Waveform?ScopeStrip::Spectrogram:ScopeStrip::Waveform;
            sc.focus=-1;
        }
        targets.clear();return;
    }
    if(a>=A::MidiFiles && a<=A::MidiStar) {
        if(!e.recording() || a==A::MidiFiles || a==A::WaveFiles || a==A::MidiStar) midiBrowserCommand(a,i);
        else status="Stop recording to scan MIDI folders";
        return;
    }
    if(a>=A::Performance && a<=A::PerfTrack) {
        auto& m=monitor;
        if(a==A::Performance) {
            if(!m.open && (picking || midiBindingsOpen || pluginBrowserOpen || exportOpen || renaming)) return;
            nativeSearchFocus=sound.typing=false;
            m.open=!m.open;
            m.frozen=false;
            m.lastMemory=m.lastSample=0;
            m.history.clear();
            targets.clear();
        } else if(m.open) {
            if(a==A::PerfFreeze) {m.frozen=!m.frozen;m.lastSample=0;}
            if(a==A::PerfReset) {
                e.resetPerformance();
                m.frozen=false;m.lastSample=0;m.history.clear();
            }
            if(a==A::PerfSort) {m.sort=std::clamp(i,0,5);m.first=0;m.order();}
            if(a==A::PerfScroll) m.first=std::clamp(m.first+i,0,m.limit());
            if(a==A::PerfTrack && track(i)) {
                const auto found=std::find_if(m.rows.begin(),m.rows.end(),[&](const auto& r){return r.index==i && r.id==track(i)->id;});
                if(found!=m.rows.end()) {select(i);navigate(View::Device);targets.clear();}
            }
        }
        return;
    }
    if(a>=A::NativeSearch && a<=A::PickerScroll) {
        nativeCommand(a,i);
        if(a==A::NativeFavorite) libraryDirty=true;
        return;
    }
    if(a>=A::PluginBrowser && a<=A::PluginSkip) { pluginCommand(a,i,j,k); return; }
    if (e.recording() && a != A::Key && a != A::Stop && a != A::Record && a != A::Play && a != A::ViewTab &&
        a!=A::OptimizeHeight && a!=A::OptimizeWidth && a!=A::Fit && a!=A::Zoom && a!=A::Scroll && a!=A::FocusClips && a!=A::ZoomBack &&
        a!=A::DeviceMixer && a!=A::Mute && a!=A::Solo && a!=A::ResetStrip && a!=A::MixRack && a!=A::MixScroll && a!=A::SendPage &&
        a!=A::AutoRecord && a!=A::Settings && a!=A::ChooseTheme && a!=A::UiScale && a!=A::Panel && a!=A::GuitarPart && a!=A::GuitarNeck && a!=A::GuitarZoom && a!=A::ToggleLibrary && a!=A::TrackScroll && a!=A::PitchScroll && a!=A::PianoZoom) {
        status = "Stop recording before editing"; return;
    }
    if(a==A::DuplicateTrack) {duplicateTrack(i);return;}
    if(a==A::DeleteTake || a==A::DeleteUnusedTakes) {
        if(a==A::DeleteUnusedTakes || j>=0)deleteTakes(i,a==A::DeleteTake?j:-1);
        return;
    }
    if(a==A::CopyDevice || a==A::PasteDevice || a==A::DuplicateDevice) {deviceCommand(a,i,j);return;}
    if(a==A::HeaderInsert || a==A::HeaderTakes || a==A::HeaderRename || a==A::MidiChannel){
        headerCommand(a,i,j);return;
    }
    if(a>=A::VocalOpen && a<=A::VocalSplit){voiceCommand(a,i);return;}
    if(a>=A::AgentMode && a<=A::AgentDismiss) {soundCommand(a,i);return;}
    auto* t = track(i);
    auto* c = selected();
    auto* current = track(row);
    const bool notes=pianoFocused();
    if (a==A::ToggleAutomation || a==A::Panel || a==A::DockPiano) automationFocus=false;
    if (automationFocus && automationOpen && view==View::Arrangement &&
        (a==A::Delete || a==A::Duplicate || a==A::Split || a==A::SelectAll || a==A::Crossfade)) {
        if (a==A::Delete && automationPoint>=0)
            automationPress(*this,{{},A::AutomationPoint,row,automationPoint,automationParam,{}},0,0,false,true);
        else status=a==A::Delete?"Select an automation point":"Click a clip or note first";
        return;
    }
    if(!notes && (a==A::Split || a==A::Duplicate || a==A::Delete || a==A::Copy || a==A::Cut) && rangeCommand(a))return;
    if(!notes && a==A::SelectAll){timeSelection={};timeDragged=false;}
    switch (a) {
        case A::AutomationListen:setAutomationListen(!automationListen);break;
        case A::MidiLearn: case A::MidiBindings: case A::RemoveBinding: case A::MidiBindingPage: case A::MidiInput:
            midiCommand(a,i);break;
        case A::DriveStage:
            if(t && j>=0 && j<int(t->devices.size())) driveStages[t->devices[j].id]=std::clamp(k,0,3);
            targets.clear();break;
        case A::AutoRecord: case A::HideLane: case A::ScrollLanes: case A::AddStripLane: case A::ShowUsedLanes:
            laneCommand(a,i,j);
            break;
        case A::Settings:
            scope.settings=false;
            audioPanel.open=false;
            settingsOpen=!settingsOpen;
            picking=settingsOpen;
            chainPicking=automationPicking=false;
            presetDevice.clear();
            targets.clear();
            break;
        case A::ChooseTheme:
            if(i>=0 && i<int(themeNames.size())) theme=UiTheme(i);
            break;
        case A::UiScale:
            uiScale=std::clamp(i,75,150);
            revealTrack=true;
            targets.clear();
            break;
        case A::ToggleClipAutomation:
            if (!selected()) {status="Select a clip to edit its envelope";break;}
            clipAutomation=!clipAutomation;
            automationPoint=-1;automationFocus=true;noteFocus=false;revealTrack=true;
            status=clipAutomation?"Clip override   /   Clear to follow the track":"Track automation";
            targets.clear();
            break;
        case A::EnableAutomation: case A::ClearAutomation: {
            if (!automationOpen || (clipAutomation && !selected())) break;
            auto& lanes=clipAutomation?selected()->automation:p.automation;
            const auto id=automationLaneId(*this,row);
            auto lane=std::find_if(lanes.begin(),lanes.end(),[&](const Lane& l){return l.id==id;});
            if(lane!=lanes.end()) {
                checkpoint(); automationPoint=-1; automationFocus=true;
                const bool enable=a==A::EnableAutomation && !lane->enabled;
                if (a==A::ClearAutomation) lanes.erase(lane);
                else lane->enabled=enable;
                e.publishAutomation();targets.clear();
                status=enable?"Envelope active":clipAutomation?"Clip follows track":"Manual value restored";
            }
            break;
        }
        case A::ToggleDraw:
            if(pianoFocused()) {
                midiDraw=!midiDraw;status=midiDraw?"Draw notes   /   B returns to selection":"Double-click to add a note";break;
            }
            if (view!=View::Arrangement) break;
            automationDraw=!automationDraw;
            automationOpen=revealTrack=automationFocus=true;
            noteFocus=false; automationPoint=-1;
            status=automationDraw?"Draw an envelope   /   B to return to points":"Click to add a point   /   Alt+drag to bend";
            break;
        case A::AddLane: case A::BrowseAutomation: {
            automationAdding=a==A::AddLane;
            if(!current || current->devices.empty()) {
                if(automationAdding && current) laneCommand(A::AddStripLane,automationParam==0?1:0,-1);
                else status="Add a device first";
                automationAdding=false;
                break;
            }
            automationSlot=std::clamp(rack,0,int(current->devices.size())-1);
            automationPage=0;
            if (automationParam==2) for (int n=0;n<int(current->devices.size());++n)
                if(current->devices[n].id==automationDevice) {
                    automationSlot=n;
                    if (auto* live=e.device(automationDevice)) if (auto* param=live->find(automationKey))
                        automationPage=int(param-live->params.data()+3)/16;
                }
            picking=automationPicking=true;chainPicking=false;presetDevice.clear();targets.clear();
            break;
        }
        case A::AutomationPage:
            if(automationPicking && !current->devices.empty()) {
                const int count=int(current->devices.size());
                if(j==1) {automationSlot=(automationSlot+count+i)%count;automationPage=0;}
                else if(auto* live=e.device(current->devices[automationSlot].id))
                    automationPage=std::clamp(automationPage+i,0,int(live->params.size()+2)/16);
                targets.clear();
            }
            break;
        case A::SelectAutomation: chooseAutomation(i,j,k);break;
        case A::GroupTracks: case A::UngroupTracks: case A::FoldGroup:
            if(view==View::Arrangement) groupCommand(a,i);
            break;
        case A::LinkTracks: case A::UnlinkTracks: linkTracks(a==A::UnlinkTracks);break;
        case A::PunchIn: case A::PunchOut: {
            checkpoint();
            bool& enabled=a==A::PunchIn?p.punchIn:p.punchOut;
            enabled=!enabled;
            if(enabled) p.fixedLoop=true;
            status=p.punchIn && p.punchOut?"Punch in and out   /   R records once inside the ruler range":
                p.punchIn?"Punch in   /   Capture starts at the left marker":
                p.punchOut?"Punch out   /   Capture stops at the right marker":"Punch off";
            targets.clear();break;
        }
        case A::ToggleTakes: case A::TakePage: case A::TakeUse: case A::TakeStore:
            takeCommand(a,i,j);break;
        case A::ToggleAutomation:
            if(view==View::Arrangement) {
                automationOpen=!automationOpen;
                if(!automationOpen && automationListen)setAutomationListen(false);
                revealTrack=true;
                noteFocus=false;
                targets.clear();
            }
            break;
        case A::Crossfade:
            if(t && j>=0 && j<int(t->clips.size())) {
                const auto& peer=t->clips[j].linkOut.peer;
                if(!peer.empty()) for(int k=0;k<int(t->clips.size());++k) {
                    if(t->clips[k].id!=peer) continue;
                    select(i,j);
                    clipSelection.emplace(i,k);
                    noteFocus=false;
                    status="Linked clips selected   /   X-fade to remove";
                    break;
                }
            } else applyCrossfade();
            break;
        case A::ResetMeters:
            if (t && j>=0 && j<int(t->devices.size())) {
                auto* d=e.device(t->devices[j].id);
                if (d && k>=0) d=d->internalFx(k);
                if (d) { d->inputMeter.reset(); d->outputMeter.reset(); }
            }
            break;
        case A::Arc: arcCommand(*this,i,j,k); break;
        case A::Key:
            if (t && j>=0 && j<int(t->devices.size())) {
                if (auto* synth=e.device(t->devices[j].id)) {
                    drag={{},a,i,j,k,"Audition"};
                    arcKey=k;
                    screenKeyHeld=e.recording() && t->type==TrackType::Midi && t->arm;
                    if(screenKeyHeld) e.pushScreenKey(k,true);
                    else synth->previewNote(k);
                }
            }
            break;
        case A::ViewTab: navigate(View(i)); break;
        case A::FileMenu:
            fileMenu=!fileMenu;
            nativeSearchFocus=pluginSearchFocus=false;targets.clear();break;
        case A::OpenRecent:
            if(unsigned(i)<recents.size()) {
                stopLibraryAudition(true);
                requestedProject=recents[i];request=A::OpenRecent;
            }
            break;
        case A::ForgetRecent:
            if(unsigned(i)<recents.size()) {
                recents.erase(recents.begin()+i);saveRecents();targets.clear();
            }
            break;
        case A::SplitOutputs: splitOutputs(i,j);break;
        case A::Export:
            exportOpen=true;
            nativeSearchFocus=pluginSearchFocus=midiLearn=false;
            exportOptions.audition=exportOptions.loopRange=false;
            targets.clear();
            break;
        case A::ExportMix: case A::ExportRange: case A::ExportTail:
        case A::ExportConfirm: case A::ExportCancel:
            if(!exportOpen) break;
            if(a==A::ExportMix) exportOptions.audition=i==1;
            if(a==A::ExportRange) exportOptions.loopRange=i==1;
            if(a==A::ExportTail) exportOptions.tailSeconds=std::clamp(i,0,30000)/1000.;
            if(a==A::ExportCancel) exportOpen=false;
            if(a==A::ExportConfirm && exportReady()) {
                exportOpen=false;
                request=A::Export;
            }
            targets.clear();
            break;
        case A::AudioList: case A::AudioChoose: case A::AudioCursor: {
            auto& st=audioPanel;
            if(!st.open || !settingsOpen)break;
            if(a==A::AudioList) {
                st.menu=i>0 && i<=AudioPanel::PairOut?i:0;
                st.cursor=0;
                auto options=st.options();
                for(int k=0;k<int(options.size());++k)if(options[k].id==st.choice())st.cursor=k;
            }else if(st.menu) {
                auto options=st.options();
                if(options.empty()){st.menu=0;break;}
                const int end=int(options.size())-1;
                if(a==A::AudioCursor)st.cursor=std::clamp(st.cursor+i,0,end);
                else{
                    int pos=i<0?st.cursor:i;
                    if(pos<0||pos>end) {st.menu=0;break;}
                    auto& d=st.draft;
                    auto id=options[pos].id;
                    if(st.menu==AudioPanel::Output)d.outputId=id;
                    if(st.menu==AudioPanel::Input)d.inputId=id;
                    if(st.menu==AudioPanel::Driver && d.device!=id){
                        d.device=id;d.asioInput=d.asioOutput=0;
                    }
                    if(st.menu==AudioPanel::PairIn)d.asioInput=pos-1;
                    if(st.menu==AudioPanel::PairOut)d.asioOutput=pos;
                    st.autoDraft=false;st.menu=0;st.message.clear();st.error=false;
                }
            }
            targets.clear();break;
        }
        case A::AudioSetup:
            audioPanel.menu=0;
            if(i==1 && !settingsOpen) {
                settingsOpen=picking=true;
                chainPicking=automationPicking=nativeSearchFocus=false;
                presetDevice.clear();
            }
            if(!settingsOpen) break;
            audioPanel.open=!audioPanel.open;
            audioPanel.refresh=audioPanel.open;
            audioPanel.draft=audioPanel.active;
            audioPanel.autoDraft=audioPanel.automatic;
            audioPanel.message.clear();
            audioPanel.error=false;
            targets.clear();
            break;
        case A::AudioDetect: case A::AudioBackend: case A::AudioDriverStep: case A::AudioPairIn: case A::AudioPairOut:
        case A::AudioAlign: case A::AudioMonitorFast: case A::AudioControl:
        case A::AudioOutputStep: case A::AudioInputStep: case A::AudioRate: case A::AudioBuffer:
        case A::AudioRefresh: case A::AudioDefaults: case A::AudioApply: {
            auto& state=audioPanel;
            if(!state.open || state.apply) break;
            state.message.clear();state.error=false;
            auto& choice=state.draft;
            if(a==A::AudioDetect) {
                choice=detectInterface(state.devices);
                state.autoDraft=true;
                state.message=choice.backend=="asio"?"Automatic   /   Try the detected ASIO driver":
                    choice.inputId.empty()?"Automatic   /   Follow system audio":"Automatic   /   USB input and output";
            } else if(a!=A::AudioRefresh && a!=A::AudioApply && a!=A::AudioControl) state.autoDraft=false;
            auto& drivers=state.devices.drivers;
            if(a==A::AudioBackend) {
                if(i==1 && state.devices.asioAvailable && choice.backend!="asio") {
                    choice.backend="asio";
                    if(state.active.backend=="asio") {
                        choice.device=state.active.device;
                        choice.asioInput=state.active.asioInput;
                        choice.asioOutput=state.active.asioOutput;
                        choice.alignTakes=state.active.alignTakes;
                        choice.fastMonitor=state.active.fastMonitor;
                    } else {
                        choice.device=drivers.empty()?"":drivers.front().id;
                        choice.frames=128;
                    }
                } else if(i==0) {
                    choice.backend="wasapi";
                    choice.device.clear();
                    choice.asioInput=choice.asioOutput=0;
                    choice.alignTakes=choice.fastMonitor=true;
                }
            }
            if(choice.backend=="asio") {
                if(a==A::AudioDriverStep && !drivers.empty()) {
                    choice.device=AudioDevices::step(drivers,choice.device,i);
                    if(choice.device.empty()) choice.device=drivers.front().id;
                    choice.asioInput=choice.asioOutput=0;
                }
                if(a==A::AudioAlign) choice.alignTakes=!choice.alignTakes;
                if(a==A::AudioMonitorFast) choice.fastMonitor=!choice.fastMonitor;
                const bool current=choice.device==state.active.device && state.asio.frames>0;
                if(a==A::AudioControl && current) state.control=true;
                if(a==A::AudioPairIn || a==A::AudioPairOut) {
                    const bool in=a==A::AudioPairIn;
                    const int channels=current?(in?state.asio.inputs:state.asio.outputs):2;
                    const int count=(std::clamp(channels,1,128)+1)/2+int(in);
                    auto& pair=in?choice.asioInput:choice.asioOutput;
                    pair=(pair+int(in)+count+(i<0?-1:1))%count-int(in);
                }
                if(a==A::AudioApply && std::none_of(drivers.begin(),drivers.end(),
                   [&](const auto& d){return d.id==choice.device;})) {
                    state.message="Select an installed ASIO driver first";
                    state.error=true;
                    break;
                }
            }
            if(a==A::AudioOutputStep) choice.outputId=AudioDevices::step(state.devices.outputs,choice.outputId,i);
            if(a==A::AudioInputStep) choice.inputId=AudioDevices::step(state.devices.inputs,choice.inputId,i);
            if(a==A::AudioBuffer && std::find(audioBuffers.begin(),audioBuffers.end(),i)!=audioBuffers.end()) choice.frames=i;
            if(a==A::AudioRate && std::find(audioRates.begin(),audioRates.end(),i)!=audioRates.end()) choice.sampleRate=i;
            if(a==A::AudioDefaults) choice=AudioSettings{};
            if(a==A::AudioRefresh) state.refresh=true;
            if(a==A::AudioApply) state.apply=true;
            targets.clear();
            break;
        }
        case A::WriteDraft:
            if(dirty) {draftNow=true;recoveryInfo="Snapshot queued";}
            else recoveryInfo="No unsaved changes";
            break;
        case A::RestoreDraft:
            if(interruptedDraft.empty()) {recoveryInfo="No interrupted session";break;}
            picking=settingsOpen=false;targets.clear();
            request=a;break;
        case A::RetryAudio: retryAudio=true; break;
        case A::SavePatch: case A::LoadPatch:
        case A::NewProject: case A::Open: case A::PreviousSave: case A::SaveAs: case A::PortableCopy: case A::Import:
            request = a; break;
        case A::Save:
            if (folder.empty()) request = A::SaveAs;
            else file(a,folder);
            break;
        case A::Undo: history(false); break;
        case A::Redo: history(true); break;
        case A::Home: e.seek(0); pollLaunches(); left = 0; break;
        case A::Stop: if (!e.playing()) e.seek(0); stop(); break;
        case A::Play: if (e.playing()) stop(); else e.play(); break;
        case A::Record:
            if (e.recording()) { stop(); break; }
            if (!outputAvailable) {status="No audio output. Check your audio device before recording.";break;}
            if (std::none_of(p.tracks.begin(),p.tracks.end(),[](const Track& x){
                return x.arm && (x.type==TrackType::Audio || x.type==TrackType::Midi);
            })) {status="Arm an audio or MIDI track first";break;}
            if(!inputAvailable && std::any_of(p.tracks.begin(),p.tracks.end(),[](const Track& x){
                return x.arm && x.type==TrackType::Audio;
            })) {status="No audio input. Check your device or disarm audio tracks.";break;}
            if(automationListen)setAutomationListen(false);
            e.setRecording(true,countInBars);
            if(!e.recording()) {status=e.takeStatus();break;}
            recordingBase=p;takeEdited=false;
            e.play();
            status=e.waitingForPunch()?"Waiting for punch in   /   Enter cancels":
                p.punchOut?"Recording   /   Auto stop at punch out":"Recording   /   Stop to finish the take";
            if(e.recordingLimitSeconds()<Engine::maxTakeSeconds)
                status+="   /   Audio buffer limit "+std::to_string(e.recordingLimitSeconds())+" s";
            break;
        case A::CountIn:
            countInBars=countInBars==0?1:countInBars==1?2:countInBars==2?4:0;
            status=countInBars?"Record from stop with "+std::to_string(countInBars)+(countInBars==1?" bar":" bars")+" of clicks":"Record immediately";
            targets.clear();break;
        case A::Metro: checkpoint(); p.metronome = !p.metronome; refresh(); break;
        case A::Loop: checkpoint(); p.loop = !p.loop; refresh(); break;
        case A::PunchRange:
            if(view!=View::Arrangement || !timeSelection.active())break;
            checkpoint();
            if(i==1) {
                p.loopStart=timeSelection.first;
                if(p.loopEnd<=p.loopStart)p.loopEnd=timeSelection.end;
                p.punchIn=true;
            } else if(i==2){
                p.loopEnd=timeSelection.end;
                if(p.loopStart>=p.loopEnd)p.loopStart=timeSelection.first;
                p.punchOut=true;
            } else {
                p.loopStart=timeSelection.first;p.loopEnd=timeSelection.end;
                p.punchIn=p.punchOut=true;
            }
            p.fixedLoop=true;refresh(true);status="Punch range set   /   P.In and P.Out toggle each flag";break;
        case A::LoopClip:
            if(view==View::Arrangement && !notes && timeSelection.active()){
                checkpoint();p.loopStart=timeSelection.first;p.loopEnd=timeSelection.end;
                p.fixedLoop=p.loop=true;playAnchor=p.loopStart;e.seek(p.loopStart);refresh(true);status="Loop selection   /   L toggles loop";break;
            }
            if (!c) break;
            checkpoint(); p.loopStart = c->startQ; p.loopEnd = c->startQ + c->lengthQ;
            if(view==View::Arrangement && !notes) for(auto [r,j]:clipSelection) {
                const auto& item=track(r)->clips[j];
                p.loopStart=std::min(p.loopStart,item.startQ);
                p.loopEnd=std::max(p.loopEnd,item.startQ+item.lengthQ);
            }
            p.fixedLoop=true; p.loop = true; playAnchor=p.loopStart;e.seek(p.loopStart); refresh(true); break;
        case A::LoopAll:
            checkpoint(); p.fixedLoop=false; p.loopStart = 0; p.loopEnd = std::max(4.,end()); p.loop = true; refresh(); break;
        case A::OptimizeWidth:
            if(!fitWidth){previousLeft=left;previousSpan=span;fit();}
            else {left=previousLeft;span=previousSpan;}
            fitWidth=!fitWidth;targets.clear();break;
        case A::OptimizeHeight:
            if(!evenHeights){heightReturn=first;first=0;}else first=heightReturn;
            evenHeights=!evenHeights;revealTrack=false;targets.clear();break;
        case A::Fit: case A::FocusClips: case A::ZoomBack: frameTimeline(a); break;
        case A::Zoom: zoom(i > 0 ? .5 : 2, timeline.x+timeline.w*.5f); break;
        case A::Scroll: left = std::max(0.,left + i * span * .25); break;
        case A::Grid: changeArrangeGrid(i==5?5:0); break;
        case A::PianoGrid: pianoGrid=(pianoGrid+1)%6; break;
        case A::Quantize: {
            if(!notes || !c || !c->mediaId.empty()) {status="Focus a MIDI clip first";break;}
            const auto step=pianoStep();
            int moved=0;
            for(int idx=0;idx<int(c->notes.size());++idx) {
                auto& n=c->notes[idx];
                if(!c->visibleLength(n) || (!noteSelection.empty() && !selectedNote(idx))) continue;
                const double last=std::max(0.,std::ceil(c->lengthQ/step-1e-8)-1);
                const auto q=std::min(last,std::round(n.startQ/step))*step;
                if(std::abs(q-n.startQ)<1e-8) continue;
                if(!moved++) checkpoint();
                n.startQ=q;
            }
            if(moved) refresh();
            status=moved?"Quantized "+std::to_string(moved)+" note starts":"Notes already on grid";
            break;
        }
        case A::DrumTrack:
            addTrack(true,{},"Drums",true);
            foldDrums=true; navigate(View::Device);
            status="Click pads to audition   /   6 opens the drum editor";
            break;
        case A::AudioTrack: case A::MidiTrack:
            addTrack(a==A::MidiTrack);
            if (a==A::MidiTrack && i==3) run(A::DockPiano);
            break;
        case A::RemoveTrack:
            if (current->type==TrackType::Audio || current->type==TrackType::Midi ||
                current->type==TrackType::Group || current->type==TrackType::Return) {
                checkpoint();
                for(auto& child:p.tracks) {
                    if(child.output==current->id) child.output=current->output.empty()?"master":current->output;
                    std::erase_if(child.sends,[&](auto& send){return send.target==current->id;});
                }
                auto prefix="track:"+current->id+":";
                std::erase_if(p.automation,[&](const Lane& lane){return lane.id.starts_with(prefix);});
                for (auto& state:current->devices) removeAutomation(*current,state.id);
                std::erase_if(p.midiBindings,[&](const auto& b){return b.id.starts_with("track:"+current->id+":");});
                p.tracks.erase(p.tracks.begin()+row);
                pruneLinks();
                select(std::max(0,row-1),0);
                rack=0;
                refresh(); status="Track removed   /   Ctrl+Z to restore";
            }
            break;
        case A::Track:
            if (t) { select(i,i==row?clip:0); noteFocus=false; }
            break;
        case A::Mute: if (t) {if(!e.recording()) checkpoint();else takeEdited=true; e.setMute(t->id,!t->mute);} break;
        case A::Solo: if (t) {if(e.recording()) takeEdited=true;markEdited(); e.setSolo(t->id,!t->solo);} break;
        case A::DeviceMixer:
            deviceMix=i?DeviceMix::Hide:DeviceMix::Show;
            targets.clear();
            break;
        case A::ResetStrip: if(t) e.resetStripPeak(t->id);break;
        case A::MixRack:
            if(view==View::Perform) performanceMixer=!performanceMixer;
            else mixRack=!mixRack;
            targets.clear();break;
        case A::SendPage: sendPage=std::max(0,sendPage+i);targets.clear();break;
        case A::AudioSource:
        case A::MonitorMode:
            if(t && j>=0 && ((a==A::AudioSource && (t->type==TrackType::Audio || t->type==TrackType::Midi) && j<=int(InputSource::Sum)) ||
                            (a==A::MonitorMode && t->type==TrackType::Audio && t->pluginSource.empty() && j<=2))) {
                if(a==A::AudioSource && int(t->inputSource)!=j) {
                    checkpoint();
                    t->inputSource=InputSource(j);
                    refresh(true);
                    status=t->type==TrackType::Midi || !t->pluginSource.empty()?
                        "Instrument channels changed   /   Other outputs unchanged":
                        "Input changed   /   Previous takes keep their recorded channels";
                } else if(a==A::MonitorMode && int(t->monitoring)!=j) {
                    checkpoint();
                    t->monitoring=Monitoring(j);
                    refresh(true);
                    status=j==0?"Auto   /   Monitor while armed":j==1?
                        "In   /   Always monitor the input":"Off   /   Record without input monitoring";
                }
            }
            break;
#include "ui/RouteActions.inc"
        case A::BrowseOutput:
            if(t && p.canRoute(*t,"master")) {
                routeRow=i;routePage=0;routeSources=false;
                picking=true;
                nativeSearchFocus=settingsOpen=automationPicking=chainPicking=false;
                presetDevice.clear();
                targets.clear();
            }
            break;
        case A::RoutePage:
            if(routeRow>=0) {routePage=std::max(0,routePage+i);targets.clear();}
            break;
        case A::RouteOutput: {
            const auto* destination=track(j);
            if(!t || !destination || !p.canRoute(*t,destination->id)) {
                status="Choose Master or a group outside this channel's signal path";
                break;
            }
            picking=false;routeRow=-1;targets.clear();
            if(t->output==destination->id || (t->output.empty() && destination==&p.master)) break;
            checkpoint();
            t->output=destination->id;
            status=t->name+"   >   "+destination->name;
            refresh(true);
            break;
        }
        case A::NewGroup: {
            // The toolbar creates an empty group. The output picker wraps the
            // clicked channel and preserves its old downstream destination.
            if(i!=-1 && (!t || !p.canRoute(*t,t->output,true))) {
                status="Group nesting limit reached";break;
            }
            checkpoint();
            picking=false;routeRow=-1;
            Track group;
            group.type=TrackType::Group;
            group.id=p.newId("group");
            group.output=t && !t->output.empty()?t->output:"master";
            int serial=0;
            do {group.name="Group "+std::to_string(++serial);}
            while(std::any_of(p.tracks.begin(),p.tracks.end(),[&](auto& other){return other.name==group.name;}));
            if(t) t->output=group.id;
            auto pos=std::find_if(p.tracks.begin(),p.tracks.end(),[](auto& other){return other.type==TrackType::Return;});
            const int index=int(pos-p.tracks.begin());
            p.tracks.insert(pos,std::move(group));
            select(index);
            mixerTop=std::clamp(mixerTop,std::max(0,index-channelsVisible+1),index);
            refresh(true);
            status=track(index)->name+" created   /   Click Out on another channel to route it here";
            break;
        }
        case A::NewReturn: {
            checkpoint();
            Track bus;bus.id=p.newId("return");bus.type=TrackType::Return;bus.output="master";
            int serial=0;
            do {
                bus.name=(serial<26?std::string(1,char('A'+serial)):std::to_string(serial+1))+" Return";
                ++serial;
            } while(std::any_of(p.tracks.begin(),p.tracks.end(),[&](auto& other){return other.name==bus.name;}));
            int at=int(p.tracks.size());
            if(j==1 && t && t->type==TrackType::Return)at=i+1;
            p.tracks.insert(p.tracks.begin()+at,std::move(bus));
            select(at);
            sendPage=int(std::count_if(p.tracks.begin(),p.tracks.begin()+at,
                [](const auto& ch){return ch.type==TrackType::Return;}))/2;
            mixerTop=std::max(0,row-channelsVisible+1);
            refresh(true);
            status="Return created   /   Add a wet effect, then raise a send";
            break;
        }
        case A::Arm:
            if(t && !t->pluginSource.empty()) status="Instrument return   /   Arm the source MIDI track instead";
            else if (t) {checkpoint(); e.setArm(t->id,!t->arm);}
            break;
        case A::Split:
            if (notes) status="Select a timeline clip before splitting";
            else splitAt(snap(e.playhead()));
            break;
        case A::Copy: case A::Cut: case A::Paste:
            clipboardEdit(a,notes);
            break;
        case A::SelectAll: case A::Duplicate: case A::Delete:
            editSelection(a,notes);
            break;
        case A::NewClip:
            if (noteLane(*current)) {
                const bool range=view==View::Arrangement && timeSelection.active() && timeDragged;
                Clip m;m.name=current->name;m.startQ=range?timeSelection.first:snap(e.playhead());
                m.lengthQ=range?timeSelection.end-timeSelection.first:16;
                for(const auto& c:current->clips) {
                    if(!c.mediaId.empty() || c.startQ+c.lengthQ<=m.startQ+1.e-7)continue;
                    m.lengthQ=std::min(m.lengthQ,c.startQ-m.startQ);
                }
                if(m.lengthQ<.001){status="Choose an empty MIDI range";break;}
                checkpoint();m.id=p.newId("clip");
                current->clips.push_back(m);
                select(row,int(current->clips.size())-1);
                if(!p.fixedLoop) p.loopEnd = std::max(p.loopEnd,m.startQ+m.lengthQ);
                refresh();
                if(i==3) run(A::DockPiano);
                else navigate(View::Piano);
            }
            break;
        case A::AddSend:
            if (t && track(j) && track(j)->type==TrackType::Return &&
                std::none_of(t->sends.begin(),t->sends.end(),[&](const auto& send){return send.target==track(j)->id;})) {
                checkpoint();
                t->sends.push_back({track(j)->id,-18.f,false});
                refresh();
            }
            break;
        case A::TapSend:
            if (t && j>=0 && j<int(t->sends.size())) {
                checkpoint();
                const auto& send=t->sends[j];
                e.setSend(t->id,send.target,send.levelDb,!send.pre);
            }
            break;
        case A::DockPiano:
            voice.active=false; e.tabMonitor.stop();panel=3;
            navigate(View::Arrangement);
            centerNotes();
            noteFocus=true;
            break;
        case A::GuitarSound:
            guitarSound(i,j);return;
        case A::GuitarNeck:
            if(i==0){guitarSoundOpen=false;guitarSettings=!guitarSettings;}
            else if(i==1&&!e.recording()){
                if(guitar.changeNeck(j,status) && e.tabMonitor.active())listenTab();
            }
            else if(i==1)status="Stop recording to change tuning";
            else if(i==2)guitarWood=std::clamp(j,0,2);
            else if(i==3)guitarLegend=std::clamp(j,0,2);
            else if(i==4)guitarSpan=std::clamp(j,0,3);
            else if(i==5)guitarRealistic=j==1;
            return;
        case A::GuitarPart:
            if(i>=0&&i<int(guitar.parts.size())){
                if(!e.recording()&&!guitar.parts[i].generated)
                    for(int ti=0;ti<int(p.tracks.size());ti++)
                        if(guitar.parts[i].matches(p.tracks[ti])){if(ti!=row)select(ti);break;}
                if(guitar.part!=i){
                    guitar.part=i;
                    if(e.tabMonitor.active())listenTab();
                }
            }
            return;
        case A::GuitarZoom:
            guitarZoom=std::clamp(guitarZoom+i,0,3);
            return;
        case A::GuitarSection:
            if(i>=0&&i<int(guitar.sections.size())&&!e.recording()){
                const double q=guitar.sections[i].first;
                e.seek(q);left=std::max(0.,q-span*.15);
            }
            return;
        case A::GuitarPhrase: {
            if(i==1 && sound.spec.drums){status="Choose a pitched phrase for guitar";return;}
            if(i!=1&&(!c || !c->mediaId.empty())){status="Select a MIDI clip to map its notes to guitar";return;}
            if(guitar.phrase(i==1?sound.midi.notes:c->notes,i==1?sound.startQ:c->startQ,
                             i==1?sound.midi.lengthQ:c->lengthQ,i==1,status)){
                const auto at=guitar.parts[guitar.part].hits.front().q;
                guitarSettings=guitarSoundOpen=false;
                if(e.tabMonitor.active())listenTab();
                panel=4;noteFocus=automationFocus=false;
                navigate(View::Arrangement);
                if(!e.playing()){e.seek(at);left=std::max(0.,at-span*.15);}
            }
            return;
        }
        case A::Panel:
            if (i<1 || i>4) break;
            if(i==3 && c && !c->mediaId.empty()){voiceCommand(A::VocalOpen);return;}
            voice.active=false;
            panel=panel==i?0:i;
            if(panel!=4) e.tabMonitor.stop();
            noteFocus=panel==3;
            focus=panel==1?Focus::Rack:panel==2?Focus::Track:Focus::Timeline;
            focusDeviceId.clear();
            revealTrack=true;
            if (panel==3) {
                if (noteLane(*current) && (!c || !c->mediaId.empty())) {
                    auto it=std::find_if(current->clips.begin(),current->clips.end(),
                        [](const Clip& candidate){return candidate.mediaId.empty();});
                    if(it!=current->clips.end()) select(row,int(it-current->clips.begin()));
                }
                centerNotes();
            }
            if (panel==2) mixerTop=std::max(0,row-3);
            targets.clear(); break;
        case A::MixScroll: mixerTop=std::max(0,mixerTop+i); break;
        case A::FocusDevice:
            if(t && j>=0 && j<int(t->devices.size())) {
                if(row!=i) select(i);
                const auto& id=t->devices[j].id;
                wideDevice=(wideDevice==id && view==View::Device)?std::string{}:id;
                if(view!=View::Device) navigate(View::Device);
                inspectedDevice=id;
                rack=j;
                targets.clear();
            }
            break;
        case A::RackFocus:
            wideDevice.clear();
            if (t && i!=row) select(i,0);
            inspectedDevice.clear();
            rack=std::max(0,j);
            if (view==View::Mixer) mixRack=true;
            else if (view==View::Arrangement) {e.tabMonitor.stop();panel=1;}
            else navigate(View::Device);
            break;
        case A::ToggleLibrary:
            showLibrary=!showLibrary;
            nativeSearchFocus=false;
            targets.clear(); break;
        case A::BrowseChains:
            chainRow=row;
            chainAppend=chainPicking=picking=true;
            presetDevice.clear(); automationPicking=false; targets.clear();
            break;
        case A::ChainMode: chainAppend=i==1;break;
        case A::ApplyChain: case A::LoadChain: case A::SaveChain:
            if (!chainPicking || !track(chainRow)) break;
            picking=chainPicking=false;targets.clear();
            if (a==A::ApplyChain) {
                if(k>=0 && k<int(factoryChains().size())) applyChain(chainRow,factoryChains()[k]);
            } else if (a==A::SaveChain && currentChain(chainRow).devices.empty()) status="Add a native audio effect first";
            else request=a;
            break;
        case A::BrowsePresets:
            automationPicking=chainPicking=false;
            if (t && j>=0 && j<int(t->devices.size()) && !factoryPresets(t->devices[j].type).empty()) {
                presetDevice=t->devices[j].id;
                if (auto* dev=e.device(presetDevice); dev && dev->type=="arc")
                    rackBank=arcBankFor(matchingPreset(*dev));
                picking=true;
                targets.clear();
            }
            break;
        case A::PresetBank:
            if(picking && !presetDevice.empty() && i>=0 && i<int(arcBankNames.size())) {
                rackBank=i;
                targets.clear();
            }
            break;
        case A::SavePreset: case A::LoadPreset: case A::ApplyPreset: {
            if(a==A::SavePreset && !picking && t && j>=0 && j<int(t->devices.size()) &&
               !t->devices[j].pluginPath.empty()) {
                presetDevice=t->devices[j].id;
                request=a;
                break;
            }
            if (!picking || presetDevice.empty()) break;
            picking=false;
            targets.clear();
            auto* d=e.device(presetDevice);
            if (!d) break;
            if (a!=A::ApplyPreset) request=a;
            else {
                const auto& bank=factoryPresets(d->type);
                if (k>=0 && k<int(bank.size())) {
                    auto params=bank[k].params;
                    // Kit changes must not remap a transcription or a controller.
                    if(d->type=="beatbox") for(int pad=0;pad<8;++pad) params.erase("note"+std::to_string(pad));
                    applyPresetValues(presetDevice,params);
                }
            }
            break;
        }
        case A::BrowseInsert:
            routeRow=-1;
            if(!picking || i<0) {pickerTop=0;nativeCursor=-1;}
            settingsOpen=automationAdding=false;
            automationPicking=chainPicking=false;
            presetDevice.clear();
            if (t && i!=row) select(i,0);
            picking=i>=0;
            insertBefore=t && j>=0 && j<=int(t->devices.size())?j:-1;
            targets.clear();
            break;
        case A::Category:
            category=i; libraryTop=0; nativeQuery.clear();
            nativeFavoritesOnly=false; nativeCursor=-1; nativeSearchFocus=false;
            break;
        case A::Insert: {
            nativeSearchFocus=false;
            auto list = nativeDeviceTypes();
            const auto* preset=libraryPreset(i);
            if(preset) i=preset->device;
            if (!current || i < 0 || i >= int(list.size())) break;
            if(!acceptsNative(current->type,list[i])) {status=instrumentWarning;break;}
            picking=false;
            checkpoint();
            DeviceState d;
            d.id = p.newId("device"); d.type = list[i]; d.name = deviceDisplayName(d.type);
            if (preset) {
                d.params=factoryPresets(d.type).at(preset->patch).params;
                if (d.type=="arc") d.name="ARC / "+preset->item.name;
            }
            else if (d.type=="arc") d.params=arcPresets()[0].params;
            wideDevice.clear();
            const int slot=std::exchange(insertBefore,-1);
            if(slot>=0 && slot<=int(current->devices.size())) {
                current->devices.insert(current->devices.begin()+slot,d);
                if(slot<rack || slot>=rack+rackSlots) rack=slot;
            } else if (d.type=="arpeggiator" || d.type=="chord" || d.type=="velocity") {
                current->devices.insert(current->devices.begin(),d);
                rack = 0;
            } else {
                current->devices.push_back(d);
                rack = std::max(0,int(current->devices.size())-1);
            }
            status = d.name + (preset && d.type!="arc"?"   /   "+preset->item.name:"") + " added to " + current->name;
            refresh(true);
            if (view==View::Arrangement && panel==0) panel=1;
            break;
        }
        case A::Bypass: case A::RemoveDevice: case A::ShiftDevice: case A::EditDevice: case A::Page:
            if (t && j>=0 && j<int(t->devices.size())) {
                auto& d = t->devices[j];
                if(a!=A::RemoveDevice && !e.inactiveReason(d.id).empty()) {status=e.inactiveReason(d.id);break;}
                if (a == A::EditDevice) {
                    if (i!=row) select(i,0);
                    rack=j;
                    if(wideDevice!=d.id) wideDevice.clear();
                    inspectedDevice=d.id;
                    if (isLayerRack(d.type)) {
                        if(view!=View::Device) navigate(View::Device);
                        wideDevice=d.id;
                        targets.clear();
                    } else if (d.type=="arc") {
                        if (arcId!=d.id) {
                            closeEditor(); arcId=d.id;
                            if(auto* live=e.device(arcId)) showArcPatch(matchingPreset(*live));
                        }
                        focusEditor=true;
                    } else if(d.type=="vst3" || d.type=="vst2") {
                        pluginEditorRequest=d.id;
                    } else if(d.type=="beatbox") navigate(View::Device);
                    else if(view==View::Mixer) mixRack=true;
                    else if(view==View::Arrangement && panel==1) revealTrack=true;
                    else navigate(View::Device);
                    focus=Focus::Rack;focusDeviceId=d.id;
                    break;
                }
                if (a == A::Page) {pages[d.id] = std::max(0,pages[d.id]+k); break;}
                if(a==A::ShiftDevice && (k==0 || j+k<0 || j+k>=int(t->devices.size()))) break;
                checkpoint();
                if (a == A::Bypass) e.setBypass(d.id,!d.bypass);
                else {
                    if (a == A::RemoveDevice) {removeAutomation(*t,d.id);t->devices.erase(t->devices.begin()+j);}
                    else {
                        auto src=t->devices.begin()+j;
                        if(k>0) std::rotate(src,src+1,src+k+1);
                        else std::rotate(src+k,src,src+1);
                        if(row==i && rackSlots>0) rack=std::clamp(rack,std::max(0,j+k-rackSlots+1),j+k);
                        status=t->devices[j+k].name+" moved to slot "+std::to_string(j+k+1);
                    }
                    refresh(true);
                }
            }
            break;
        case A::RackScroll: wideDevice.clear();inspectedDevice.clear();rack = std::max(0,rack+i); break;
        case A::LibraryScroll: libraryTop = std::clamp(libraryTop+i,0,libraryCount); break;
        case A::TrackScroll:
            if (view==View::Mixer || view==View::Session)
                mixerTop = std::max(0,mixerTop+i);
            else first = std::max(0,first+i);
            break;
        case A::DrumFold: foldDrums=!foldDrums;centerNotes();targets.clear();break;
        case A::PitchScroll: if(drumRows) break;centerPitch=-1; high = std::clamp(high+i,pianoRows-1,127); break;
        case A::PianoZoom: zoomPiano(i,keys.x+keys.w*.5f); break;
        case A::NoteLength: noteLength = noteLength >= 4 ? .25 : noteLength*2; break;
        case A::Scene: case A::Slot: case A::CaptureSlot: case A::CaptureScene: case A::ClearSlot:
        case A::LaunchGrid: case A::CancelLaunch:
        case A::SlotToArrange: case A::SceneToArrange: case A::ScenePage: sessionCommand(a,i,j); break;
        case A::Back: e.returnToArrangement(); scene=queuedScene=-1; slots.clear(); queuedSlots.clear(); navigate(View::Arrangement); break;
        default: break;
    }
}

Target Studio::hit(float x,float y) const {
    for (auto it=targets.rbegin(); it!=targets.rend(); ++it)
        if (it->box.contains(x,y)) return *it;
    return {};
}
void Studio::press(float x,float y,bool twice,bool right,bool copy,bool shift) {
    sound.typing=false;
    release();
    mx = x; my = y;
    auto h = hit(x,y);
    const auto a=h.action;
    if(a==A::OptimizeHeight && twice){resetHeights();return;}
    if(a==A::TrackHeight && !right){
        if(twice)resizeLane(h,0,true);
        else {base=h.plot.h;drag=h;startX=x;startY=y;}
        return;
    }
    fadeFocus=A::None;
    if(!picking && !fileMenu && !monitor.open && !analysis.open && !exportOpen && !tagOpen && !pluginBrowserOpen) {
        if(a==A::EditDevice || a==A::FocusDevice || a==A::Bypass) {
            focus=Focus::Rack;noteFocus=automationFocus=false;
            auto* t=track(h.row);
            focusDeviceId=t && unsigned(h.index)<t->devices.size()?t->devices[h.index].id:"";
        } else if(a==A::Slot || a==A::CaptureSlot || a==A::ClearSlot || a==A::SlotToArrange) {
            slotRow=h.row;slotScene=h.index;focus=Focus::Slot;
        } else if(a==A::Track || a==A::HeaderInput || a==A::HeaderOutput ||
                  (view==View::Arrangement && headers.contains(x,y) && right)) {
            focus=Focus::Track;noteFocus=automationFocus=false;
        } else if(a==A::Seek || a==A::MoveClip || a==A::Trim || a==A::Lane || a==A::FadeIn || a==A::FadeOut ||
                  (view==View::Arrangement && timeline.contains(x,y))) {
            focus=Focus::Timeline;noteFocus=automationFocus=false;
        } else if(a==A::Fader || a==A::Parameter || a==A::Volume || a==A::Pan || a==A::Send ||
                  a==A::GainTrim || a==A::Arm || a==A::Mute || a==A::Solo || a==A::TakeSwipe || a==A::TakeTrim ||
                  a==A::VocalNoteDrag || a==A::VocalBlendDrag) {
            focus=Focus::Control;noteFocus=false;
        } else if(library.contains(x,y) && showLibrary){focus=Focus::Library;noteFocus=false;}
    }
    if(headerPress(h,x,y,right))return;
    if(timeSelection.menu){
        timeSelection.menu=false;
        if(!right && (a==A::LoopClip || a==A::PunchRange))run(a,h.row);
        targets.clear();return;
    }
    const bool inTimeline=view==View::Arrangement && timeline.contains(x,y) && !picking && !fileMenu &&
                          !monitor.open && !analysis.open && !exportOpen && !pluginBrowserOpen &&
                          !tagOpen && !midiBindingsOpen && !e.recording();
    if(!right && copy && altDown && (inTimeline || a==A::Seek) && !e.recording()){
        drag=h;drag.action=A::Seek;drag.sub=-1;startX=x;startY=y;base=float(first);
        rulerLeft=left;rulerSpan=span;rulerMode=RulerMode::Pan;
        swipeStart=swipeEnd=0;return;
    }
    if(inTimeline && (a==A::Lane || a==A::MoveClip || a==A::Trim || a==A::None)) {
        const int lane=h.row>=0?h.row:std::max(0,row);
        const double q=left+(x-timeline.x)*span/std::max(1.f,timeline.w);
        const bool inside=timeSelection.active() && q>=timeSelection.first && q<=timeSelection.end;
        if(right && (inside || a==A::Lane || a==A::None)){
            if(!inside)timeSelection=gridRange(x,x,lane);
            if(timeSelection.active()){
                timeSelection.menu=true;timeSelection.x=x;timeSelection.y=y;targets.clear();
                return;
            }
        }
        if(!right && !twice && !copy && !shift &&
           (a==A::None || (a==A::MoveClip && y>=h.box.y+.70f*h.box.h))) {
            h.action=A::Lane;h.row=lane;
            startX=x;startY=y;drag=h;preview={};timeSelection={};
            return;
        }
        if(!right)timeSelection={};
    }
    if(a==A::Seek && twice && !right && !e.recording()) {
        frameTimeline(timeSelection.active() || !clipSelection.empty()?A::FocusClips:A::Fit);
        return;
    }
    if(a==A::Seek && !right && (!e.recording() || h.sub==1)){
        drag=h;drag.plot.x=x;startX=x;startY=y;swipeFree=shift || altDown;
        rulerMode=RulerMode::Waiting;rulerLeft=left;rulerSpan=span;base=float(first);
        updateSwipe();return;
    }
    if(a==A::Track || a==A::Overview)timeSelection={};
    if(a==A::PunchFlag && !e.recording()){
        drag=h;startX=x;punchFree=altDown||shift;
        punchOrigin=h.row==0?p.loopStart:p.loopEnd;swipeStart=p.loopStart;swipeEnd=p.loopEnd;
        return;
    }
    if(fileMenu) {
        if(a==A::None || right) run(A::FileMenu);
        else run(a,h.row,h.index,h.sub);
        return;
    }
    if(wt) wt->typing=false;
    if(a==A::WaveEdit) {wavePress(*this,h,right,shift);return;}
    if(monitor.open || a==A::Performance) {
        if(a>=A::Performance && a<=A::PerfTrack) run(a,h.row);
        return;
    }
    if(analysis.open) {
        if(a==A::MidiFileDrag && !right && !e.recording() && !analysis.job) {
            // The preview uses channel 10 for drums, 1 for bass and 2 for melody.
            for(auto& part:analysis.parts()) if(part.channel==(h.index==0?9:h.index-1)) {
                midiTransfer={};midiTransfer.origin=view;midiTransfer.name=part.name;
                midiTransfer.file.lengthQ=analysis.result.lengthQ;
                midiTransfer.file.parts.push_back(std::move(part));
                drag=h;startX=x;startY=y;return;
            }
            return;
        }
        if(a==A::MixMinVelocity) {
            if(right) run(a,h.row,0);
            else {drag=h;move(x,y);}
        } else if(a>=A::MixSource && a<=A::MixClose) run(a,h.row,a==A::MixKey?(right?-1:1)*(shift?12:1):h.index);
        return;
    }
    if(exportOpen) {
        if(a>=A::ExportMix && a<=A::ExportCancel) run(a,h.row);
        return;
    }
    if(a>=A::NativeTags && a<=A::TagClose) {run(a,h.row);return;}
    if(tagOpen) return;
    if(a==A::PreviewLevel) {
        drag=h;
        if(twice) {audition.level=75;drag={};}
        else audition.level=std::clamp(int(std::round(100*(x-h.box.x)/h.box.w)),0,100);
        if(audition.playing) e.setPreviewGain(audition.level*.01f);
        return;
    }
    if(a>=A::NativeSearch && a<=A::PickerScroll) {run(a,h.row);return;}
    if(a!=A::LibraryItem) audition.focused=false;
    if(a==A::VocalGrid || a==A::VocalNoteDrag) {
        auto* c=selected();auto* layer=voiceNotes();
        if(e.recording()||!layer||!c)return;
        if(a==A::VocalGrid){
            double pos=voice.left+(x-voice.grid.x)*voice.span/voice.grid.w;
            e.seek(std::max(0.,c->startQ+(pos-voiceStart())*p.bpm/(60.*voice.media->sampleRate)));
            return;
        }
        if(h.row<0||h.row>=int(layer->notes.size()))return;
        voice.index=h.row;
        const auto& n=layer->notes[h.row];
        if(right) {
            double point=voice.left+(x-voice.grid.x)*voice.span/voice.grid.w;
            voiceCommand(A::VocalSplit,int(1000*(point-n.first)/std::max(1,n.end-n.first)));
            return;
        }
        if(twice){voiceCommand(A::VocalCenter);return;}
        voice.fine=shift;voice.preview=base=n.cents;startY=y;drag=h;
        return;
    }
    if(a==A::GuitarSeek){
        if(e.recording() || guitar.parts.empty()) return;
        auto q=std::max(0.,e.playhead()+(x-guitarCursor)/guitarPixels);
        auto& hits=guitar.parts[guitar.part].hits;
        auto it=std::lower_bound(hits.begin(),hits.end(),q,[](const auto& note,double pos){return note.q<pos;});
        if(it!=hits.begin()&&(it==hits.end()||q-(it-1)->q<it->q-q))--it;
        if(it!=hits.end()&&std::abs(it->q-q)*guitarPixels<=12)q=it->q;
        e.seek(q);return;
    }
    if(a==A::Overview) {
        nativeSearchFocus=false;
        if(twice) {run(A::Fit);return;}
        overviewDrag={left,span,overviewRange(),false,shift};
        startX=x;startY=y;drag=h;
        return;
    }
    if(a>=A::Scope && a<=A::ScopeSize) {
        nativeSearchFocus=false;
        if(a==A::ScopeSize && twice) {scope.height=ScopeStrip::defaultHeight;return;}
        if(a==A::ScopeOrbit) {
            if(twice) {scope.focus=-1;run(A::ScopeFull,ScopeStrip::Waterfall);return;}
            if(right) {scope.camera={};return;}
            drag=h;drag.sub=shift;startX=x;startY=y;return;
        }
        if(a==A::ScopeDivider && unsigned(h.row+1)<scope.widths.size() && h.row>=0) {
            if(twice) {scope.resizePair(h.row,(scope.widths[h.row]+scope.widths[h.row+1])*.5f);return;}
            drag=h;startX=x;base=scope.widths[h.row];return;
        }
        if(a==A::ScopePane && unsigned(h.row)<scope.order.size()) {
            if(right) {run(A::ScopeSettings,1);return;}
            if(twice) {
                scope.focus=-1;
                run(A::ScopeFull,scope.order[h.row]);return;
            }
        }
        if(a==A::ScopePane || a==A::ScopeSize) {
            drag=h;startX=x;startY=y;base=h.box.y+h.box.h;return;
        }
        if(a==A::ScopeReset && twice) scope.choose(0);
        run(a,h.row,right?-1:1);return;
    }
    if(a>=A::MidiFiles && a<=A::MidiStar) {run(a,h.row);return;}
    if(a==A::AgentMidiDrag || a==A::MidiFileDrag) {
        if(right || e.recording()) {status="Stop recording before dragging a file";return;}
        nativeSearchFocus=false;
        midiTransfer={};midiTransfer.origin=view;
        if(a==A::MidiFileDrag) {
            if(h.row<0 || h.row>=int(activeFiles().files.size())) return;
            auto& item=activeFiles().files[h.row];
            if(twice) {
                if(!audition.automatic) return;
                if(waveFilesOpen) importWavePath(item.path,-1,-1);
                else importMidiPath(item.path,-1,-1);
                return;
            }
            midiTransfer.wave=waveFilesOpen;
            midiTransfer.path=item.path;midiTransfer.name=item.name;
        } else midiTransfer.name=sound.midi.name;
        drag=h;startX=x;startY=y;status="Drag to Arrange   /   Esc cancels";return;
    }
    if(a==A::LibraryItem && !right) {
        const int id=h.row;
        if(libraryFilter==3 && bank.listingPlugins() && id>=1000 && id<bankBase) {
            openPluginBank(id-1000);return;
        }
        if(twice && audition.automatic && canAudition(id)) {
            nativeSearchFocus=false;
            insertLibraryItem(id,row,insertBefore);
            return;
        }
        if(id>=1000 && id<bankBase) {
            if(id-1000>=int(plugins->entries.size())) return;
            const auto& item=plugins->entries[id-1000];
            if(item.blocked) return;
            dragPluginPath=item.path;
            dragDeviceName=item.name;
        } else dragDeviceName=browserItem(id).name;
        drag=h;
        drag.action=A::RackDrag;
        libraryDrag=true;
        movingDevice=deviceCopy=false;
        startX=x;startY=y;
        if(!canAudition(id) || !audition.automatic) nativeSearchFocus=false;
        status.clear();
        return;
    }
    nativeSearchFocus=false;
    if(a>=A::PluginBrowser && a<=A::PluginSkip) {
        run(a,h.row,h.index,right?-1:1);
        return;
    }
    if(pluginBrowserOpen) return;
    if(midiLearn) {
        const auto id=controlId(h);
        if(!id.empty()) {learnControl(id,right);return;}
    }
    if(!gestures.empty()) flushControls();
    if(a==A::BrowseOutput && copy && track(h.row)) {
        const auto& output=track(h.row)->output;
        int dest=int(p.tracks.size());
        for(int i=0;i<int(p.tracks.size());++i)
            if(track(i)->type==TrackType::Group && track(i)->id==output) { dest=i;break; }
        select(dest);
        if(dest<int(p.tracks.size()))
            mixerTop=std::clamp(mixerTop,std::max(0,dest-channelsVisible+1),dest);
        status="Selected output   /   "+track(dest)->name;
        targets.clear();
        return;
    }
    if (a==A::EditDevice && !right && ((h.sub==0 && h.row==row) || h.sub==1)) {
        drag=h;
        drag.action=A::RackDrag;
        movingDevice=false;
        deviceCopy=copy;
        startX=x; startY=y;
        status.clear();
        return;
    }
    if (a==A::ScaleSlider) {
        if(twice) {run(A::UiScale,100);return;}
        drag=h;
        move(x,y);
        return;
    }
    if(a==A::ChannelScrollbar) {
        if(right) return;
        drag=h;
        const float offset=x-h.plot.x;
        base=offset>=0 && offset<h.plot.w?offset:h.plot.w*.5f;
        move(x,y);
        return;
    }
    if(a==A::VocalBlendDrag) {
        const auto* layer=voiceNotes();
        if(e.recording()||!layer||h.row<1||h.row>=int(layer->notes.size()))return;
        voice.index=h.row;
        const auto& n=layer->notes[h.row];
        if(twice||right){voiceCommit(n.cents,n.steady,0);return;}
        startX=x;drag=h;base=n.blendMs;
        voice.blendPreview=base>0?base:80.f;
        return;
    }
    if(a==A::MixResize) {
        if(twice) mixHeight=0;
        else {base=dock.h;startY=y;drag=h;}
        return;
    }
    if (a!=A::Delete && a!=A::Play && a!=A::Stop) automationFocus=false;
    auto* t = track(h.row);
    if(a==A::Track && view==View::Arrangement && headers.contains(x,y) &&
       t && t->type!=TrackType::Master && t->type!=TrackType::Return && !e.recording()) {
        selectHeader(h.row,copy,shift);return;
    }
    if(a==A::TakeTrim) {
        if(!right && !e.recording() && t && h.index>=0 && h.index<int(t->takes.size())){
            drag=h;startX=x;startY=y;changed=false;edgeFree=shift || altDown;
            original=t->takes[h.index];
        }
        return;
    }
    if(a==A::TakeSwipe || a==A::TakeListen) {
        if(!right) beginTakeGesture(h,shift || altDown);
        return;
    }
    if(a==A::TrackOffset) {
        if(right || !t || (t->type!=TrackType::Audio && t->type!=TrackType::Midi)) return;
        if(e.recording()) { status="Stop recording to adjust playback timing"; return; }
        status.clear();
        drag=h;
        startY=y;
        fineFader=shift;
        offsetPreviewMs=twice?0.:t->boundedOffsetMs();
        if(twice) release();
        return;
    }
    if (a==A::PanelResize || a==A::BrowserResize || a==A::HeaderResize || a==A::VelocityResize) {
        if (twice) {
            if (a==A::PanelResize) panelHeights[panel]=0;
            if (a==A::BrowserResize) browserWidth=210;
            if (a==A::HeaderResize) headerWidth=0;
            if (a==A::VelocityResize) velocityHeight=0;
            revealTrack=true;
        } else {
            base=a==A::PanelResize?dock.h:a==A::BrowserResize?library.w:
                a==A::HeaderResize?headers.w:a==A::VelocityResize?velocityVisible:currentRowHeight;
            startX=x; startY=y; drag=h;
        }
        return;
    }
    if(view==View::Arrangement && panel==3 && !voice.active && !picking) {
        if(dock.contains(x,y)){noteFocus=true;focus=Focus::Timeline;automationFocus=false;}
        else if (a==A::MoveClip || a==A::Trim || a==A::FadeIn || a==A::FadeOut ||
                 a==A::Lane || a==A::Seek || a==A::Split || a==A::Delete || a==A::Duplicate)
            noteFocus=false;
    }
    if (!h.laneId.empty() && a!=A::HideLane) focusAutomationLane(*this,h.laneId);
    const bool stripGesture=a==A::Pan || a==A::Volume || a==A::Fader;
    const bool liveMix=stripGesture || a==A::Send;
    if (e.recording() && !automationArm && !liveMix) {run(a,h.row,h.index,h.sub);return;}
    if (right && t && h.index>=0 && h.index<int(t->devices.size()) &&
        (a==A::Parameter || a==A::GainTrim || a==A::Bypass || a==A::EnvelopeBend || a==A::EnvelopeNode)) {
        auto* live=e.device(t->devices[h.index].id);
        if (live && (a!=A::Parameter || altDown || live->params[h.sub].choices.empty())) {
            chooseAutomation(h.row,h.index,a==A::Bypass?-3:a==A::GainTrim?-1-h.sub:h.sub);
            return;
        }
    }
    if(automationListen && !right && (a==A::Bypass || a==A::Parameter)){
        // Discrete buttons must be pickable without switching a circuit or preset.
        if(a==A::Bypass){listenControl(controlId(h));return;}
        if(t && unsigned(h.index)<t->devices.size()){
            auto* d=e.device(t->devices[h.index].id);
            if(d && unsigned(h.sub)<d->params.size()){
                const auto& param=d->params[h.sub];
                if(!param.choices.empty() || (d->type=="eq" && (param.id.starts_with("on") || param.id=="side")) ||
                    (d->type=="utility" && param.id=="mono")){
                    listenControl(controlId(h));return;
                }
            }
        }
    }
    if (!beginWrite(h)) return;
    if (e.recording() && !writing() && !liveMix) {run(a,h.row,h.index,h.sub);return;}
    if(stripGesture) auditionMixer(h);
    if (a==A::Bypass && writing()) {
        if (h.index>=0 && h.index<int(t->devices.size())) {
            const auto& state=t->devices[h.index];
            if (auto* d=e.device(state.id))
                touchControl("device:"+d->id+":@bypass",d->effectivelyBypassed()?0.f:1.f,state.bypass?1.f:0.f,true);
        }
        return;
    }
    if ((a==A::EnvelopeNode || a==A::EnvelopeBend) && t) {
        auto* d=e.device(t->devices[h.index].id);
        if(!d) return;
        auto& param=d->params[h.sub];
        if(twice) {
            if (!writing()) checkpoint();
            writeParameter(h.row,*d,param,a==A::EnvelopeBend?0.f:param.value);
            return;
        }
        base=writing()?param.effectiveTarget():param.target.load();
        if(auto* sustain=envelopeSustain(*d,param.id)) envelopeBase=writing()?sustain->effectiveTarget():sustain->target.load();
        drag=h;startX=x;startY=y;changed=false;
        return;
    }
    if (a==A::PianoSeek) {
        if(twice) {zoomPiano(0,x);return;}
        if (auto* c=selected()) {
            double q=pianoTime(x);
            playAnchor=c->startQ+std::clamp(noteDelta(q),0.,c->lengthQ);e.seek(playAnchor);
        }
        return;
    }
    if(a==A::AutomationLane || a==A::AutomationPoint || a==A::AutomationParam) {
        noteFocus=false;
        automationPress(*this,h,x,y,twice,right);
        return;
    }
    if (a==A::Lane || a==A::Seek) {
        if(a==A::Lane && !twice && !right && !e.recording()) {
            drag=h; startX=x; startY=y; preview={}; preview.add=shift;
            return;
        }
        const double q = snap(left+(x-timeline.x)/timeline.w*span);
        e.seek(q);
        if (a == A::Lane && t) {
            select(h.row);
            if (twice && noteLane(*t)) run(A::NewClip,3);
        }
        return;
    }
    if (a == A::AddNote) {
        if(!selected() || right) return;
        drag=h;startX=x;startY=y;noteMarquee={};noteMarquee.add=shift;noteMarquee.draw=midiDraw||twice;
        return;
    }
    if (a==A::MoveClip || a==A::Trim || a==A::FadeIn || a==A::FadeOut) {
        if (a==A::MoveClip && shift) {
            if(row==h.row && selected() && clip!=h.index) {
                const auto l=std::min(selected()->startQ,t->clips[h.index].startQ);
                const auto r=std::max(selected()->startQ,t->clips[h.index].startQ);
                for(int j=0;j<int(t->clips.size());++j)
                    if(t->clips[j].startQ>=l && t->clips[j].startQ<=r)clipSelection.emplace(row,j);
                expandLinked(clipSelection);
            } else toggleClip(h.row,h.index);
            return;
        }
        if(a==A::MoveClip && copy && !twice){beforeClick=clipSelection;ctrlClipClick=true;}
        if (a==A::MoveClip && !twice && selectedClip(h.row,h.index) && clipSelection.size()>1) {
            row=h.row;clip=h.index;note=-1;noteSelection.clear();
            collapseTo=h.index;
        } else select(h.row,h.index);
        if (!selected()) return;
        if(a==A::FadeIn || a==A::FadeOut) {
            fadeFocus=a;fadeClip=selected()->id;
            if(twice && h.sub==2) {
                original=*selected();drag=h;startY=y-3;previewFade(0);finishFade(true);return;
            }
        }
        if (twice && (a==A::FadeIn || a==A::FadeOut)) {
            if(!(a==A::FadeIn?selected()->linkIn:selected()->linkOut).peer.empty()) {
                status="Trim the linked overlap to resize this crossfade";return;
            }
            checkpoint();
            track(row)->unlinkFade(*selected(),a==A::FadeIn);
            (a==A::FadeIn?selected()->fadeInQ:selected()->fadeOutQ)=0;
            matchEdges(a);
            (a==A::FadeIn?selected()->powerIn:selected()->powerOut)=false;
            refresh();
            return;
        }
        if(twice && a==A::MoveClip && !selected()->mediaId.empty()){openVoice();return;}
        if (twice && noteLane(*t) && selected()->mediaId.empty()) {run(A::DockPiano);return;}
        if(a==A::MoveClip)playAnchor=selected()->startQ;
        original = *selected();
        if(a==A::Trim){edgeFree=shift || altDown;edgeOverlap=copy;}
    } else if (a==A::MoveNote || a==A::ResizeNote || a==A::Velocity) {
        auto* c = selected();
        if (!c || h.index<0 || h.index>=int(c->notes.size()) || !c->visibleLength(c->notes[h.index])) return;
        if(right){noteSelection={h.index};note=h.index;status="Delete removes selected notes";return;}
        if(a==A::MoveNote && (twice || midiDraw) && !copy && !shift) {
            note=h.index;noteSelection={note};run(A::Delete);return;
        }
        if (shift && !right) {
            if(!noteSelection.erase(h.index)) noteSelection.insert(h.index);
            note=noteSelection.empty()?-1:noteSelection.contains(h.index)?h.index:*noteSelection.begin();
            return;
        }
        keyboardVelocity=a==A::MoveNote && altDown && !copy;
        note = h.index; oldNote = c->notes[note];
        if (!selectedNote(note)) noteSelection={note};
        else if (a==A::MoveNote && noteSelection.size()>1 && !right) collapseTo=note;
        if(a==A::Velocity) base=oldNote.velocity;

    } else if (a==A::Tempo) base = float(p.bpm);
    else if (a==A::Pan && t) base=e.stripValue(*t,true);
    else if ((a==A::Volume || a==A::Fader) && t) base=e.stripValue(*t,false);
    else if (a==A::Send && t && h.index>=0 && h.index<int(t->sends.size())) {
        if(right) {
            if(e.recording()) {status="Stop recording before removing a send";return;}
            checkpoint();
            t->sends.erase(t->sends.begin()+h.index);
            refresh(true);
            status="Send removed   /   Ctrl+Z to restore";
            return;
        }
        base=t->sends[h.index].levelDb;
    }
    else if (a==A::GainTrim && t && h.index>=0 && h.index<int(t->devices.size())) {
        auto& state=t->devices[h.index];
        auto& db=h.sub==0?state.inputTrim:state.outputTrim;
        base=db;
        if (writing()) if(auto* live=e.device(state.id))
            base=h.sub==0?live->effectiveInputTrim():live->effectiveOutputTrim();
        if (twice) {
            if (writing()) {touchControl("device:"+state.id+(h.sub==0?":@input":":@output"),0,db,false);return;}
            checkpoint(); db=0;
            if(auto* live=e.device(state.id)) (h.sub==0?live->inputTrim:live->outputTrim).store(0);
            return;
        }
    }
    else if (a==A::Parameter && t && h.index<int(t->devices.size())) {
        auto* d=e.device(t->devices[h.index].id);
        if (!d || h.sub<0 || h.sub>=int(d->params.size())) return;
        auto& param=d->params[h.sub];
        base=writing()?param.effectiveTarget():param.target.load();
        const bool graph=h.plot.w>0 && h.plot.h>0;
        if(graph) {
            if(d->type=="eq") pages[d->id]=h.sub/5;
            const int mode=d->type=="eq"?int(d->params[h.sub-1].effectiveTarget()):0;
            auto& vertical=d->params[h.sub+(mode>=3?2:1)];
            envelopeBase=writing()?vertical.effectiveTarget():vertical.target.load();
        }
        const bool toggle=(d->type=="eq" && (param.id.starts_with("on") || param.id=="side")) ||
            (d->type=="utility" && param.id=="mono");
        if (twice || !param.choices.empty() || toggle) {
            if(!writing()) checkpoint();
            float v=param.value;
            if(toggle && !twice) v=base>=.5f?0.f:1.f;
            if(graph) {
                const int mode=d->type=="eq"?int(d->params[h.sub-1].effectiveTarget()):0;
                auto& vertical=d->params[h.sub+(mode>=3?2:1)];
                writeParameter(h.row,*d,vertical,vertical.value);
            }
            if (!param.choices.empty()) v=float((int(base)+(right?int(param.choices.size())-1:1))%int(param.choices.size()));
            writeParameter(h.row,*d,param,v);
            return;
        }
    } else {run(a,h.row,h.index,h.sub);return;}
    startX=x; startY=y; drag=h; changed=false;
    fineFader=shift;
    faderGrab=a==A::Fader && (view==View::Device || shift || std::abs(y-(h.box.y+h.box.h*(1.f-std::clamp((base+60)/66,0.f,1.f))))<=10);
    copyDrag=copy && (a==A::MoveNote || a==A::MoveClip);
    if(a==A::MoveClip) {preview={};preview.copy=copy;dragLeft=left;}
    if (twice && (a==A::Pan || a==A::Volume || a==A::Fader)) {
        if(e.recording()) takeEdited=true;
        if (!writing() && auditionId.empty() && !e.recording()) checkpoint();
        changeMixer(h.row,a==A::Pan,0);
        drag={};
    } else if ((a==A::Fader && !faderGrab) || a==A::Velocity) move(x,y);
}

int Studio::rackBoundary() const {
    if(!movingDevice || rackSlots<1 || rackArea.w<=0 || !rackArea.contains(mx,my)) return -1;
    const auto& t=row==int(p.tracks.size())?p.master:p.tracks.at(row);
    const int last=std::min(rack+rackSlots+rackTail,int(t.devices.size()));
    for(int slot=rack-rackLead;slot<last;++slot)
        if(mx<(rackEdge(slot)+rackEdge(slot+1))*.5f) return std::max(0,slot);
    return last;
}

void Studio::cancelRackDrag() {
    if(drag.action==A::RackDrag) {
        drag={};
        movingDevice=deviceCopy=libraryDrag=false;
        dragPluginPath.clear();
        dragDeviceName.clear();
    }
}

void Studio::move(float x,float y) {
    mx=x; my=y;
    if(drag.action==A::Overview) {
        auto& d=overviewDrag;
        if(!d.moved && std::abs(x-startX)+std::abs(y-startY)<4) return;
        d.moved=true;
        const double q=std::clamp(double((startX-drag.box.x)/drag.box.w),0.,1.)*d.range;
        const double clamped=std::min(d.span,d.range);
        const bool outside=q<d.left || q>d.left+clamped;
        const double anchor=outside?.5:(q-d.left)/clamped;
        span=std::clamp(clamped*std::exp2((startY-y)/90.),ArrangeGrid::minimumSpan,d.range);
        left=std::clamp(q+(x-startX)*d.range/drag.box.w-anchor*span,0.,d.range-span);
        return;
    }
    if(drag.action==A::WaveEdit) {waveMove(*this,x,y);return;}
    if(drag.action==A::PunchFlag) {
        const double q=std::max(0.,punchOrigin+(x-startX)*span/std::max(1.f,timeline.w));
        const double at=punchFree?q:snap(q);
        const double minimum=std::min(1./64.,arrangeGrid().unit());
        if(drag.row==0)swipeStart=std::clamp(at,0.,std::max(0.,swipeEnd-minimum));
        else swipeEnd=std::max(swipeStart+minimum,at);
        return;
    }
    if(drag.action==A::TakeSwipe || drag.action==A::Seek) {updateSwipe();return;}
    if(drag.action==A::TakeListen) return;
    if(draggingMidi()) {moveMidiDrag();return;}
    if(drag.action==A::ScopePane) return;
    if(drag.action==A::ScopeOrbit) {
        scope.camera.drag((x-startX)/drag.box.w,(y-startY)/drag.box.h,drag.sub==1);
        startX=x;startY=y;return;
    }
    if(drag.action==A::ScopeDivider) {
        scope.resizePair(drag.row,base+(x-startX)/std::max(1.f,drag.plot.w));return;
    }
    if(drag.action==A::ScopeSize) {scope.height=int(std::clamp(base+y-startY,82.f,260.f));return;}
    const auto a=drag.action;
    if (a==A::None) return;
    if(a==A::FadeIn || a==A::FadeOut){previewFade(drag.sub==2?1.f:x-startX);return;}
    if(a==A::PreviewLevel) {
        audition.level=std::clamp(int(std::round(100*(x-drag.box.x)/drag.box.w)),0,100);
        if(audition.playing) e.setPreviewGain(audition.level*.01f);
        return;
    }
    if(a==A::VocalBlendDrag) {
        voice.blendPreview=std::clamp(std::round((base>0?base:80.f)+(x-startX)*2),0.f,500.f);
        return;
    }
    if(a==A::TrackOffset) {
        // Preview locally so a drag only publishes one updated playback graph.
        if(const auto* t=track(drag.row)) {
            const double delta=std::round(startY-y)*(fineFader?.1:1.);
            const double original=t->boundedOffsetMs();
            offsetPreviewMs=delta==0 ? original :
                std::clamp(std::round((original+delta)*10.)/10.,-500.,500.);
        }
        return;
    }
    if(a==A::MixMinVelocity) {
        const float t=std::clamp((x-drag.box.x-5)/(drag.box.w-10),0.f,1.f);
        mixCommand(a,drag.row,int(std::round(127*t)));
        return;
    }
    if(a==A::AddNote) {updateNoteMarquee();return;}
    if (a==A::Lane || a==A::MoveClip) {
        if(preview.active || std::abs(x-startX)+std::abs(y-startY)>=4) {
            preview.active=true;
            previewArrangement();
        }
        return;
    }
    if(a==A::VocalNoteDrag) {
        const float amount=voice.fine?1.f:100.f/std::max(1.f,voice.step);
        voice.preview=std::clamp(std::round(base+(startY-y)*amount),-600.f,600.f);
        return;
    }
    if(a==A::ChannelScrollbar) {
        const int last=std::max(0,int(p.tracks.size())-channelsVisible);
        const float extent=std::max(1.f,drag.box.w-drag.plot.w);
        const float relative=std::clamp((x-drag.box.x-base)/extent,0.f,1.f);
        mixerTop=int(std::round(relative*last));
        return;
    }
    if(a==A::MixResize) {mixHeight=std::clamp(base+startY-y,158.f,mixMax);return;}
    if(a==A::RackDrag) {
        movingDevice |= std::abs(x-startX)>5 || std::abs(y-startY)>5;
        if(libraryDrag && movingDevice && audition.active()) stopLibraryAudition(true);
        if(libraryDrag && movingDevice && picking) {
            picking=false;
            insertBefore=-1;
            targets.clear();
        }
        return;
    }
    if (a==A::ScaleSlider) {
        uiScale=75+5*std::clamp(int(std::round(15*(x-drag.box.x)/drag.box.w)),0,15);
        revealTrack=true;
        return;
    }
    if (a==A::AutomationPoint) {automationMove(*this,x,y);return;}
    if (a==A::Key) {
        const auto h=hit(x,y);
        if (h.action==A::Key && h.sub!=arcKey) run(A::Key,h.row,h.index,h.sub);
        return;
    }
    const float dx=x-startX, dy=startY-y;
    if(a==A::TrackHeight) {
        if(std::abs(dy)>=1 || changed){changed=true;resizeLane(drag,base-dy,false);}
        return;
    }
    if (a==A::PanelResize || a==A::BrowserResize || a==A::HeaderResize || a==A::VelocityResize) {
        if (a==A::VelocityResize) { velocityHeight=std::clamp(base+dy,34.f,maxVelocity); return; }
        if (a==A::PanelResize) panelHeights[panel]=std::clamp(base+dy,minPanel,maxPanel);
        if (a==A::BrowserResize) browserWidth=std::clamp(base+dx,178.f,maxBrowser);
        if (a==A::HeaderResize) headerWidth=std::clamp(base+dx,180.f,maxHeader);
        revealTrack=true;
        return;
    }
    if(!changed && a==A::Fader && faderGrab && std::abs(dy)<.5f) return;
    if(!changed && a==A::Velocity && std::abs(dy)<.5f &&
       std::abs(y-(drag.box.y+(1-base)*drag.box.h))<=3) return;
    if (!changed && a!=A::Fader && a!=A::Velocity && std::abs(dx)+std::abs(dy)<2) return;
    if (!changed) {
        if(((a==A::MoveNote && !keyboardVelocity) || a==A::ResizeNote) &&
           noteDelta(dx/keys.w*pianoSpan)==0 &&
           (a==A::ResizeNote || std::round(dy*pianoRows/keys.h)==0)) return;
        if (!writing() && !e.recording() && auditionId.empty()) checkpoint();
        if(e.recording() && auditionId.empty()) takeEdited=true;
        changed=true;
        if (a==A::MoveNote || a==A::ResizeNote || a==A::Velocity) beginNoteDrag();
    }
    auto* t=track(drag.row);
    auto* c=selected();
    const auto r=drag.box;
    float fraction=std::clamp(1.f-(y-r.y)/r.h,0.f,1.f);
    if (a==A::MoveNote && keyboardVelocity && c) {
        for(const auto& [i,n]:noteOrigins)c->notes[i].velocity=std::clamp(n.velocity+dy/127.f,1.f/127,1.f);
    } else if (a==A::MoveNote) moveNotes(dx,dy);
    else if ((a==A::Trim && c) || a==A::TakeTrim) {
        dragEdge(dx*span/std::max(1.f,timeline.w));
    }
    else if (a==A::Tempo) p.setTempo(std::clamp(std::round(base+dy*.5),30.,300.));
    else if (a==A::Pan && t) changeMixer(drag.row,true,std::clamp(base+(dx+dy)/90,-1.f,1.f));
    else if (a==A::Volume && t) changeMixer(drag.row,false,std::clamp(base+(dx+dy)*.2f,-60.f,6.f));
    else if (a==A::Fader && t) changeMixer(drag.row,false,faderGrab?
        std::clamp(base+dy*(fineFader?6.6f:66.f)/r.h,-60.f,6.f):66*fraction-60);
    else if (a==A::Send && t) {
        const auto& send=t->sends[drag.index];
        e.setSend(t->id,send.target,std::clamp(base+(dx+dy)*(fineFader?.05f:.5f),-60.f,6.f),send.pre);
    } else if (a==A::GainTrim && t) {
        auto& state=t->devices[drag.index];
        float v=std::clamp(base+(dy+.5f*dx)*.1f,-36.f,18.f);
        if (writing()) {
            touchControl("device:"+state.id+(drag.sub==0?":@input":":@output"),v,
                drag.sub==0?state.inputTrim:state.outputTrim,false);
            return;
        }
        (drag.sub==0?state.inputTrim:state.outputTrim)=v;
        if (auto* live=e.device(state.id)) (drag.sub==0?live->inputTrim:live->outputTrim).store(v);
    } else if ((a==A::EnvelopeNode || a==A::EnvelopeBend) && t) {
        moveEnvelope(*this,drag,base,envelopeBase,dx,dy);
    } else if (a==A::Parameter && t) {
        auto& device=t->devices[drag.index];
        auto* live=e.device(device.id);
        auto& param=live->params[drag.sub];
        if(drag.plot.w>0 && drag.plot.h>0 && drag.sub+1<int(live->params.size())) {
            const float scale=fineFader?.1f:1.f;
            const float freq=base*std::pow(1000.f,dx*scale/drag.plot.w);
            writeParameter(drag.row,*live,param,std::clamp(freq,param.minV,param.maxV));
            const int mode=live->type=="eq"?int(live->params[drag.sub-1].effectiveTarget()):99;
            auto& vertical=live->params[drag.sub+(mode>=3 && mode<=6?2:1)];
            const float v=live->type=="eq" && mode<3?
                envelopeBase+36.f*dy*scale/drag.plot.h:envelopeBase*std::exp(4*dy*scale/drag.plot.h);
            writeParameter(drag.row,*live,vertical,std::clamp(v,vertical.minV,vertical.maxV));
            return;
        }
        const float d=(dy+dx*.5f)/(fineFader?1400.f:140.f);
        float v=base+d*(param.maxV-param.minV);
        if (param.minV>0 && param.maxV/param.minV>100)
            v=base*std::pow(param.maxV/param.minV,d);
        if (!param.choices.empty() || (isLayerRack(live->type) && param.steps()>0)) v=std::round(v);
        if (param.id.ends_with("semi") || param.id=="unison" || param.id=="bands" ||
            (live->type=="crusher" && (param.id=="bits" || param.id=="hold"))) v=std::round(v);
        writeParameter(drag.row,*live,param,std::clamp(v,param.minV,param.maxV));
    } else if (c && note>=0 && note<int(c->notes.size())) {
        if(a==A::ResizeNote) {
            const double delta=noteDelta(dx/keys.w*pianoSpan);
            for(const auto& [i,n]:noteOrigins) {
                const auto visible=c->visibleLength(n);
                c->notes[i].lengthQ=delta==0?n.lengthQ:
                    std::min(c->lengthQ-n.startQ,std::max(std::min(visible,pianoSnap&&!altDown?pianoStep():1./64.),visible+delta));
            }
        } else if(a==A::Velocity) {
            for(const auto& [i,n]:noteOrigins)
                c->notes[i].velocity=std::clamp(n.velocity+(fraction-oldNote.velocity),1.f/127,1.f);
        }
    }
}
void Studio::release() {
    if(drag.action==A::TrackHeight){drag={};changed=false;return;}
    if(drag.action==A::FadeIn || drag.action==A::FadeOut){finishFade(true);return;}
    if(drag.action==A::PunchFlag){
        drag={};
        if(!e.recording() && std::abs(mx-startX)>=2 && (swipeStart!=p.loopStart||swipeEnd!=p.loopEnd)){
            checkpoint();p.loopStart=swipeStart;p.loopEnd=swipeEnd;p.fixedLoop=true;
            timeSelection={};refresh(true);status=p.punchIn || p.punchOut?"Punch marker moved":"Loop boundary moved";
        }
        return;
    }
    if(drag.action==A::Overview) {
        if(!overviewDrag.moved && !e.recording()) {
            double q=std::clamp(double((startX-drag.box.x)/drag.box.w),0.,1.)*overviewDrag.range;
            const double bar=4.*std::max(1,p.numerator)/std::max(1,p.denominator);
            if(overviewDrag.snapBar) q=std::round(q/bar)*bar;
            playAnchor=q;e.seek(q);
            if(q<left || q>=left+span)
                left=std::clamp(q-span*.5,0.,std::max(0.,overviewDrag.range-span));
        }
        drag={};
        return;
    }
    if(drag.action==A::VocalNoteDrag) {
        int i=drag.row;drag={};
        auto* layer=voiceNotes();
        if(layer && i>=0 && i<int(layer->notes.size()) && i==voice.index)
            voiceCommit(voice.preview,layer->notes[i].steady);
        return;
    }
    if(drag.action==A::ChannelScrollbar) {drag={};return;}
    if(drag.action==A::WaveEdit) {waveRelease(*this);drag={};return;}
    if(drag.action==A::TakeSwipe || drag.action==A::TakeListen || drag.action==A::Seek) {finishTakeGesture(true);return;}
    if(drag.action==A::ScopeOrbit || drag.action==A::ScopeSize || drag.action==A::ScopeDivider) {drag={};return;}
    if(drag.action==A::VocalBlendDrag) {
        const int k=drag.row;drag={};
        const auto* layer=voiceNotes();
        if(layer && k>0 && k<int(layer->notes.size()) && k==voice.index){
            const auto& n=layer->notes[k];
            voiceCommit(n.cents,n.steady,voice.blendPreview);
            status=voice.blendPreview>0?"Pitch blend   "+std::to_string(int(voice.blendPreview))+" ms":"Natural pitch transition";
        }
        return;
    }
    if(drag.action==A::ScopePane) {
        auto destination=hit(mx,my);
        const int i=drag.row,j=destination.row;
        drag={};
        if(destination.action!=A::ScopePane || unsigned(i)>=scope.order.size() || unsigned(j)>=scope.order.size()) return;
        if(i==j && std::abs(mx-startX)+std::abs(my-startY)<5) scope.focus=scope.focus==i?-1:i;
        else if(i!=j) {std::swap(scope.order[i],scope.order[j]);std::swap(scope.widths[i],scope.widths[j]);}
        targets.clear();return;
    }
    if(draggingMidi()) {finishMidiDrag();return;}
    if(canSaveDraggedMidi()) {
        const int r=drag.row,j=drag.index;
        cancelArrangementDrag();select(r,j);
        request=A::MidiClipSave;
        return;
    }
    endAudition();
    finishWrite();
    const auto a=drag.action;
    if(a==A::TrackOffset) {
        auto* t=track(drag.row);
        drag={};
        if(t && !e.recording() && t->offsetMs!=offsetPreviewMs) {
            checkpoint();
            t->offsetMs=offsetPreviewMs;
            refresh(true);
        }
        return;
    }
    if(a==A::RackDrag) {
        if(libraryDrag) {finishLibraryDrag();return;}
        const auto site=deviceDrop();
        const int src=drag.index;
        const bool click=!movingDevice && drag.box.contains(mx,my);
        const bool duplicate=deviceCopy;
        const int origin=drag.row;
        cancelRackDrag();
        if(click) run(A::EditDevice,origin,src);
        else if(site.row>=0) transferDevice(origin,src,site.row,site.slot,duplicate);
        return;
    }
    if (a==A::AutomationPoint) automationRelease(*this);
    if(a==A::AddNote) {finishNoteMarquee();return;}
    if(a==A::Lane) finishMarquee();
    if(a==A::MoveClip && ctrlClipClick) {
        if(!preview.active) {
            clipSelection=std::move(beforeClick);toggleClip(drag.row,drag.index);collapseTo=-1;
        }
        beforeClick.clear();ctrlClipClick=false;
    }
    if(a==A::MoveClip && preview.active) {
        collapseTo=-1;
        changed=commitClipMove();
    }
    preview={};
    if (!changed && collapseTo>=0) {
        if(a==A::MoveClip) select(row,collapseTo);
        if(a==A::MoveNote) noteSelection={collapseTo};
    }
    collapseTo=-1;
    if (a==A::Key) {
        auto* t=track(drag.row);
        if(screenKeyHeld) e.pushScreenKey(arcKey,false);
        else if (t && drag.index>=0 && drag.index<int(t->devices.size()))
            if (auto* d=e.device(t->devices[drag.index].id)) d->previewNote(-1);
        screenKeyHeld=false;
        arcKey=-1;
    }
    if (changed) {
        if (copyDrag && selected() && a==A::MoveNote && note>=0 &&
            selected()->notes[note].startQ==oldNote.startQ && selected()->notes[note].pitch==oldNote.pitch) {
            // Returning to the origin cancels the copies as one gesture.
            p=std::move(past.back());
            past.pop_back();
            select(row,clip);
            changed=false;
        }
        if (changed && a==A::MoveClip) for (const auto& [r,j]:clipSelection) {
            const auto& moved=track(r)->clips[j];
            if(!p.fixedLoop) p.loopEnd=std::max(p.loopEnd,moved.startQ+moved.lengthQ);
        }
        if (a==A::Trim && selected()) {
            auto& c=*selected();
            // dragEdge has already moved the linked row and each peer from
            // the same checkpoint. Restore unpaired fades before syncing.
            matchEdges(a,true);
            // During a trim the old overlap can be longer than the new clip.
            // Recompute the unpaired edge from its pre-drag value before
            // normalizing it against the actual overlap at release.
            if(!c.linkOut.peer.empty()) c.fadeInQ=original.fadeInQ;
            if(!c.linkIn.peer.empty()) c.fadeOutQ=original.fadeOutQ;
            if (c.mediaId.empty()) {
                if(pianoClip==c.id && pianoLeft==0 && pianoSpan==original.lengthQ) pianoSpan=c.lengthQ;
                centerNotes();
            }
            if(!p.fixedLoop) p.loopEnd=std::max(p.loopEnd,c.startQ+c.lengthQ);
        }
        if (changed && (a==A::MoveClip || a==A::Trim)) syncCrossfades(true);
        if (a==A::Trim || a==A::FadeIn || a==A::FadeOut) {
            std::vector<int> rows;
            for(auto [r,j]:clipSelection)if(rows.empty() || rows.back()!=r)rows.push_back(r);
            e.publishClipEdges(rows);
            targets.clear();
        } else if(a==A::TakeTrim) targets.clear();
        else if (a==A::MoveClip || a==A::MoveNote || a==A::ResizeNote || a==A::Velocity || a==A::Tempo)
            refresh(a!=A::Tempo);
    }
    noteOrigins.clear();
    // Keep the original control and its drag geometry until pointer-up.
    const auto touched=automationListen?controlId(drag):std::string{};
    drag={}; changed=false; copyDrag=false;
    if(!touched.empty())listenControl(touched);
}
void Studio::wheel(float delta,bool ctrl,bool shift) {
    if(settingsOpen && audioPanel.open && audioPanel.menu && delta!=0){run(A::AudioCursor,delta>0?-1:1);return;}
    if(view==View::Arrangement && panel==3 && voice.active && dock.contains(mx,my) && !picking && delta!=0 && drag.action==A::None) {
        if(ctrl)voiceZoom(delta>0?.8:1.25,mx);else voicePan(delta>0?-1:1);
        return;
    }
    if(timeSelection.menu || fileMenu || headerPopup.open()) return;
    if(view==View::Arrangement && !picking && !monitor.open && !analysis.open && !tagOpen &&
       !pluginBrowserOpen && !midiBindingsOpen && !exportOpen && delta!=0 && drag.action==A::None &&
       (timeline.contains(mx,my) || (mx>=timeline.x && mx<=timeline.x+timeline.w && my>=timeline.y-45 && my<timeline.y) ||
           (headers.contains(mx,my) && my>=timeline.y))) {
        if(ctrl){zoom(std::pow(.8,std::clamp(delta,-8.f,8.f)),mx);return;}
        if(altDown) {
            // Scale only the common base. Never feed a visually clamped height back into a lane weight.
            trackHeight=std::clamp((trackHeight>0?trackHeight:std::max(53.f,currentRowHeight))*
                std::pow(1.14f,std::clamp(delta,-5.f,5.f)),12.f,1024.f);
            evenHeights=false;p.arrangeHeight=trackHeight;markEdited();
            revealTrack=false;return;
        }
        if(shift){left=std::max(0.,left-delta*span/8.);return;}
    }
    if(auto over=hit(mx,my);over.action==A::Overview && drag.action==A::None && delta!=0) {
        const double range=overviewRange();
        const double q=range*(mx-over.box.x)/over.box.w;
        const double old=std::min(span,range);
        const double anchor=q<left || q>left+old?.5:(q-left)/old;
        span=std::clamp(old*std::pow(.8,delta),ArrangeGrid::minimumSpan,range);
        left=std::clamp(q-anchor*span,0.,range-span);
        return;
    }
    if(hit(mx,my).action==A::ScopeOrbit) {scope.camera.dolly(delta);return;}
    if(monitor.open) {
        if(delta!=0) run(A::PerfScroll,(delta>0?-1:1)*(shift?monitor.visible:3));
        return;
    }
    if(analysis.open) {
        const auto h=hit(mx,my);
        if(h.action==A::MixMinVelocity && delta!=0 && drag.action==A::None)
            run(h.action,h.row,analysis.minVelocity[h.row]+(delta>0?1:-1)*(shift?10:1));
        return;
    }
    if(tagOpen || exportOpen) return;
    if(view==View::Arrangement && takesOpen && !automationOpen && !picking && !e.recording() &&
       takeArea.contains(mx,my) && drag.action==A::None && !ctrl && !shift && delta!=0) {
        run(A::TakePage,delta>0?-1:1);return;
    }
    if(picking && routeRow>=0 && delta!=0) {run(A::RoutePage,delta>0?-1:1);return;}
    if(draggingMidi()) {
        if(delta!=0 && midiTransfer.active) {
            revealTrack=false;
            if(ctrl) zoom(delta>0?.5:2,mx);
            else if(shift) left=std::max(0.,left+(delta>0?-1:1)*span/8.);
            else first=std::max(0,first+(delta>0?-1:1));
        }
        return;
    }
    if(drag.action==A::MoveClip && delta!=0) {
        revealTrack=false;
        if(shift) left=std::max(0.,left+(delta>0?-1:1)*span/8.);
        else first=std::max(0,first+(delta>0?-1:1));
        preview.active=true;
        return;
    }
    if(drag.action==A::RackDrag && delta!=0 && !rackArea.contains(mx,my)) {
        const int step=delta>0?-1:1;
        if(view==View::Mixer || view==View::Session ||
           (libraryDrag && (view==View::Piano || view==View::Perform || view==View::Assistant)) ||
           (view==View::Arrangement && panel==2 && dock.contains(mx,my)))
            mixerTop=std::clamp(mixerTop+step,0,std::max(0,int(p.tracks.size())-channelsVisible));
        else if(view==View::Device || view==View::Browser || view==View::Arrangement) {
            revealTrack=false;
            first=std::max(0,first+step);
        }
        movingDevice=true;
        return;
    }
    if(drag.action==A::RackDrag && delta!=0 && rackArea.contains(mx,my)) {
        const int last=std::max(0,int(track(row)->devices.size())-rackSlots);
        const int next=std::clamp(rack+(delta>0?-1:1),0,last);
        movingDevice |= next!=rack;
        rack=next;
        return;
    }
    if(pluginBrowserOpen) {
        if(delta!=0) run(A::PluginScroll,delta>0?-3:3);
        return;
    }
    if(picking && !settingsOpen && !automationPicking && !chainPicking && presetDevice.empty() && delta!=0) {
        run(A::PickerScroll,delta>0?-3:3);return;
    }
    if (picking || midiBindingsOpen || drag.action!=A::None || delta==0) return;
    int n=delta>0 ? -1 : 1;
    if ((view==View::Device || view==View::Browser) && !library.contains(mx,my) &&
        (shift || (rackArea.contains(mx,my) && track(row) && int(track(row)->devices.size())>rackSlots)))
        run(A::RackScroll,n);
    else if (library.contains(mx,my)) run(A::LibraryScroll,n*2);
    else if(view==View::Perform && performanceMixer && dock.contains(mx,my)) run(A::MixScroll,n);
    else if(view==View::Perform || (view==View::Session && shift)) run(A::ScenePage,n);
    else if(view==View::Mixer && mixRack && dock.contains(mx,my)) run(A::RackScroll,n);
    else if (view==View::Piano || (view==View::Arrangement && panel==3 && dock.contains(mx,my))) {
        if(ctrl) zoomPiano(-n,mx);
        else if(shift) {
            if(auto* c=selected(); c && keys.w>0) {
                pianoLeft=std::clamp(pianoLeft+n*pianoSpan/4.,0.,std::max(0.,c->lengthQ-pianoSpan));
                status=pianoSpan>=c->lengthQ?"Ctrl + wheel to zoom before panning":"Shift + wheel to pan   /   Fit for whole clip";
            }
        } else run(A::PitchScroll,-n*3);
    }
    else if (view==View::Arrangement && panel==4 && dock.contains(mx,my)) run(A::GuitarZoom,delta>0?1:-1);
    else if (view==View::Arrangement && dock.contains(mx,my)) run(panel==2?A::MixScroll:A::RackScroll,n);
    else if (view==View::Arrangement && ctrl) zoom(n<0?.8:1.25,mx);
    else if (view==View::Arrangement && shift) run(A::Scroll,n);
    else if (view==View::Arrangement && automationArea.contains(mx,my) && int(automationPins.size())>automationVisible) run(A::ScrollLanes,n);
    else run(A::TrackScroll,n);
}
} // namespace ghovlz
