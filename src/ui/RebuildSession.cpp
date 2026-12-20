#include "ui/Studio.h"
#include <algorithm>
#include <cmath>

namespace ghovlz {
void Studio::beginRebuild() {
    auto& m=analysis;
    if(!m.open || m.job || m.output==1 || !m.any() || !m.validMap() || e.recording() ||
       !m.result.original || !(m.result.lengthQ>0)) return;
    if(m.bpm!=p.bpm) {m.message="Tempo changed. Analyze again.";return;}
    if(sound.busy) {m.message="Finish the current Assistant request first.";return;}
    auto seed=std::make_shared<RebuildTake>();
    auto& in=seed->input;
    in.bpm=p.bpm;in.numerator=p.numerator;in.denominator=p.denominator;
    in.lengthQ=m.result.lengthQ;
    // Choose unique spare notes for muted pads, preserving the active map.
    std::array<bool,128> used{};
    for(int pass=0;pass<2;++pass) for(int pad=0;pad<8;++pad) {
        if(m.enabled[pad]!=(pass==0)) continue;
        int key=std::clamp(m.map[pad],0,127);
        while(used[key]) key=(key+1)%128;
        used[key]=true;in.map[pad]=key;
    }
    for(auto& part:m.parts()) in.notes[part.channel==9?0:part.channel+1]=std::move(part.notes);
    seed->recipe.fourFloor=seed->recipe.backbeat=in.numerator==4 && in.denominator==4;
    e.stopPreview();
    sound.resetConversation();
    sound.mode=RebuildMix;
    sound.source=std::move(seed);
    sound.reference=m.result.original;
    sound.sourceName=m.source==2?m.fileName:m.source==1 && selected()?selected()->name:p.name;
    if(sound.sourceName.empty()) sound.sourceName="Mix";
    m.open=false;m.result={};
    navigate(View::Assistant);
    status="Rebuild   /   Review a new arrangement before creating a project";
}

void Studio::applyRebuild() {
    if(sound.mode!=RebuildMix || !sound.take || sound.take->plan.tracks.empty() ||
       sound.busy || e.recording() || !soundCurrent()) return;
    Project next=Project::makeEmpty();
    next.bpm=p.bpm;next.numerator=p.numerator;next.denominator=p.denominator;
    next.name=sound.sourceName+" - Rebuild";
    next.metronome=false;next.loopEnd=sound.take->input.lengthQ;
    auto& source=next.tracks.emplace_back();
    source.id=next.newId("track");source.name="Source - "+sound.sourceName;
    source.type=TrackType::Audio;source.output="master";source.color=0xff9096a8;source.mute=true;
    auto& c=source.clips.emplace_back();
    c.id=next.newId("clip");c.name=source.name;c.color=source.color;c.lengthQ=next.loopEnd;
    c.mediaId=next.newId("media");
    sound.reference->id=c.mediaId;
    next.media.emplace(c.mediaId,sound.reference);
    auto& tracks=sound.take->plan.tracks;
    next.tracks.insert(next.tracks.end(),tracks.begin(),tracks.end());
    reset(std::move(next));markEdited();panel=0;
    select(1,0);fit();revealTrack=true;
    status="Rebuild   /   Original muted   /   Space to play   /   Save As to keep";
}
} // namespace ghovlz
