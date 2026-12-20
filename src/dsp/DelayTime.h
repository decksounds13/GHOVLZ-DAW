#pragma once
#include <algorithm>
#include <cmath>

namespace ghovlz {
// Preserve the existing Time automation range. In sync mode the knob selects
// the nearest straight, triplet or dotted value on a 120 BPM reference scale.
struct DelayTime {
    float ms;
    const char* division;
    DelayTime(float knob,bool sync,double bpm) :ms(knob),division("") {
        if(!sync) return;
        constexpr float durations[]={31.25f,62.5f,83.33333f,93.75f,125.f,166.66667f,187.5f,250.f,333.33333f,
            375.f,500.f,666.66667f,750.f,1000.f,1500.f,2000.f};
        constexpr const char* names[]={"1/64","1/32","1/16T","1/32.","1/16","1/8T","1/16.","1/8",
            "1/4T","1/8.","1/4","1/2T","1/4.","1/2","1/2.","1/1"};
        int nearest=0;
        for(int i=1;i<16;++i) if(std::abs(knob-durations[i])<std::abs(knob-durations[nearest])) nearest=i;
        division=names[nearest];
        ms=float(durations[nearest]*120/std::clamp(bpm,30.,400.));
    }
};
}
