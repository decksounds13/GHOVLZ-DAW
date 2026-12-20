#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace ghovlz {
// Preserve headroom in the graph. Only the final hardware conversion clips.
// Keep dry capture independent of monitoring. Preserve precise sample tags
// and large finite values, rejecting samples that cannot be squared safely.
inline float capturedFrameValue(float x) noexcept {
    return std::isfinite(x) && std::abs(x)<0x1p64f ? x : 0.f;
}
// Use a much stricter sanity check before metering and processing live input.
inline float inputFrameValue(float x) noexcept {
    return std::isfinite(x) && std::abs(x)<=64.f ? x : 0.f;
}
inline void guardHardwareOutput(float* samples,size_t count) noexcept {
    // Silence the entire callback on an invalid sample or catastrophic runaway.
    // Never convert NaN, infinity or float overflow into a full-scale transient.
    for(size_t i=0;i<count;++i) {
        const float x=samples[i];
        if(!std::isfinite(x) || std::abs(x)>64.f) {
            std::fill_n(samples,count,0.f);
            return;
        }
        samples[i]=std::clamp(x,-1.f,1.f);
    }
}
}
