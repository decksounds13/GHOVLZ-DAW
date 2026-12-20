#pragma once
#include "engine/ScopeFeed.h"
#include "dsp/Biquad.h"
#include "ui/Canvas.h"
#include "ui/ScopeStrip.h"
#include <array>
#include <complex>
#include <vector>

namespace ghovlz {

// Owned by the display. The audio thread does not touch these windows or pixels.
struct ScopeAnalysis {
    static constexpr int capacity=8192,bins=224,columns=300,bands=108;
    int fftSize=4096;
    ScopeStrip::Values options=ScopeStrip::initialValues();
    void configure(const ScopeStrip::Values& settings);
    std::array<float,bins> balance{};
    Spectrum3D surface;
    struct Point {float lufs=-120,rms=-120,peak=-120;};
    std::array<Point,300> history{};
    std::array<float,7> harmonics{};
    std::array<float,6> residual{};
    float thd=-1,fundamental=0;
    struct Levels {float peak[2]{},rms[2]{},held[2]{};int age[2]{};float last[2][3]{};};
    Levels input,output;
    explicit ScopeAnalysis(double sampleRate);
    void push(const ScopeFeed::Sample& sample,bool pre);
    float moment=-120,shortTerm=-120,integrated=-120,correlation=0;
    float frequency=0;
    int position=0;
    uint64_t frames=0;
    uint32_t gaps=0;
    double rate;
    std::array<float,bins> spectrum{},ridge{};
    Image heat;
    std::array<std::complex<float>,capacity> trace{};
    std::complex<float> recent(int offset) const {return trace[(position-1-offset)&(capacity-1)];}
private:
    void transform();
    void distortion();
    float historyPeak=0;
    double historyRms=0;
    int holdFrames=0;
    void loudnessBlock();
    int hop=0,toNext=0,block=0,count=0;
    Biquad shelf[2],cut[2];
    float decay=0,average=0;
    double energy=0,left=0,right=0,cross=0;
    int span=0;
    std::array<double,30> powers{};
    struct Cell {double sum=0;uint64_t n=0;};
    std::array<Cell,901> histogram{};
    std::vector<std::complex<float>> fft;
    std::array<float,capacity> window{};
    std::array<int,bins+1> edges{};
};
}
