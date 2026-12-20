#pragma once

#include "model/Project.h"
#include <cstdint>
#include <map>
#include <string>

namespace ghovlz {

// Bytes of project data, including reserved vector capacity. The categories
// are subsets of total. shared is the part of media shared across tracks.
// devices counts saved state and parameters, not a running plug-in's heap.
struct TrackMemory {
    uint64_t total=0, media=0, shared=0, devices=0;
};
struct ProjectMemory {
    TrackMemory total;
    std::map<std::string,TrackMemory> tracks; // Includes the master channel.
};

// UI thread only. Samples, notes, envelope points and plug-in blobs are
// measured by storage size without reading their contents. The project total
// also includes global data and unreferenced audio. This is an estimate of
// owned data, excluding allocator overhead, undo history and engine buffers.
ProjectMemory projectMemory(const Project& p);

} // namespace ghovlz
