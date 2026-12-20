#include "ui/MidiAudition.h"
#include "dsp/Arc.h"
#include "dsp/Devices.h"
#include "engine/Transcribe.h"
#include <algorithm>
#include <cmath>

namespace ghovlz {

DeviceState midiPreviewInstrument(bool drums) {
    DeviceState state;
    if(drums) {
        state.type="beatbox";
        state.name="Drum Machine";
        state.params["kit"]=1; // Stock 909, independent of the transcription map.
        for(size_t i=0;i<gmMap.size();++i)
            state.params["note"+std::to_string(i)]=float(gmMap[i]);
    } else {
        state.type="arc";
        state.name="ARC";
        for(const auto& patch:arcPresets()) if(patch.name=="Glass Keys") {
            state.params=patch.params;
            break;
        }
    }
    return state;
}

std::shared_ptr<const Media> renderMidiPreview(const MidiPlan& plan,const MidiSpec& spec,int sampleRate) {
    if(sampleRate<8000 || sampleRate>192000 || !validMidiPlan(plan,spec)) return {};

    constexpr int block=256;
    const double samplesPerQuarter=60.*sampleRate/spec.bpm;
    // Match Engine's half-open note intervals, including fractional samples
    // and exact callback boundaries. The cap also bounds stereo storage.
    auto frame=[&](double q) {
        return int(std::ceil(std::min(q*samplesPerQuarter,32.*sampleRate)-1e-8));
    };
    const int end=frame(plan.lengthQ);
    const int total=end+sampleRate*3/4, fade=sampleRate/50;
    std::vector<MidiEvent> events;
    events.reserve(2*plan.notes.size());
    for(const auto& note:plan.notes) {
        const int on=frame(note.startQ), off=std::min(end,frame(note.startQ+note.lengthQ));
        if(on>=off) continue;
        const auto key=uint8_t(note.pitch);
        events.push_back({on,0x90,key,uint8_t(note.velocity*127.f)});
        events.push_back({off,0x80,key,0});
    }
    if(events.empty()) return {};
    std::stable_sort(events.begin(),events.end(),[](const MidiEvent& a,const MidiEvent& b) {
        // Release a repeated pitch before sounding it again on the same frame.
        return a.sample==b.sample ? a.isNoteOff() && b.isNoteOn() : a.sample<b.sample;
    });

    const auto state=midiPreviewInstrument(spec.drums);
    auto instrument=createDevice(state.type);
    if(!instrument) return {};
    for(const auto& [id,value]:state.params) instrument->set(id,value);
    instrument->prepare(sampleRate,block);

    auto out=std::make_shared<Media>();
    out->sampleRate=sampleRate;
    out->channels=2;
    out->interleaved.resize(size_t(total)*2);
    AudioBuffer audio(2,block);
    MidiBuffer midi;
    midi.events.reserve(events.size());
    auto next=events.begin();
    bool audible=false;
    for(int base=0;base<total;base+=block) {
        const int count=std::min(block,total-base);
        audio.resize(2,count);
        midi.clear();
        while(next!=events.end() && next->sample<base+count) {
            midi.add(next->sample-base,next->status,next->data1,next->data2);
            ++next;
        }
        instrument->process(audio,midi);
        for(int i=0;i<count;++i) {
            const int pos=base+i;
            // Fixed attenuation preserves velocity differences across takes.
            const float gain=.5f*std::min(1.f,float(total-pos-1)/fade);
            for(int ch=0;ch<2;++ch) {
                const float sample=audio.ch(ch)[i];
                if(!std::isfinite(sample)) return {};
                const float value=gain*std::clamp(sample,-1.f,1.f);
                out->interleaved[2*pos+ch]=value;
                audible|=std::abs(value)>1.e-8f;
            }
        }
    }
    if(!audible) return {};
    return out;
}

} // namespace ghovlz
