#include "dsp/EnvelopeFit.h"
#include "io/WavFile.h"
#include "model/Project.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

namespace ghovlz {
namespace {
constexpr int maxFrames=4194304;
constexpr int maxMs=90000;
constexpr int minMs=16;
float held(const EnvelopeFit& f,float t) {
    if(t<=0) return 0;
    if(t<=f.attackMs) return automationShape(t/f.attackMs,f.attackCurve);
    const float d=1-std::exp(-5*(t-f.attackMs)/f.decayMs);
    return 1-(1-f.sustain)*automationShape(d,f.decayCurve);
}
float at(const EnvelopeFit& f,float t,float off) {
    t-=f.onsetMs;
    if(t<=f.gateMs) return held(f,t);
    if(t>=f.gateMs+f.releaseMs) return 0;
    return off*(1-automationShape((t-f.gateMs)/f.releaseMs,f.releaseCurve));
}

// Fit the same attack, exponential decay, sustain and note-off law used by ARC.
// A file does not carry a note-off event, so try several gate lengths. Prefer
// simpler curves when two candidates explain the measured contour equally well.
struct FitSearch {
    const std::vector<float>& y;
    int begin,end;
    float score(const EnvelopeFit& f) const {
        const int step=std::max(1,(end-begin)/1200);
        const float off=held(f,f.gateMs);
        double sum=0;
        for(int i=begin;i<end;i+=step) {
            const float d=at(f,i+.5f,off)-y[i];
            sum+=d*d;
        }
        return float(sum*step/(end-begin))+.00035f*(f.attackCurve*f.attackCurve+
            f.decayCurve*f.decayCurve+f.releaseCurve*f.releaseCurve);
    }
    EnvelopeFit solve(int first,int last,int top,float release) const {
        EnvelopeFit m;
        const float duration=float(last-first);
        m.onsetMs=float(first);
        m.attackMs=std::clamp(float(top-first)+.5f,.5f,std::min(6000.f,duration-3));
        m.releaseMs=std::clamp(release,2.f,std::min(10000.f,duration-m.attackMs));
        m.gateMs=duration-m.releaseMs;
        m.sustain=y[first+int(std::lerp(m.attackMs,m.gateMs,.7f))];
        m.decayMs=std::clamp((m.gateMs-m.attackMs)*.55f,1.f,6000.f);
        float best=score(m);
        auto tryModel=[&](const EnvelopeFit& f) {
            const float fit=score(f);
            if(fit<best) {best=fit;m=f;}
        };
        for(float ratio:{.03f,.08f,.17f,.36f,.7f,1.f,2.f}) {
            auto f=m;
            f.decayMs=std::clamp(duration*ratio,1.f,6000.f);
            tryModel(f);
        }
        for(float delta:{.20f,.11f,.06f,.03f,.015f,.007f,.003f,.0015f}) {
            for(int pass=0;pass<2;++pass) {
                for(int sign:{-1,1}) {
                    const float scale=delta*sign;
                    const float step=scale*std::min(duration,2000.f);
                    const float peak=m.onsetMs+m.attackMs,tail=m.gateMs+m.releaseMs;
                    EnvelopeFit f=m;
                    f.sustain=std::clamp(m.sustain+scale,0.f,1.f);
                    tryModel(f);
                    f=m;
                    f.decayMs=std::clamp(m.decayMs*(1+4*scale),1.f,6000.f);
                    tryModel(f);
                    f=m;
                    f.gateMs=std::clamp(m.gateMs+step,std::max(m.attackMs,tail-10000.f),std::max(m.attackMs,tail-2));
                    f.releaseMs=tail-f.gateMs;
                    tryModel(f);
                    f=m;
                    f.attackMs=std::clamp(m.attackMs+step,.5f,std::min(m.gateMs,6000.f));
                    tryModel(f);
                    f=m;
                    const float shift=std::clamp(step,-std::min(m.onsetMs,6000.f-m.attackMs),m.attackMs-.5f);
                    f.onsetMs+=shift;f.attackMs-=shift;f.gateMs-=shift;
                    if(f.onsetMs<peak && f.onsetMs<first+20) tryModel(f);
                    f=m;
                    f.releaseMs=std::clamp(m.releaseMs+step,2.f,10000.f);
                    if(f.onsetMs+f.gateMs+f.releaseMs<=float(y.size())+.01f) tryModel(f);
                    if(delta<=.11f) {
                        for(auto member:{&EnvelopeFit::attackCurve,&EnvelopeFit::decayCurve,&EnvelopeFit::releaseCurve}) {
                            f=m;
                            f.*member=std::clamp(m.*member+scale*3.f,-1.f,1.f);
                            tryModel(f);
                        }
                    }
                }
            }
        }
        return m;
    }
};
} // namespace
float EnvelopeFit::level(float ms) const {
    return at(*this,ms,held(*this,gateMs));
}
void EnvelopeFit::measureError() {
    double sum=0;
    const float off=held(*this,gateMs);
    int n=0;
    for(size_t i=0;i<measured.size();++i) {
        const float y=at(*this,float(i)+.5f,off);
        if(std::max(measured[i],y)<.01f) continue;
        const float d=measured[i]-y;
        sum+=d*d;++n;
    }
    error=float(std::sqrt(sum/std::max(1,n)));
}
bool envelopeSource(const float* input,int frames,int channels,int rate,EnvelopeSource& out,std::string& error) {
    error.clear();
    if(!input || frames<1 || frames>maxFrames || (channels!=1 && channels!=2) || rate<8000 || rate>384000 ||
        int64_t(frames)*1000>int64_t(rate)*maxMs) {
        error="Use a mono or stereo WAV up to 90 seconds and 4,194,304 frames";return false;
    }
    const int bins=int((int64_t(frames)*1000+rate-1)/rate);
    if(bins<minMs) {error="Choose at least 16 ms of audio";return false;}
    EnvelopeSource next;
    for(auto& a:next.levels) a.resize(bins);
    struct Band {
        double lo,hi,x=0,y=0;
        static double alpha(int rate,double hz) {return 1-std::exp(-6.28318530718*hz/rate);}
        Band():lo(0),hi(0) {}
        Band(int rate,double low,double high):lo(alpha(rate,low)),hi(alpha(rate,high)) {}
        double tick(double v) {
            x+=lo*(v-x);y+=hi*(v-x-y);return y;
        }
    };
    std::array<Band,3> filters[2];
    for(int ch=0;ch<channels;++ch) filters[ch]={Band(rate,35,150),Band(rate,170,1800),Band(rate,1800,6200)};
    // Two unity-peak band-pass sections emphasize the 700 Hz vowel ridge.
    // Maintain independent channel histories before combining energy.
    const double omega=6.28318530718*700/rate,alpha=std::sin(omega)/(2*3.5);
    const double b0=alpha/(1+alpha),a1=-2*std::cos(omega)/(1+alpha),a2=(1-alpha)/(1+alpha);
    struct Resonator {double z1=0,z2=0;} vowel[2][2];
    int pos=0;
    for(int i=0;i<bins;++i) {
        const int limit=std::min(frames,int((int64_t(i+1)*rate)/1000));
        const int count=(limit-pos)*channels;
        double energy[5]{};
        for(;pos<limit;++pos) for(int ch=0;ch<channels;++ch) {
            const double v=input[pos*channels+ch];
            if(!std::isfinite(v) || std::abs(v)>16384) {error="Invalid sample level";return false;}
            energy[0]+=v*v;
            for(int j=0;j<3;++j) {
                const double u=filters[ch][j].tick(v);
                energy[j+1]+=u*u;
            }
            double tone=v;
            for(auto& s:vowel[ch]) {
                const double u=b0*tone+s.z1;
                s.z1=s.z2-a1*u;
                s.z2=-b0*tone-a2*u;
                tone=u;
            }
            energy[4]+=tone*tone;
        }
        for(size_t k=0;k<next.levels.size();++k) next.levels[k][i]=float(std::sqrt(energy[k]/std::max(1,count)));
    }
    out=std::move(next);
    return true;
}
bool readEnvelopeSource(const std::string& path,EnvelopeSource& out,std::string& error) {
    WavData wav;int frames=0;
    if(!readWavPrefix(path,wav,0,frames) || frames<1 || frames>maxFrames || int64_t(frames)*1000>int64_t(wav.sampleRate)*maxMs ||
       !readWavPrefix(path,wav,maxMs/1000,frames) || size_t(frames)*wav.channels!=wav.interleaved.size()) {
        error="Use a PCM or float WAV up to 90 s and 4,194,304 frames";return false;
    }
    return envelopeSource(wav.interleaved.data(),frames,wav.channels,wav.sampleRate,out,error);
}
bool fitEnvelope(const EnvelopeSource& source,EnvelopeFit& out,std::string& error,double startMs,double endMs,int band) {
    error.clear();
    if(band<0 || band>=int(source.levels.size()) || !std::isfinite(startMs) || !std::isfinite(endMs) ||
        source.levels[band].size()>size_t(maxMs) || startMs<0 || startMs>maxMs) {
        error="Invalid selection";return false;
    }
    const auto& selected=source.levels[band];
    const int from=int(std::round(startMs));
    const int to=endMs<0?int(selected.size()):int(std::round(std::min(endMs,double(selected.size()))));
    const int n=to-from;
    if(n<minMs) {error="Select at least 16 ms";return false;}
    std::vector<float> y(n);
    const int radius=std::min(n/6,band==1?13:6);
    for(int i=0;i<n;++i) {
        double sum=0,weight=0;
        for(int j=std::max(0,i-radius);j<=std::min(n-1,i+radius);++j) {
            const float v=selected[from+j];
            if(!std::isfinite(v) || v<0 || v>65536) {error="Invalid envelope";return false;}
            const int w=radius+1-std::abs(i-j);
            sum+=double(v)*v*w;weight+=w;
        }
        y[i]=float(std::sqrt(sum/weight));
    }
    const float peak=*std::max_element(y.begin(),y.end());
    if(peak<1e-6f) {error="No audible signal in this selection";return false;}
    for(auto& v:y) v/=peak;
    int first=0,last=n;
    while(first<n && y[first]<.032f) ++first;
    while(last>first && y[last-1]<.018f) --last;
    if(last-first<8) {error="The transient is too short to fit";return false;}
    int top=first;
    while(top<last-1 && y[top]<.94f) ++top;
    FitSearch search{y,std::max(0,first-12),std::min(n,last+12)};
    EnvelopeFit best;
    float cost=std::numeric_limits<float>::max();
    for(float ratio:{.02f,.14f,.35f,.65f,.9f}) {
        auto model=search.solve(first,last,top,ratio*(last-first));
        const float c=search.score(model);
        if(c<cost) {best=model;cost=c;}
    }
    best.cropped=y.front()>.22f || y.back()>.12f;
    best.measured=std::move(y);
    best.measureError();
    out=std::move(best);
    return true;
}
bool fitEnvelopeWav(const std::string& path,EnvelopeFit& out,std::string& error,double startMs,double endMs,int band) {
    EnvelopeSource source;
    return readEnvelopeSource(path,source,error) && fitEnvelope(source,out,error,startMs,endMs,band);
}
} // namespace ghovlz
