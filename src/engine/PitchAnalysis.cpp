#include "engine/Transcribe.h"
#include "dsp/Fft.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace ghovlz {
namespace {
constexpr int size=1024;
using Stereo=std::complex<float>;

// Decimate to roughly 8 kHz, preserving bass resolution without doing
// full-rate FFTs. Only the input window and one spectrum are kept in memory.
struct Spectrum {
    const AnalysisAudio& source;
    const int stride;
    const double hz;
    std::array<Stereo,size> ring{};
    std::array<float,size> window{};
    std::vector<float> taps;
    std::vector<Stereo> data=std::vector<Stereo>(size);
    std::array<float,size/2> power{};
    int64_t next=0;

    explicit Spectrum(const AnalysisAudio& a)
        : source(a),stride(std::max(1,a.rate/8000)),hz(double(a.rate)/stride/size) {
        constexpr double pi=std::numbers::pi;
        for(int i=0;i<size;++i) window[i]=float(.5-.5*std::cos(2*pi*i/size));
        // Symmetric anti-alias FIR with unity DC gain. The tap center
        // coincides with the timestamp, including near the song boundaries.
        if(stride==1) {taps.push_back(1.f);return;}
        const int half=4*stride;
        double sum=0;
        for(int i=-half;i<=half;++i) {
            const double x=.8*pi*i/stride;
            const double h=(i?std::sin(x)/x:1.)*(.5+.5*std::cos(pi*i/half));
            taps.push_back(float(h));
            sum+=h;
        }
        for(auto& tap:taps) tap/=float(sum);
    }
    void read(int64_t center) {
        const int64_t frames=int64_t(source.pcm.size()/source.channels);
        for(;next<center+size/2;++next) {
            int64_t frame=next*stride-int64_t(taps.size()/2);
            float l=0,r=0;
            for(float tap:taps) {
                if(frame>=0 && frame<frames) {
                    const auto pos=size_t(frame)*source.channels;
                    l+=source.pcm[pos]*tap;
                    if(source.channels==2) r+=source.pcm[pos+1]*tap;
                }
                ++frame;
            }
            ring[next%size]={std::isfinite(l)?l:0.f,std::isfinite(r)?r:0.f};
        }
        for(int i=0;i<size;++i) {
            const auto sample=center+i-size/2;
            data[i]=sample<0?Stereo{}:ring[sample%size]*window[i];
        }
        fftRadix2(data,false);
        // Pack L and R as real and imaginary samples in one transform.
        // Fold conjugate bins to sum channel powers without phase cancellation.
        const float scale=8.f/(size*size*source.channels);
        for(int i=1;i<size/2;++i)
            power[i]=(std::norm(data[i])+std::norm(data[size-i]))*scale;
    }
};

struct Peak {
    int pitch=-1;
    float level=0;
    double bin=0;
};
using Parts=std::array<Peak,2>;

// One dominant source per register. Demand both a narrow peak and
// contrast against its neighborhood to reject broadband percussion.
Parts candidates(const Spectrum& s,const Parts& previous,float sensitivity) {
    Parts result{};
    std::array<float,2> best{};
    const auto& p=s.power;
    const int end=std::min(size/2-3,int(1700/s.hz));
    const float loudest=*std::max_element(p.begin()+2,p.begin()+end+1);
    const float relative=.21f-.17f*sensitivity;
    const float floor=std::max(1e-8f,loudest*relative*relative);
    for(int k=3;k<=end;++k) {
        if(p[k]<floor || p[k]<p[k-1] || p[k]<=p[k+1]) continue;
        if(std::max(p[k-2],p[k+2])>p[k]*(.15f+.25f*sensitivity)) continue;
        float noise=0;int count=0;
        for(int j=std::max(2,k-14);j<=std::min(size/2-1,k+14);++j)
            if(std::abs(j-k)>2) {noise+=std::min(p[j],p[k]);++count;}
        if(noise*(13-9*sensitivity)>count*p[k]) continue;

        // Parabolic interpolation on the log spectrum resolves semitones
        // even when neighboring bass notes share their strongest FFT bin.
        const double a=std::log(std::max(1e-20f,p[k-1]));
        const double b=std::log(p[k]);
        const double c=std::log(std::max(1e-20f,p[k+1]));
        const double bin=k+.5*(a-c)/std::min(-1e-9,a+c-2*b);
        const double midi=69+12*std::log2(bin*s.hz/440.);
        int pitch=int(std::round(midi));
        if(pitch<21 || pitch>92) continue;
        const int line=pitch<=50?0:1;
        const auto& prior=previous[line];
        if(std::abs(prior.pitch-midi)<.63) pitch=prior.pitch;
        const float level=std::sqrt(p[k]);
        // Don't transcribe a weaker overtone of an already detected note
        // as another instrument. Strong independent peaks may share a series.
        auto partial=[&](const Peak& lower) {
            if(lower.level*.67f<level || lower.pitch<0) return false;
            const double n=std::round(bin/lower.bin);
            return n>=2 && n<=12 && std::abs(bin-n*lower.bin)<std::max(.45,.012*bin);
        };
        if(partial(result[0]) || partial(result[1])) continue;
        float score=level*(pitch==prior.pitch?1.18f:1.f);
        for(int h=2;h<=4;++h) {
            const int harmonic=int(std::round(h*bin));
            if(harmonic<size/2) score+=.4f*std::min(level,std::sqrt(p[harmonic]));
        }
        if(score>best[line]) {
            best[line]=score;
            result[line]={pitch,level,bin};
        }
    }
    return result;
}

// Bridge short dropouts or stray pitches. A sustained change starts from
// its first observed frame rather than when it crosses the duration gate.
struct Line {
    std::vector<Note>& notes;
    double hopQ,endQ;
    int minimum;
    int pitch=-1;
    int64_t first=0,last=0;
    int hits=0;
    float peak=0;

