#include "dsp/WaveModifiers.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace ghovlz {
namespace {
using L=WaveLayer;
bool valid(const WaveModifier& layer) {
    auto unit=[](float v){return v>=0 && v<=1;};
    return unsigned(layer.type)<waveLayerNames.size() && layer.first>=0 && layer.last<=255 &&
        layer.first<=layer.last && unit(layer.start) && unit(layer.end) && unit(layer.mix);
}
float noise(uint32_t& state) {
    state^=state<<13;state^=state>>17;state^=state<<5;
    return float(state>>8)*(1.f/8388608)-1;
}
float peak(float harmonic,float center,float width) {
    float t=(harmonic-center)/width;
    return 1/(1+t*t);
}
void spectral(WaveFrame& wave,L type,float amount) {
    auto bins=waveSpectrum(wave);
    const float center=std::exp2(1+7*amount);
    // U, O, A, E, I. Centers are partial numbers, so the vowel transposes.
    constexpr float formants[][3]={{5,13,39},{7,15,42},{12,20,41},{8,30,44},{5,36,48}};
    const int a=std::min(3,int(amount*4));
    float f[3]{};
    for(int i=0;i<3;++i) f[i]=std::lerp(formants[a][i],formants[a+1][i],amount*4-a);
    auto seed=uint32_t(0xf437a911);
    bins.amplitude[0]=0;
    for(int k=1;k<=1024;++k) {
        float gain=1;
        switch(type) {
        case L::Vowel:
            gain=.025f+3*peak(k,f[0],1.45f)+2.65f*peak(k,f[1],2.f)+.95f*peak(k,f[2],3.25f);
            break;
        case L::Resonance:
            // An uneven series of resonances forms a metallic, diffuse tail inside the cycle.
            gain=.04f;
            for(float r:{1.f,1.4142f,1.73f,2.27f,3.41f}) gain+=4*peak(k,r*center,.65f+center*.027f)/r;
            bins.phase[k]+=1.8f*noise(seed);
            break;
        case L::Bandpass:gain=.008f+3.f*peak(k,center,std::max(1.f,.23f*center));break;
        case L::Comb:gain=1.f+.94f*std::cos(k*2*std::numbers::pi_v<float>/center);break;
        case L::Tilt:gain=std::clamp(std::pow(k/16.f,(amount-.5f)*2.f),.04f,24.f);break;
        case L::Disperse:bins.phase[k]+=amount*noise(seed)*std::numbers::pi_v<float>;break;
        default:break;
        }
        bins.amplitude[k]*=gain;
    }
    wave=waveFromSpectrum(bins);
    if(type!=L::Disperse) processWaveFrame(wave,WaveOp::Normalize);
}
}
WaveModifier newWaveModifier(WaveLayer type) {
    WaveModifier m{type};
    switch(type) {
    case L::Noise:m.start=.18f;m.end=.68f;break;
    case L::Drive:m.start=.53f;m.end=.88f;break;
    case L::Vowel:m.start=.08f;m.end=.92f;break;
    case L::Bandpass:case L::Lowpass:case L::Resonance:case L::Comb:
        m.start=.25f;m.end=.64f;break;
    case L::Tilt:m.start=.4f;m.end=.75f;break;
    case L::Highpass:m.start=.1f;m.end=.34f;break;
    case L::Sync:case L::Fold:case L::Shift:case L::Disperse:
        m.start=0;m.end=.67f;break;
    default:m.start=m.end=1;break;
    }
    return m;
}
bool validWaveModifiers(const WaveTable& table) {
    return table.modifiers.size()<=waveLayerLimit &&
        std::all_of(table.modifiers.begin(),table.modifiers.end(),valid);
}
void processWaveModifier(WaveFrame& samples,const WaveModifier& layer,int frame) {
    if(!valid(layer) || !layer.enabled || frame<layer.first || frame>layer.last || layer.mix==0) return;
    const auto dry=samples;
    const float t=float(frame-layer.first)/std::max(1,layer.last-layer.first);
    const float amount=std::lerp(layer.start,layer.end,t);
    float mix=layer.mix;
    if(layer.type==L::Noise) {
        // Adjacent cycles share most of their noise, avoiding frame-rate crackle.
        uint32_t a=0xa7e43e5du+uint32_t(frame/32)*0x9e3779b9u,b=a+0x9e3779b9u;
        float blend=(frame%32)/32.f;
        for(float& v:samples) v=std::lerp(v,std::lerp(noise(a),noise(b),blend),amount);
    } else if(layer.type==L::Drive) processWaveFrame(samples,WaveOp::Drive,amount);
    else if(layer.type<=L::Disperse) spectral(samples,layer.type,amount);
    else {
        using Op=WaveOp;
        constexpr Op ops[]{Op::Fold,Op::Sync,Op::Lowpass,Op::Highpass,Op::Odd,Op::Even,Op::Crush,Op::Shift,
            Op::Invert,Op::Mirror,Op::Reverse,Op::Smooth,Op::Align,Op::Seam,Op::RemoveDC,Op::Normalize};
        const auto op=ops[int(layer.type)-int(L::Fold)];
        if(op==Op::Odd || op==Op::Even || op==Op::Invert || op==Op::Mirror || op==Op::Reverse ||
           op==Op::Align || op==Op::RemoveDC || op==Op::Normalize) mix*=amount;
        processWaveFrame(samples,op,amount);
    }
    if(mix<1) for(size_t i=0;i<samples.size();++i) samples[i]=std::lerp(dry[i],samples[i],mix);
}
bool renderWaveModifiers(WaveTable& table) {
    if(!validWaveModifiers(table)) return false;
    if(!table.sourceKeys.empty()) {
        table.keys=std::move(table.sourceKeys);
        table.sourceKeys.clear();
    }
    if(table.modifiers.empty()) {table.editSource=false;return true;}
    if(table.keys.empty()) return false;
    if(table.editSource || std::none_of(table.modifiers.begin(),table.modifiers.end(),
        [](const auto& m){return m.enabled && m.mix>0;})) return true;
    WaveTable source;
    source.morph=table.morph;
    source.keys.swap(table.keys);
    // Bake each position once, including in-between cycles and exact range edges.
    // No spectral transforms, random generators or allocations run on playback.
    for(int i=0;i<=255;++i) {
        auto wave=sampleWaveFrame(source,i);
        for(const auto& modifier:table.modifiers) processWaveModifier(wave,modifier,i);
        table.keys.emplace(i,std::move(wave));
    }
    table.sourceKeys.swap(source.keys);
    return true;
}
void flattenWaveModifiers(WaveTable& table) {
    table.sourceKeys.clear();
    table.modifiers.clear();
    table.editSource=false;
}
} // namespace ghovlz
