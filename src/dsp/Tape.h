#pragma once

#include "dsp/Biquad.h"
#include <algorithm>
#include <cmath>

namespace ghovlz {

// Quasi-static magnetisation curve. Remove the idle bias and normalise the
// small-signal slope before applying half of the record gain as make-up.
struct TapeTransfer {
    float slope, bias, idle, scale;

    TapeTransfer(float driveDb,float biasAmount) {
        const float drive=std::pow(10.f,driveDb/20.f);
        const float k=.9f*(1+.4f*biasAmount);
        slope=k*drive;
        bias=.22f*biasAmount;
        idle=std::tanh(bias);
        scale=1.f/(k*std::sqrt(drive)*(1-idle*idle));
    }
    float operator()(float x) const {return (std::tanh(slope*x+bias)-idle)*scale;}
};

// Record loss and anti-alias filtering run at twice the playback rate.
// The low-frequency head resonance and DC rejection run at playback rate.
struct TapeTone {
    double rate;
    float bumpHz, cutoffHz, dcAlpha;
    Biquad head, loss, antiAlias;

    TapeTone(double sampleRate,int speed,float bias,float bumpDb,float lossAmount,float wear)
        :rate(sampleRate) {
        constexpr float bumps[]={50,80,120}, limits[]={16000,22000,30000};
        speed=std::clamp(speed,0,2);
        bumpHz=bumps[speed];
        cutoffHz=std::min(.46f*float(rate),
            limits[speed]*std::exp2(-2*lossAmount-.65f*wear-.45f*bias));
        head=Biquad::peak(rate,bumpHz,.78f,bumpDb);
        loss=Biquad::lowPass(2*rate,cutoffHz);
        antiAlias=Biquad::lowPass(2*rate,.43f*float(rate),.88f);
        dcAlpha=1.f-std::exp(-2.f*3.14159265f*7.f/float(rate));
    }

    float magnitude(float hz) const {
        const float s=2.f*std::sin(3.14159265f*hz/float(rate));
        const float pass=1-dcAlpha;
        const float dc=pass*s/std::sqrt(dcAlpha*dcAlpha+pass*s*s);
        return head.magnitude(rate,hz)*loss.magnitude(2*rate,hz)*antiAlias.magnitude(2*rate,hz)*dc;
    }
};

} // namespace ghovlz
