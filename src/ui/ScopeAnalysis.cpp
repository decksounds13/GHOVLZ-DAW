// Native adaptation of GHOVLZ-EQ analyzer/main bde1c98. See ScopeModules,
// LoudnessComponent, GoniometerComponent and SpectrogramComponent (Inferno).
#include "ui/ScopeAnalysis.h"
#include "ui/ScopeStrip.h"
#include "engine/Engine.h"
#include "dsp/Fft.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <istream>
#include <ostream>

namespace ghovlz {
using M=ScopeStrip;
namespace {
float lufs(double power) {return power<1.e-11?-120.f:float(-.691+10*std::log10(power));}
Color heatColor(float level) {
    // Inferno stops and the black floor used in the suite's spectrograph.
    static constexpr Color ramp[]={{5,6,10,255},{40,11,84,255},{101,21,110,255},{159,42,99,255},
                                    {212,72,66,255},{245,125,21,255},{252,255,164,255}};
    const float pos=std::clamp(level*6.f,0.f,6.f);
    const int i=std::min(5,int(pos));
    const auto blend=[&](int a,int b){return uint8_t(a+(b-a)*(pos-i));};
    return {blend(ramp[i].r,ramp[i+1].r),blend(ramp[i].g,ramp[i+1].g),blend(ramp[i].b,ramp[i+1].b),255};
}
}

// Four-point Hermite intersample estimate, as in ROG HistogramComponent.
static float intersample(float* p,float x) {
    const float a=p[0],b=p[1],c=p[2],d=x;
    const float c1=.5f*(c-a),c2=a-2.5f*b+2*c-.5f*d,c3=.5f*(d-a)+1.5f*(b-c);
    for(float t:{.25f,.5f,.75f}) x=std::max(std::abs(x),std::abs(((c3*t+c2)*t+c1)*t+b));
    p[0]=b;p[1]=c;p[2]=d;
    return x;
}
void ScopeAnalysis::configure(const M::Values& settings) {
    const bool reset=fft.empty() || options[M::Fft]!=settings[M::Fft] || options[M::Duration]!=settings[M::Duration]
        || options[M::Range]!=settings[M::Range];
    if(options[M::Peak]!=settings[M::Peak]) {input={};output={};historyPeak=0;history={};}
    options=settings;
    constexpr float speed[]={4.6f,2.3f,1.15f},rms[]={.1f,.3f,1.f};
    decay=float(std::exp(-speed[options[M::Speed]]/rate));
    average=float(-std::expm1(-1./(rms[options[M::Rms]]*rate)));
    holdFrames=options[M::Hold]==2?0:int(rate*(options[M::Hold]?3:1));
    if(!reset) return;
    fftSize=2048<<options[M::Fft];fft.resize(fftSize);
    hop=toNext=std::max(1,int(std::round(rate/(80>>options[M::Duration]))));
    spectrum={};ridge={};balance={};surface={};
    for(int i=0;i<fftSize;++i) window[i]=float(.5-.5*std::cos(6.283185307179586*i/(fftSize-1)));
    for(int i=0;i<=bins;++i)
        edges[i]=std::clamp(int(std::lround(20*std::pow(1000.,double(i)/bins)*fftSize/rate)),1,fftSize/2);
    heat.w=columns;heat.h=bands;
    heat.rgba.resize(columns*bands*4);
    for(size_t i=0;i<heat.rgba.size();i+=4) {
        const auto cold=heatColor(0);
        heat.rgba[i]=cold.r;heat.rgba[i+1]=cold.g;heat.rgba[i+2]=cold.b;heat.rgba[i+3]=255;
    }
}

ScopeAnalysis::ScopeAnalysis(double sampleRate):rate(sampleRate) {
    configure(options);
    block=std::max(1,int(std::round(rate*.1)));
    for(int ch=0;ch<2;++ch) {
        shelf[ch]=Biquad::highShelf(rate,1681.97445f,.70710678f,3.99984385f);
        cut[ch]=Biquad::highPass(rate,38.13547f,.70710678f);
    }
}

void ScopeAnalysis::push(const ScopeFeed::Sample& s,bool pre) {
    auto measure=[&](Levels& m,float x,int channel) {
        x=std::isfinite(x)?std::clamp(x,-64.f,64.f):0.f;
        const float peak=options[M::Peak]?intersample(m.last[channel],x):std::abs(x);
        if(peak>=m.held[channel] || (holdFrames && ++m.age[channel]>=holdFrames)) {
            m.held[channel]=peak;m.age[channel]=0;
        }
        m.peak[channel]=std::max(peak,m.peak[channel]*decay);
        if(pre==(&m==&input)) historyPeak=std::max(historyPeak,peak);
        m.rms[channel]+=average*(x*x-m.rms[channel]);
        return x;
    };
    const float il=measure(input,s.inL,0),ir=measure(input,s.inR,1);
    const float ol=measure(output,s.outL,0),orr=measure(output,s.outR,1);
    const float l=pre?il:ol,r=pre?ir:orr;
    trace[position]={l,r};
    position=(position+1)&(capacity-1);
    ++frames;
    const auto a=cut[0].tick(shelf[0].tick(l)), b=cut[1].tick(shelf[1].tick(r));
    // Sum two independent channels to avoid losing anti-phase material.
    energy+=double(a)*a+double(b)*b;
    left+=l*l;right+=r*r;cross+=l*r;
    if(++count==block) {
        historyRms+=(1-std::exp(-.1/3))*((left+right)/double(count*2)-historyRms);
        loudnessBlock();
        std::rotate(history.begin(),history.begin()+1,history.end());
        history.back()={integrated,float(10*std::log10(1.e-12+historyRms)),float(20*std::log10(1.e-6+historyPeak))};
        historyPeak=0;
    }
    if(--toNext==0) {transform();toNext=hop;}
}

void ScopeAnalysis::loudnessBlock() {
    correlation=left*right>1.e-16?std::clamp(float(cross/std::sqrt(left*right)),-1.f,1.f):0.f;
    left=right=cross=0;
    std::rotate(powers.begin(),powers.begin()+1,powers.end());
    powers.back()=energy/count;
    count=0;energy=0;
    span=std::min(30,span+1);
    double sum=0,ms=0;
    for(int i=0;i<span;++i) {
        sum+=powers[29-i];
        if(i==3) ms=sum*.25;
    }
    if(span==30) shortTerm=lufs(sum/30);
    if(span<4) return;
    moment=lufs(ms);
    if(moment< -70) return;
    // Fixed-size 0.1 LU buckets allow a relative gate without keeping a
    // session-long list of blocks. Absolute floor -70, relative gate -10 LU.
    auto& cell=histogram[std::clamp(int(std::lround((moment+70)*10)),0,900)];
    cell.sum+=ms;++cell.n;
    auto gated=[&](int start) {
        Cell total;
        for(int i=start;i<int(histogram.size());++i) {
            total.sum+=histogram[i].sum;total.n+=histogram[i].n;
        }
        return total.n?lufs(total.sum/total.n):-120.f;
    };
    const int start=std::clamp(int(std::lround((gated(0)+60)*10)),0,900);
    integrated=gated(start);
}

void ScopeAnalysis::transform() {
    for(int i=0;i<fftSize;++i) fft[i]=trace[(position+capacity-fftSize+i)&(capacity-1)]*window[i];
    // Pack L and R into one complex transform. Combining both halves yields
    // stereo power without cancelling a wide or phase-inverted source.
    fftRadix2(fft,false);
    float highest=0;
    int peak=0;
    std::array<float,bins> current{};
    auto& readings=surface.readings[surface.cursor];
    for(int b=0;b<bins;++b) {
        float power=0,pan=0;
        int dominant=0;
        for(int k=edges[b];k<std::min(fftSize/2,std::max(edges[b]+1,edges[b+1]));++k) {
            const float energy=(std::norm(fft[k])+std::norm(fft[fftSize-k]))*.5f;
            if(energy>power) {
                power=energy;dominant=k;
                const auto inverse=std::conj(fft[fftSize-k]);
                const auto l=std::abs(fft[k]+inverse),r=std::abs(fft[k]-inverse);
                pan=(r-l)/std::max(1.e-12f,r+l);
            }
            if(energy>highest) {highest=energy;peak=k;}
        }
        const float db=10*std::log10(1.e-12f+power*(8.f/(fftSize*fftSize)));
        if(!(b&1) || db>readings[b/2].centiDb*.01f)
            readings[b/2]={uint16_t(dominant),int16_t(std::lround(std::clamp(db,-120.f,90.f)*100))};
        balance[b]+=.28f*(pan-balance[b]);
        const float range=60+24*options[M::Range];
        current[b]=std::clamp(1+db/range,0.f,1.f);
        const float seconds=float(hop/rate);
        spectrum[b]=std::max(current[b],spectrum[b]-seconds);
        ridge[b]=std::max(current[b],ridge[b]-(options[M::Ridge]==2?0:.2f*seconds));
    }
    distortion();
    auto& row3D=surface.heights[surface.cursor];
    for(int i=0;i<Spectrum3D::cols;++i) row3D[i]=std::max(current[2*i],current[2*i+1]);
    surface.cursor=(surface.cursor+1)%Spectrum3D::rows;
    surface.filled=std::min(surface.filled+1,Spectrum3D::rows);
    surface.hopSeconds=float(hop/rate);
    frequency=highest>.01f?float(peak*rate/fftSize):0;
    for(int y=0;y<bands;++y) {
        auto* row=heat.rgba.data()+4*y*columns;
        std::memmove(row,row+4,(columns-1)*4);
        float v=0;
        for(int j=(bands-1-y)*bins/bands;j<(bands-y)*bins/bands;++j) v=std::max(v,current[j]);
        const auto col=heatColor(v*1.18f);
        row+=4*(columns-1);
        row[0]=col.r;row[1]=col.g;row[2]=col.b;row[3]=255;
    }
}

Spectrum3D::Probe Spectrum3D::pick(float x,float y) const {
    const auto& p=parameters;
    if(!filled || !(x>=0 && x<=1 && y>=0 && y<=1) || p.sx<=0 || p.syScale<=0 ||
       p.depth<=0 || p.height<=0 || p.span<2 || p.span>rows) return {};
    const float u=(2*x-1-p.offsetX)/p.sx,v=(1-2*y-p.offsetY)/p.syScale;
    // camera + distance * direction, in vertex-grid coordinates
    const float fx=p.sy*p.cp,fz=-p.cy*p.cp;
    const float sign=p.reverse>.5f?-1.f:1.f;
    const float a=(1-3.36f*fx/p.depth)*.5f*(rows-1);
    const float b=(1+3.36f*fz*sign)*.5f*(cols-1);
    const float h=.5f+3.36f*p.sp/p.height;
    const float da=(fx+u*p.cy+v*p.sy*p.sp)*.5f*(rows-1)/p.depth;
    const float db=-(fz+u*p.sy-v*p.cy*p.sp)*sign*.5f*(cols-1);
    const float dh=(-p.sp+v*p.cp)/p.height;
    float first=0,last=8;
    auto clip=[&](float origin,float slope,float edge) {
        if(std::abs(slope)<1.e-6f) return origin>=0 && origin<=edge;
        float l=-origin/slope,r=(edge-origin)/slope;
        first=std::max(first,std::min(l,r));last=std::min(last,std::max(l,r));
        return first<=last;
    };
    if(!clip(a,da,rows-1) || !clip(b,db,cols-1) || !clip(h,dh,1)) return {};
    const int n=int(p.span);
    auto rowAt=[&](int t){return (cursor+rows-n+std::clamp(t,0,n-1))%rows;};
    auto sample=[&](float time,int band) {
        auto c=std::clamp(band,0,cols-1);
        int i=int(std::floor(time));float k=time-i;
        return std::lerp(heights[rowAt(i)][c],heights[rowAt(i+1)][c],k);
    };
    auto vertex=[&](int t,int band) {
        const float q=t*(n-1.f)/(rows-1);
        const float level=sample(q,band);
        const float neighbors=sample(q-1,band)+sample(q+1,band)+sample(q,band-1)+sample(q,band+1);
        return std::lerp(level,(neighbors+4*level)*.125f,p.smooth);
    };
    // Height is linear inside each triangle. Split at both grid directions
    // and the triangle diagonal, then solve for the nearest crossing.
    std::array<float,2*(rows+cols)+2> cuts{};
    int count=0;
    auto crossings=[&](float origin,float slope,int limit) {
        if(std::abs(slope)<1.e-6f) return;
        for(int i=1;i<limit;++i) {
            float q=(i-origin)/slope;
            if(q>first && q<last) cuts[count++]=q;
        }
    };
    crossings(a,da,rows-1);crossings(b,db,cols-1);crossings(a+b,da+db,rows+cols-2);
    std::sort(cuts.begin(),cuts.begin()+count);cuts[count++]=last;
    auto difference=[&](float q) {
        const float t=std::clamp(a+da*q,0.f,rows-1.f),f=std::clamp(b+db*q,0.f,cols-1.f);
        const int i=std::min(rows-2,int(t)),j=std::min(cols-2,int(f));
        const float l=t-i,r=f-j;
        const float value=l+r<=1?vertex(i,j)*(1-l-r)+vertex(i+1,j)*l+vertex(i,j+1)*r:
            vertex(i+1,j+1)*(l+r-1)+vertex(i+1,j)*(1-r)+vertex(i,j+1)*(1-l);
        return h+dh*q-value;
    };
    float prev=first,above=difference(first);
    if(p.closed>.5f && above<-.0001f) return {}; // Looking at a vertical skirt.
    for(int i=0;i<count;++i) {
        float next=cuts[i],after=difference(next);
        if((above>=0 && after<=0) || (above<=0 && after>=0)) {
            const float hit=above==after?prev:std::lerp(prev,next,above/(above-after));
            const int t=std::clamp(int(std::lround((a+da*hit)*(n-1)/(rows-1))),0,n-1);
            if(n-1-t>=filled) return {};
            return {rowAt(t),std::clamp(int(std::lround(b+db*hit)),0,cols-1),n-1-t};
        }
        prev=next;above=after;
    }
    return {};
}

float ScopeStrip::extent(float h) const {
    return visible?std::clamp(float(height),82.f,std::clamp(h-620,82.f,260.f)):0;
}
void ScopeStrip::clear(Engine& e) {
    e.scopeFeed.listen(0);
    source=0;analysis.reset();frozen=false;
}
void ScopeStrip::update(Engine& e,const std::string& id) {
    if(!visible) {if(source || analysis) clear(e);return;}
    const auto next=e.scopeSource(id);
    const auto rate=e.exportRate();
    if(next!=source || !analysis || rate!=analysis->rate) {
        source=next;
        e.scopeFeed.listen(next);
        analysis=std::make_shared<ScopeAnalysis>(std::max(1.,rate));
        analysis->gaps=e.scopeFeed.gaps();frozen=false;
    }
    analysis->configure(values);
    if(!frozen) e.scopeFeed.drain([&](const auto& s){analysis->push(s,pre);});
}

// Adapted from ThdMeterComponent. Estimate H2..8 only with a plausible
// fundamental. The six-band view shows non-peak energy, not THD.
void ScopeAnalysis::distortion() {
    const int half=fftSize/2;
    const float binHz=float(rate/fftSize);
    const auto power=[&](int k) {return (std::norm(fft[k])+std::norm(fft[fftSize-k]))*.5f;};
    const int lo=std::clamp(int(40/binHz),2,half-2),hi=std::min(int(5000/binHz),half/8-1);
    float peak=0,mean=0;
    int bin=lo;
    for(int i=lo;i<=hi;++i) {
        const float v=std::sqrt(power(i));mean+=v;
        if(v>peak) {peak=v;bin=i;}
    }
    thd=-1;fundamental=0;harmonics={};
    if(peak>.001f && peak*(hi-lo+1)>mean*5) {
        const float a=std::sqrt(power(bin-1)),b=std::sqrt(power(bin+1));
        const float base=bin+std::clamp(.5f*(a-b)/std::min(-1.e-12f,a+b-2*peak),-.5f,.5f);
        fundamental=base*binHz;
        float sum=0;
        for(int n=2;n<=8;++n) {
            const int k=std::clamp(int(std::lround(base*n)),2,half-2);
            const float ratio=std::max({power(k-1),power(k),power(k+1)})/(peak*peak);
            harmonics[n-2]=std::sqrt(ratio);
            sum+=ratio;
        }
        thd=100*std::sqrt(sum);
    }
    for(int i=0;i<6;++i) {
        float total=0,top=0;
        for(int k=edges[i*bins/6];k<edges[(i+1)*bins/6];++k) {
            const float v=power(k);total+=v;top=std::max(top,v);
        }
        residual[i]=total>.001f?std::sqrt(std::max(0.f,1-top/total)):0;
    }
}

bool ScopeStrip::enabled(int module) const {
    return std::find(order.begin(),order.end(),module)!=order.end();
}
void ScopeStrip::choose(int layout) {
    if(unsigned(layout)>=4) return;
    preset=layout;focus=-1;
    switch(layout) {
        case 0: order=defaults;widths={.115f,.216f,.252f,.14f,.162f,.115f};height=defaultHeight;break;
        case 1: order={4,2,3,6,7};widths={.25f,.32f,.16f,.17f,.10f};height=120;break;
        case 2: order={0,4,1,2,5,6,7};widths={.08f,.18f,.22f,.19f,.12f,.13f,.08f};height=160;break;
        case 3: order={3,6,4,2,7,5,1,9,8};widths.assign(9,1.f/9);height=198;break;
    }
    values[Palette]=layout==3;
}
void ScopeStrip::enable(int module) {
    if(unsigned(module)>=Tiled) return;
    auto it=std::find(order.begin(),order.end(),module);
    if(it!=order.end()) {
        if(order.size()==1) return;
        widths.erase(widths.begin()+(it-order.begin()));
        order.erase(it);
    } else {
        widths.push_back(1.f/order.size());
        order.push_back(module);
    }
    float sum=0;for(auto f:widths) sum+=f;
    for(auto& f:widths) f/=sum;
    focus=-1;
}
// Preserve the sum of the two adjacent fractions, matching the ROG strip.
void ScopeStrip::resizePair(int i,float fraction) {
    if(i<0 || size_t(i+1)>=widths.size() || !std::isfinite(fraction)) return;
    const float pair=widths[i]+widths[i+1];
    const float minimum=std::min(.08f,.45f*pair);
    widths[i]=std::clamp(fraction,minimum,pair-minimum);
    widths[i+1]=pair-widths[i];
}
void ScopeStrip::write(std::ostream& out) const {
    out<<' '<<int(visible)<<' '<<int(follow)<<' '<<int(pre)<<' '<<height<<' '<<preset<<' '<<order.size();
    for(size_t i=0;i<order.size();++i) out<<' '<<order[i]<<' '<<widths[i];
    for(int v:values) out<<' '<<v;
    for(float f:splits) out<<' '<<f;
    out<<' '<<camera.yaw<<' '<<camera.pitch<<' '<<camera.zoom<<' '<<camera.x<<' '<<camera.y;
}
bool ScopeStrip::read(std::istream& in,int version) {
    int show,target,tap,h,layout,n;
    if(!(in>>show>>target>>tap>>h>>layout>>n) || unsigned(show)>1 || unsigned(target)>1 ||
       unsigned(tap)>1 || h<82 || h>260 || unsigned(layout)>3 || n<1 || n>Tiled) return false;
    Layout modules(n);
    std::vector<float> fractions(n);
    unsigned seen=0;
    float sum=0;
    for(int i=0;i<n;++i) {
        auto& module=modules[i];
        if(!(in>>module>>fractions[i]) || unsigned(module)>=Tiled || (seen&(1u<<module)) ||
           !(fractions[i]>0 && fractions[i]<=1)) return false;
        seen|=1u<<module;
        sum+=fractions[i];
    }
    if(std::abs(1-sum)>.0001f) return false;
    Values settings=initialValues();
    for(int i=0;i<(version>=7?OptionCount:Style);++i)
        if(!(in>>settings[i]) || unsigned(settings[i])>=3 || !choices[i].values[settings[i]]) return false;
    auto sizes=defaultSplits;
    for(auto& f:sizes) if(!(in>>f) || !(f>=.1f && f<=.9f)) return false;
    Spectrum3D::Camera view;
    if(version>=7 && (!(in>>view.yaw>>view.pitch>>view.zoom>>view.x>>view.y) || !view.valid())) return false;
    if(version==6 && layout==0 && h==122 && modules==defaults) h=defaultHeight;
    camera=view;
    splits=sizes;
    visible=show;follow=target;pre=tap;height=h;order=modules;widths=fractions;preset=layout;values=settings;focus=-1;
    return true;
}
} // namespace ghovlz
