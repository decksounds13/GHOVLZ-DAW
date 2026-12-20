#include "engine/TabMonitor.h"

namespace ghovlz {
struct TabMonitor::Voice {
    struct Edge {double q; uint8_t pitch,velocity;};
    std::vector<Edge> edges;
    std::unique_ptr<Device> device;
    std::shared_ptr<Device> amp;
    double sampleRate=48000;
    AudioBuffer audio;
    MidiBuffer midi;
    size_t next=0;
    double expected=-1;
    int block=0,ramp=0;
    void render(int frames,double q,double spq) {
        auto& events=midi.events;
        events.clear();
        // Seek or loop. Grip releases precede the next stroke, so at most eight
        // pending attacks need chasing, even at the end of a long song.
        if(std::abs(q-expected)*spq>.51) {
            if(expected>=0) device->allNotesOff();
            next=std::lower_bound(edges.begin(),edges.end(),q,
                [](const Edge& edge,double t){return edge.q<t;})-edges.begin();
            while(next && edges[next-1].velocity) --next;
        }
        while(next<edges.size()) {
            auto& edge=edges[next];
            const double offset=(edge.q-q)*spq;
            if(offset>=frames) break;
            midi.add(int(std::max(0.,offset)),edge.velocity?0x90:0x80,edge.pitch,edge.velocity);
            ++next;
        }
        expected=q+frames/spq;
        audio.resize(2,frames);
        device->process(audio,midi);
        if(amp){
            midi.clear();
            amp->processMetered(audio,midi,sampleRate);
        }
    }
};
TabMonitor::TabMonitor()=default;
TabMonitor::~TabMonitor()=default;
bool TabMonitor::start(std::unique_ptr<Device> instrument,const std::vector<TabStroke>& strokes,double rate,int block,
                       std::shared_ptr<Device> preparedAmp){
    if(!instrument || strokes.empty() || !(rate>=8000) || block<1) return false;
    auto v=std::make_unique<Voice>();
    v->block=block;
    v->ramp=std::max(1,int(rate*.003));
    v->device=std::move(instrument);
    v->device->prepare(rate,block);
    v->amp=std::move(preparedAmp);
    v->sampleRate=rate;
    v->audio.resize(2,block);
    for(auto& stroke:strokes) {
        if(stroke.count<1 || stroke.count>8 || !(stroke.q>=0 && stroke.end>stroke.q) ||
           (!v->edges.empty() && stroke.q<v->edges.back().q)) return false;
        const double step=std::min(.005,(stroke.end-stroke.q)*.28/stroke.count);
        for(int i=0;i<stroke.count;i++) {
            if(stroke.pitch[i]>127) return false;
            v->edges.push_back({stroke.q+step*i,stroke.pitch[i],uint8_t(std::clamp(stroke.velocity-2*i,1,127))});
        }
        for(int i=0;i<stroke.count;i++) v->edges.push_back({stroke.end,stroke.pitch[i],0});
    }
    v->midi.events.reserve(v->edges.size());
    auto* published=v.get();
    owned.push_back(std::move(v));
    current.store(published);
    const auto* reader=reading.load();
    std::erase_if(owned,[&](const auto& p){return p.get()!=published && p.get()!=reader;});
    return true;
}
void TabMonitor::mix(float* out,int frames,double q,double spq){
    auto* v=current.load();
    if(!out || frames<1 || !(spq>0)) {dry=1;wet=previousL=previousR=0;fade=0;return;}
    if(!v && !fade && wet==0 && dry==1) return;
    reading.store(v);
    if(v!=current.load() || (v && frames>v->block)) v=nullptr;
    if((v && v->expected<0) || (!v && wet>0)) {
        if(v) fadeLength=v->ramp;
        fade=fadeLength; carryL=previousL; carryR=previousR; wet=0;
    }
    if(v) v->render(frames,q,spq);
    const float target=v?std::clamp(gain.load(),0.f,1.f):0.f;
    const float backing=v && isolated.load()?0.f:1.f;
    const float step=1.f/fadeLength;
    for(int i=0;i<frames;i++) {
        wet+=std::clamp(target-wet,-step,step);
        dry+=std::clamp(backing-dry,-step,step);
        const float tail=fade>0?float(--fade)*step:0.f;
        previousL=carryL*tail+(v?wet*v->audio.ch(0)[i]:0.f);
        previousR=carryR*tail+(v?wet*v->audio.ch(1)[i]:0.f);
        out[i*2]=std::clamp(out[i*2]*dry+previousL,-1.f,1.f);
        out[i*2+1]=std::clamp(out[i*2+1]*dry+previousR,-1.f,1.f);
    }
    reading.store(nullptr);
}
}
