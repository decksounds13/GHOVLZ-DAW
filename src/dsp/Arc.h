#pragma once
#include "core/Types.h"
#include <array>
#include <cmath>
#include <map>
#include <memory>

namespace ghovlz {

enum class ArcBank { Core, Juno, Cinema, Poly, Mono, EightOhEight, Rave, Bass, Club, Pop, Waves };
inline constexpr std::array arcBankNames{"Original", "Juno", "Cinema", "Poly", "Mono", "808s", "Rave", "Bass", "Club", "Pop", "Waves"};
inline constexpr bool modernArcBank(ArcBank bank) { return bank>=ArcBank::EightOhEight; }

struct ArcPreset {
    std::string name;
    std::map<std::string, float> params;
    ArcBank bank = ArcBank::Core;
    std::string character, tags;
};

// The DSP and the editor graph share one stereo delay law, in milliseconds.
inline float arcEnsembleMs(float phase,float depth,int side) {
    const float triangle=1-4*std::abs(phase-.5f);
    return 5.2f+(side?-1.f:1.f)*triangle*depth*3.1f;
}
float arcResonantGain(int mode,float center,float resonance,float hz);
std::unique_ptr<Device> createArc();
std::unique_ptr<Device> createArcChorus();
int arcBankFor(int patch);
const std::vector<int>& arcBankSlots(int bank);
// Controls are append-only so older patches keep their original parameter indexes.
inline bool legacyArcSize(size_t n) { return n==77 || n==83 || n==104 || n==106 || n==110; }
const std::vector<ArcPreset>& arcPresets();
// 0 drive, 1 chorus, 2 delay, 3 reverb. The order index is the persisted parameter.
const std::array<std::array<int, 4>, 24>& arcOrders();

} // namespace ghovlz