    void finish() {
        if(hits>=minimum) {
            const double start=std::max(0.,(first-.5)*hopQ);
            const double end=std::min(endQ,(last+.5)*hopQ);
            if(end>start) notes.push_back({start,end-start,pitch,
                std::clamp(.12f+1.1f*std::sqrt(peak),.12f,1.f)});
        }
        pitch=-1;peak=0;hits=0;
    }
    void push(int64_t i,Peak candidate) {
        if(candidate.pitch<0) {if(i-last>2) finish();return;}
        if(pitch!=candidate.pitch) {
            finish();
            pitch=candidate.pitch;first=i;
        }
        last=i;++hits;
        peak=std::max(peak,candidate.level);
    }
};
}

PitchedParts analyzePitches(const AnalysisAudio& audio) {
    PitchedParts out;
    if(audio.cancelled() || audio.channels<1 || audio.channels>2 ||
       audio.rate<4000 || audio.rate>768000 || !(audio.bpm>0) ||
       !std::isfinite(audio.bpm) || !std::isfinite(audio.sensitivity)) return out;
    const int64_t frames=int64_t(audio.pcm.size()/audio.channels);
    const float sensitivity=std::clamp(audio.sensitivity,0.f,1.f);
    Spectrum spectrum(audio);
    const int hop=std::max(1,audio.rate/spectrum.stride/80);
    const double qPerFrame=audio.bpm/(60.*audio.rate);
    const double step=hop*spectrum.stride*qPerFrame;
    const int minimum=9-int(std::round(sensitivity*5));
    Line bass{out.bass,step,frames*qPerFrame,minimum+1};
    Line melody{out.melody,step,frames*qPerFrame,minimum};
    Parts prior{};
    for(int64_t i=0;i*hop*spectrum.stride<frames;++i) {
        if(audio.cancelled()) return {};
        if(i%16==0) audio.update(float(i*hop*spectrum.stride)/frames);
        spectrum.read(i*hop);
        prior=candidates(spectrum,prior,sensitivity);
        bass.push(i,prior[0]);
        melody.push(i,prior[1]);
    }
    bass.finish();melody.finish();
    audio.update(1);
    return out;
}
} // namespace ghovlz
