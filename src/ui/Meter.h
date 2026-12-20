#pragma once
#include "ui/Canvas.h"

namespace ghovlz {
class Device;
class Studio;

void drawMeterEdges(Canvas&, Studio&, Rect, Device&, int track, int slot, float edgeWidth, int fx=-1);
void drawSpectrum(Canvas&, Rect, const Device&, Color tint);
} // namespace ghovlz
