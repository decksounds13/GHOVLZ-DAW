#pragma once

#include "model/Project.h"
#include <string>
#include <vector>

namespace ghovlz {

struct MidiSpec {
    double bpm=120;
    int numerator=4, denominator=4, bars=4;
    bool drums=false;
};

// Relative quarter-note times, normalized velocities. Drum notes use gmMap,
// the default eight keys on the native Drum Machine.
struct MidiPlan {
    std::string name;
    double lengthQ=0;
    std::vector<Note> notes;
};

std::string midiRequest(const std::string& prompt,const MidiSpec& spec,const MidiPlan& previous,const std::string& model);
bool parseMidiResponse(const std::string& body,const MidiSpec& spec,MidiPlan& plan,std::string& error);
MidiPlan midiExample(const MidiSpec& spec);
bool validMidiPlan(const MidiPlan& plan,const MidiSpec& spec);

} // namespace ghovlz
