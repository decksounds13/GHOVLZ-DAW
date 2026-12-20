#pragma once
#include <array>
#include <string>
#include <vector>

namespace ghovlz {

// One RMS value per millisecond and band. No source audio is retained.
struct EnvelopeSource {
    std::array<std::vector<float>,5> levels;
    int lengthMs() const { return int(levels[0].size()); }
};
struct EnvelopeFit {
    float attackMs=5,decayMs=180,sustain=.6f,releaseMs=90;
    float attackCurve=0,decayCurve=0,releaseCurve=0;
    float onsetMs=0,gateMs=0,error=0;
    bool cropped=false;
    std::vector<float> measured;
    float level(float ms) const; // ms relative to the selection
    void measureError();
};
bool envelopeSource(const float* input,int frames,int channels,int rate,EnvelopeSource& out,std::string& error);
bool readEnvelopeSource(const std::string& path,EnvelopeSource& out,std::string& error);
bool fitEnvelope(const EnvelopeSource& source,EnvelopeFit& out,std::string& error,
                 double startMs=0,double endMs=-1,int band=0);
bool fitEnvelopeWav(const std::string& path,EnvelopeFit& out,std::string& error,
                    double startMs=0,double endMs=-1,int band=0);
} // namespace ghovlz
