#include "engine/StemSplit.h"
#include "dsp/Fft.h"
#include <algorithm>
#include <numbers>

namespace ghovlz {
namespace {
using Complex=std::complex<float>;

// Seven-input odd-even merge network, skipping the two last compares
// outside the median pair.
float median7(float a,float b,float c,float d,float e,float f,float g) {
    auto order=[](float& x,float& y) {
        const float lo=std::min(x,y),hi=std::max(x,y);
        x=lo; y=hi;
    };
    order(a,b);order(c,d);order(e,f);
    order(a,c);order(b,d);order(e,g);
    order(b,c);order(f,g);
    order(a,e);order(b,f);order(c,g);
    order(c,e);order(d,f);
    order(d,e);
    return d;
}

struct Slice {
    std::vector<float> magnitude;
    std::vector<Complex> spectrum;
};

// Sparse samples on each side of the current slice distinguish repeated
// kicks from a sustained bass note. A pitched note that starts abruptly
// can still have strong support on just one side.
constexpr int spacing=3;
constexpr int radius=7*spacing;
constexpr int capacity=2*radius+1;

float lowWeight(float hz) {
    const float t=std::clamp((hz-145.f)/118.f,0.f,1.f);
    return 1-t*t*(3-2*t);
}
}

StemSplit splitStems(const AnalysisAudio& a) {
    if(a.cancelled() || a.pcm.empty() || (a.channels!=1 && a.channels!=2) ||
        a.rate<8000 || a.rate>384000 || a.pcm.size()%a.channels) return {};
    a.update(0);
    const auto frames=static_cast<int64_t>(a.pcm.size()/a.channels);
    // Scale window size with sample rate to keep the time / frequency
    // tradeoff near 45 ms. Only the two output estimates and residual
    // scale with the length of the song. History is a fixed-size ring.
    int n=512;
    while(n<16384 && n*32<a.rate) n*=2;
    const int hop=n/4, bins=n/2+1;
    const int64_t slices=(frames-1)/hop+1;
    std::array<Slice,capacity> ring;
    for(auto& s:ring) {
        s.magnitude.resize(bins);
        s.spectrum.resize(n);
    }
    std::vector<float> window(n),low(bins),mask(bins);
    for(int i=0;i<n;++i)
        window[i]=.5f-.5f*std::cos(2*std::numbers::pi_v<float>*i/n);
    for(int k=0;k<bins;++k) low[k]=lowWeight(float(a.rate)*k/n);
    auto at=[&](int64_t s)->Slice& {return ring[(s+capacity*2)%capacity];};
    auto sample=[](float v){return std::isfinite(v)?v:0.f;};
    auto read=[&](int64_t slice) {
        auto& frame=at(slice);
        auto& x=frame.spectrum;
        int64_t pos=slice*hop-n/2;
        for(int j=0;j<n;++j,++pos) {
            if(pos<0 || pos>=frames) {x[j]={}; continue;}
            const auto offset=pos*a.channels;
            const float l=sample(a.pcm[offset]);
            const float r=a.channels==2?sample(a.pcm[offset+1]):0.f;
            x[j]={l*window[j],r*window[j]};
        }
        // Pack L + iR. Mirrored energies recover stereo power, including
        // opposite-polarity material. Use one symmetric real mask to
        // preserve phase and stereo placement in each separated part.
        fftRadix2(x,false);
        for(int k=0;k<bins;++k)
            frame.magnitude[k]=std::sqrt(std::norm(x[k])+std::norm(x[(n-k)%n]));
    };
    StemSplit out;
    for(auto& part:out.pcm) {
        if(a.cancelled()) return {};
        part.resize(a.pcm.size());
    }
    std::vector<Complex> drums(n),bass(n);
    for(int s=-1-radius;s<radius-1;++s) {
        if(a.cancelled()) return {};
        read(s);
    }
    for(int64_t s=-1;s<=slices+1;++s) {
        if(a.cancelled()) return {};
        if(s%8==0) a.update(.98f*float(s)/float(slices+2));
        read(s+radius);
        const auto& cur=at(s);
        const auto& mag=cur.magnitude;
        const auto& spectrum=cur.spectrum;
        std::array<const float*,7> past{},future{};
        for(int i=0;i<7;++i) {
            past[i]=at(s-spacing*(i+1)).magnitude.data();
            future[i]=at(s+spacing*(i+1)).magnitude.data();
        }
        auto axis=[](const auto& m,int k) {
            return median7(m[0][k],m[1][k],m[2][k],m[3][k],m[4][k],m[5][k],m[6][k]);
        };
        for(int k=0;k<bins;++k) {
            const float before=axis(past,k),after=axis(future,k);
            const float harmonic=.82f*std::max(before,after)+.18f*std::min(before,after);
            auto bin=[&](int delta) {return mag[std::abs(std::min(k+delta,n-k-delta))];};
            const float vertical=median7(bin(-5),bin(-3),bin(-2),mag[k],bin(2),bin(3),bin(5));
            // Vertical energy captures broadband hits. Excess over the
            // horizontal median also recovers narrow-band drum shells.
            const float excess=std::max(0.f,mag[k]-1.12f*harmonic);
            // At low frequencies a drum and a sustained bass note may
            // occupy the same few bins. Give sudden excess energy more
            // weight there, retaining the smooth horizontal floor.
            const float p=.94f*std::min(vertical,mag[k])+(.45f+1.85f*low[k])*excess;
            const float h=harmonic*(1.24f+.08f*low[k]);
            mask[k]=p*p/(p*p+h*h+1e-18f);
        }
        for(int k=0;k<n;++k) {
            const int j=std::min(k,n-k);
            const float gain=.84f*mask[j]+.08f*(mask[std::max(0,j-1)]+mask[std::min(j+1,bins-1)]);
            drums[k]=spectrum[k]*gain;
            bass[k]=spectrum[k]*((1.f-gain)*low[j]);
        }
        fftRadix2(drums,true);
        fftRadix2(bass,true);
        // Four overlapping squared Hann windows sum to 3/2, including
        // song boundaries because the first centre precedes sample 0.
        int64_t pos=s*hop-n/2;
        for(int j=0;j<n && pos<frames;++j,++pos) {
            if(pos<0) continue;
            const auto idx=pos*a.channels;
            const float gain=window[j]*(2.f/3.f);
            out.pcm[0][idx]+=drums[j].real()*gain;
            out.pcm[1][idx]+=bass[j].real()*gain;
            if(a.channels==2) {
                out.pcm[0][idx+1]+=drums[j].imag()*gain;
                out.pcm[1][idx+1]+=bass[j].imag()*gain;
            }
        }
    }
    for(size_t i=0;i<a.pcm.size();++i) {
        if((i&65535)==0 && a.cancelled()) return {};
        out.pcm[2][i]=sample(a.pcm[i])-(out.pcm[0][i]+out.pcm[1][i]);
    }
    a.update(1);
    return out;
}
} // namespace ghovlz
