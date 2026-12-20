#pragma once

#include "ui/MidiPlan.h"
#include <memory>

namespace ghovlz {

// Give the inserted device its own project ID. Audition uses the same patch.
DeviceState midiPreviewInstrument(bool drums);

// Offline worker only. Render up to 32 s of MIDI plus a 750 ms release tail.
// Invalid, inaudible or unsupported requests return an empty pointer. The
// plan itself is never trimmed or changed, even when the preview is shorter.
std::shared_ptr<const Media> renderMidiPreview(const MidiPlan& plan,const MidiSpec& spec,int sampleRate);

} // namespace ghovlz
