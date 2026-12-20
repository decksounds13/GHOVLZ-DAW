#pragma once
#include "ui/Canvas.h"
#include <array>

namespace ghovlz {
class Device;

// Use the visible knob position, including logarithmic tapers. Hold HSV hue
// at 28 degrees while the orange grows brighter and more saturated.
inline constexpr Color effectKnobFill(float position) {
    const float t=position>0.f ? (position<1.f ? position : 1.f) : 0.f;
    const float value=120.f+135.f*t;
    const float saturation=.34f+.66f*t;
    const float chroma=value*saturation;
    const float low=value-chroma;
    return {uint8_t(value+.5f),uint8_t(low+chroma*(28.f/60.f)+.5f),uint8_t(low+.5f)};
}

// UI-thread curves use parameter targets and, for Analog, modulation snapshots.
void drawDockDisplay(Canvas&,Rect,const Device&,Color,float sampleRate,float bpm);
Rect drawDockEq(Canvas&,Rect,const Device&,Color,float rate,int selected,std::array<Rect,8>& handles);
void drawEffectGraph(Canvas&, Rect, const Device&, Color tint,float rate=48000,float bpm=120,
                     std::array<Rect,8>* handles=nullptr);
void drawDistortionGraph(Canvas&,Rect,const Device&,Color tint,int stage);
void drawDriveGraph(Canvas&, Rect, float driveDb, float mix, float outputDb, Color tint);
} // namespace ghovlz
