#include "ui/Envelope.h"
#include <algorithm>
#include <cmath>

namespace ghovlz {
Param* envelopeSustain(Device& d,const std::string& control) {
    if(control=="decay") return d.find("sustain");
    if(control=="ampD" || control=="modD") return d.find(control.substr(0,3)+"S");
    return nullptr;
}
void moveEnvelope(Studio& s,const Target& h,float base,float sustain,float dx,float dy) {
    auto& state=s.track(h.row)->devices[h.index];
    auto* d=s.e.device(state.id);
    if (!d) return;
    auto& p=d->params[h.sub];
    float v=base;
    if (h.action==Action::EnvelopeBend) {
        bool rising=p.id=="attackCurve" || p.id.ends_with("ACurve") ||
                    (p.id=="pitchCurve" && d->find("pitchEnv")->effectiveTarget()>=0);
        v=base+(rising?-dy:dy)/55;
    } else {
        const bool release=p.id=="release" || p.id.ends_with("R");
        v=base*std::exp2((release?-dx:dx)/36.f);
        if(auto* level=envelopeSustain(*d,p.id))
            if (dy!=0 || !s.writing() || s.touchValues.contains("device:"+d->id+":"+level->id))
                s.writeParameter(h.row,*d,*level,std::clamp(sustain+dy/85.f,0.f,1.f));
    }
    if (dx!=0 || h.action==Action::EnvelopeBend || !s.writing() || s.touchValues.contains("device:"+d->id+":"+p.id))
        s.writeParameter(h.row,*d,p,std::clamp(v,p.minV,p.maxV));
}
void paintEnvelope(Canvas& c,Studio& s,Device& d,int row,int slot,Rect r,Color accent,const std::string& prefix) {
    const bool arc=!prefix.empty(),ar=d.type=="sampler";
    const auto control=[&](const char* id,const char* suffix){return d.find(arc?prefix+suffix:std::string(id));};
    auto* attack=control("attack","A");
    auto* decay=control("decay","D");
    auto* release=control("release","R");
    auto* sustain=control("sustain","S");
    if(!attack || !release || (!ar && (!decay || !sustain)) || r.w<56 || r.h<15) return;
    auto timeWidth=[](Param* p){return .28f+std::log(p->effectiveTarget()/p->minV)/std::log(p->maxV/p->minV);};
    const float a=timeWidth(attack),b=ar?0:timeWidth(decay),z=timeWidth(release);
    const float unit=(r.w-16)/(a+b+.56f+z);
    const float x[]={r.x+8,r.x+8+a*unit,r.x+8+(a+b)*unit,r.x+r.w-8-z*unit,r.x+r.w-8};
    const float level=ar?1:sustain->effectiveTarget();
    auto y=[&](float value){return r.y+7+(1-value)*(r.h-14);};
    const float v[]={0,1,level,level,0};
    Param* nodes[]={attack,decay,nullptr,release};
    const Color ink{14,18,25},white{238,245,255};
    auto handle=[&](float cx,float cy,Param* p,bool bend) {
        const Rect hit{cx-6,cy-6,12,12};
        bool hover=hit.contains(s.mx,s.my);
        if(bend) {
            c.fillRoundRect({cx-4,cy-4,8,8},2,ink);
            c.fillRoundRect({cx-3,cy-3,6,6},2,hover?white:accent);
        } else {
            c.fillEllipse(cx,cy,5,5,ink);
            c.fillEllipse(cx,cy,3.6f,3.6f,hover?accent:white);
        }
        s.targets.push_back({hit,bend?Action::EnvelopeBend:Action::EnvelopeNode,row,slot,int(p-d.params.data()),
            p->name+(bend?"   /   Drag vertically to bend   /   Double-click to reset":
            p==decay?"   /   Drag sideways for time, vertically for sustain":"   /   Drag sideways for time")});
    };
    for (int i=0;i<4;++i) {
        if(ar && i==1) continue;
        auto* bend=nodes[i]?d.find(nodes[i]->id+"Curve"):nullptr;
        const float curve=bend?bend->effectiveTarget():0;
        const auto height=[&](float t) {
            if(i==1) t=(1-std::exp(-5.f*t))/(1-std::exp(-5.f));
            return y(v[i]+(v[i+1]-v[i])*automationShape(t,curve));
        };
        const float width=x[i+1]-x[i];
        const int n=std::max(4,int(width/3));
        for(int j=1;j<=n;++j) {
            float t=float(j)/n,prev=float(j-1)/n;
            const float px=x[i]+width*prev,py=height(prev);
            c.fillRect({px,py,width/n+.25f,std::max(0.f,y(0)-py)},accent.withAlpha(22));
            c.line(px,py,x[i]+width*t,height(t),accent,1.9f);
        }
        if (bend) handle(x[i]+width*.5f,height(.5f),bend,true);
    }
    handle(x[1],y(1),attack,false);
    if(!ar) handle(x[2],y(level),decay,false);
    handle(x[3],y(level),release,false);
}
} // namespace ghovlz
