#pragma once
#include "engine/Transcribe.h"
#include "model/MidiFile.h"
#include <future>

namespace ghovlz {
class Engine;
struct MixResult {
    // Internal drum pitches use the Halpern map until preview or commit.
    std::array<std::vector<Note>,3> notes;
    std::shared_ptr<Media> original;
    std::array<std::shared_ptr<Media>,3> stems;
    std::array<std::array<float,288>,3> peaks{};
    double lengthQ=0;
    std::string error;
};
struct MixJob {
    std::atomic<bool> cancel{false};
    std::atomic<float> progress{0};
    std::atomic<int> stage{0};
    std::unique_ptr<Engine> renderer;
    std::future<MixResult> pending;
    ~MixJob();
};
struct MixAnalysis {
    bool open=false,assisted=true;
    int output=0; // 0 MIDI, 1 stems, 2 both
    std::array<bool,3> keepStem{true,true,true};
    bool hasStems() const;
    bool canAdd() const;
    int source=0, sensitivity=1;
    DrumMap map=halpernMap;
    std::array<bool,8> enabled{true,true,true,true,true,true,true,true};
    std::array<int,8> minVelocity{}; // MIDI 1..127, 0 bypasses the filter
    bool keepDrum(const Note& note) const;
    std::array<bool,3> include{true,true,true};
    std::string filePath,fileName,message;
    double bpm=120,startQ=0;
    MixResult result;
    std::shared_ptr<MixJob> job;
    bool any() const;
    bool validMap() const;
    std::vector<MidiPart> parts() const;
};
}
