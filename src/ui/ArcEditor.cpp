#include "ui/ArcEditor.h"
#include "ui/Studio.h"
#include "ui/Envelope.h"
#include "ui/EffectGraph.h"
#include "ui/Meter.h"
#include "dsp/Arc.h"
#include "dsp/ArcTables.h"
#include "ui/WaveEdit.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>

namespace ghovlz {
void paintMidiLearn(Canvas&,Studio&,Rect);
namespace {
using S = std::string;
enum Command { Page, LoadPatch, Octave, ShiftFx, Bank, PitchView };
constexpr float tau = 6.283185307f;
const Color gold{248,187,97}, mint{98,219,172}, sky{101,197,238}, iris{184,151,254},
            rose{249,132,151}, white{239,240,242}, grey{174,179,190}, coal{13,15,19},
            edge{53,56,65}, deck{25,27,32}, plate{38,41,49}, line{41,45,54};
const Color accents[] = {gold,sky,mint,iris};
S decimal(float v, int precision=1) {
    char buf[48];
    std::snprintf(buf,sizeof buf,"%.*f",precision,v);
    return buf;
}
int patchIndex(const DeviceState& d) {
    const auto& bank=arcPresets();
    for (int n=0; n<int(bank.size()); ++n)
        if (d.name=="ARC / "+bank[n].name) return n;
    return d.name.starts_with("ARC / ") ? -1 : 0;
}
int orderIndex(const Device& d) {
    auto* param = d.find("order");
    return param ? std::clamp(int(std::round(param->effectiveTarget())),0,23) : 0;
}
enum Unit { Percent, Pitch, PitchDepth, Cents, Hz, Time, Pan, Db, Number, Octaves };
S valueText(float v, Unit unit) {
    switch (unit) {
        case Pitch: return decimal(v,0)+" st";
        case PitchDepth: return decimal(v,2)+" st";
        case Cents: return decimal(v,0)+" ct";
        case Hz: return v>=1000 ? decimal(v/1000,v<10000?2:1)+" kHz" : decimal(v,v<10 ? 2 : 0)+" Hz";
        case Time: return v>=1000 ? decimal(v/1000,2)+" s" : decimal(v,v<10?1:0)+" ms";
        case Pan: return std::abs(v)<.005f ? "C" : (v<0?"L ":"R ")+decimal(std::abs(v)*100,0);
        case Db: return decimal(v)+" dB";
        case Number: return decimal(v,2);
        case Octaves: return decimal(v)+" oct";
        default: return decimal(v*100,0)+"%";
    }
}

struct Editor {
    Canvas& c;
    Studio& s;
    int slot;
    Device& synth;
    int targetRow;
    DeviceState& state;
    float w, y0, end, gap, toolbar, piano;
    bool small;
    Editor(Canvas& canvas,Studio& studio,int index,Device& d,float top,float bottom,int row=-1)
        : c(canvas),s(studio),slot(index),synth(d),targetRow(row<0?s.editorRow():row),state(s.track(targetRow)->devices[index]),
          w(float(c.width())),y0(top),end(bottom),gap(w<1200?8.f:12.f),
          toolbar(std::clamp((end-y0)*.1f,54.f,74.f)),piano(std::clamp((end-y0)*.135f,72.f,103.f)),
          small(w<1200 || end-y0<600) {}

