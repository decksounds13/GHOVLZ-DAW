#pragma once

#include "model/MidiFile.h"

namespace ghovlz {

struct MidiFileData {
    std::vector<MidiPart> parts;
    double lengthQ=0;
};

// SMF 0/1, PPQ division. One part per nonempty track/channel combination.
// All start at the file origin and share the end of the longest track.
// The destination project supplies tempo. On failure out is unchanged.
bool readMidiFile(const std::string& utf8Path,MidiFileData& out,std::string& error);

} // namespace ghovlz
