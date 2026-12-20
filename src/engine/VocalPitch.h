#pragma once
#include "model/Project.h"
#include <algorithm>
#include <atomic>
namespace ghovlz {
// Time is measured in the original media's frame coordinates. Both clip splits
// and trim edits keep the same reference. Contours are sampled every 10 ms.
VocalLayer detectVocal(const Media&, InputSource,int first,int end,const std::atomic<bool>* cancel=nullptr);
bool renderVocal(const Media&,VocalNote&);
// The incoming transition belongs to the right-hand note.
struct VocalBlend {
    double first=0,end=0;
    float a=0,b=0;
    float at(double frame) const {
        double t=std::clamp((frame-first)/std::max(1.,end-first),0.,1.);
        return a+(b-a)*float(t*t*(3-2*t));
    }
};
VocalBlend vocalBlend(const VocalNote&,const VocalNote&,int rate,float ms);
bool renderVoiceEdits(const Media&,VocalLayer&,int changed=-1);
float vocalPitchAt(const VocalNote&,float unit);
inline const float* vocalFrame(const Clip& c,const Media& m,int frame) noexcept {
    if(c.vocal && !c.vocalBypass) {
        const auto& notes=c.vocal->notes;
        auto it=std::lower_bound(notes.begin(),notes.end(),frame,
             [](const VocalNote& a,int i){return a.end<=i;});
        if(it!=notes.end() && frame>=it->first && it->pcm) {
            const size_t k=size_t(frame-it->first)*m.channels;
            if(k+m.channels<=it->pcm->size()) return it->pcm->data()+k;
        }
    }
    return m.interleaved.data()+size_t(frame)*m.channels;
}
}
