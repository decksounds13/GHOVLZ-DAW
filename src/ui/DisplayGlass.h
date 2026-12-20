#pragma once
#include "ui/Canvas.h"
#include <algorithm>

namespace ghovlz {
// Only the rim catches the light. Leave all pixels in the readout untouched.
// Direct2D caches the quarter-arc paths. No textures, animation, or DSP work.
inline void displayGlass(Canvas& c,Rect screen,float radius=5.f) {
    if(screen.w<30 || screen.h<14)return;
    constexpr float pi=3.14159265f;
    const float r=std::max(1.f,radius-.65f);
    const float w=std::min(32.f,screen.w*.19f),h=std::min(12.f,screen.h*.23f);
    for(int k=0;k<2;++k){
        const float x=k?screen.x+screen.w-radius:screen.x+radius;
        const float y=k?screen.y+screen.h-radius:screen.y+radius;
        const float sign=k?-1:1,a=k?0:pi;
        const auto gleam=[&](float strength){return Color{230,240,255,uint8_t(strength*(k?.46f:1.f))};};
        c.arc(x,y,r,a,a+.19f*pi,gleam(55),1.05f);
        c.arc(x,y,r,a+.19f*pi,a+.36f*pi,gleam(107),1.12f);
        c.arc(x,y,r,a+.36f*pi,a+.5f*pi,gleam(82),1.05f);
        for(int i=0;i<6;++i) {
            float t=float(i)/6,u=float(i+1)/6,fall=(1-t)*(1-t);
            c.line(x+sign*w*t,y-sign*r,x+sign*w*u,y-sign*r,gleam(73*fall),1.f);
            c.line(x-sign*r,y+sign*h*t,x-sign*r,y+sign*h*u,gleam(48*fall),1.f);
        }
    }
}
} // namespace ghovlz
