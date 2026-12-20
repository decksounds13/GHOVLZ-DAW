#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace ghovlz {
inline constexpr int distortionParameterCount = 3 + 3 * 6;

// Shared by ARC and the insert. Append after their original parameters so
// legacy sessions, automation and MIDI mappings keep the same identities.
template<class Add, class Choice>
void addDistortionControls(const std::string& prefix, Add add, Choice choice) {
    choice(prefix+"routing", "Routing", {"Single","Serial","Parallel","Multiband","Mid/Side"}, 0);
    add(prefix+"lowSplit", "Low split", 40, 800, 180);
    add(prefix+"highSplit", "High split", 1000, 12000, 3200);
    for (int j=1; j<=3; ++j) {
        const auto id=prefix+"s"+std::to_string(j);
        const auto name="S"+std::to_string(j)+" ";
        choice(id+"on", name+"Power", {"Off","On"}, 1);
        choice(id+"shape", name+"Shape", {"Soft","Hard","Tube","Fold","Clip","Sine"}, j==1?2:j==2?0:4);
        add(id+"drive", name+"Drive", 0, 36, j==1?4.f:2.f);
        add(id+"bias", name+"Bias", -1, 1, 0);
        add(id+"cut", name+"Cutoff", 100, 20000, 20000);
        add(id+"level", name+"Level", -24, 12, -3);
    }
}

inline float distortionShape(int shape, float x) noexcept {
    switch (shape) {
        case 1: return std::clamp(x,-1.f,1.f);
        case 2: return x >= 0 ? std::tanh(x) : .65f * std::tanh(x / .65f);
        case 3: return 1.f - std::abs(std::remainder(x - 1.f, 4.f));
        case 4: {
            const float t=std::clamp(x,-1.f,1.f);
            return t * (1.5f - .5f*t*t);
        }
        case 5: return std::sin(x);
        default: return std::tanh(x);
    }
}

// Bias offsets the transfer curve without producing a DC output at silence.
inline float distortionTransfer(int shape, float x, float gain, float bias) noexcept {
    return distortionShape(shape, x*gain+bias) - distortionShape(shape, bias);
}
} // namespace ghovlz
