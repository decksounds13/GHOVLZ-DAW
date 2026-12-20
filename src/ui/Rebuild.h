#pragma once
#include "engine/Transcribe.h"

namespace ghovlz {
struct RebuildInput {
    double bpm=120,lengthQ=0;
    int numerator=4,denominator=4;
    std::array<std::vector<Note>,3> notes;
    DrumMap map=halpernMap;
};
struct RebuildRecipe {
    bool fourFloor=true,backbeat=true,sub=true;
    float quantize=.5f,movement=.65f,drumsDb=-5,bassDb=-7,leadDb=-9;
    std::string kit="Warehouse 909",bass="Gargoyle",lead="Gridlock";
};
struct RebuildPlan {
    std::vector<Track> tracks;
};
RebuildPlan makeRebuild(const RebuildInput&,const RebuildRecipe&);
std::shared_ptr<Media> renderRebuildPreview(const RebuildPlan&,const RebuildInput&,int rate);
std::vector<std::string> rebuildPresets(int part);
} // namespace ghovlz
