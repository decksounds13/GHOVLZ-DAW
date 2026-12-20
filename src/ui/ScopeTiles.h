#pragma once
#include "ui/Canvas.h"
#include "ui/ScopeStrip.h"
#include <algorithm>
#include <array>

namespace ghovlz {
// ParametricEqProject ScopeViewport split tree from the saved ROG Pane XML.
// Compute geometry once for hit testing and drawing, including small windows.
struct ScopeTiles {
    using M=ScopeStrip;
    struct Split {
        Rect parent{},grip{};
        bool vertical=false;
        float minimum=.1f,maximum=.9f;
        float fraction(float x,float y) const {
            const float f=vertical?(x-parent.x)/parent.w:(y-parent.y)/parent.h;
            return std::clamp(f,minimum,maximum);
        }
    };
    struct Pair { Rect a,b; };
    std::array<Split,8> splits{};
    std::array<Rect,M::Tiled> panes{};
    ScopeTiles(float w,float h,const M& sc) {
        auto pair=[&](int index,Rect r,bool vertical,int first=1,int second=1) {
            auto& s=splits[index];
            s.parent=r;s.vertical=vertical;
            float span=vertical?r.w:r.h;
            const float minPane=std::min(vertical?100.f:72.f,span/(first+second));
            s.minimum=std::max(.1f,minPane*first/span);
            s.maximum=std::max(s.minimum,std::min(.9f,1-minPane*second/span));
            float a=std::clamp(sc.splits[index],s.minimum,s.maximum)*span;
            if(vertical) {
                s.grip={r.x+a-3,r.y,6,r.h};
                return Pair{{r.x,r.y,a,r.h},{r.x+a,r.y,r.w-a,r.h}};
            }
            s.grip={r.x,r.y+a-3,r.w,6};
            return Pair{{r.x,r.y,r.w,a},{r.x,r.y+a,r.w,r.h-a}};
        };
        auto cols=pair(0,{5,37,w-10,h-42},true,1,2);
        auto left=pair(1,cols.a,false,1,2),lower=pair(2,left.b,false);
        panes[M::Phase]=left.a;panes[M::Spectrum]=lower.a;panes[M::Spectrogram]=lower.b;
        auto rows=pair(3,cols.b,false,1,2);
        auto top=pair(4,rows.a,true),bottom=pair(5,rows.b,true);
        panes[M::Loudness]=top.a;panes[M::Waveform]=top.b;
        auto a=pair(6,bottom.a,false),b=pair(7,bottom.b,false);
        panes[M::Output]=a.a;panes[M::Waterfall]=a.b;
        panes[M::Stereo]=b.a;panes[M::History]=b.b;
    }
    int divider(float x,float y) const {
        for(int i=0;i<8;++i) if(splits[i].grip.contains(x,y)) return i;
        return -1;
    }
    int pane(float x,float y) const {
        for(int i=0;i<M::Tiled;++i) if(panes[i].contains(x,y)) return i;
        return -1;
    }
};
}
