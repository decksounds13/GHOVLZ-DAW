#pragma once

#include <cstdint>

namespace ghovlz {
struct ProcessUsage {
    // Percent of total CPU capacity, unavailable until a second sample.
    double cpuPercent=-1;
    // Resident working set and Windows private commit. Zero means unavailable.
    uint64_t residentBytes=0,privateBytes=0;
};

// UI thread only. Never call from the audio callback.
ProcessUsage processUsage();
} // namespace ghovlz
