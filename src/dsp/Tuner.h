#pragma once
#include "core/Types.h"
#include <memory>

namespace ghovlz {
struct TunerReading {
    float hz=0, cents=0, clarity=0;
    int midi=-1;
};
std::unique_ptr<Device> createTuner();
// Single display reader. Pitch detection runs outside the audio callback.
TunerReading readTuner(const Device& device);
}
