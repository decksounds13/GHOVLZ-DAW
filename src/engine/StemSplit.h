#pragma once
#include "engine/Transcribe.h"

namespace ghovlz {
// Drums, bass, remaining music. Samples follow the input's channel layout,
// rate and exact timeline. Invalid or cancelled analyses return empty stems.
struct StemSplit {
    std::array<std::vector<float>,3> pcm;
};
StemSplit splitStems(const AnalysisAudio& audio);
}
