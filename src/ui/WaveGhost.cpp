#include "ui/WaveEdit.h"
#include <algorithm>
#include <cmath>

namespace ghovlz {
namespace {
// Cached back-to-front raster. Both canvas backends accept a single live image,
// avoiding a draw call for every strip of the translucent gradient.
struct Surface {
    Image& img;
    float depth=1.f;
    void blend(int x,int y,Color c,int a) {
        auto* p=img.rgba.data()+4*(y*img.w+x);
        p[0]=(p[0]*(256-a)+c.r*a+128)>>8;
        p[1]=(p[1]*(256-a)+c.g*a+128)>>8;
        p[2]=(p[2]*(256-a)+c.b*a+128)>>8;
    }
    void ridge(int x,float a,float b,Color ink,int opacity) {
        float lo=std::min(a,b)-.65f,hi=std::max(a,b)+.65f;
        for(int y=std::max(0,int(lo));y<=std::min(img.h-1,int(hi));++y)
            blend(x,y,ink,int(opacity*std::clamp(std::min(hi-y,y+1-lo),0.f,1.f)));
    }
    void ribbon(const WaveFrame& samples,float z,int zoom,int pan,bool stack,bool focus,bool live) {
        const float left=stack?img.w*(.03f+.18f*z):0;
        const float width=stack?img.w*.76f:float(img.w);
        const float height=stack?img.h*.39f:float(img.h);
        const float mid=stack?img.h*(.785f-.58f*z):img.h*.5f;
        const Color edge=live?Color{255,190,96}:focus?Color{114,248,202}:
            Color{uint8_t(65+98*z),uint8_t(205-73*z),250};
        const Color shade=focus?Color{49,222,169}:Color{uint8_t(25+41*z),uint8_t(151-88*z),206};
        auto sample=[&](float u) {
            float ix=std::clamp(2047*(stack?u:(pan+u)/zoom),0.f,2047.f);
            int k=int(ix);
            return mid-height*.485f*std::clamp(std::lerp(samples[k],samples[std::min(2047,k+1)],ix-k),-1.f,1.f);
        };
        float prev=sample(0);
        for(int x=int(left);x<std::min(img.w,int(left+width));++x) {
            float next=sample((x+1-left)/width);
            const float y=.5f*(next+prev);
            if(!live) {
                const float to=stack && !focus?std::min(float(img.h-1),y+height*.65f):mid;
                const float extent=std::max(1.f,std::abs(y-to));
                const float strength=focus?92.f:depth*(stack?42.f:8.f);
                for(int i=std::max(0,int(std::min(y,to)));i<std::min(img.h,int(std::max(y,to)));++i) {
                    const float alpha=std::max(0.f,1-std::abs(i+.5f-y)/extent);
                    blend(x,i,shade,int(strength*(.08f+.92f*alpha)));
                }
            }
            if(focus || live) {
                for(int i=std::max(0,int(y)-6);i<=std::min(img.h-1,int(y)+6);++i)
                    blend(x,i,edge,int(44.f*std::max(0.f,1-std::abs(i+.5f-y)/7)));
            }
            ridge(x,prev,next,edge,live?242:focus?166:int(std::min(232.f,depth*(stack?(155-43*z):57.f))));
            prev=next;
        }
    }
};
}
void WaveEdit::ghostPlot(Canvas& c,Rect r,float live,const WaveFrame& scan) {
    if(r.w<1 || r.h<1) return;
    const int width=std::clamp(int(r.w),1,2560),height=std::clamp(int(r.h),1,1024);
    const int nx=snap?std::max(2,snap/zoom):8,ny=gridY?gridY:4;
    std::array<int,8> key{width,height,view,zoom,pan,nx,ny,shade};
    if(key!=layerKey) {
        layerKey=key;
        layers.w=width;layers.h=height;
        layers.rgba.resize(size_t(width)*height*4);
        for(int y=0;y<height;++y) {
            const int base=13+(height-y)*5/height;
            const int level=base+(y==height/2?27:(y*ny)%height<ny?11:0);
            for(int x=0;x<width;++x) {
                const int v=level+((x*nx)%width<nx?10:0);
                auto* p=layers.rgba.data()+4*(y*width+x);
                p[0]=v;p[1]=v+3;p[2]=v+7;p[3]=255;
            }
        }
        Surface bg{layers,shade==0?.54f:shade==2?1.45f:1.f};
        for(int i=int(slices.size())-1;i>=0;--i)
            bg.ribbon(slices[i],i/float(slices.size()-1),zoom,pan,view,false,false);
    }
    display=layers;
    Surface front{display};
    if(live>=0 && std::abs(live*255-frame)>1) {
        front.ribbon(scan,live,zoom,pan,view,false,true);
    }
    front.ribbon(frameData,frame/255.f,zoom,pan,view,true,false);
    c.drawLiveImage(display,r);
}
} // namespace ghovlz
