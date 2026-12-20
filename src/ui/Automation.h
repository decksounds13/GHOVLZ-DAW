#pragma once
#include "ui/Studio.h"

namespace ghovlz {
std::string automationLaneId(Studio&, int row);
// Includes the focused lane, with duplicates and unavailable targets omitted.
std::vector<std::string> automationLaneOrder(Studio&, int row);
void focusAutomationLane(Studio&, const std::string& laneId);
void paintAutomationStack(Canvas&, Studio&, int row, Rect label, Rect area, Color tint, int visibleCount);
void paintAutomation(Canvas&, Studio&, int row, Rect label, Rect area, Color tint);
void automationPress(Studio&, const Target&, float x, float y, bool twice, bool right);
void automationMove(Studio&, float x, float y);
void automationRelease(Studio&);
} // namespace ghovlz
