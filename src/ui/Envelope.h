#pragma once
#include "ui/Studio.h"

namespace ghovlz {
Param* envelopeSustain(Device& d,const std::string& control);
void paintEnvelope(Canvas&,Studio&,Device&,int row,int slot,Rect,Color,const std::string& prefix);
void moveEnvelope(Studio&,const Target&,float base,float sustain,float dx,float dy);
}
