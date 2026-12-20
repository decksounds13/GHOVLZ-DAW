#pragma once
#include <memory>
#include <stop_token>
#include <vector>

namespace ghovlz {
struct Media;
struct DeviceState;
class Device;

// Audio processors play the same two beats twice. The wet pass includes
// a tail, so the switch is slightly earlier than the clip's midpoint.
bool presetAuditionCompare(int libraryId);
float presetAuditionWetStart(int rate,double bpm);

// Worker only. A library preset ID selects immutable factory settings.
// Returns an isolated monitor clip or null for cancellation or invalid inputs.
std::shared_ptr<const Media> renderPresetAudition(int libraryId, int rate, double bpm,
                                                 std::stop_token cancel = {});

// One saved native preset, or an ordered chain of native audio effects.
bool bankAuditionCompare(const std::vector<DeviceState>& devices);
std::shared_ptr<const Media> renderBankAudition(const std::vector<DeviceState>& devices,
                                               int rate,double bpm,std::stop_token cancel = {});

// The scanner owns this private plug-in instance and restores the program
// before calling. Never prepare or process a live track device here.
std::shared_ptr<const Media> renderDeviceAudition(Device& device,bool instrument,
                                                 int rate,double bpm,std::stop_token cancel = {});
} // namespace ghovlz
