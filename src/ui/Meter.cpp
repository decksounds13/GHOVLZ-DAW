#include "ui/Meter.h"
#include "ui/DisplayGlass.h"
#include "ui/Studio.h"
#include "dsp/Devices.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ghovlz {
namespace {
using S=std::string;
constexpr Color coal{12,14,18}, grid{35,40,49}, edge{53,61,73}, dim{158,169,185},
                ink{232,237,243}, green{88,214,169}, gold{250,197,93}, red{255,90,102};
S number(float value,int places=1,bool sign=false) {
    char text[36];
    std::snprintf(text,sizeof text,sign?"%+.*f":"%.*f",places,value);
    return text;
}
void align(Canvas& c,float x,float y,float factor,const S& text,float sz,Color col,bool bold=false) {
    c.drawText(text,x-factor*c.textWidth(text,sz,bold),y,sz,col,bold);
}
float db(float level) { return gainToDb(std::isfinite(level)?level:0.f); }
// Give the last 18 dB more space without losing the low-level signal.
float scale(float v) {
    return std::clamp(v< -12 ? (v+60)/96 : .5f+(v+12)/36,0.f,1.f);
}
struct Reading {
    float peaks[2], held[2], maximum;
    explicit Reading(const StereoMeter& source) {
        for (int i=0;i<2;++i) {
            peaks[i]=db(source.peak[i].load(std::memory_order_relaxed));
            held[i]=db(source.held[i].load(std::memory_order_relaxed));
        }
        maximum=std::max(held[0],held[1]);
    }
    S label() const { return maximum<-99.9f ? "-inf" : number(maximum,1,maximum>0); }
};

void vertical(Canvas& c,Rect r,const Reading& v,bool input) {
    const bool clip=v.maximum>=0;
    const bool graduated=r.w>=40 && r.h>=175;
    const bool numeric=r.w>=19 && r.h>=78;
    const float middle=r.x+r.w/2;
    const float font=r.w<24?9.f:r.w<34?10.f:12.f;
    const float lo=r.y+r.h-(numeric?font+7:4);
    const float hi=r.y+font+6, height=lo-hi;
    const float lane=graduated?7.f:std::clamp(std::floor((r.w-8)/2),3.f,7.f);
    const float x=graduated?r.x+(input?4:r.w-4-lane*2-2):middle-lane-1;
    c.fillRoundRect(r,3,coal);
    const S title=r.w<23?(input?"I":"O"):(input?"IN":"OUT");
    align(c,middle,r.y+1,.5f,title,font,clip?red:dim,true);
    if(numeric) {
        if(clip) c.fillRoundRect({r.x+1,lo+2,r.w-2,font+4},2,red);
        S text=v.label();
        if(c.textWidth(text,font,true)>r.w-2) text=number(v.maximum,0,v.maximum>0);
        align(c,middle,lo+2,.5f,text,font,clip?coal:v.maximum<-99.9f?dim:ink,true);
    }
    const auto y=[&](float value){return lo-height*scale(value);};
    for(int ch=0;ch<2;++ch) {
        const float left=x+ch*(lane+2);
        const auto band=[&](float a,float b,Color on,Color off) {
            const float bottom=y(a),top=y(b);
            c.fillRect({left,top,lane,bottom-top},off);
            if(v.peaks[ch]>a) {
                const float lit=y(std::min(b,v.peaks[ch]));
                c.fillRect({left,lit,lane,bottom-lit},on);
            }
        };
        band(-60,-12,green,{25,52,48});
        band(-12,0,gold,{62,48,28});
        band(0,6,red,{67,32,38});
        for(int d:{-48,-36,-24,-18,-12,-9,-6,-3,0,3}) {
            if(height<80 && d!=0 && d!=-12 && d!=-24) continue;
            if(d==0) c.fillRect({left-1,y(0),lane+2,1},ink.withAlpha(178));
            else c.fillRect({left,y(float(d)),lane,1},coal.withAlpha(135));
        }
        if(v.held[ch]>-60)
            c.fillRect({left-1,std::clamp(y(v.held[ch])-1,hi,lo-2),lane+2,2},v.held[ch]>=0?red:ink);
    }
    if(graduated) for(int d:{0,-6,-12,-24,-36,-48})
        align(c,input?r.x+r.w-2:r.x+2,y(float(d))-6,input?1.f:0.f,std::to_string(d),10,d?dim:ink);
}
} // namespace

