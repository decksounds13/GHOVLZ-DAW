#pragma once
#include <string>

namespace ghovlz {
class Canvas;
class Studio;
enum class Action;

void paintArcWindow(Canvas& canvas, Studio& studio);
void arcCommand(Studio& studio, int command, int argument, int extra);
bool arcFile(Studio& studio, Action action, std::string path);
} // namespace ghovlz
