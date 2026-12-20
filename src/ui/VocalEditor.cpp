#include "ui/Studio.h"
#include <algorithm>
#include <chrono>
#include <cmath>
namespace ghovlz {
using A=Action;
double Studio::voiceStart() const {
    if(!voice.media || row<0 || row>=int(p.tracks.size()) || clip<0 || clip>=int(p.tracks[row].clips.size()))return 0;
    return p.tracks[row].clips[clip].offsetQ*60./p.bpm*voice.media->sampleRate;
}
double Studio::voiceEnd() const {
    if(!voice.media || row<0 || row>=int(p.tracks.size()) || clip<0 || clip>=int(p.tracks[row].clips.size()))return 1;
    return voiceStart()+p.tracks[row].clips[clip].lengthQ*60./p.bpm*voice.media->sampleRate;
}
void Studio::openVoice(){
    auto* c=selected();
    if(!c||c->mediaId.empty()||e.recording()){status="Select a recorded single-voice clip first";return;}
    auto found=p.media.find(c->mediaId);
    if(found==p.media.end()||!found->second){status="Vocal audio is offline";return;}
    auto audio=found->second;
    const bool same=voice.media==audio && voice.source==c->recordedSource;
    voice.clipId=c->id;
    voice.active=true;panel=3;noteFocus=automationFocus=false;e.tabMonitor.stop();
    targets.clear();voice.index=-1;
    if(!same) {
        if(voice.cancel)voice.cancel->store(true);
        voice.media=audio;voice.source=c->recordedSource;voice.raw.reset();
        voice.cancel=std::make_shared<std::atomic<bool>>(false);
        if(!c->vocal) {
            voice.job=std::async(std::launch::async,[audio,source=c->recordedSource,cancel=voice.cancel](){
                auto r=detectVocal(*audio,source,0,int(audio->interleaved.size()/std::max(audio->channels,1)),cancel.get());
                return std::shared_ptr<const VocalLayer>(std::make_shared<VocalLayer>(std::move(r)));
            });
        }else voice.job={};
    }
    voice.span=std::max(1.,std::min(voiceEnd()-voiceStart(),audio->sampleRate*8.));
    voice.left=voiceStart();
    if(e.playhead()>c->startQ && e.playhead()<c->startQ+c->lengthQ)
        voice.left+=std::max(0.,(e.playhead()-c->startQ)*60./p.bpm*audio->sampleRate-voice.span*.2);
    voicePan(0);
}
const VocalLayer* Studio::voiceNotes(){
    auto* c=selected();
    if(!c || !voice.active || !voice.media || c->id!=voice.clipId || c->recordedSource!=voice.source)return nullptr;
    auto found=p.media.find(c->mediaId);
    if(found==p.media.end() || found->second!=voice.media)return nullptr;
    if(c->vocal)return c->vocal.get();
    if(voice.job.valid() && voice.job.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        try{voice.raw=voice.job.get();}catch(...){status="Could not analyze this recording";}
    }
    return voice.raw.get();
}
void Studio::voicePan(int dir) {
    voice.span=std::clamp(voice.span,1.,std::max(1.,voiceEnd()-voiceStart()));
    voice.left=std::clamp(voice.left+dir*voice.span*.65,voiceStart(),std::max(voiceStart(),voiceEnd()-voice.span));
}
void Studio::voiceZoom(double factor,float anchor) {
    if(!voice.media)return;
    const double pos=std::clamp(double(anchor-voice.grid.x)/std::max(1.f,voice.grid.w),0.,1.);
    const double focus=voice.left+pos*voice.span;
    voice.span=std::min(voiceEnd()-voiceStart(),std::max(voice.media->sampleRate*.28,voice.span*factor));
    voice.left=focus-voice.span*pos;voicePan(0);
}
void Studio::voiceCommit(float cents,float steady,float blend) {
    auto* c=selected();auto* layer=voiceNotes();
    const int k=voice.index;
    if(!c||!layer||k<0||k>=int(layer->notes.size())||e.recording())return;
    const auto& old=layer->notes[k];
    cents=std::clamp(std::round(cents),-600.f,600.f);
    steady=std::clamp(steady,0.f,1.f);
    if(blend<0)blend=old.blendMs;
    if(old.cents==cents && old.steady==steady && old.blendMs==blend)return;
    auto changed=std::make_shared<VocalLayer>(*layer);
    auto& n=changed->notes[k];n.cents=cents;n.steady=steady;n.blendMs=blend;
    if(!renderVoiceEdits(*voice.media,*changed,k)){status="Unable to correct this note";return;}
    checkpoint();c->vocal=changed;c->vocalBypass=false;
    refresh(true);
    status="Pitch   "+std::to_string(int(cents))+" cents";
}
void Studio::voiceCommand(Action a,int i) {
    if(e.recording())return;
    if(a==A::VocalOpen){
        if(panel==3 && voice.active && selected() && voice.clipId==selected()->id && i!=1) {
            panel=0;voice.active=false;targets.clear();
        } else openVoice();
        return;
    }
    auto* c=selected();auto* layer=voiceNotes();
    if(!layer || !c)return;
    if(a==A::VocalFit){voice.left=voiceStart();voice.span=std::max(1.,voiceEnd()-voice.left);return;}
    if(a==A::VocalPan){voicePan(i);return;}
    if(a==A::VocalZoom){voiceZoom(i>0?.6:1.65,voice.grid.x+voice.grid.w*.5f);return;}
    if(a==A::VocalBypass) {
        if(!c->vocal){status="Tune a note to compare";return;}
        checkpoint();c->vocalBypass=!c->vocalBypass;
        refresh(true);return;
    }
    const int k=voice.index;
    if(k<0||k>=int(layer->notes.size())){status="Select a pitch first";return;}
    auto& note=layer->notes[k];
    if(a==A::VocalPitchStep)voiceCommit(note.cents+i,note.steady);
    if(a==A::VocalReset)voiceCommit(0,0);
    if(a==A::VocalCenter)voiceCommit(100*(std::round(note.center+note.cents*.01f)-note.center),note.steady);
    if(a==A::VocalSmooth)voiceCommit(note.cents,note.steady>=.99f?0:note.steady+.25f);
    if(a==A::VocalSplit){
        const int len=int(note.line.size());
        if(len<10){status="Choose a note longer than 100 ms";return;}
        const int cut=std::clamp(int(std::round(i*.001*len)),4,len-4);
        auto updated=std::make_shared<VocalLayer>(*layer);
        VocalNote left=note,right=note;
        left.end=right.first=note.first+int(double(note.end-note.first)*cut/len);
        right.blendMs=0;left.line.resize(cut);right.line.erase(right.line.begin(),right.line.begin()+cut);
        for(auto* n:{&left,&right}) {
            auto mid=n->line;
            std::sort(mid.begin(),mid.end());
            n->center=mid[mid.size()/2];

        }
        updated->notes[k]=std::move(left);updated->notes.insert(updated->notes.begin()+k+1,std::move(right));
        if(!renderVoiceEdits(*voice.media,*updated))return;
        checkpoint();c->vocal=updated;refresh(true);
    }
}
}
