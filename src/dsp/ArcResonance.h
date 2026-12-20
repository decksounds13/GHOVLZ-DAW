#pragma once
#include <algorithm>
#include <cmath>
#include <complex>

namespace ghovlz {
// Shared coefficient law for the oscillator filters and the editor response.
// Vowel uses parallel formants, Room a pair of damped fractional delays.
// All memory belongs to the voice. Changing modes never allocates.
struct ArcResonance {
    static constexpr float pi=3.14159265359f;
    struct Params {
        float g[3]{},k[3]{},length[2]{},feedback=0;
        Params(int mode,float hz,float q,float sr) {
            if(mode==6) {
                const float ratio[]={1.f,1.24f,3.48f};
                const float width[]={1.f,1.22f,1.66f};
                for(int i=0;i<3;++i) {
                    g[i]=std::tan(pi*std::min(.44f,hz*ratio[i]/sr));
                    k[i]=(.53f-.466f*q)*width[i];
                }
            } else {
                length[0]=std::clamp(sr/hz,2.f,254.f);
                length[1]=std::clamp(sr/(1.37f*hz),2.f,254.f);
                feedback=.2f+.724f*q;
            }
        }
    };
    static constexpr float weight[3]{.63f,.37f,.43f};
    struct Band {float s=0,l=0;} band[3];
    struct Delay {
        float line[256]{},memory=0;
        unsigned write=0;
        float tick(float x,float d,float feedback) {
            unsigned j=unsigned(d);
            float a=line[(write-j)&255],b=line[(write-j-1)&255];
            float delayed=a+(b-a)*(d-j);
            memory+=.71f*(delayed-memory);
            line[write++&255]=x+memory*feedback;
            return delayed;
        }
    } echo[2];
    float tick(int mode,float x,const Params& p) {
        if(mode==6) {
            float sum=0;
            for(int i=0;i<3;++i) {
                auto& z=band[i];
                float g=p.g[i],k=p.k[i];
                float b=(z.s+g*(x-z.l))/(1+g*(g+k));
                float l=z.l+g*b;
                z.s=2*b-z.s;z.l=2*l-z.l;
                sum+=weight[i]*(2.5f*k)*b;
            }
            return sum;
        }
        float a=echo[0].tick(x,p.length[0],p.feedback);
        float b=echo[1].tick(x,p.length[1],p.feedback);
        return .39f*x+(.6f*a-.4f*b)*(.98f-.62f*p.feedback);
    }
    // Small-signal response, without the drive stage.
    static float magnitude(int mode,float hz,float q,float f,float sr=48000) {
        using C=std::complex<float>;
        const Params p(mode,hz,q,sr);
        if(mode==6) {
            C sum{};
            for(int i=0;i<3;++i) {
                float r=std::tan(pi*f/sr)/p.g[i];
                sum+=weight[i]*C{0,2.5f*p.k[i]*r}/C{1-r*r,p.k[i]*r};
            }
            return std::abs(sum);
        }
        const float omega=-2*pi*f/sr;
        const C z=std::polar(1.f,omega);
        auto response=[&](float d) {
            const float t=d-std::floor(d);
            C tap=std::polar(1.f,omega*std::floor(d))*((1-t)+t*z);
            return tap/(1.f-p.feedback*.71f*tap/(1.f-.29f*z));
        };
        return std::abs(.39f+(.6f*response(p.length[0])-.4f*response(p.length[1]))*(.98f-.62f*p.feedback));
    }
};
} // namespace ghovlz