    void box(Rect r, Color color,float rounding=0) {
        if (rounding) c.fillRoundRect(r,rounding,color);
        else c.fillRect(r,color);
    }
    void txt(const S& text,float x,float y,float sz,Color color,bool bold=false) {
        c.drawText(text,x,y,sz,color,bold);
    }
    void center(Rect r,S text,float sz,Color color,bool bold=true) {
        float len=c.textWidth(text,sz,bold);
        // Preserve full values and units in narrow cells before shortening long patch names.
        while (len>r.w-4 && sz>12) {
            sz-=1;
            len=c.textWidth(text,sz,bold);
        }
        if (len>r.w-4) {
            while (!text.empty() && c.textWidth(text+"..",sz,bold)>r.w-4) {
                size_t pos=text.size()-1;
                while(pos && (static_cast<unsigned char>(text[pos])&0xc0)==0x80) --pos;
                text.resize(pos);
            }
            text+="..";
            len=c.textWidth(text,sz,bold);
        }
        txt(text,r.x+(r.w-len)*.5f,r.y+(r.h-sz)*.5f-1,sz,color,bold);
    }
    void dot(float x,float y,float r,Color a) { c.fillEllipse(x,y,r,r,a); }
    bool hover(Rect r) { return r.contains(s.mx,s.my); }
    void button(Rect r,const S& title,int command,int arg,int extra,const S& hint,Color a=white,bool on=false) {
        box(r,on?a:hover(r)?edge:plate,4);
        center(r,title,small?14.f:16.f,on?coal:a);
        s.targets.push_back({r,Action::Arc,command,arg,extra,hint});
    }
    float value(const S& id) const {
        auto* p=synth.find(id);
        return p ? p->effectiveTarget() : 0;
    }
    void bind(Rect r,Param& p,const S& help) {
        s.targets.push_back({r,Action::Parameter,targetRow,slot,int(&p-synth.params.data()),p.name+"   /   "+help});
    }
    void choice(Rect r,const S& id,Color a,const S& prefix="") {
        auto* p=synth.find(id);
        if (!p || p->choices.empty()) return;
        const int n=std::clamp(int(std::round(p->effectiveTarget())),0,int(p->choices.size())-1);
        S name=p->choices[n];
        const bool filterMode=id=="type1" || id=="type2";
        if (filterMode) {
            static constexpr const char* modes[]={"Off","Low-pass","High-pass","Band-pass","Notch","Low-pass 24"};
            if(n<6) name=modes[n];
        }
        box(r,hover(r)?edge:plate,4);
        center({r.x,r.y,r.w-12,r.h},prefix+(filterMode && r.w<106?p->choices[n]:name),small?14.f:15.f,a);
        const float x=r.x+r.w-12, y=r.y+r.h*.5f;
        c.line(x-3,y-1,x,y+2,a,1.4f);
        c.line(x,y+2,x+3,y-1,a,1.4f);
        bind(r,*p,name+"   /   Click for next, right-click for previous");
    }
    struct Knob { S id,name; Unit unit=Percent; };
    void dial(Rect r,const Knob& k,Color a,float maxRadius=31.f) {
        auto* p=synth.find(k.id);
        if (!p || p->maxV<=p->minV) return;
        const float v=std::clamp(p->effectiveTarget(),p->minV,p->maxV);
        float t=(v-p->minV)/(p->maxV-p->minV);
        if (p->minV>0 && p->maxV/p->minV>100)
            t=std::log(v/p->minV)/std::log(p->maxV/p->minV);
        const bool active=hover(r) || (s.drag.action==Action::Parameter && s.drag.row==targetRow &&
                                       s.drag.index==slot && s.drag.sub==int(p-synth.params.data()));
        const float x=r.x+r.w*.5f, y=r.y+r.h*.5f;
        const bool large=synth.type=="saturator" && r.h>=120;
        const float limit=large?52.f:maxRadius;
        const float radius=std::clamp(std::min({(r.h-43.f)*.5f,r.w*.34f,limit}),10.f,large?52.f:31.f);
        const float angle=2.31f+4.805f*t;
        const float start=p->minV<0 && p->minV==-p->maxV ? 4.712f : 2.31f;
        if (active) box(r,plate,5);
        const float size=r.w<66 || r.h<80 ? 13.f : 15.f;
        center({r.x,large?y-radius-21:r.y,r.w,19},k.name,size,p->automated()?mint:active?white:grey,false);
        dot(x,y+1,radius,coal);
        dot(x,y,radius-2,active?Color{67,72,84}:Color{49,53,63});
        dot(x,y+1,radius-4,Color{35,38,45});
        c.arc(x,y,radius,2.31f,7.115f,Color{65,70,81},2.5f);
        if (std::abs(start-angle)>.005f) {
            const bool effect=synth.type=="saturator" || k.id.starts_with("fx");
            c.arc(x,y,radius,std::min(start,angle),std::max(start,angle),effect?effectKnobFill(t):a,2.5f);
        }
        const float dx=std::cos(angle), dy=std::sin(angle);
        c.line(x+dx*radius*.37f,y+dy*radius*.37f,x+dx*(radius-3),y+dy*(radius-3),white,2);
        const auto readout=valueText(v,k.unit);
        auto compact=readout;
        if(c.textWidth(compact,size,true)>r.w-4) std::erase(compact,' ');
        center({r.x,large?y+radius+2:r.y+r.h-18,r.w,18},compact,size,a);
        const bool width=k.id.starts_with("osc") && k.id.ends_with("width");
        bind(r,*p,readout+(width?"   /   Pulse wave only":"")+"   /   Drag to adjust, double-click to reset");
    }
    void knobs(Rect area,std::initializer_list<Knob> controls,Color a) {
        const float pitch=area.w/controls.size();
        int n=0;
        for (const auto& k:controls) dial({area.x+n++*pitch,area.y,pitch-1,area.h},k,a);
    }
    void panel(Rect r,const S& title,Color a) {
        box(r,edge,7);
        box({r.x+1,r.y+1,r.w-2,r.h-2},deck,6);
        box({r.x+12,r.y+13,3,13},a,1);
        txt(title,r.x+23,r.y+9,small?15.f:16.f,white,true);
    }
    void scope(Rect r) {
        box(r,coal,4);
        for (int n=1;n<10;++n) box({r.x+r.w*n/10,r.y+3,1,r.h-6},Color{27,31,38});
        for (int n=1;n<4;++n) box({r.x+3,r.y+r.h*n/4,r.w-6,1},n==2?edge:Color{27,31,38});
    }
    template<class F>
    void plot(Rect r,Color a,F fn,bool grid=true) {
        if(grid) scope(r);
        float last=0;
        constexpr int parts=112;
        for (int n=0;n<=parts;++n) {
            const float t=float(n)/parts, inc=(r.w-12)/parts;
            const float x=r.x+6+inc*n, y=r.y+r.h*.5f-std::clamp(fn(t),-1.f,1.f)*(r.h*.5f-4);
            if (n>0) {
                box({x-inc,std::min(y,r.y+r.h*.5f),inc,std::abs(y-r.y-r.h*.5f)},a.withAlpha(29));
                c.line(x-inc,last,x,y,a,1.7f);
            }
            last=y;
        }
    }
    Rect knobArea(Rect r) const {
        const float kh=std::clamp(r.h*.46f,58.f,118.f);
        return {r.x+7,r.y+r.h-kh-6,r.w-14,kh};
    }
    Rect display(Rect r) const {
        const float pad=r.h<130?30.f:35.f;
        return {r.x+10,r.y+pad,r.w-20,std::max(15.f,knobArea(r).y-r.y-pad-2)};
    }
    Rect selector(Rect r,float width=102.f) const { return {r.x+r.w-width-9,r.y+(r.h<130?3:6),width,25}; }
    void detail(Rect r) {
        const bool zoom=s.arcPage==0;
        s.targets.push_back({r,Action::Arc,Page,zoom?1:0,0,
            zoom?"Enlarge filters and envelopes":"Return to synth overview"});
        if (hover(r)) {
            box({r.x+r.w-23,r.y+1,22,18},plate,3);
            center({r.x+r.w-23,r.y+1,22,18},zoom?"+":"-",15,white);
        }
    }
    void wave(Rect r,Color a,const S& id,float width=.5f) {
        S shape;
        if (auto* p=synth.find(id); p && !p->choices.empty())
            shape=p->choices[std::clamp(int(value(id)),0,int(p->choices.size())-1)];
        plot(r,a,[&](float t) {
            const float phase=std::fmod(t*2.5f,1.f);
            if (shape.starts_with("Random")) {
                constexpr float levels[]={-.46f,.12f,.94f,-.13f,-.88f,.67f,.15f,.81f};
                return levels[std::min(7,int(t*8))];
            }
            if (shape.starts_with("Saw")) return phase*2-1;
            if (shape.starts_with("Tri")) return 1-4*std::abs(phase-.5f);
            if (shape.starts_with("Pul") || shape.starts_with("Sq")) return phase<width?1.f:-1.f;
            return std::sin(phase*tau);
        });
    }
    #include "ui/WaveModifiers.inc"
    #include "ui/WaveSample.inc"
    #include "ui/EnvelopeFitPanel.inc"
    #include "ui/WavePanel.inc"
    void source(Rect r,int n) {
        const bool sub=n==3;
        const S suffix=std::to_string(n+1), id=sub?"sub":"osc"+suffix;
        const Color a=accents[n];
        panel(r,sub?"SUB":"OSC  0"+suffix,a);
        const float block=std::max(100.f,r.w*.265f), margin=r.h<100?4.f:9.f;
        const float rowH=std::min(112.f,r.h-8), y=r.y+(r.h-rowH)*.5f;
        const float x=r.x+block+5, pitch=(r.w-block-10)/5;
        const bool table=!sub && int(value(id+"wave"))==4;
        const Rect screen{r.x+9,r.y+31,block-13,r.h-61-margin};
        if(table) {
            int bank=std::clamp(int(value(id+"table")),0,int(arcTableNames().size())-1);
            int at=std::clamp(int(std::round(value(id+"pos")*255)),0,255);
            auto& edit=waveEdit(s);
            const auto& source=bank==arcCustomTable && !edit.custom[n].keys.empty()?
                edit.custom[n]:arcFactoryTable(bank);
            const float live=arcScanPosition(synth,n);
            if(live>=0) at=int(live*255+.5f);
            auto samples=sampleWaveFrame(source,at);
            scope(screen);
            if(edit.ghost && source.keys.size()>1) {
                // Use stored keys to keep thumbnail redraw free of spectral synthesis.
                for(int i=0;i<=6;++i) {
                    auto it=source.keys.lower_bound(i*255/6);
                    if(it==source.keys.end()) it=std::prev(source.keys.end());
                    auto& other=it->second;
                    float last=0;
                    for(int k=0;k<=80;++k) {
                        float x=screen.x+6+(screen.w-12)*k/80;
                        float y=screen.y+screen.h*.5f-other[2047*k/80]*(screen.h*.5f-4);
                        if(k) c.line(x-(screen.w-12)/80,last,x,y,a.withAlpha(edit.shade==0?21:edit.shade==2?65:39),1);
                        last=y;
                    }
                }
            }
            plot(screen,a,[&](float t){return samples[int(2047*t)];},false);
        } else wave(screen,a,id+"wave",sub?.5f:value(id+"width"));
        if(!sub) {
            wtHit(screen,WT::Open,n,"Open the wavetable editor for oscillator "+suffix);
            wtBtn({r.x+block-35,r.y+4,32,20},"WT",WT::Open,"Enable wavetable and edit OSC "+suffix,n,table,a);
        }
        choice({r.x+9,r.y+r.h-25-margin,block-13,25},id+"wave",a);
        box({x+4*pitch-1,r.y+10,1,r.h-20},edge);
        if (sub) {
            center({x,y+rowH*.5f-27,2*pitch,20},"Octave",14,grey);
            choice({x+5,y+rowH*.5f-3,2*pitch-10,25},"suboct",a);
            dial({x+2*pitch,y,2*pitch,rowH},{"noise","Noise"},grey,std::min(31.f,(pitch-1)*.34f));
        } else {
            knobs({x,y,4*pitch,rowH},{{id+"semi","Tune",Pitch},{id+"fine","Fine",Cents},
                  {id+(table?"pos":"width"),table?"Pos":"Width"},{id+"pan","Pan",Pan}},a);
        }
        dial({x+4*pitch+1,y,pitch-1,rowH},{id+"level","Level"},a);
    }
    void pitchContour(Rect r) {
        auto d=display(r);
        const float amount=value("pitchEnv"), bend=value("pitchCurve"), ms=value("pitchTime");
        const float width=.21f+.77f*std::log(ms/2)/std::log(1250.f);
        auto sweep=[&](float t){
            return (1-automationShape(std::min(1.f,t/width),bend))*amount/std::max(12.f,std::abs(amount));
        };
        plot(d,gold,sweep);
        auto handle=[&](float pos,const char* id,Action action,const S& hint) {
            float x=d.x+6+(d.w-12)*pos,y=d.y+d.h*.5f-sweep(pos)*(d.h*.5f-6);
            if(action==Action::EnvelopeBend) box({x-4,y-4,8,8},gold,1);
            else dot(x,y,4,white);
            s.targets.push_back({{x-7,y-7,14,14},action,targetRow,slot,
                int(synth.find(id)-synth.params.data()),hint});
        };
        handle(width,"pitchTime",Action::EnvelopeNode,"Drag horizontally to set the pitch decay time");
        handle(width*.5f,"pitchCurve",Action::EnvelopeBend,"Drag vertically to bend the pitch envelope");
        knobs(knobArea(r),{{"pitchEnv","Pitch",PitchDepth},{"pitchTime","Time",Time},{"pitchCurve","Bend",Number}},gold);
    }
    void fm(Rect r) {
        const bool pitch=s.arcPitchView;
        panel(r,"",pitch?gold:rose);
        const float yTab=r.y+(r.h<130?3:6);
        button({r.x+20,yTab,44,24},"FM",PitchView,0,0,"FM routing",rose,!pitch);
        button({r.x+67,yTab,62,24},"Pitch",PitchView,1,0,"Edit the pitch envelope and mono retrigger",gold,pitch);
        if(pitch) {
            if(value("mode")>.5f) choice(selector(r,std::min(108.f,r.w-143)),"legato",mint);
            else center({r.x+133,yTab,r.w-141,24},"Poly",13,grey);
            pitchContour(r);
            return;
        }
        auto d=display(r);
        scope(d);
        const float y=d.y+d.h*(d.h<42?.36f:.41f);
        const float radius=std::clamp(d.h*.25f,8.f,20.f);
        for(int n=0;n<3;++n) {
            float x=d.x+d.w*(1+2*n)/6.f;
            if (n<2) {
                float to=x+d.w/3.f-radius-5;
                const Color a=value(n?"fm21":"fm32")>0?rose:Color{86,91,102};
                box({x+radius+4,y-1,to-x-radius-4,2},a);
                c.line(to-5,y-4,to,y,a,2);
                c.line(to-5,y+4,to,y,a,2);
            }
            dot(x,y,radius,accents[2-n]);
            dot(x,y,radius-1.5f,deck);
            center({x-15,y-11,30,20},std::to_string(3-n),radius>14?18.f:radius<10?12.f:14.f,accents[2-n]);
        }
        if (d.h>=24) {
            float x=d.x+d.w/6, z=d.x+5*d.w/6, v=d.y+d.h-std::max(5.f,d.h*.12f);
            const Color a=value("fm31")>0?rose:Color{86,91,102};
            box({x-1,y+radius,2,v-y-radius},a);
            box({x-1,v-1,z-x+2,2},a);
            box({z-1,y+radius,2,v-y-radius},a);
            const float mid=(x+z)*.5f;
            c.line(mid-6,v-4,mid,v,a,2);
            c.line(mid-6,v+4,mid,v,a,2);
            if (d.h>80) center({x,y+radius+2,z-x,v-y-radius-6},"3 > 1    /    "+decimal(value("fm31"),2),14,a);
        }
        knobs(knobArea(r),{{"fm21","2 > 1",Number},{"fm31","3 > 1",Number},
                           {"fm32","3 > 2",Number},{"fmEnv","Mod env",Number}},rose);
    }
    void voices(Rect r) {
        box({r.x,r.y+6,1,r.h-12},edge);
        const float mid=r.y+r.h*.5f;
        choice({r.x+12,mid-27,91,25},"mode",mint);
        choice({r.x+12,mid+2,91,25},"unison",mint,"Stack ");
        knobs({r.x+108,r.y+3,r.w-114,r.h-6},
              {{"detune","Detune",Cents},{"spread","Spread"},{"glide","Glide",Time},{"velocity","Velocity"}},mint);
    }
    void filter(Rect r,int n) {
        S tail=std::to_string(n+1);
        auto a=accents[n];
        panel(r,(r.w<322?"FILTER ":"FILTER  0")+tail,a);
        float sw=std::clamp(r.w*.25f,74.f,118.f);
        choice(selector(r,sw),"type"+tail,a);
        if(n==0) choice({r.x+r.w-sw-104,selector(r).y,90,25},"rout",mint);
        const float centerHz=value("cut"+tail);
        const int mode=int(value("type"+tail));
        const float q=value("res"+tail);
        const Rect d=display(r);
        Rect graph=d;
        const bool expanded=s.arcPage==1;
        if(expanded) {
            // Use the same log scale as the response and show the unmodulated cutoff.
            box(d,coal,4);
            graph.h-=18;
            graph.x+=16;
            graph.w-=32;
            auto xFor=[&](float hz) {
                return graph.x+6+(graph.w-12)*std::log10(hz/20.f)/3;
            };
            constexpr float ticks[]={20,50,100,200,500,1000,2000,5000,10000,20000};
            for(float hz:ticks) {
                const float x=xFor(hz);
                box({x,graph.y+4,1,graph.h-4},line);
                const S label=hz<1000 ? decimal(hz,0)+(hz==20?" Hz":"") : decimal(hz/1000,0)+"k";
                center({x-21,graph.y+graph.h-1,42,17},label,12,grey,false);
            }
            const float unity=graph.y+graph.h*.5f-.44f*(graph.h*.5f-4);
            box({graph.x+6,unity,graph.w-12,1},edge);
            if(mode) box({xFor(centerHz)-.5f,graph.y+3,1.5f,graph.h-3},a.withAlpha(120));
        }
        // The linear, unmodulated response of the two-integrator filter at 48 kHz.
        const float omega=std::tan(.5f*tau*std::max(1.f,centerHz)/48000.f);
        plot(graph,a,[&](float x){
            float hz=20*std::pow(1000.f,x), ratio=std::tan(.5f*tau*hz/48000.f)/omega;
            float r2=ratio*ratio, k=(1.96f-1.84f*q)*ratio;
            float den=std::sqrt((1-r2)*(1-r2)+k*k);
            float gain=1;
            if (mode==1) gain=1/den;
            if (mode==2) gain=r2/den;
            if (mode==3) gain=ratio/den;
            if (mode==4) gain=std::abs(1-r2)/den;
            if (mode==5) gain=1/(den*den);
            if (mode>=6) gain=arcResonantGain(mode,centerHz,q,hz);
            return .44f+.65f*std::log10(std::max(.001f,gain));
        },!expanded);
        detail(d);
        const Knob cut{"cut"+tail,"Cutoff",Hz},res{"res"+tail,"Res"},env{"env"+tail,"Env",Octaves},
                   key{"key"+tail,"Key"},drive{"drive"+tail,"Drive",Db};
        if(expanded && n==0) knobs(knobArea(r),{cut,res,env,key,drive,{"pressureCut","Pressure",Octaves}},a);
        else knobs(knobArea(r),{cut,res,env,key,drive},a);
    }
    void envelope(Rect r,const S& id) {
        const bool amp=id=="amp";
        const auto a=amp?gold:sky;
        panel(r,amp?"AMP ENVELOPE":"MOD ENVELOPE",a);
        wtBtn({r.x+r.w-87,r.y+4,80,21},"Fit WAV",WT::Analyze,
              "Measure a note and fit amplitude or modulation without changing the oscillator",0,false,a);
        if(s.arcPage==1 && r.w>=556)
            center({r.x+r.w-372,r.y+7,276,23},"Drag circles for timing, squares for bend",13,grey,false);
        auto d=display(r); scope(d);
        detail(d);
        paintEnvelope(c,s,synth,s.editorRow(),slot,d,a,id);
        knobs(knobArea(r),{{id+"A","Attack",Time},{id+"D","Decay",Time},{id+"S","Sustain"},{id+"R","Release",Time}},a);
    }
    void lfo(Rect r) {
        panel(r,"LFO",mint);
        choice(selector(r,114),"lfoWave",mint);
        wave(display(r),mint,"lfoWave");
        knobs(knobArea(r),{{"lfoRate","Rate",Hz},{"lfoPitch","Pitch",PitchDepth},{"lfoCut","Cutoff",Octaves},
                           {"lfoWidth","PWM"},{"lfoAmp","Amp"}},mint);
    }
    void drivePanel(Rect r,Color a,bool embedded) {
        const S pre=embedded?"fx0":"";
        const int stage=std::clamp(s.driveStages[synth.id],0,3);
        const int route=int(std::round(value(pre+"routing")));
        const bool split=route==3 && !stage;
        const bool stackTabs=r.w<325;
        const bool twoRows=split || (r.w<256 && (stage || !embedded)) || (!embedded && !stage && r.h>=296 && r.w<760);
        const float header=(stackTabs?60.f:30.f)+(stage?30.f:0.f);
        const float rows=twoRows?2.f:1.f;
        if (embedded) {
            const float knobsH=std::clamp((r.h-header)*.48f,rows*62.f,rows*104.f);
            const float graphH=std::max(58.f,r.h-header-knobsH-8);
            drawDistortionGraph(c,{r.x,r.y,r.w,graphH},synth,a,stage);
            r.y+=graphH+8;
            r.h-=graphH+8;
        }
        const float selectorW=stackTabs?r.w:std::clamp(r.w*.46f,158.f,204.f);
        choice({r.x,r.y,selectorW,25},pre+"routing",a,selectorW>=158?"Route   ":"");
        const float tabX=stackTabs?r.x:r.x+selectorW+5;
        const float tabY=r.y+(stackTabs?30:0);
        const float tabsW=r.x+r.w-tabX;
        const float first=std::max(53.f,tabsW*.31f),rest=(tabsW-first)/3;
        for (int i=0;i<4;++i) {
            const Rect tab{i?tabX+first+(i-1)*rest:tabX,tabY,(i?rest:first)-(i==3?0:3),25};
            const bool selected=i==stage;
            box(tab,selected?a:hover(tab)?edge:plate,4);
            center(tab,i?std::to_string(i):"Main",14,selected?coal:white);
            if (i && !selected && route && value(pre+"s"+std::to_string(i)+"on")>.5f)
                box({tab.x+5,tab.y+22,tab.w-10,2},a,1);
            s.targets.push_back({tab,Action::DriveStage,targetRow,slot,i,
                !i?"Main distortion controls":route?"Edit distortion stage "+std::to_string(i):
                "Edit stage "+std::to_string(i)+"   /   Choose a multi-stage route to hear it"});
        }
        const float available=r.h-header;
        const float kh=std::min(embedded?116.f:184.f,available/rows);
        const float top=r.y+header+(available-rows*kh)*.5f;
        const Rect k{r.x,top,r.w,kh},next{r.x,top+kh,r.w,kh};
        if (!stage) {
            const Knob drive{pre+"drive","Drive",Db},tone{pre+"tone","Tone",Number},
                       mix{pre+"mix","Mix"},out{"output","Out",Db};
            if (embedded) knobs(k,{drive,tone,mix},a);
            else if (twoRows && !split) {
                knobs(k,{drive,tone},a);
                knobs(next,{mix,out},a);
            } else knobs(k,{drive,tone,mix,out},a);
            if (split) knobs(next,{{pre+"lowSplit","Low split",Hz},{pre+"highSplit","High split",Hz}},mint);
        } else {
            const S id=pre+"s"+std::to_string(stage);
            const float onWidth=std::clamp(r.w*.34f,60.f,112.f);
            choice({r.x,tabY+30,onWidth,25},id+"on",value(id+"on")>.5f?mint:grey);
            choice({r.x+onWidth+4,tabY+30,r.w-onWidth-4,25},id+"shape",a,r.w>=255?"Shape   ":"");
            const Knob drive{id+"drive","Drive",Db},bias{id+"bias","Bias",Number},
                       cut{id+"cut","Cutoff",Hz},level{id+"level","Level",Db};
            if (twoRows) {
                knobs(k,{drive,bias},a);
                knobs(next,{cut,level},a);
            } else knobs(k,{drive,bias,cut,level},a);
        }
    }
    void fx(Rect r,int pos) {
        const int id=arcOrders()[orderIndex(synth)][pos];
        const S names[]={"Drive","Chorus","Delay","Reverb"};
        const S prefix="fx"+std::to_string(id);
        const bool on=value(prefix+"on")>.5f;
        const auto a=on?accents[id]:grey;
        panel(r,"0"+std::to_string(pos+1)+"     "+names[id],a);
        if (pos>0) button({r.x+r.w-84,r.y+7,32,25},"<",ShiftFx,pos,-1,"Move "+names[id]+" earlier",a);
        if (pos<3) button({r.x+r.w-43,r.y+7,32,25},">",ShiftFx,pos,1,"Move "+names[id]+" later",a);
        const Rect body{r.x+6,r.y+41,r.w-12,r.h-51};
        const float rail=std::clamp(std::floor(body.w*.09f),19.f,32.f);
        const float pad=rail+5,controls=std::clamp(r.h*.25f,68.f,114.f);
        const Rect sw{body.x+pad,body.y+body.h-29,body.w-2*pad,29};
        const Rect k{sw.x,sw.y-controls-9,sw.w,controls};
        if (auto* effect=synth.internalFx(id)) {
            Rect graph{sw.x,body.y,sw.w,k.y-body.y-10};
            if(id==1) {
                choice({sw.x,body.y,sw.w,25},"fx1style",a,sw.w>=160?"Style   ":"");
                graph.y+=31; graph.h-=31;
            }
            if(id==0) drivePanel({sw.x,body.y,sw.w,sw.y-body.y-9},a,true);
            else drawEffectGraph(c,graph,*effect,a);
            drawMeterEdges(c,s,body,*effect,s.editorRow(),slot,rail,id);
        }
        if(id==1) knobs(k,{{"fx1rate","Rate",Hz},{"fx1depth","Depth"},{"fx1mix","Mix"}},a);
        if(id==2) knobs(k,{{"fx2time","Time",Time},{"fx2feedback",k.w<202?"Fdbk":"Feedback"},{"fx2mix","Mix"}},a);
        if(id==3) knobs(k,{{"fx3size","Size"},{"fx3damp","Damp"},{"fx3mix","Mix"}},a);
        box(sw,on?a:plate,4);
        center(sw,on?"Enabled":"Bypassed",14,on?coal:grey);
        if (auto* p=synth.find(prefix+"on")) bind(sw,*p,"Click to toggle this effect");
    }
    void keyboard() {
        const int octaves=w>=1500?5:w>=1150?4:3;
        const float vw=std::clamp(w*.33f,360.f,530.f);
        const float y=end-piano, left=100, kw=(w-left-gap-vw)/(octaves*7);
        const float kh=piano-2*gap;
        box({0,y,w,piano},deck);
        box({0,y,w,1},edge);
        voices({w-vw,y,vw,piano});
        center({5,y+piano*.5f-26,90,20},"OCT  "+std::to_string(s.arcOctave),14,grey);
        button({14,y+piano*.5f-2,33,25},"-",Octave,-1,0,"Lower keyboard one octave");
        button({52,y+piano*.5f-2,33,25},"+",Octave,1,0,"Raise keyboard one octave");
        constexpr int notes[]={0,2,4,5,7,9,11};
        constexpr const char* names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        constexpr char shortcuts[]="AWSEDFTGYHUJKOLP;";
        const bool showKeys=hover({left,y+gap,kw*octaves*7,kh});
        for (int pass=0;pass<2;++pass) {
            for(int i=0;i<octaves*7;++i) {
                if(pass && (i%7==2 || i%7==6)) continue;
                const int pitch=12*(s.arcOctave+1+i/7)+notes[i%7]+pass;
                const int offset=pitch-12*(s.arcOctave+1);
                const S shortcut=offset<int(sizeof(shortcuts)-1)?S(1,shortcuts[offset]):"";
                const S note=names[pitch%12]+std::to_string(pitch/12-1);
                Rect r{left+kw*i,y+gap,kw-1.5f,kh};
                if (pass) r={r.x+.69f*kw-1,r.y,.62f*kw,kh*.61f};
                const bool down=s.arcKey==pitch;
                box(r,down?gold:pass?coal:hover(r)?white:Color{199,204,212},3);
                if(pass) box({r.x+2,r.y+1,r.w-4,r.h-5},down?gold:hover(r)?edge:deck,2);
                if(showKeys && !shortcut.empty())
                    center({r.x-1,r.y+r.h-(pass?22:18),r.w+2,17},shortcut,12,pass && !down?white:coal);
                else if(!pass && i%7==0) center({r.x-1,r.y+r.h-19,r.w+2,19},note,12,coal);
                s.targets.push_back({r,Action::Key,s.editorRow(),slot,pitch,"Audition "+note+"   /   MIDI "+
                    std::to_string(pitch)+(shortcut.empty()?"":"   /   Computer key "+shortcut)});
            }
        }
    }
    void header() {
        const float y=y0+toolbar*.5f;
        box({0,y0,w,toolbar},deck);
        box({0,y0+toolbar-1,w,1},edge);
        for (int k=0;k<3;++k) c.arc(31,y+6,10.f+4*k,3.27f,6.15f,accents[k],2);
        txt("ARC",56,y-15,26,white,true);
        auto& bank=arcPresets();
        const int n=patchIndex(state);
        const int size=int(bank.size());
        const float width=std::clamp(w*.15f,142.f,245.f);
        bool edited=false;
        if(n>=0) for (const auto& [id,v]:bank[n].params)
            if(std::abs(value(id)-v)>.0001f) {edited=true;break;}
        const auto title=n>=0?bank[n].name:state.name.substr(6);
        button({121,y-16,29,32},"<",LoadPatch,(std::max(0,n)+size-1)%size,0,"Previous patch");
        button({153,y-16,width,32},title+(edited?" *":""),Page,s.arcPage==3?0:3,0,title+"   /   Browse factory patches",gold,s.arcPage==3);
        button({156+width,y-16,29,32},">",LoadPatch,(n+1)%size,0,"Next patch");
        const float start=width+201;
        const float buttonWidth=w<1140?54.f:94.f;
        const float rail=std::clamp(std::floor(w*.027f),28.f,34.f);
        const float masterW=2*(rail+7)+76+8+98;
        const Rect master{w-8-masterW,y0+4,masterW,toolbar-8};
        const float fileX=master.x-8-buttonWidth*2;
        const float tab=std::min(159.f,(fileX-start-8)/4);
        const S names[]={"Synth",w<1080?"Detail":"Filter + env","FX chain"};
        for(int i=0;i<3;++i)
            button({start+tab*i,y-16,tab-4,32},names[i],Page,i,0,names[i],gold,s.arcPage==i);
        wtBtn({start+tab*3,y-16,tab-4,32},tab<91?"WT":"Wavetable",WT::Open,"Enable wavetable mode on the selected oscillator",s.wtOsc,s.arcPage==4,mint);
        for(int i=0;i<2;++i) {
            Rect r{fileX+i*buttonWidth,y-16,buttonWidth-4,32};
            box(r,hover(r)?edge:plate,4);
            center(r,S(i?"Save":"Load")+(w<1140?"":" patch"),small?14.f:15.f,mint);
            s.targets.push_back({r,i?Action::SavePatch:Action::LoadPatch,-1,-1,-1,
                                 i?"Save this sound as an ARC patch   /   Ctrl+S":"Load an ARC patch from disk   /   Ctrl+O"});
        }
        drawMeterEdges(c,s,master,synth,s.editorRow(),slot,rail);
        const Rect bypass{master.x+rail+7,y-16,76,32};
        const bool bypassed=synth.effectivelyBypassed();
        box(bypass,bypassed?rose:plate,4);
        center(bypass,bypassed?"Bypass":"Active",14,bypassed?coal:mint);
        s.targets.push_back({bypass,Action::Bypass,s.editorRow(),slot,-1,"Toggle instrument bypass"});
        const Rect out{bypass.x+bypass.w+8,y-20,98,40};
        box(out,coal,4);
        center({out.x,out.y+1,out.w,18},"GAIN",12,grey);
        center({out.x,out.y+18,out.w,20},valueText(value("output"),Db),15,gold);
        if(auto* p=synth.find("output")) bind(out,*p,"Drag to set the output gain");
    }
    void patchCard(Rect r,const ArcPreset& patch,int n,bool selected) {
        const auto a=selected?gold:accents[n%4];
        box(r,selected?gold:hover(r)?grey:edge,6);
        box({r.x+1,r.y+1,r.w-2,r.h-2},selected?Color{48,41,31}:hover(r)?plate:deck,5);
        const auto& params=patch.params;
        center({r.x+5,r.y,41,r.h},(n<9?"0":S())+std::to_string(n+1),15,a);
        const float y=r.y+r.h*.5f;
        txt(patch.name,r.x+51,y-20,small?16.f:19.f,white,true);
        S mode=params.at("mode")>.5f?"Mono":"Poly";
        mode+="   /   Stack "+decimal(params.at("unison")+1,0);
        int enabled=0;
        for(int i=0;i<4;++i) enabled+=params.at("fx"+std::to_string(i)+"on")>.5f;
        const auto info=mode+"   /   "+std::to_string(enabled)+" FX";
        txt(patch.character.empty()?info:patch.character,r.x+51,y+3,14,grey);
        // Show a single cycle of the primary oscillator at this patch's pulse width.
        const int type=int(params.at("osc1wave"));
        const float width=params.at("osc1width");
        const bool both=r.w>=530 && r.h>=78;
        const float ww=r.w*(both?.235f:.32f), wh=std::min(68.f,r.h-(both?34:18));
        const float left=r.x+r.w-ww-12, top=y-wh*.5f-(both?9:0);
        plot({left,top,ww,wh},a,[&](float t){
            if(type==4) {
                const auto& wave=arcFactoryTable(int(params.at("osc1table")));
                auto key=wave.keys.lower_bound(int(255*params.at("osc1pos")));
                if(key==wave.keys.end()) --key;
                return key->second[int(t*2047)];
            }
            if(type==0) return t*2-1;
            if(type==1) return t<width?1.f:-1.f;
            if(type==2) return 1-4*std::abs(t-.5f);
            return std::sin(t*tau);
        });
        if(both) {
            // Compare the amp contour of a two-second note on a fixed time axis.
            const float attack=params.at("ampA"),decay=params.at("ampD"),sustain=params.at("ampS");
            const float release=params.at("ampR"), ac=params.at("ampACurve"),
                        dc=params.at("ampDCurve"), rc=params.at("ampRCurve");
            auto held=[&](float ms) {
                if(ms<attack) return automationShape(ms/attack,ac);
                return 1-(1-sustain)*automationShape(1-std::exp(-5*(ms-attack)/decay),dc);
            };
            const float finalLevel=held(2000);
            Rect env{left-ww-12,top,ww,wh};
            plot(env,mint,[&](float t){
                const float ms=t*7500;
                const float level=ms<2000?held(ms):finalLevel*(1-automationShape(std::min(1.f,(ms-2000)/release),rc));
                return level*2-1;
            });
            center({env.x,top+wh+2,ww,18},"AMP    /    "+valueText(attack,Time)+"    "+valueText(release,Time),12,grey);
            constexpr const char* waves[]={"Saw","Pulse","Triangle","Sine","Wavetable"};
            center({left,top+wh+2,ww,18},S("OSC 1    /    ")+waves[type],12,grey);
        }
        s.targets.push_back({r,Action::Arc,LoadPatch,n,0,patch.name+"   /   "+info+"   /   Ctrl+Z to undo"});
    }
    void draw() {
        header();
        keyboard();
        const float top=y0+toolbar+gap, height=end-piano-top-gap;
        const float cellH=(height-gap)*.5f;
        if(s.arcPage==4) {tableEditor(top,height);return;}
        if(s.wt && s.wt->id==s.arcId && s.wt->menu==5) {
            fitPanel({gap,top,w-2*gap,height},*s.wt);
            return;
        }
        if (s.arcPage==3) {
            auto& bank=arcPresets();
            const auto& indices=arcBankSlots(s.arcBank);
            const int rows=std::max(1,(int(indices.size())+1)/2), active=patchIndex(state);
            const float lineH=(height-42)/rows, width=(w-gap*3)/2;
            const float tab=std::min(124.f,(w-2*gap-180)/arcBankNames.size());
            txt("FACTORY PATCHES",gap+3,top+6,16,gold,true);
            for(int i=0;i<int(arcBankNames.size());++i)
                button({gap+169+i*tab,top,tab-5,30},arcBankNames[i],Bank,i,0,
                       "Browse "+S(arcBankNames[i])+" patches",mint,s.arcBank==i);
            if(w>=1770) txt("Play the keys to audition    /    Ctrl+Z to undo",gap+180+arcBankNames.size()*tab,top+7,14,grey);
            for(int i=0;i<int(indices.size());++i) {
                Rect r{gap+(i%2)*(width+gap),top+42+i/2*lineH,width,lineH-6};
                int n=indices[i];
                patchCard(r,bank[n],n,active==n);
            }
        } else if(s.arcPage==2) {
            const float width=(w-gap*5)/4;
            for(int n=0;n<4;++n) fx({gap+n*(width+gap),top,width,height},n);
        } else if (s.arcPage==1) {
            const float width=(w-3*gap)*.5f;
            for (int n=0;n<2;++n) {
                float x=gap+n*(width+gap);
                filter({x,top,width,cellH},n);
                envelope({x,top+cellH+gap,width,cellH},n?"mod":"amp");
            }
        } else {
            const float avail=w-4*gap, left=avail*.4f, column=(avail-left)*.5f;
            const float sourceH=(height-3*gap)/4, h=(height-2*gap)/3;
            for (int n=0;n<4;++n) source({gap,top+n*(sourceH+gap),left,sourceH},n);
            const float x=left+gap*2, right=x+column+gap;
            for (int n=0;n<2;++n) {
                const float y=top+n*(h+gap);
                filter({x,y,column,h},n);
                envelope({right,y,column,h},n?"mod":"amp");
            }
            fm({x,top+2*(h+gap),column,h});
            lfo({right,top+2*(h+gap),column,h});
        }
    }
};
} // namespace

void paintDriveControls(Canvas& c,Studio& s,Rect r,Device& device,int row,int slot,Color tint) {
    Editor(c,s,slot,device,0,float(c.height()),row).drivePanel(r,tint,false);
}

void paintArcWindow(Canvas& c,Studio& s) {
    c.theme=s.theme;
    std::swap(s.targets,s.editorTargets);
    std::swap(s.mx,s.editorX);
    std::swap(s.my,s.editorY);
    s.targets.clear();
    c.begin();
    c.clear(coal);
    auto* track=s.track(s.editorRow());
    const int index=s.editorSlot();
    if(track && index>=0) {
        if(auto* d=s.e.device(s.arcId)) {
            const float foot=c.height()-26.f;
            Editor(c,s,index,*d,0,foot).draw();
            const Rect learn{c.width()-120.f,foot+2,110,22};
            const Color learnColor=s.learnTarget.empty()?iris:gold;
            c.fillRoundRect(learn,4,s.midiLearn?learnColor:learn.contains(s.mx,s.my)?edge:plate);
            c.drawText("MIDI Learn",learn.x+20,foot+5,14,s.midiLearn?coal:iris,true);
            s.targets.push_back({learn,Action::MidiLearn,-1,-1,-1,"Learn a MIDI controller   /   Ctrl+M"});
            auto hint=s.hit(s.mx,s.my).hint;
            float left=12;
            if(s.automationArm) {
                const bool writing=s.recordingControls();
                Rect rec{9,foot+2,116,22};
                c.fillRoundRect(rec,4,writing?rose:plate);
                c.drawText(writing?"WRITING":s.clipAutomation?"REC CLIP":"REC TRACK",20,foot+5,14,writing?coal:rose,true);
                s.targets.push_back({rec,Action::AutoRecord,-1,-1,-1,"Turn off automation recording"});
                if (hint.empty()) hint=s.e.playing()?"Move a control to record":"Start playback to record automation";
                left=138;
            }
            if (s.midiLearn) paintMidiLearn(c,s,{left-6,foot,learn.x-left,26});
            else {
                if(s.arcPage==4 && s.wt && !s.wt->message.empty() && (hint.empty() || s.wt->typing || s.hit(s.mx,s.my).row==int(WT::Generate))) hint=s.wt->message;
                if(hint.empty()) hint="Drag controls   /   Right-click to cycle back   /   Hover the keys for typing shortcuts";
                c.clip({left,foot,learn.x-left-8,26});
                c.drawText(hint,left,foot+5,14,grey,false);
                S name=track->name+"   /   Insert "+std::to_string(index+1);
                const float x=learn.x-c.textWidth(name,14,true)-14;
                if (x>c.textWidth(hint,14,false)+left+12) c.drawText(name,x,foot+5,14,mint,true);
                c.resetClip();
            }
        }
    }
    c.end();
    std::swap(s.targets,s.editorTargets);
    std::swap(s.mx,s.editorX);
    std::swap(s.my,s.editorY);
}

void arcCommand(Studio& s,int command,int argument,int extra) {
    auto* track=s.track(s.editorRow());
    const int index=s.editorSlot();
    if(index<0) return;
    auto& state=track->devices[index];
    auto* d=s.e.device(state.id);
    if(!d) return;
    if(command==Page) {
        if(s.wt) {
            if(s.wt->sample.playing!=SliceOp::None) s.e.stopPreview();
            s.wt->sample.playing=SliceOp::None;s.wt->menu=0;s.wt->typing=false;
        }
        s.arcPage=argument;
        if(argument==3) s.arcBank=arcBankFor(patchIndex(state));
    }
    if(command==PitchView) s.arcPitchView=argument!=0;
    if(command==Bank && argument>=0 && argument<int(arcBankNames.size())) s.arcBank=argument;
    if(command==Octave) {
        s.arcAutoOctave=false;
        s.arcOctave=std::clamp(s.arcOctave+argument,-1,4);
    }
    if(command==LoadPatch && argument>=0 && argument<int(arcPresets().size())) {
        s.applyPresetValues(state.id,arcPresets()[argument].params);
    }
    if(command==ShiftFx && argument>=0 && argument<4 && argument+extra>=0 && argument+extra<4) {
        auto& all=arcOrders();
        auto next=all[orderIndex(*d)];
        std::swap(next[argument],next[argument+extra]);
        auto it=std::find(all.begin(),all.end(),next);
        if(it!=all.end()) if(auto* order=d->find("order"))
            s.stepParameter(s.editorRow(),*d,*order,float(it-all.begin()));
    }
    s.targets.clear();
}

bool arcFile(Studio& s,Action action,std::string path) {
    using Json=nlohmann::json;
    namespace fs=std::filesystem;
    auto fail=[&](const S& message){ s.status=message; return false; };
    auto* track=s.track(s.editorRow());
    const int index=s.editorSlot();
    if(index<0 || s.e.recording()) return fail("Open the ARC insert and stop recording first");
    auto& state=track->devices[index];
    auto* synth=s.e.device(state.id);
    if(!synth || path.empty()) return fail("No instrument or patch path");
    const bool saving=action==Action::SavePatch;
    if(!saving && action!=Action::LoadPatch) return fail("Unknown patch operation");
    const auto validName=[](const S& name) {
        return !name.empty() && name.size()<=240 && name!="." && name!=".." &&
               name.find_first_of("/\\:")==S::npos &&
               std::none_of(name.begin(),name.end(),[](unsigned char ch){ return ch<32; });
    };
    const auto validParam=[](const Param& p,float value) {
        if(!std::isfinite(value) || value<p.minV || value>p.maxV) return false;
        return (p.choices.empty() && p.id!="order") || std::round(value)==value;
    };
    try {
        S lower=path;
        for(char& ch:lower) ch=char(std::tolower(static_cast<unsigned char>(ch)));
        if(!lower.ends_with(".arc.json")) {
            if(!saving) return fail("Choose an .arc.json patch");
            path+=".arc.json";
            if(fs::exists(fs::u8path(path))) return fail("Choose the existing patch explicitly to replace it");
        }
        const auto file=fs::u8path(path);
        const auto stem=file.stem().stem().u8string();
        const S name(stem.begin(),stem.end());
        if(!validName(name)) return fail("Choose a valid patch filename");
        std::map<S,float> params;
        if(saving) {
            for(const auto& p:synth->params) {
                const float v=p.target.load();
                if(!validParam(p,v)) return fail("Invalid ARC control value");
                params[p.id]=v;
            }
            Json data={{"version",1},{"name",name},{"params",params}};
            if(!state.state.empty()) {data["version"]=2;data["tables"]=state.state;}
            const auto bytes=data.dump(2);
            auto temp=file;
            temp+="."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".tmp";
            if(fs::exists(temp)) return fail("Could not create temporary patch file");
            std::ofstream out(temp,std::ios::binary);
            if(!out) return fail("Could not write patch");
            out<<bytes<<'\n';
            out.close();
            std::error_code ec;
            if(out) fs::rename(temp,file,ec);
            if(!out || ec) {
                fs::remove(temp,ec);
                return fail("Patch save failed. Check folder permissions.");
            }
            s.status="Saved ARC patch   /   "+name;
            return true;
        }
        if(!fs::is_regular_file(file) || fs::file_size(file)>9*1024*1024) return fail("Invalid ARC patch file");
        std::ifstream in(file,std::ios::binary);
        if(!in) return fail("Could not read patch");
        // Reject duplicate keys and nested content before touching live controls.
        std::set<S> keys[3];
        const auto data=Json::parse(in,[&](int depth,Json::parse_event_t event,Json& token) {
            if(depth>2 || event==Json::parse_event_t::array_start ||
               (event==Json::parse_event_t::key && !keys[depth].insert(token.get<S>()).second))
                throw std::invalid_argument("patch structure");
            return true;
        });
        const bool wt=data.contains("tables");
        if(!data.is_object() || data.size()!=(wt?4:3) || !data.at("version").is_number_integer() ||
           data.at("version")!=(wt?2:1) || !validName(data.at("name").get<S>()))
            return fail("Unsupported ARC patch");
        const auto& values=data.at("params");
        const bool legacy=legacyArcSize(values.size());
        if(!values.is_object() || (!legacy && values.size()!=synth->params.size())) return fail("Incomplete ARC patch");
        for(size_t i=0;i<synth->params.size();++i) {
            const auto& p=synth->params[i];
            // New controls are appended so older patches retain their sound.
            if (legacy && i>=values.size()) {params[p.id]=arcPresets().front().params.at(p.id);continue;}
            const auto& v=values.at(p.id);
            if(!v.is_number() || !validParam(p,v.get<float>())) return fail("Invalid ARC parameter   /   "+p.id);
            params[p.id]=v.get<float>();
        }
        auto tables=data.value("tables",std::string{});
        if((wt && tables.empty()) || !loadArcTables(*synth,tables)) return fail("Invalid ARC wavetable");
        s.checkpoint();state.state=std::move(tables);
        for(const auto& [id,v]:params) s.e.setDeviceParam(state.id,id,v);
        wavePatchChanged(s);
        state.name="ARC / "+name;
        s.showArcPatch(patchIndex(state));
        if(s.arcPage==3) s.arcPage=0;
        s.targets.clear();
        s.status="Loaded ARC patch   /   "+name;
        return true;
    } catch(const std::exception&) {
        return fail(saving?"Could not save ARC patch":"Invalid or unreadable ARC patch");
    }
}
} // namespace ghovlz
