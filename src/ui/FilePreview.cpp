#include "ui/FilePreview.h"
#include "engine/Engine.h"
#include "io/WavFile.h"
#include "model/MidiRead.h"
#include <algorithm>
#include <cmath>

namespace ghovlz {
std::shared_ptr<const Media> previewFile(const std::string& path,bool wave,int rate,double bpm,
                                         std::stop_token cancel,std::string& error) {
    if(rate<8000 || rate>192000 || !std::isfinite(bpm) || bpm<1 || cancel.stop_requested()) return {};
    constexpr int seconds=12,block=256;
    auto out=std::make_shared<Media>();
    out->sampleRate=rate;out->channels=2;
    if(wave) {
        WavData source;
        int frames=0;
        if(!readWavPrefix(path,source,seconds,frames) || source.interleaved.empty()) {
            error="Cannot preview WAV   /   Check the file and refresh";return {};
        }
        const int count=int(source.interleaved.size()/source.channels);
        const int length=int(std::ceil(double(count)*rate/source.sampleRate));
        out->interleaved.resize(length*2);
        for(int i=0;i<length;++i) {
            if(i%block==0 && cancel.stop_requested()) return {};
            const double pos=double(i)*source.sampleRate/rate;
            const int at=std::min(int(pos),count-1),next=std::min(count-1,at+1);
            for(int ch=0;ch<2;++ch) {
                const int c=std::min(ch,source.channels-1);
                const float a=source.interleaved[at*source.channels+c],b=source.interleaved[next*source.channels+c];
                out->interleaved[i*2+ch]=std::lerp(a,b,float(pos-at));
            }
        }
    } else {
        MidiFileData midi;
        if(!readMidiFile(path,midi,error) || midi.parts.empty() || midi.parts.size()>32 ||
           !(midi.lengthQ>0) || cancel.stop_requested()) return {};
        auto project=std::make_shared<Project>(Project::makeEmpty());
        project->bpm=bpm;project->metronome=project->loop=false;
        const double maxBeat=seconds*bpm/60;
        size_t notes=0;
        for(auto& part:midi.parts) {
            std::erase_if(part.notes,[&](const Note& n){return n.startQ>=maxBeat;});
            if(part.notes.empty()) continue;
            notes+=part.notes.size();
            if(notes>200000 || cancel.stop_requested()) return {};
            auto& track=project->tracks.emplace_back();
            track.id=project->newId("track");track.output="master";track.type=TrackType::Midi;
            track.volumeDb=-6;
            auto device=fileInstrument(part);
            device.id=project->newId("device");track.devices.push_back(std::move(device));
            Clip c;c.id=project->newId("clip");c.lengthQ=midi.lengthQ;c.notes=std::move(part.notes);
            track.clips.push_back(std::move(c));
        }
        if(!notes) {error="No notes in the first 12 seconds";return {};}
        Engine player;
        player.setProject(project);player.prepare(rate,block);player.play();
        const int length=int(std::lround(std::min(double(seconds),midi.lengthQ*60/bpm+.35)*rate));
        out->interleaved.resize(length*2);
        for(int i=0;i<length;i+=block) {
            if(cancel.stop_requested()) return {};
            player.process(out->interleaved.data()+2*i,nullptr,std::min(block,length-i));
        }
    }
    const int count=int(out->interleaved.size()/2);
    const int fade=std::max(1,std::min(rate/100,count/10));
    float peak=0;
    for(auto& sample:out->interleaved) {
        if(!std::isfinite(sample)) sample=0;
        peak=std::max(peak,std::abs(sample));
    }
    if(!peak) {error="Silent preview   /   Check the first 12 seconds";return {};}
    const float gain=std::min(1.f,.8f/peak);
    for(int i=0;i<count;++i) {
        const auto level=gain*std::min(1.f,float(count-1-i)/fade);
        out->interleaved[2*i]*=level;out->interleaved[2*i+1]*=level;
    }
    return out;
}
}
