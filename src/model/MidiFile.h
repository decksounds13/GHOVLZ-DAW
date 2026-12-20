#pragma once

#include "model/Project.h"

namespace ghovlz {

struct MidiPart {
    std::string name;
    int channel = 0; // Zero based. Use 9 for percussion.
    std::vector<Note> notes;
};

// Type 1 SMF, 960 ticks per quarter. All parts share time zero. The caller
// chooses the full filename and confirms replacement of an existing file.
bool writeMidiFile(const std::string& utf8Path, double bpm,
                   const std::vector<MidiPart>& parts, std::string& error,
                   double lengthQ=0, int numerator=0, int denominator=4);

} // namespace ghovlz
