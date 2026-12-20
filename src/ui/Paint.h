#pragma once
#include "ui/Studio.h"
namespace ghovlz {
struct StudioPrompt;
struct Frame {
    Studio* studio = nullptr;
    const char* backend = "CPU";
    const char* audioBackend = "Off";
    std::string midiPort;
    bool pluginLoaded = false;
    ProcessUsage usage{};
    StudioPrompt* prompt=nullptr;
};
void paintScopeWindow(Canvas&,const Frame&,int module,float mx,float my,bool full);
void paintFrame(Canvas& canvas, const Frame& frame);
void drawZoomLens(Canvas&,float x,float y,float radius,Color ink,float weight);
} // namespace ghovlz
