#pragma once

#include "ui/Paint.h"

namespace ghovlz {

// The smoke test draws hidden frames without opening audio or MIDI devices.
int runWindow(Frame& frame, bool smokeTest = false, bool localControl = false);

} // namespace ghovlz
