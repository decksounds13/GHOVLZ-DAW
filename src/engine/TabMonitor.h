#pragma once
#include "core/Types.h"
#include <array>
#include <memory>

namespace ghovlz {
// One grip at a time. The string order is also the order of the pick stroke.
struct TabStroke {
    double q=0,end=0;
    std::array<uint8_t,8> pitch{};
    int count=0,velocity=90;
};
class TabMonitor {
public:
    TabMonitor();
    ~TabMonitor();
    // Single UI producer. Only the audio consumer mutates the published voice.
    bool start(std::unique_ptr<Device>,const std::vector<TabStroke>&,double rate,int block,
               std::shared_ptr<Device> preparedAmp={});
    void stop(){current.store(nullptr);}
    bool active() const {return current.load()!=nullptr;}
    std::atomic<float> gain{.55f};
    std::atomic<bool> isolated{false};
    void mix(float* stereo,int frames,double quarter,double samplesPerQuarter);
private:
    struct Voice;
    std::vector<std::unique_ptr<Voice>> owned;
    std::atomic<Voice*> current{nullptr},reading{nullptr};
    float previousL=0,previousR=0,carryL=0,carryR=0,wet=0,dry=1;
    int fade=0,fadeLength=128;
};
}
