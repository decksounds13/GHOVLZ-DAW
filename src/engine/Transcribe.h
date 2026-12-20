#pragma once
#include "model/Project.h"
#include <atomic>
#include <array>
#include <span>
#include <string_view>

namespace ghovlz {
// Both passes consume interleaved PCM (one or two channels). Note times are
// quarter notes relative to the first frame, with no rounding to a grid.
struct AnalysisAudio {
    std::span<const float> pcm;
    int channels, rate;
    double bpm;
    float sensitivity=0.5f; // 0 strict .. 1 sensitive
    std::atomic<bool>* cancel=nullptr;
    std::atomic<float>* progress=nullptr; // set from 0 to 1 within this pass
    bool cancelled() const {return cancel && cancel->load(std::memory_order_relaxed);}
    void update(float v) const {if(progress) progress->store(v,std::memory_order_relaxed);}
};
enum class DrumVoice { Kick, Snare, ClosedHat, OpenHat, Rack, Floor, Crash, Ride };
using DrumMap=std::array<int,8>;
inline constexpr DrumMap halpernMap{24,26,47,53,33,37,62,72};
inline constexpr DrumMap massive2Map{36,38,51,53,42,45,58,68};
inline constexpr DrumMap ggdMap{36,37,49,52,42,43,58,73};
inline constexpr DrumMap massiveGmMap{36,38,54,46,50,43,49,51};
inline constexpr DrumMap gmMap{36,38,42,46,48,41,49,51};
inline constexpr std::array<DrumMap,5> drumMaps{halpernMap,massive2Map,gmMap,ggdMap,massiveGmMap};
inline constexpr std::array<std::string_view,8> drumNames{"Kick","Snare","Closed hat","Open hat","Rack tom","Floor tom","Crash","Ride"};
std::vector<Note> analyzeDrums(const AnalysisAudio& audio,const DrumMap& map);
std::vector<Note> analyzeDrumStem(const AnalysisAudio& drums,const AnalysisAudio& original,const DrumMap& map);
struct PitchedParts { std::vector<Note> bass, melody; };
PitchedParts analyzePitches(const AnalysisAudio& audio);
}
