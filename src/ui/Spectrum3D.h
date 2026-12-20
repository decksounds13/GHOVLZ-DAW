#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace ghovlz {
// Y-up orbit rig and 2 x 2 time-frequency footprint, matching the ROG
// Spectrogram3DComponent. This object never crosses the audio thread.
struct Spectrum3D {
    struct Camera {
        float yaw=-40,pitch=35,zoom=1,x=0,y=0;
        void drag(float dx,float dy,bool pan) {
            if(pan) {
                x=std::clamp(x+dx,-1.f,1.f);y=std::clamp(y+dy,-1.f,1.f);
            } else {
                yaw=std::remainder(yaw+dx*210,360.f);
                pitch=std::clamp(pitch+dy*120,4.f,89.f);
            }
        }
        void dolly(float steps) {zoom=std::clamp(zoom*std::pow(1.13f,steps),.4f,4.f);}
        bool valid() const {
            return std::abs(yaw)<=180 && pitch>=4 && pitch<=89 && zoom>=.4f && zoom<=4 &&
                   std::abs(x)<=1 && std::abs(y)<=1;
        }
    };
    static constexpr int rows=192,cols=112;
    std::array<std::array<float,cols>,rows> heights{};
    // Each display cell retains the dominant raw FFT bin and its calibrated
    // level. The vertex shader clamps and smooths only the height texture.
    struct Cell {uint16_t bin=0;int16_t centiDb=-12000;};
    std::array<std::array<Cell,cols>,rows> readings{};
    int cursor=0,filled=0;
    float hopSeconds=0;
    struct Parameters {
        float cy,sy,cp,sp;
        float sx,syScale,offsetX,offsetY;
        float height,depth,palette,style;
        float ambient,reverse,closed,smooth;
        float start,span,exposure,padding;
    };
    Parameters parameters{};
    struct Probe {
        int row=-1,band=-1,age=0;
        explicit operator bool() const {return row>=0;}
    };
    // Inverse of NativeHeightField's projection. Coordinates are relative to
    // the graph. Walk only the viewing ray, avoiding a GPU readback.
    Probe pick(float x,float y) const;
    void setup(float w,float h,Camera camera) {
        float yaw=camera.yaw*.01745329252f,pitch=camera.pitch*.01745329252f;
        auto& v=parameters;
        v.cy=std::cos(yaw);v.sy=std::sin(yaw);v.cp=std::cos(pitch);v.sp=std::sin(pitch);
        // Frame the entire projected box including the nearer skirt.
        float left=0,right=0,top=0,bottom=0;
        for(float x:{-v.depth,v.depth}) for(float y:{-.5f*v.height,.5f*v.height}) for(float z:{-1.f,1.f}) {
            const float distance=3.36f+(v.sy*x-v.cy*z)*v.cp-y*v.sp;
            const float u=(v.cy*x+v.sy*z)/distance;
            const float p=(v.sp*(v.sy*x-v.cy*z)+v.cp*y)/distance;
            left=std::min(left,u);right=std::max(right,u);
            bottom=std::min(bottom,p);top=std::max(top,p);
        }
        const float fit=1.88f*std::min(w/std::max(.001f,right-left),h/std::max(.001f,top-bottom))*camera.zoom;
        v.sx=fit/w;v.syScale=fit/h;
        v.offsetX=2*camera.x-.5f*(left+right)*v.sx;
        v.offsetY=-2*camera.y-.5f*(top+bottom)*v.syScale;
        v.start=float(cursor);
    }
};
}
