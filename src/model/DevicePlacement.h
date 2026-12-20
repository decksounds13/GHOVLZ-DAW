#pragma once
#include "model/Project.h"
#include <algorithm>
#include <cctype>
#include <string_view>

namespace ghovlz {
inline constexpr char instrumentWarning[]="Instruments cannot go on audio tracks. Choose a MIDI track.";
inline bool nativeInstrument(std::string_view type) {
    return type=="arc" || type=="wavetable" || type=="sampler" || type=="beatbox" ||
           type=="drumrack" || type=="instrumentrack";
}
inline bool permitsInstruments(TrackType type) {return type!=TrackType::Audio;}
inline bool acceptsNative(TrackType track,std::string_view type) {
    return permitsInstruments(track) || !nativeInstrument(type);
}
// Categories come from the processor class, never the file or preset name.
// Audio effects can have MIDI input (including guitar processors).
inline bool instrumentCategory(std::string category) {
    std::transform(category.begin(),category.end(),category.begin(),
                   [](unsigned char c){return char(std::tolower(c));});
    return category.find("instrument")!=std::string::npos ||
           category.find("synth")!=std::string::npos ||
           category.find("generator")!=std::string::npos;
}
} // namespace ghovlz
