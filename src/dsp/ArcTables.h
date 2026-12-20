#pragma once
#include "dsp/Arc.h"
#include "dsp/WaveData.h"

namespace ghovlz {
// Keep the original custom slot stable for saved projects and automation.
inline constexpr int arcCustomTable=12;
const std::vector<std::string>& arcTableNames();
const WaveTable& arcFactoryTable(int index);
const ArcPreset& arcWobblePatch();
float arcScanPosition(const Device&,int oscillator);
void primeArcTable(int index); // All factory choices share a single immutable cache.
bool loadArcTables(Device& device,const std::string& encoded);

// The editor is the only writer. The audio thread holds a read reference
// from begin() to end(), with no shared pointer traffic in the callback.
class ArcTablePlayback {
public:
    ArcTablePlayback();
    ~ArcTablePlayback();
    bool replace(const std::string& encoded);
    std::string encoded() const;
    size_t bytes() const;
    void prepare();
    void begin(int first,int second,int third);
    float read(int oscillator,float phase,float increment,float position,int warp,float amount) const;
    void end();
private:
    struct State;
    std::unique_ptr<State> state;
};
} // namespace ghovlz
