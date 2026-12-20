#include "ui/EffectGraph.h"
#include "ui/DisplayGlass.h"
#include "core/Types.h"
#include "dsp/Biquad.h"
#include "dsp/Arc.h"
#include "dsp/Devices.h"
#include "dsp/Distortion.h"
#include "dsp/Tape.h"
#include "dsp/PeakShape.h"
#include "dsp/DelayTime.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>

namespace ghovlz {
namespace {
using S=std::string;
constexpr float tau=6.283185307f;
constexpr Color panel{13,15,19}, grid{34,38,46}, axis{60,66,79}, ref{128,140,159}, ink{193,201,214};
S num(float v,int dp=0) {
    char buf[32];
    std::snprintf(buf,sizeof buf,"%.*f",dp,v);
    return buf;
}
S hz(float f) { return f<1000 ? num(f)+" Hz" : num(f/1000,1)+" kHz"; }
float norm(float v) { return std::clamp(v,0.f,1.f); }
float logX(float f) { return norm(std::log10(std::max(20.f,f)/20)/3); }
float db(float ratio) { return 20*std::log10(std::max(.00001f,ratio)); }

struct Graph {
    Canvas& c;
    Rect r;
    Color tint;
    float left,top,w,h,size;
    bool mini=false;
    Graph(Canvas& canvas,Rect rect,Color color,bool compact=false) : c(canvas),r(rect),tint(color),
        left(r.x+10),top(r.y+22),w(r.w-20),h(r.h-43),size(r.w<280 || r.h<105 ? 12.f:14.f) {
        mini=compact;
        if(mini){
            const float pad=std::min(10.f,r.h*.16f);
            top=r.y+pad;h=std::max(1.f,r.h-2*pad-(r.h>=72?15.f:0.f));size=10;
        }
        c.fillRoundRect(r,5,panel);
    }
    float x(float t) const { return left+w*norm(t); }
    float y(float v) const { return top+h*(1-norm(v)); }
    void caption(S name,S info,S lo,S mid,S hi) {
        if(mini) {
            if(r.h<72)return;
            const float y=r.y+r.h-15;
            const float l=c.textWidth(lo,10,false),m=c.textWidth(mid,10,false),z=c.textWidth(hi,10,false);
            if(l+z+12<w){
                c.drawText(lo,r.x+7,y,10,ref,false);
                c.drawText(hi,r.x+r.w-7-z,y,10,ref,false);
                if(2*std::max(l,z)+m+9<w)c.drawText(mid,x(.5f)-m/2,y,10,ref,false);
            }
            return;
        }
        float stop=r.x+r.w-7;
        const float rightWidth=c.textWidth(info,size,true);
        const float nameWidth=c.textWidth(name,size,true);
        if (rightWidth<w)
            c.drawText(info,stop-rightWidth,r.y+3,size,tint,true);
        if (nameWidth+rightWidth+8<w || rightWidth>=w)
            c.drawText(name,r.x+8,r.y+3,size,ink,true);
        float base=r.y+r.h-18;
        const float endWidth=c.textWidth(hi,size,false);
        c.drawText(lo,r.x+8,base,size,ink,false);
        c.drawText(hi,stop-endWidth,base,size,ink,false);
        const float middleWidth=c.textWidth(mid,size,false);
        if (!mid.empty() && 2*std::max(c.textWidth(lo,size,false),endWidth)+middleWidth+8<w)
            c.drawText(mid,x(.5f)-middleWidth/2,base,size,ref,false);
    }
    void gridLines(bool frequency=false) {
        for(int i=0;i<=4;++i)
            c.fillRect({left,y(.25f*i),w,1},i==2?axis:grid);
        if (frequency) {
            for (int decade=10;decade<=10000;decade*=10)
                for (int n=1;n<10;++n) {
                    const float f=float(decade*n);
                    if(f>=20 && f<=20000)
                        c.fillRect({x(logX(f)),top,1,h},n==1?axis:grid);
                }
        } else {
            for(int i=0;i<=10;++i)
                c.fillRect({x(i*.1f),top,1,h},i==5?axis:grid);
        }
    }
    void node(float t,float v,Color a) {
        c.fillEllipse(x(t),y(v),4.3f,4.3f,panel);
        c.fillEllipse(x(t),y(v),3.1f,3.1f,a);
        c.fillEllipse(x(t),y(v),1.2f,1.2f,panel);
    }
    template<class F>
    void plot(F fn,Color color,float baseline=.5f,bool diagonal=false) {
        int n=mini?std::clamp(int(w*.43f),56,118):std::clamp(int(w*.52f),96,180);
        float px=x(0),py=y(fn(0));
        for (int i=1;i<=n;++i) {
            float t=float(i)/n, xx=x(t), yy=y(fn(t));
            if (baseline>=0) {
                float bottom=y(diagonal?t:baseline);
                float dy=std::abs(yy-bottom);
                if(dy>1) c.fillRect({px,std::min(yy,bottom),xx-px,dy},color.withAlpha(35));
            }
            c.line(px,py,xx,yy,color,1.9f);
            px=xx; py=yy;
        }
    }
    void dry(float a=0,float b=1) {
        for(int i=0;i<32;i+=2)
            c.line(x(i/32.f),y(a+(b-a)*i/32),x((i+1)/32.f),y(a+(b-a)*(i+1)/32),ref,1.6f);
    }
};

struct Targets {
    const Device& device;
    float operator()(const S& id) const {
        const auto* p=device.find(id);
        if(!p) return 0;
        float t=p->effectiveTarget();
        return std::isfinite(t)?std::clamp(t,p->minV,p->maxV):p->minV;
    }
};

Biquad band(int type,float f,float q,float gain,float rate) {
    switch(type) {
        case 1: return Biquad::lowShelf(rate,f,q,gain);
        case 2: return Biquad::highShelf(rate,f,q,gain);
        case 3: return Biquad::notch(rate,f,q);
        case 4: return Biquad::bandPass(rate,f,q);
        case 5: return Biquad::highPass(rate,f,q);
        case 6: return Biquad::lowPass(rate,f,q);
        default:return Biquad::peak(rate,f,q,gain);
    }
}
// Keep phase for parallel dry/wet summation and residual-band crossovers.
using Complex=std::complex<double>;
Complex response(const Biquad& b,Complex z) {
    return (double(b.b0)+z*(double(b.b1)+z*double(b.b2))) /
           (1.0+z*(double(b.a1)+z*double(b.a2)));
}
Complex unit(float t,float rate) { return std::polar(1.,-double(tau*20*std::pow(1000.f,t)/rate)); }
void frequency(Graph& g,const Targets& p,bool eq,float rate,std::array<Rect,8>* handles,int selected=-1) {
    Biquad stages[8];
    float loc[8]{};
    int indices[8]{};
    int count=0;
    double drive=1,mix=1;
    if (eq) {
        for(int i=1;i<=8;++i) {
            const auto n=std::to_string(i);
            if(p("on"+n)<.5f) continue;
            float f=p("freq"+n);
            stages[count]=band(int(p("type"+n)),f,std::max(.1f,p("q"+n)),p("gain"+n),rate);
            indices[count]=i-1;
            loc[count++]=logX(f);
        }
        const bool mod=p("lfoDepth")>.001f && p("on3")>=.5f;
        const float current=effectReading(p.device,0);
        if(selected<0)g.caption("EQ RESPONSE",mod?"B3  "+hz(current>0?current:p("freq3")):std::to_string(count)+" active    +/-18 dB","20 Hz",mod?"Base + sweep":"632 Hz","20 kHz");
        if(mod && current>0 && !p.device.effectivelyBypassed()) {
            float x=g.x(logX(current));
            g.c.fillRect({x,g.top,1.5f,g.h},g.tint.withAlpha(170));
        }
    } else {
        const int type=std::clamp(int(p("type")),0,2);
        float f=p("cutoff");
        loc[count]=logX(f);
        stages[count++]=band(type==0?6:type==1?5:4,f,std::max(.2f,p("reso")),0,rate);
        drive=dbToGain(p("drive")); mix=p("mix");
        g.caption(type==0?"LOW PASS":type==1?"HIGH PASS":"BAND PASS",hz(f)+"    Q "+num(p("reso"),2),"20 Hz","0 dB mid","20 kHz");
    }
    g.gridLines(true);
    auto magnitude=[&](float t){
        Complex z=unit(t,rate), wet=1.;
        for(int k=0;k<count;++k) wet*=response(stages[k],z);
        // Small-signal gain at zero for the filter's tanh drive stage.
        return .5f+db(float(std::abs((1.-mix)+drive*mix*wet)))/(eq?36.f:48.f);
    };
    g.plot(magnitude,g.tint);
    for(int i=0;i<count;++i) {
        const float response=magnitude(loc[i]);
        g.node(loc[i],response,g.tint);
        if(!handles) continue;
        const float x=g.x(loc[i]),y=g.y(response);
        (*handles)[indices[i]]={x-9,y-9,18,18};
        if(eq) {
            if(indices[i]==selected) {
                g.c.fillEllipse(x,y,9.f,9.f,ink);
                g.c.fillEllipse(x,y,8.f,8.f,panel);
            }
            g.c.fillEllipse(x,y,selected>=0?6.5f:7.5f,selected>=0?6.5f:7.5f,indices[i]==selected?Color{255,188,83}:g.tint);
            const auto title=std::to_string(indices[i]+1);
            g.c.drawText(title,x-g.c.textWidth(title,11,true)*.5f,y-6,11,panel,true);
        }
    }
}
void multiband(Graph& g,const Targets& p,float rate) {
    const int n=std::clamp(int(std::round(p("bands"))),1,6);
    float freq[5]{};
    Biquad low[5];
    for(int k=0;k<n-1;++k) {
        freq[k]=std::max(p("f"+std::to_string(k+1)),k?freq[k-1]*1.2f:0.f);
        low[k]=Biquad::lowPass(rate,freq[k],.707f);
    }
    g.caption("CROSSOVERS",g.w>=240?"Cut / boost   dB":"Gain   dB","20 Hz","-48 to +12 dB","20 kHz");
    const float meters=g.h>=62?24.f:g.h>=32?9.f:0.f;
    g.h-=meters;
    g.gridLines(true);
    const Color colors[]={g.tint,{101,197,238},{98,219,172},{184,151,254},{249,132,151},{248,187,97}};
    for(int k=0;k<n;++k) {
        auto branch=[&](float t) {
            Complex z=unit(t,rate), signal=1.;
            for(int j=0;j<k;++j) signal*=1.-response(low[j],z);
            if(k<n-1) signal*=response(low[k],z);
            return (48+db(float(std::abs(signal))))/60;
        };
        g.plot(branch,colors[k],0);
        if(k<n-1) g.node(logX(freq[k]),branch(logX(freq[k])),colors[k]);
        if(!meters) continue;
        const float cut=effectReading(p.device,k), boost=effectReading(p.device,k+6);
        const float width=g.w/n-4, x=g.left+k*g.w/n+2, y=g.top+g.h+4, mid=x+width*.5f;
        const Color down{251,158,93},up{101,218,184};
        g.c.fillRoundRect({x,y,width,4},2,colors[k].withAlpha(48));
        const float reduction=width*.5f*norm(cut/24);
        if(reduction>0) g.c.fillRect({mid-reduction,y,reduction,4},down);
        if(boost>0) g.c.fillRect({mid,y,width*.5f*norm(boost/24),4},up);
        g.c.fillRect({mid,y-1,1,6},colors[k]);
        if(meters>=24) {
            const float gain=boost>cut?boost:-cut;
            const S value=std::abs(gain)<.05f?"0":(gain>0?"+":"")+num(gain,width<37?0:1);
            const float textWidth=g.c.textWidth(value,12,true);
            if(textWidth<=width) g.c.drawText(value,mid-textWidth*.5f,y+5,12,
                std::abs(gain)<.05f?ref:gain>0?up:down,true);
        }
    }
}

// Separate the playback filters from the memoryless wet transfer. A single
// frequency plot cannot describe level-dependent saturation or tape motion.
void tapeGraphs(Canvas& c,Rect r,const Targets& p,Color tint,float rate,bool mini) {
    const int speed=std::clamp(int(std::round(p("speed"))),0,2);
    const char* speeds[]={"7.5 ips","15 ips","30 ips"};
    const TapeTone tone(rate,speed,p("bias"),p("bump"),p("loss"),p("wear"));
    const bool split=r.w>=226 && !mini;
    const float width=split?std::floor(std::min(r.w*.60f,r.w-106)):r.w;
    Graph responseGraph(c,{r.x,r.y,width,r.h},tint,mini);
    auto magnitude=[&](float t) {
        return .5f+db(tone.magnitude(20*std::pow(1000.f,t)))/16;
    };
    responseGraph.caption("TONE",speeds[speed],"20 Hz","0 dB","20 kHz");
    responseGraph.gridLines(true);
    responseGraph.plot(magnitude,tint);
    const float peak=logX(tone.bumpHz);
    responseGraph.node(peak,magnitude(peak),tint);
    if(tone.cutoffHz<20000) {
        const float cutoff=logX(tone.cutoffHz);
        responseGraph.node(cutoff,magnitude(cutoff),ink);
    }
    if(!split) return;
    Graph transfer(c,{r.x+width+4,r.y,r.w-width-4,r.h},tint);
    const TapeTransfer wet(p("drive"),p("bias"));
    transfer.caption("WET",num(p("drive"),1)+" dB","-1","In","+1");
    transfer.gridLines();
    transfer.dry();
    transfer.plot([&](float t){return .5f+.5f*wet(2*t-1);},tint,0,true);
}

void analogBands(Graph& g,const Targets& p) {
    constexpr Color left{94,210,244},right{255,174,81},difference{196,159,252};
    constexpr const char* names[]={"Low","Mid","Upper","High"};
    constexpr const char* types[]={"Tube","Xfmr","Console","Diode"};
    constexpr const char* flavor[]={"lowFlavor","midFlavor","upperFlavor","highFlavor"};
    const int count=p("bands")>=.5f?4:3;
    // Match the four-pixel gutter in the band controls below the graph.
    const float pitch=(g.r.w+4)/count;
    const float width=pitch-(pitch<90?12.f:16.f);
    const bool detail=g.h>=38;
    const float residual=detail?std::clamp(g.h*.22f,10.f,26.f):0;
    const float height=g.h-(detail?residual+4:0);
    const float baseline=g.top+height*.5f, center=g.top+g.h-residual*.5f;
    const bool compact=g.w<300 || g.r.h<106;
    const float font=compact?12.f:14.f;
    auto& c=g.c;
    float stop=g.left+g.w;
    auto legend=[&](const S& title,Color color,bool dashed=false) {
        stop-=c.textWidth(title,font,true);
        c.drawText(title,stop,g.r.y+3,font,color,true);
        if(g.w>=210) {
            const float y=g.r.y+4+font*.5f;
            if(dashed) {
                c.line(stop-17,y,stop-12,y,color,2);
                c.line(stop-9,y,stop-4,y,color,2);
            } else c.line(stop-17,y,stop-4,y,color,2);
            stop-=17;
        }
        stop-=compact?9.f:14.f;
    };
    const float peakWidth=c.textWidth("100.0%",12,true)+8;
    const bool showPeak=detail && width>=c.textWidth("Upper",12,true)+peakWidth;
    if(detail) legend(showPeak?"L-R x10   /   Peak % FS":"L-R x10",difference);
    legend(compact?"R":"Right",right,true);
    legend(compact?"L":"Left",left);
    const S title=c.textWidth("WET TRANSFER",font,true)<=stop-g.left?"WET TRANSFER":"WET";
    if(g.left+c.textWidth(title,font,true)<=stop)
        c.drawText(title,g.left,g.r.y+3,font,ink,true);
    const float textY=g.r.y+g.r.h-18;
    const bool showFlavor=c.textWidth("Upper",12,true)+c.textWidth("Console",12,false)+6
        <=width-(showPeak?peakWidth:0);
    for(int band=0;band<count;++band) {
        // The Classic DSP indexes High as band 2. Its controls remain High.
        const int control=count==3 && band==2?3:band;
        const float mid=g.r.x+(band+.5f)*pitch-2;
        const float x=mid-width*.5f;
        if(band) c.fillRect({mid-.5f*pitch,g.top,1,g.h},grid);
        c.fillRect({x,baseline,width,1},axis);
        c.fillRect({mid,g.top,1,height},axis);
        c.line(x,g.top+height,x+width,g.top,grid,1.3f);
        if(detail) {
            c.fillRoundRect({x,center-residual*.5f,width,residual},2,difference.withAlpha(15));
            c.fillRect({x,center,width,1},axis);
        }
        // The two traces can coincide at small stereo tolerances. Show the
        // actual signed difference underneath, magnified at a fixed scale.
        const int steps=2*std::clamp(int(width*.31f),16,48);
        float px=x,pl=0,pr=0,pd=0,peak=0;
        for(int i=0;i<=steps;++i) {
            const float t=float(i)/steps, xx=x+t*width;
            const float l=analogCurve(p.device,band,0,2*t-1);
            const float r=analogCurve(p.device,band,1,2*t-1);
            peak=std::max(peak,std::abs(l-r));
            const float yl=baseline-height*.5f*std::clamp(l,-1.f,1.f);
            const float yr=baseline-height*.5f*std::clamp(r,-1.f,1.f);
            const float yd=center-(residual*.5f-1)*std::clamp((l-r)*10,-1.f,1.f);
            if(i) {
                if(std::abs(yl-yr)>2) c.fillRect({px,std::min(yl,yr),xx-px,std::abs(yl-yr)},difference.withAlpha(38));
                c.line(px,pl,xx,yl,left,1.9f);
                if(i%5<3) c.line(px,pr,xx,yr,right,1.7f);
                if(detail) c.line(px,pd,xx,yd,difference,1.5f);
            }
            px=xx; pl=yl; pr=yr; pd=yd;
        }
        const int type=std::clamp(int(std::round(p(flavor[control]))),0,3);
        const S name=names[control], style=types[type];
        const float nameW=c.textWidth(name,12,true);
        const float total=nameW+(showFlavor?6+c.textWidth(style,12,false):0);
        const float labelX=showPeak?x:mid-total*.5f;
        c.drawText(name,labelX,textY,12,ink,true);
        if(showFlavor) c.drawText(style,labelX+nameW+6,textY,12,ref,false);
        if(showPeak) {
            const S amount=num(peak*100,1)+"%";
            c.drawText(amount,x+width-c.textWidth(amount,12,true),textY,12,difference,true);
        }
    }
}

void dynamics(Graph& g,const Targets& p) {
    bool gate=p.device.type=="gate", lim=p.device.type=="limiter";
    float threshold=p(lim?"ceiling":"threshold"),low=gate?-84.f:-60.f,span=12-low;
    float range=p("range"), ratio=std::max(1.f,p("ratio")), mix=p("mix"), knee=p("knee"), makeup=p("makeup");
    const float reduction=std::max(0.f,effectReading(p.device,0));
    g.caption(S(lim?"CEILING  ":gate?"GATE  ":"THRESH  ")+num(threshold,1)+" dB",
              "GR  "+num(reduction,1)+" dB",num(low)+" dB","Input / output","+12 dB");
    if(!g.mini && g.h>=32) {
        const float extent=g.w*norm(reduction/(gate?80.f:24.f));
        g.c.fillRoundRect({g.left,g.top,g.w,4},2,grid);
        if(extent>0) g.c.fillRect({g.x(1)-extent,g.top,extent,4},{252,162,91});
        g.top+=9; g.h-=9;
    }
    g.gridLines();
    g.dry();
    auto curve=[&](float t) {
        float input=low+span*t, over=input-threshold, out=input;
        if(lim) out=std::min(input,threshold);
        else if(gate) out+=over<0?range:0;
        else {
            if(knee>0 && std::abs(over)<knee*.5f) {
                float q=over+knee*.5f;
                over=q*q/(2*knee);
            }
            float reduction=std::max(0.f,over)*(1-1/ratio);
            out+=db(1-mix+mix*dbToGain(makeup-reduction));
        }
        return (out-low)/span;
    };
    float t=(threshold-low)/span;
    if(knee>0 && !lim && !gate){
        const float half=knee*.5f/span;
        g.c.fillRect({g.x(t-half),g.top,g.x(t+half)-g.x(t-half),g.h},g.tint.withAlpha(21));
    }
    g.c.fillRect({g.x(t),g.top,1,g.h},g.tint.withAlpha(145));
    g.plot(curve,g.tint,0,true);
    if(!g.mini)g.node(t,curve(t),g.tint);
    else g.c.fillEllipse(g.x(t),g.y(curve(t)),2.25f,2.25f,g.tint);
    const auto& peaks=p.device.inputMeter.peak;
    const float level=std::max(peaks[0].load(std::memory_order_relaxed),peaks[1].load(std::memory_order_relaxed));
    if(!p.device.effectivelyBypassed() && level>dbToGain(low)) {
        const float input=norm((db(level)-low)/span);
        g.node(input,curve(input),ink);
    }
}

void stereo(Graph& g,const Targets& p) {
    const float corr=effectReading(p.device,0);
    const float mid=effectReading(p.device,1),side=effectReading(p.device,2);
    const bool active=mid>1.e-6f || side>1.e-6f;
    const Color color=corr<0?Color{252,143,111}:Color{98,219,172};
    const S value=active?(corr>0?"+":"")+num(corr,2):"--";
    g.caption("M/S RMS",g.w<200?"Corr  "+value:"Correlation  "+value,"-1","0","+1");
    const float height=std::clamp(g.h*.16f,6.f,14.f);
    if(g.h>=38) {
        const float row=(g.h-height-3)*.5f;
        for(int i=0;i<2;++i) {
            const float gain=i?side:mid;
            const float center=g.top+(i+.5f)*row;
            const float y=center-height*.5f;
            const S label=gain<=1e-6f?"-inf dBFS":num(db(gain),1)+" dBFS";
            const float width=g.w-108;
            g.c.drawText(i?"Side":"Mid",g.left,center-7,12,ink,true);
            g.c.drawText(label,g.x(1)-g.c.textWidth(label,12,false),center-7,12,ink,false);
            g.c.fillRoundRect({g.left+32,y,width,height},2,grid);
            const float length=width*norm((db(gain)+60)/66);
            if(length>0) g.c.fillRect({g.left+32,y,length,height},i?Color{107,199,241}:g.tint);
        }
    }
    const float y=g.top+g.h-height, cursor=g.x(.5f+.5f*corr);
    g.c.fillRoundRect({g.left,y,g.w,height},2,grid);
    if(active) {
        g.c.fillRect({std::min(cursor,g.x(.5f)),y,std::abs(cursor-g.x(.5f)),height},color.withAlpha(130));
        g.c.fillRect({cursor-1,y-2,2,height+4},color);
    }
    g.c.fillRect({g.x(.5f),y-1,1,height+2},ref);
}
#include "ui/ShapeGraphs.inc"
#include "ui/StereoGraphs.inc"
} // namespace

static void driveCurve(Canvas& c,Rect r,float driveDb,float mix,float outputDb,Color tint,bool mini) {
    if(r.w<105 || r.h<(mini?16:58)) return;
    Graph g(c,r,tint,mini);
    // At steady state the tone low-pass equals its input, so tilt contributes zero.
    const float drive=dbToGain(driveDb), output=dbToGain(outputDb);
    const float scale=std::max(1.f,output), normal=std::max(.05f,std::tanh(drive));
    g.caption("TRANSFER",num(driveDb,1)+" dB    "+num(100*mix)+"% wet","-1 in","Dry / wet","+1 in");
    g.gridLines();
    auto curve=[&](float t) {
        float x=t*2-1;
        float y=x*(1-mix)+std::tanh(x*drive)*mix/normal;
        return .5f+.5f*y*output/scale;
    };
    g.dry(.5f-.5f/scale,.5f+.5f/scale);
    g.plot(curve,tint,.5f);
    g.node(.5f,.5f,tint);
}

void drawDriveGraph(Canvas& c,Rect r,float driveDb,float mix,float outputDb,Color tint) {
    driveCurve(c,r,driveDb,mix,outputDb,tint,false);
}
static void driveStages(Canvas& c,Rect r,const Device& d,Color tint,int stage,bool mini) {
    const Targets p{d};
    const S pre=d.type=="arc"?"fx0":"";
    const int route=std::clamp(int(std::round(p(pre+"routing"))),0,4);
    if(route==0) return driveCurve(c,r,p(pre+"drive"),p(pre+"mix"),pre.empty()?p("output"):0.f,tint,mini);
    if(r.w<110 || r.h<(mini?16:54)) return;
    Graph g(c,r,tint,mini);
    static constexpr Color colors[]={{109,219,246},{193,156,255},{251,185,102}};
    static constexpr const char* routes[]={"Single","Serial","Parallel","Multiband","Mid / Side"};
    static constexpr const char* shapes[]={"Soft","Hard","Tube","Fold","Clip","Sine"};
    g.gridLines();
    g.dry(0,1);
    // Plot the static shapers independently. Frequency splits and stereo
    // matrices cannot be represented by a single input/output curve.
    if(!stage) g.caption("STAGES",routes[route],"-1","Transfer","+1");
    for(int n=1;n<=3;++n) {
        if(stage && n!=stage) continue;
        const S key=pre+"s"+std::to_string(n);
        const bool on=p(key+"on")>.5f;
        const int shape=std::clamp(int(std::round(p(key+"shape"))),0,5);
        const float drive=p(key+"drive"),bias=p(key+"bias"),gain=dbToGain(drive),level=dbToGain(p(key+"level"));
        if(stage) g.caption("S"+std::to_string(n)+"  "+shapes[shape],on?num(drive,1)+" dB":"Off","-1","Transfer","+1");
        if(!on) continue;
        const auto curve=[&](float t) {
            const float out=distortionTransfer(shape,2*t-1,gain,bias)*level;
            return std::clamp(.5f+.5f*out,0.f,1.f);
        };
        g.plot(curve,stage?tint:colors[n-1],stage?.5f:-1.f);
        if(stage) g.node(.5f,.5f,tint);
    }
}

Rect drawDockEq(Canvas& c,Rect r,const Device& d,Color tint,float rate,int selected,std::array<Rect,8>& handles) {
    Graph g(c,r,tint);
    const bool scale=r.h>=78;
    g.top=r.y+10;
    g.h=std::max(1.f,r.h-(scale?35.f:20.f));
    frequency(g,Targets{d},true,rate,&handles,selected);
    if(scale) {
        for(float hz:{20.f,100.f,1000.f,10000.f,20000.f}) {
            if(hz==10000 && r.w<270)continue;
            const S title=hz<1000?num(hz):num(hz/1000)+"k";
            const float width=c.textWidth(title,10,false);
            const float x=std::clamp(g.x(logX(hz))-width*.5f,r.x+5,r.x+r.w-width-5);
            c.drawText(title,x,r.y+r.h-15,10,ref,false);
        }
    }
    displayGlass(c,r);
    return {g.left,g.top,g.w,g.h};
}

static void renderGraph(Canvas& c,Rect r,const Device& d,Color tint,float rate,float bpm,std::array<Rect,8>* handles,bool mini) {
    if(r.w<105 || r.h<(mini?16:58) || d.type=="analyzer")return;
    const Targets p{d};
    if(d.type=="tape") return tapeGraphs(c,r,p,tint,rate,mini);
    if(d.type=="saturator") {
        driveStages(c,r,d,tint,0,mini);
        return;
    }
    Graph g(c,r,tint,mini);
    const auto& kind=d.type;
    if(kind=="deesser" || kind=="transient") return shapeGraph(g,p);
    if(mini && kind=="imager" && g.h<30){stereo(g,p);return;}
    if(kind=="imager" || kind=="autopan") return stereoGraph(g,p);
    if(kind=="clipper") {
        const float gain=dbToGain(p("drive")),cap=dbToGain(p("ceiling")),knee=p("knee");
        const auto shape=[&](float t){return .5f+.5f*clipSample((2*t-1)*gain,cap,knee);};
        g.caption("4x CLIPPER",num(effectReading(d,0),1)+" dB cut","-1","Wet / dry","+1");
        g.gridLines();g.dry();g.plot(shape,tint,.5f,true);
        const float x=.5f+.5f*norm(effectReading(d,1)/gain);
        g.node(x,shape(x),Color{254,177,84});
        return;
    }
    if(kind=="crusher") {
        const int bits=int(std::round(p("bits"))),period=int(std::round(p("hold")));
        const float scale=std::exp2(float(bits-1));
        g.caption("SAMPLE HOLD",num(bits)+" bit   /   "+hz(rate/period),"0 ms","Pre-filter",num(256000/rate,1)+" ms");
        g.gridLines();
        float last=g.y(.5f);
        for(int i=0;i<256;i+=period) {
            float t=i/256.f;
            float y=g.y(.5f+.45f*crushSample(std::sin(tau*t*2),scale));
            c.line(g.x(t),last,g.x(t),y,tint,1.25f);
            c.line(g.x(t),y,g.x(t+period/256.f),y,tint,1.8f);
            last=y;
        }
        return;
    }
    if(mini && kind=="analog"){
        const int bands=p("bands")>=.5f?4:3;
        g.gridLines();g.caption("","","Low","L / R","High");
        for(int b=0;b<bands;++b){
            float width=g.w/bands;
            if(b)c.fillRect({g.left+b*width,g.top,1,g.h},ref.withAlpha(136));
            for(int side=0;side<2;++side){
                auto curve=[&](float t){return g.y(.5f+.5f*analogCurve(d,b,side,2*t-1));};
                float x=g.left+b*width+3,y=curve(0);
                for(int i=1;i<=32;++i){
                    float t=i/32.f,xx=g.left+b*width+3+(width-6)*t,yy=curve(t);
                    if(!side || i%5<3)c.line(x,y,xx,yy,side?Color{255,174,81}:Color{94,210,244},1.7f);
                    x=xx;y=yy;
                }
            }
        }
        return;
    }
    if(kind=="analog") return analogBands(g,p);
    if(kind=="eq" || kind=="filter") return frequency(g,p,kind=="eq",rate,handles);
    if(kind=="dyn") return multiband(g,p,rate);
    if(kind=="compressor" || kind=="limiter" || kind=="gate") return dynamics(g,p);
    if(kind=="utility" && mini){
        // Width scales the side signal independently of the common gain.
        const float width=p("mono")>=.5f?0.f:p("width");
        g.gridLines();g.caption("","","-36 dB","Mid / side","+30 dB");
        for(int side=0;side<2;++side){
            const float level=side?width:1.f;
            const float y=g.top+g.h*(side?.73f:.27f);
            const float x=g.x((36+p("gain")+db(level))/66.f);
            const auto ink=side?Color{108,200,241}:tint;
            if(g.h>=24)g.c.drawText(side?"S":"M",g.left+1,y-6,10,ink,true);
            const auto start=g.left+(g.h>=24?15.f:0.f);
            g.c.fillRect({start,y-2,g.x(1)-start,4},axis);
            if(x>start && level>0)g.c.fillRect({start,y-2,x-start,4},ink.withAlpha(138));
            const float rms=effectReading(d,side?2:1);
            if(rms>0 && !d.effectivelyBypassed())g.c.fillEllipse(std::max(start,g.x((36+db(rms))/66.f)),y,2,2,ink);
        }
        g.c.fillRect({g.x(36.f/66),g.top,1,g.h},ref);
        return;
    }
    if(kind=="utility") return stereo(g,p);

    g.gridLines();
    if(kind=="delay") {
        const DelayTime timing(p("timeMs"),p("sync")>=.5f,bpm);
        float time=timing.ms, feedback=p("feedback"), mix=p("mix");
        g.caption(p("sync")>=.5f?S("SYNC  ")+timing.division:"ECHO TAPS",num(time)+" ms    "+num(100*feedback)+"% FB","0 ms","Time",num(time*8*.001f,2)+" s");
        for(int i=0;i<=8;++i) {
            float amp=i==0?1-mix:mix*std::pow(feedback,float(i-1));
            if(amp<=.00001f) continue;
            float t=float(i)/8, yy=g.y(std::sqrt(amp));
            auto col=i==0?ref:tint;
            c.fillRect({g.x(t)-3,yy,6,g.y(0)-yy},col.withAlpha(145));
            c.fillRect({g.x(t)-4,yy,8,2},col);
        }
    } else if(kind=="reverb") {
        // Approximate decay of one comb at DC and Nyquist, ignoring the all-pass diffuser.
        float feedback=.55f+.4f*p("size"), damp=p("damp");
        float seconds=1516.75f/rate, mix=p("mix");
        float cycles=-3.f/std::log10(feedback);
        g.caption("COMB DECAY","Wet "+num(mix*100)+"%","0 ms","Low / high",num(seconds*cycles,2)+" s");
        auto envelope=[&](float t,float gain) {
            return (60+db(mix)+20*std::log10(gain)*cycles*t)/60;
        };
        g.plot([&](float t){return envelope(t,feedback);},tint,0);
        g.plot([&](float t){return envelope(t,feedback*(1-damp)/(1+damp));},ink,-1);
    } else if(kind=="chorus" && p("style")>.5f) {
        const float phase=norm(effectReading(d,0)),depth=p("depth");
        const auto ms=[&](float t,int side){return arcEnsembleMs(t,depth,side);};
        g.caption("L / R",d.effectivelyBypassed()?"Bypass":num(ms(phase,0),2)+" / "+num(ms(phase,1),2)+" ms",
                  "2 ms",num(1.f/p("rate"),2)+" s / cycle","8.4 ms");
        for(int side=0;side<2;++side) {
            auto y=[&](float t){return (ms(t,side)-2.f)/6.4f;};
            const Color color=side?Color{251,180,96}:tint;
            g.plot(y,color,-1);
            if(!d.effectivelyBypassed()) g.node(phase,y(phase),color);
        }
    } else if(kind=="phaser" || kind=="flanger" || kind=="chorus") {
        bool phaser=kind=="phaser", chorus=kind=="chorus";
        float rateHz=p("rate"), depth=p("depth");
        float start=phaser?200.f:chorus?7.f:.5f, range=phaser?2000.f:chorus?12.f:6.f;
        float period=1/std::max(.05f,rateHz);
        const float phase=norm(effectReading(d,0));
        auto sweep=[&](float t){return (.5f+.5f*std::sin(tau*t))*depth;};
        auto position=[&](float v){return phaser?hz(v):num(v,2)+" ms";};
        g.caption("LFO  "+num(rateHz,2)+" Hz",d.effectivelyBypassed()?"Bypass":position(start+range*sweep(phase)),
            position(start),num(period,2)+" s / cycle",position(start+depth*range));
        g.plot(sweep,tint,0);
        if(!d.effectivelyBypassed()) {
            c.fillRect({g.x(phase),g.top,1,g.h},ink.withAlpha(120));
            g.node(phase,sweep(phase),ink);
        }
    } else if(kind=="velocity") {
        float slope=p("scale"), offset=std::trunc(p("offset"));
        g.caption("VELOCITY",num(slope,2)+"x","1","Input / output","127");
        g.dry();
        g.plot([&](float t){return (std::trunc((1+t*126)*slope+offset)-1)/126;},tint,0,true);
    } else if(kind=="chord" || kind=="arpeggiator") {
        bool chord=kind=="chord";
        const int mode=std::clamp(int(p("mode")),0,2);
        const int notes[3][3]={{0,4,7},{0,3,7},{0,7,12}};
        int oct=std::clamp(int(p("octaves")),1,4);
        const char* names[]={"Major","Minor","Fifth"};
        int count=chord?3:3*oct;
        g.caption(chord?"INTERVALS":"ARP EXAMPLE",chord?S(names[mode]):num(240000.f/std::max(1.f,bpm)/std::max(1.f,p("rate")))+" ms / step",
                  chord?"Root":"C",chord?"Semitones":"C major",chord?"+"+std::to_string(notes[mode][2]):num(oct)+" oct");
        for(int k=0;k<count;++k) {
            float pitch=chord?notes[mode][k]:notes[0][k%3]+12*(k/3);
            const float y=g.y(.12f+.76f*pitch/(12*oct));
            float bar=g.w/count;
            c.fillRoundRect({g.left+bar*k+2,y-3,bar-4,6},2,tint);
        }
    } else if(kind=="sampler") {
        const float a=p("attack"), rel=p("release"), amp=p("level"), total=a+rel+.4f;
        g.caption("AMPLITUDE","Root "+num(p("root")),num(a*1000)+" ms","Attack / release",num(rel*1000)+" ms");
        g.plot([&](float x){return amp*std::min({1.f,x*total/a,(1-x)*total/rel});},tint,0);
    } else if(kind=="drumrack") {
        const float tone=1.5f*(80+200*p("tone")), level=p("level");
        g.caption("KICK SHAPE",hz(tone),"0 ms","Pad 36","45 ms");
        g.plot([&](float x){float t=.045f*x;return .5f+.5f*std::sin(tau*tone*t)*std::exp(-18*t)*level;},tint);
    } else if(kind=="arc" || kind=="wavetable") {
        const bool arc=kind=="arc";
        int shape=int(p("osc1wave"));
        float blend=p("wave"), width=arc?p("osc1width"):.5f;
        float level=arc?p("osc1level"):p("level");
        g.caption(arc?"OSC 01":"WAVETABLE",hz(p(arc?"cut1":"cutoff"))+" cutoff","0","Phase","2 cycles");
        g.plot([&](float t){
            float x=std::fmod(t*2,1.f), saw=2*x-1, sine=std::sin(tau*x);
            float square=x<width?1.f:-1.f, tri=1-4*std::abs(x-.5f);
            float out=shape==0?saw:shape==1?square:shape==2?tri:sine;
            if(!arc) out=blend>.66f?tri+(square-tri)*(blend-.66f)*3:sine+(saw-sine)*blend;
            return .5f+.5f*out*level;
        },tint);
    } else {
        g.caption("PARAMETERS",num(float(d.params.size()))+" controls","0%","","100%");
        int n=std::min(24,int(d.params.size()));
        for(int i=0;i<n;++i) {
            const auto& par=d.params[i];
            float t=norm((p(par.id)-par.minV)/std::max(.0001f,par.maxV-par.minV));
            c.fillRect({g.left+i*g.w/n+1,g.y(t),g.w/n-2,g.h*t},tint);
        }
    }
}

void drawDistortionGraph(Canvas& c,Rect r,const Device& d,Color tint,int stage) {
    driveStages(c,r,d,tint,stage,false);displayGlass(c,r);
}

void drawEffectGraph(Canvas& c,Rect r,const Device& d,Color tint,float rate,float bpm,std::array<Rect,8>* handles) {
    renderGraph(c,r,d,tint,rate,bpm,handles,false);
    if(d.type!="analyzer" && r.h>=58 && r.w>=145)displayGlass(c,r);
}

static void dockMeters(Graph& g,const Device& d) {
    g.gridLines();
    g.caption("","","-60 dB","Input / output","0 dB");
    for(int side=0;side<2;++side) {
        const auto& meter=side?d.outputMeter:d.inputMeter;
        const float center=g.top+g.h*(side?.75f:.25f);
        const auto color=side?g.tint:Color{103,208,186};
        const float h=std::clamp(g.h*.075f,1.f,5.f);
        if(g.h>=31)g.c.drawText(side?"OUT":"IN",g.left,center-6,10,ink,true);
        const float left=g.left+(g.h>=31?27:0),width=g.x(1)-left;
        for(int ch=0;ch<2;++ch){
            const float peak=meter.peak[ch].load(std::memory_order_relaxed);
            const float level=peak>0?norm((db(peak)+60)/60):0;
            const float y=center+(ch?1:-h-1);
            g.c.fillRoundRect({left,y,width,h},1,axis);
            if(level>0)g.c.fillRect({left,y,width*level,h},peak>=1?Color{255,114,113}:color);
        }
    }
}

void drawDockDisplay(Canvas& c,Rect r,const Device& d,Color tint,float rate,float bpm) {
    if(r.w<110 || r.h<16)return;
    const auto& kind=d.type;
    const bool bypass=d.effectivelyBypassed();
    if(bypass)tint=ref;
    if(kind=="analyzer"){
        Graph g(c,r,tint,true);g.gridLines(true);g.caption("","","20 Hz","FFT","20 kHz");
        if(!bypass) {
            auto snapshot=readAnalyzer(d);
            g.plot([&](float t){return snapshot.spectrum[int(255*t)];},tint,0);
        }
    } else if(kind=="arc") {
        // The amp envelope applies equally to oscillators, noise, sub and imported tables.
        Graph g(c,r,tint,true);Targets p{d};
        const float a=p("ampA"),dec=p("ampD"),s=norm(p("ampS")),rel=p("ampR");
        const float hold=std::max(50.f,.20f*(a+dec+rel)),total=a+dec+hold+rel;
        g.gridLines();g.caption("","","0 ms","AMP  /  ADSR",num(total*.001f,2)+" s");
        auto point=[&](float t,float value){g.node(t/total,value,tint);};
        const float times[]={0,a,a+dec,a+dec+hold,total};
        const float values[]={0,1,s,s,0};
        for(int j=1;j<=4;++j){
            c.line(g.x(times[j-1]/total),g.y(values[j-1]),g.x(times[j]/total),g.y(values[j]),tint,1.9f);
            if(j!=4)point(times[j],values[j]);
        }
    } else if(kind=="effectrack" || kind=="instrumentrack"){
        Graph g(c,r,tint,true);g.gridLines();
        for(int i=0;i<8 && i<int(d.params.size());++i){
            const auto& v=d.params[i];
            const float t=norm((v.effectiveTarget()-v.minV)/std::max(.001f,v.maxV-v.minV));
            const float w=g.w/8;
            c.fillRoundRect({g.left+w*i+2,g.y(t)-1,w-4,t*g.h+1},1,tint);
        }
    } else {
        static const auto types=nativeDeviceTypes();
        if(std::find(types.begin(),types.end(),kind)==types.end()){
            Graph g(c,r,tint,true);dockMeters(g,d);
        }else renderGraph(c,r,d,tint,rate,bpm,nullptr,true);
    }
    if(bypass) {
        c.fillRoundRect(r,5,panel.withAlpha(132));
        if(r.h>25){
            c.fillRoundRect({r.x+r.w*.5f-26,r.y+r.h*.5f-9,52,18},4,panel);
            c.drawText("BYPASS",r.x+r.w*.5f-19,r.y+r.h*.5f-6,10,ink,true);
        }
    }
    displayGlass(c,r);
}
} // namespace ghovlz
