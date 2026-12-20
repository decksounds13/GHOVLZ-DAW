#pragma once
#include "dsp/EnvelopeFit.h"
#include "ui/Canvas.h"
#include <algorithm>

namespace ghovlz {
enum class FitAction { Ignore=0,Open=1,Reset=2,Amp=3,Mod=4,Region=5,Graph=6,Band=7,All=8,Close=9 };
struct EnvelopeFitUI {
    EnvelopeSource source;
    EnvelopeFit result;
    std::string name,message;
    int first=0,last=0,band=0,handle=-1;
    bool valid=false,selecting=false;
    std::array<std::array<float,2>,5> handles() const {
        const auto& f=result;
        const float peak=f.onsetMs+f.attackMs,gate=f.onsetMs+f.gateMs;
        return {{{f.onsetMs,0},{peak,1},{std::min(peak+f.decayMs,gate),f.sustain},
            {gate,f.level(gate)},{gate+f.releaseMs,0}}};
    }
};
} // namespace ghovlz
