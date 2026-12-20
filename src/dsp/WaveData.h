#pragma once
#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace ghovlz {
using WaveFrame=std::array<float,2048>;
enum class WaveLayer {
    Noise,Drive,Vowel,Resonance,Bandpass,Comb,Tilt,Disperse,
    Fold,Sync,Lowpass,Highpass,Odd,Even,Crush,Shift,
    Invert,Mirror,Reverse,Smooth,Align,Seam,RemoveDC,Normalize
};
struct WaveModifier {
    WaveLayer type=WaveLayer::Drive;
    float start=.5f,end=.5f,mix=1.f;
    int first=0,last=255;
    bool enabled=true;
    bool operator==(const WaveModifier&) const=default;
};
struct WaveTable {
    std::map<int,WaveFrame> keys; // frame index 0..255
    int morph=1; // Hold, Crossfade, Spectral, Phase lock
    // keys is always playable. While editing the source it holds the original
    // keys directly. Otherwise sourceKeys is retained beneath the rendered keys.
    std::vector<WaveModifier> modifiers;
    std::map<int,WaveFrame> sourceKeys;
    bool editSource=false;
};
using WaveSet=std::array<WaveTable,3>;
struct WaveSpectrum {
    std::array<float,1025> amplitude{},phase{}; // unit sine => 1, radians -pi..pi
};
WaveFrame sampleWaveFrame(const WaveTable&,int frame);
WaveFrame sampleWaveSource(const WaveTable&,int frame);
WaveSpectrum waveSpectrum(const WaveFrame&);
WaveFrame waveFromSpectrum(const WaveSpectrum&);
enum class WaveOp {
    Normalize,RemoveDC,Align,Seam,Smooth,Invert,Reverse,Fold,Lowpass,Highpass,Odd,Even,Crush,Shift,Drive,Mirror,Sync
};
void processWaveFrame(WaveFrame&,WaveOp op,float amount=.5f); // amount 0..1
bool waveFormula(const std::string& formula,float t,WaveFrame& result,std::string& error);
WaveFrame basicWave(int shape); // 0 sine 1 triangle 2 saw 3 square 4 noise

std::string encodeWaveTables(const WaveSet&); // empty set => empty string
bool decodeWaveTables(const std::string&,WaveSet&); // empty string allowed
// Staging and direct import share the same mono loader, cycle resampler and pitch detector.
bool waveReadSource(const std::filesystem::path&,std::vector<float>&,int&,std::string&);
WaveFrame waveResample(const float*,int);
WaveTable wavePitchTable(const std::vector<float>&,int);
enum class WaveImport { Table,Pitch,Cycle,Single };
bool importWaveFile(const std::filesystem::path&,WaveImport,int cycleSamples,WaveTable&,std::string& error);
bool exportWaveFile(const std::filesystem::path&,const WaveTable&,int frame,std::string& error); // -1 entire table, else single frame
} // namespace ghovlz
