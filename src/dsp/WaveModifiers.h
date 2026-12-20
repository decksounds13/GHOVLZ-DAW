#pragma once
#include "dsp/WaveData.h"

namespace ghovlz {
inline constexpr int waveLayerLimit=6;
inline constexpr std::array waveLayerNames{
    "Noise","Drive","Vowel","Resonator","Band pass","Comb","Tilt","Disperse",
    "Fold","Sync","Low pass","High pass","Odd only","Even only","Bit crush","Rotate",
    "Invert","Mirror","Reverse","Smooth","Align","Fix seam","Remove DC","Normalize"
};
static_assert(int(WaveLayer::Normalize)+1==waveLayerNames.size());
bool validWaveModifiers(const WaveTable& table);
// Render on the editor / loader thread. Each call starts with the dry source.
bool renderWaveModifiers(WaveTable& table);
void flattenWaveModifiers(WaveTable& table);
void processWaveModifier(WaveFrame& samples,const WaveModifier& layer,int frame);
WaveModifier newWaveModifier(WaveLayer type);
} // namespace ghovlz