void drawMeterEdges(Canvas& c,Studio& s,Rect r,Device& device,int track,int slot,float width,int fx) {
    if(width<14 || r.w<2*width || r.h<32) return;
    const Reading in(device.inputMeter),out(device.outputMeter);
    S hint="IN "+in.label()+"   OUT "+out.label()+" dBFS";
    if(in.maximum>-99.9f && out.maximum>-99.9f)
        hint+="   /   OUT - IN  "+number(out.maximum-in.maximum,1,true)+" dB";
    hint+="   /   Click to reset peak holds";
    for(int side=0;side<2;++side) {
        Rect box{side?r.x+r.w-width:r.x,r.y,width,r.h};
        vertical(c,box,side?out:in,side==0);
        displayGlass(c,box,3);
        if(box.contains(s.mx,s.my)) c.fillRoundRect(box,3,ink.withAlpha(16));
        s.targets.push_back({box,Action::ResetMeters,track,slot,fx,hint});
    }
}

void drawSpectrum(Canvas& c,Rect r,const Device& device,Color tint) {
    if(r.w<165 || r.h<60) return;
    const auto data=readAnalyzer(device);
    const float x=r.x+31,y=r.y+23,w=r.w-43,h=r.h-44;
    const float font=r.w<300?11.f:12.f;
    const bool bypass=device.bypass.load(std::memory_order_relaxed);
    c.fillRoundRect(r,5,coal);
    c.drawText(bypass?"FFT  /  HOLD":"FFT  /  MID",r.x+7,r.y+4,font,tint,true);
    if(r.w>242)
        align(c,r.x+r.w*.49f,r.y+4,.5f,"Corr "+number(data.correlation,2,true),font,dim);
    align(c,r.x+r.w-7,r.y+4,1,data.peakDb<=-99.9f?"-inf dBFS":number(data.peakDb)+" dBFS",
          font,data.peakDb>=0?red:ink,true);
    auto freqX=[&](float hz) {return x+w*(std::log10(hz/20.f)/3.f);};
    for(int d=10;d<=10000;d*=10)
        for(int n=1;n<10;++n) {
            const int f=d*n;
            if(f>=20 && f<=20000)
                c.fillRect({freqX(float(f)),y,1,h},n==1?edge:grid);
        }
    for(int i=0;i<=6;++i) {
        float yy=y+h*i/6;
        c.fillRect({x,yy,w,1},i%2?grid:edge);
        if(i==0 || i==6 || (h>65 && i%2==0) || (h<=65 && h>=35 && i==3))
            align(c,x-5,yy-font*.5f-1,1,std::to_string(-12*i),font,dim);
    }
    // The analyzer publishes 256 log-spaced bins covering 20 Hz to 20 kHz.
    // Their stored 0..1 range represents -72..0 dBFS.
    float last=0;
    const float dx=w/256;
    for (int i=0;i<256;++i) {
        float level=std::clamp(data.spectrum[i],0.f,1.f);
        float yy=y+h*(1-level), xx=x+dx*(i+.5f);
        if (level>0) c.fillRect({xx-dx*.5f,yy,dx,h*level},tint.withAlpha(55));
        if(i>0) c.line(xx-dx,last,xx,yy,tint,1.7f);
        last=yy;
    }
    for(int f:{20,100,500,1000,5000,20000}) {
        if(w<245 && (f==500 || f==5000)) continue;
        const S title=f==20?"20 Hz":f<1000?std::to_string(f):std::to_string(f/1000)+"k";
        align(c,freqX(float(f)),r.y+r.h-17,f==20?0.f:f==20000?1.f:.5f,title,font,dim);
    }
}
} // namespace ghovlz
