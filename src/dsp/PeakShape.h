#pragma once
#include <algorithm>
#include <cmath>

namespace ghovlz {
inline float clipSample(float driven,float ceiling,float knee) {
    const float x=std::abs(driven);
    const float span=knee*ceiling;
    if(x<=ceiling-span) return driven;
    if(x>=ceiling+span || span<1.e-7f) return std::copysign(ceiling,driven);
    const float left=ceiling+span-x;
    return std::copysign(ceiling-left*left/(4*span),driven);
}
inline float crushSample(float v,float scale) {
    return std::clamp(std::round(v*scale),-scale,scale-1.f)/scale;
}
}
