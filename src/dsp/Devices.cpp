// Provenance: dynamics, EQ, filters and the analyzer were re-expressed from
// GHOVLZ-EQ (main, dyn/main, analyzer/main). The EQ repository does not
// publish a license file. This is an internal port of the math, not a copy
// of the original sources.
#include "dsp/Devices.h"
#include "core/Assets.h"
#include "io/WavFile.h"
#include <span>
#include <mutex>
#include <map>
#include <fstream>
#include <filesystem>
#include <bit>
#include "dsp/Tuner.h"
#include "dsp/LayerRack.h"
#include "dsp/Tape.h"
#include "dsp/PeakShape.h"
#include "dsp/DelayTime.h"
#include "dsp/Distortion.h"
#include "dsp/Arc.h"
#include "dsp/Biquad.h"
#include "dsp/Fft.h"
#include "engine/Transcribe.h"
#include <array>

#include <algorithm>
#include <cmath>
#include <atomic>
#include <complex>
#include <cstdlib>

#include "model/Project.h"

namespace ghovlz {
namespace {

constexpr float kPi = 3.14159265f;

float coeff(float ms, double sr) {
    const float sec = std::max(0.0001f, ms * 0.001f);
    return 1.f - std::exp(-1.f / (sec * static_cast<float>(sr)));
}

Param P(const char* id, const char* name, float mn, float mx, float v, float skew = 1.f) {
    Param p;
    p.id = id;
    p.name = name;
    p.minV = mn;
    p.maxV = mx;
    p.value = v;
    p.target.store(v, std::memory_order_relaxed);
    p.smoothed = v;
    p.skew = skew;
    if (p.id=="bands" || p.id=="unison" || p.id=="root" || p.id=="octaves" ||
        p.id=="mono" || p.id=="side" || p.id=="sync" || p.id.starts_with("on"))
        p.stepCount=int(mx-mn);
    return p;
}
Param Choice(const char* id, const char* name, std::vector<std::string> choices, float index) {
    Param p;
    p.id = id;
    p.name = name;
    p.choices = std::move(choices);
    p.minV = 0.f;
    p.maxV = static_cast<float>(p.choices.size() - 1);
    p.value = index;
    p.target.store(index, std::memory_order_relaxed);
    p.smoothed = index;
    return p;
}

class Utility : public Device {
    std::atomic<float> meters[3]{};
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    Utility() {
        type = "utility";
        name = "Utility";
        params = {P("gain", "Gain", -24, 24, 0), P("width", "Width", 0, 2, 1), P("mono", "Mono", 0, 1, 0)};
    }
    void prepare(double, int) override {
        for(auto& meter:meters) meter.store(0,std::memory_order_relaxed);
    }
    float reading(int index) const {
        return index>=0 && index<3 && !effectivelyBypassed() ?
            meters[index].load(std::memory_order_relaxed) : 0.f;
    }
    void process(AudioBuffer& a, MidiBuffer&) override {
        if (effectivelyBypassed() || a.channels < 2 || a.frames<1) {
            for(auto& meter:meters) meter.store(0,std::memory_order_relaxed);
            return;
        }
        const float g = dbToGain(at(0));
        const float w = at(1);
        const bool mono = at(2) >= 0.5f;
        float* l = a.ch(0);
        float* r = a.ch(1);
        double ll=0,rr=0,lr=0;
        for (int i = 0; i < a.frames; ++i) {
            float mid = 0.5f * (l[i] + r[i]);
            float side = 0.5f * (l[i] - r[i]) * w;
            if (mono)
                side = 0.f;
            l[i] = (mid + side) * g;
            r[i] = (mid - side) * g;
            ll+=double(l[i])*l[i];
            rr+=double(r[i])*r[i];
            lr+=double(l[i])*r[i];
        }
        const double energy=std::sqrt(ll*rr);
        const double correlation=energy>1.e-15?std::clamp(lr/energy,-1.,1.):0.;
        meters[0].store(float(correlation),std::memory_order_relaxed);
        meters[1].store(float(.5*std::sqrt(std::max(0.,ll+rr+2*lr)/a.frames)),std::memory_order_relaxed);
        meters[2].store(float(.5*std::sqrt(std::max(0.,ll+rr-2*lr)/a.frames)),std::memory_order_relaxed);
    }
};

class FilterDevice : public Device {
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    FilterDevice() {
        type = "filter";
        name = "Filter";
        params = {Choice("type", "Type", {"LP", "HP", "BP"}, 0),
                  P("cutoff", "Cutoff", 20, 20000, 800, 0.3f),
                  P("reso", "Reso", 0.2f, 8.f, 0.7f),
                  P("drive", "Drive", 0, 24, 0),
                  P("mix", "Mix", 0, 1, 1)};
    }
    void prepare(double sr, int) override { sampleRate = sr; z.assign(2, {}); }
    void process(AudioBuffer& a, MidiBuffer&) override {
        if (effectivelyBypassed())
            return;
        const int kind = static_cast<int>(at(0));
        const float cut = at(1);
        const float q = std::max(0.2f, at(2));
        const float drive = dbToGain(at(3));
        const float mix = at(4);
        Biquad proto = kind == 1 ? Biquad::highPass(sampleRate, cut, q)
                     : kind == 2 ? Biquad::bandPass(sampleRate, cut, q)
                                 : Biquad::lowPass(sampleRate, cut, q);
        if (static_cast<int>(z.size()) < a.channels) {
            if (rtGuardActive())
                rtGuardHit("filter-state");
            z.resize(a.channels);
        }
        for (int c = 0; c < a.channels; ++c) {
            Biquad b = proto;
            b.z1 = z[c].z1;
            b.z2 = z[c].z2;
            float* x = a.ch(c);
            for (int i = 0; i < a.frames; ++i) {
                const float dry = x[i];
                float y = b.tick(dry);
                y = std::tanh(y * drive);
                x[i] = dry * (1.f - mix) + y * mix;
            }
            z[c] = b;
        }
    }
    double sampleRate = 48000;
    std::vector<Biquad> z;
};

class Dynamics : public Device {
    // Maximum attenuation of the wet path in this block, before makeup.
    std::atomic<float> reductionDb{0};
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes()+(delay[0].capacity()+delay[1].capacity()+gainDelay.capacity())*sizeof(float); }
    float reading(int index) const {
        return index==0 && !effectivelyBypassed()?reductionDb.load(std::memory_order_relaxed):0.f;
    }
    enum Kind { Comp, Lim, Gate } kind;
    explicit Dynamics(Kind k) : kind(k) {
        if (k == Comp) {
            type = "compressor";
            name = "Glue";
            params = {P("threshold", "Threshold", -60, 0, -18), P("ratio", "Ratio", 1, 20, 4),
                      P("attack", "Attack", 0.1f, 200, 10), P("release", "Release", 5, 2000, 120),
                      P("knee", "Knee", 0, 24, 6), P("makeup", "Makeup", 0, 24, 0), P("mix", "Mix", 0, 1, 1)};
        } else if (k == Lim) {
            type = "limiter";
            name = "Limiter";
            params = {P("ceiling", "Ceiling", -24, 0, 0), P("lookahead", "Lookahead", 0, 20, 0),
                      P("release", "Release", 5, 500, 80)};
        } else {
            type = "gate";
            name = "Gate";
            params = {P("threshold", "Threshold", -80, 0, -45), P("attack", "Attack", 0.1f, 50, 1),
                      P("release", "Release", 5, 1000, 80), P("range", "Range", -80, 0, -80)};
        }
    }
    void prepare(double sr, int block) override {
        sampleRate = sr;
        env = kind == Lim ? 1.f : 0.f;
        reductionDb.store(0,std::memory_order_relaxed);
        lat = 0;
        if (kind == Lim) {
            lat = static_cast<int>(std::round(get("lookahead") * 0.001 * sr));
            const int cap = std::max(8, int(std::ceil(.02*sr)) + block + 8);
            for (auto& d : delay) {
                d.assign(cap, 0.f);
            }
            gainDelay.assign(cap, 1.f);
            w = 0;
            capN = cap;
        }
    }
    int latency() const override { return lat; }
    void process(AudioBuffer& a, MidiBuffer&) override {
        if (effectivelyBypassed() || a.channels < 1)
            return;
        if (kind == Lim)
            processLim(a);
        else if (kind == Gate)
            processGate(a);
        else
            processComp(a);
    }

    void processComp(AudioBuffer& a) {
        const float thr = at(0);
        const float ratio = std::max(1.f, at(1));
        const float atk = coeff(at(2), sampleRate);
        const float rel = coeff(at(3), sampleRate);
        const float knee = at(4);
        const float makeup = dbToGain(at(5));
        const float mix = at(6);
        float reduction=0;
        float* l = a.ch(0);
        float* r = a.channels > 1 ? a.ch(1) : l;
        for (int i = 0; i < a.frames; ++i) {
            const float peak = std::max(std::abs(l[i]), std::abs(r[i]));
            const float c = peak > env ? atk : rel;
            env += c * (peak - env);
            const float db = gainToDb(env);
            float over = db - thr;
            float gr = 0.f;
            if (knee > 0.f && over > -knee * 0.5f && over < knee * 0.5f) {
                const float x = over + knee * 0.5f;
                over = x * x / (2.f * knee);
            }
            if (over > 0.f)
                gr = over * (1.f - 1.f / ratio);
            reduction=std::max(reduction,gr);
            const float g = dbToGain(-gr) * makeup;
            const float dryL = l[i], dryR = r[i];
            l[i] = dryL * (1.f - mix) + dryL * g * mix;
            if (a.channels > 1)
                r[i] = dryR * (1.f - mix) + dryR * g * mix;
        }
        reductionDb.store(reduction,std::memory_order_relaxed);
    }
    void processGate(AudioBuffer& a) {
        const float thr = dbToGain(at(0));
        const float atk = coeff(at(1), sampleRate);
        const float rel = coeff(at(2), sampleRate);
        const float floorG = dbToGain(at(3));
        float minimum=1;
        float* l = a.ch(0);
        float* r = a.channels > 1 ? a.ch(1) : l;
        for (int i = 0; i < a.frames; ++i) {
            const float peak = std::max(std::abs(l[i]), std::abs(r[i]));
            const float target = peak >= thr ? 1.f : 0.f;
            const float c = target > env ? atk : rel;
            env += c * (target - env);
            const float g = floorG + (1.f - floorG) * env;
            minimum=std::min(minimum,g);
            l[i] *= g;
            if (a.channels > 1)
                r[i] *= g;
        }
        reductionDb.store(-gainToDb(minimum),std::memory_order_relaxed);
    }
    void processLim(AudioBuffer& a) {
        const int want = static_cast<int>(std::round(at(1) * 0.001 * sampleRate));
        lat=std::clamp(want,0,capN-1);
        const float ceiling = dbToGain(at(0));
        float minimum=1;
        const float rel = coeff(at(2), sampleRate);
        float* l = a.ch(0);
        float* r = a.channels > 1 ? a.ch(1) : l;
        for (int i = 0; i < a.frames; ++i) {
            const float peak = std::max(std::abs(l[i]), std::abs(r[i]));
            float target = 1.f;
            if (peak > ceiling && peak > 1.0e-8f)
                target = ceiling / peak;
            if (target < env)
                env = target;
            else
                env += rel * (target - env);
            const int cap = capN;
            const int read = lat <= 0 ? w : (w - lat + cap * 4) % cap;
            const float g = lat <= 0 ? env : gainDelay[read];
            minimum=std::min(minimum,g);
            const float yl = lat <= 0 ? l[i] : delay[0][read];
            const float yr = lat <= 0 ? r[i] : delay[1][read];
            delay[0][w] = l[i];
            delay[1][w] = r[i];
            gainDelay[w] = env;
            l[i] = yl * g;
            if (a.channels > 1)
                r[i] = yr * g;
            w = (w + 1) % cap;
        }
        reductionDb.store(-gainToDb(minimum),std::memory_order_relaxed);
    }

    double sampleRate = 48000;
    float env = 0.f;
    int lat = 0;
    int capN = 8;
    int w = 0;
    std::vector<float> delay[2];
    std::vector<float> gainDelay;
};

class Saturator : public Device {
    struct Stage {
        bool enabled;
        int shape;
        float gain, bias, offset, cutoff, level;
    };
    struct Channel {
        float split[2]{}, filtered[3]{}, dc[3]{};
        float previousIn=0, previousOut=0;
    };
    Channel state[2]{};
    Stage stages[3]{};
    int route=0, enabled=0;
    float split[2]{}, blocker=0;

    float stage(Channel& channel, int index, float x) const {
        const auto& s = stages[index];
        if (!s.enabled) return x;
        const float y = distortionShape(s.shape, x*s.gain + s.bias) - s.offset;
        // Remove the DC generated by asymmetric clipping before the next stage.
        float& dc = channel.dc[index];
        dc += blocker*(y-dc);
        float& lp = channel.filtered[index];
        lp += s.cutoff*(y-dc-lp);
        return lp*s.level;
    }
    float path(Channel& channel, float x, float drive) const {
        if (route==1) {
            x *= drive;
            for (int k=0;k<3;++k) x=stage(channel,k,x);
            return x;
        }
        if (route==2) {
            float sum=0;
            for (int k=0;k<3;++k) if (stages[k].enabled) sum+=stage(channel,k,x*drive);
            return sum/enabled;
        }
        // Complementary splits. A disabled band passes at unity.
        for (int k=0;k<2;++k) channel.split[k]+=split[k]*(x-channel.split[k]);
        float bands[]{channel.split[0], channel.split[1]-channel.split[0], x-channel.split[1]};
        for (int k=0;k<3;++k) if (stages[k].enabled) bands[k]=stage(channel,k,bands[k]*drive);
        return bands[0]+bands[1]+bands[2];
    }
    void stereo(float& l,float& r,float drive) {
        if (route!=4) {
            l=path(state[0],l,drive);
            r=path(state[1],r,drive);
            return;
        }
        float mid=.5f*(l+r), side=.5f*(l-r);
        if (stages[0].enabled) mid=stage(state[0],0,mid*drive);
        if (stages[1].enabled) side=stage(state[1],1,side*drive);
        const float post=(!stages[0].enabled && !stages[1].enabled) ? drive : 1.f;
        l=stage(state[0],2,(mid+side)*post);
        r=stage(state[1],2,(mid-side)*post);
    }
    void multi(AudioBuffer& a,float drive,float tone,float mix,float outG,float pole) {
        const auto coefficient=[&](float hz) {
            return 1.f-std::exp(-kPi*hz/float(sampleRate)); // 2x sample rate
        };
        blocker=coefficient(12);
        split[0]=coefficient(at(5));
        split[1]=coefficient(at(6));
        enabled=0;
        for (int k=0;k<3;++k) {
            const int base=7+6*k;
            auto& s=stages[k];
            const bool on=at(base)>.5f;
            if (on && !s.enabled)
                for(auto& ch:state) ch.dc[k]=ch.filtered[k]=0;
            s.enabled=on;
            enabled+=on;
            s.shape=int(std::round(at(base+1)));
            s.gain=dbToGain(at(base+2));
            s.bias=at(base+3);
            s.offset=distortionShape(s.shape,s.bias);
            const float cut=at(base+4);
            s.cutoff=cut>=19999.f ? 1.f : coefficient(cut);
            s.level=dbToGain(at(base+5));
        }
        for (int i=0;i<a.frames;++i) {
            const float dryL=a.ch(0)[i], dryR=a.channels>1?a.ch(1)[i]:dryL;
            // Interpolate before the whole nonlinear network, then decimate
            // with a three-tap half-band filter. History spans audio blocks.
            float ml=.5f*(state[0].previousIn+dryL), mr=.5f*(state[1].previousIn+dryR);
            float l=dryL, r=dryR;
            if (enabled) {
                stereo(ml,mr,drive);
                stereo(l,r,drive);
            }
            for (int c=0;c<std::min(2,a.channels);++c) {
                auto& ch=state[c];
                const float dry=c?dryR:dryL, wet=c?r:l;
                const float y=.25f*(ch.previousOut+wet)+.5f*(c?mr:ml);
                ch.previousIn=dry;
                ch.previousOut=wet;
                low[c]+=(1.f-pole)*(y-low[c]);
                const float tilted=y+tone*(low[c]-y);
                a.ch(c)[i]=(enabled?dry+(tilted-dry)*mix:dry)*outG;
            }
            if (a.channels==1) state[1].previousIn=dryR;
        }
    }
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    Saturator() {
        type = "saturator";
        name = "Saturator";
        params = {P("drive", "Drive", 0, 36, 6), P("tone", "Tone", -1, 1, 0),
                  P("mix", "Mix", 0, 1, 1), P("output", "Output", -24, 12, 0)};
        addDistortionControls("", [&](const auto& id, const std::string& name, float lo, float hi, float v) {
            params.push_back(P(id.c_str(),name.c_str(),lo,hi,v));
        }, [&](const auto& id, const std::string& name, std::vector<std::string> labels, int index) {
            params.push_back(Choice(id.c_str(),name.c_str(),std::move(labels),float(index)));
        });
    }
    void prepare(double sr, int) override {
        sampleRate=std::max(8000.,sr);
        for(auto& c:state) c={};
        low[0]=low[1]=0;
        route=0;
    }
    void process(AudioBuffer& a, MidiBuffer&) override {
        if (effectivelyBypassed() || a.channels<1)
            return;
        const float drive = dbToGain(at(0));
        const float tone = at(1);
        const float mix = at(2);
        const float outG = dbToGain(at(3));
        const float pole = std::exp(-2.f * kPi * 1200.f / static_cast<float>(sampleRate));
        const int routing=int(std::round(at(4)));
        if (routing!=route) {
            route=routing;
            for(auto& c:state) c={};
            low[0]=low[1]=0;
        }
        if (route) return multi(a,drive,tone,mix,outG,pole);
        const float norm = std::tanh(drive);
        for (int c = 0; c < std::min(a.channels,2); ++c) {
            float* x = a.ch(c);
            float lp = low[c];
            for (int i = 0; i < a.frames; ++i) {
                const float dry = x[i];
                float y = std::tanh(dry * drive) / std::max(0.05f, norm);
                lp = lp + (1.f - pole) * (y - lp);
                const float tilted = y + tone * (lp - y);
                x[i] = (dry * (1.f - mix) + tilted * mix) * outG;
            }
            low[c] = lp;
        }
    }
    double sampleRate = 48000;
    float low[2] {};
};

class DelayDevice : public Device {
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes()+(buf[0].capacity()+buf[1].capacity())*sizeof(float); }
    std::atomic<float> tempo{120.f};
    DelayDevice() {
        type = "delay";
        name = "Delay";
        params = {P("timeMs", "Time", 1, 2000, 375), P("feedback", "Feedback", 0, 0.95f, 0.35f),
                  P("mix", "Mix", 0, 1, 0.25f), Choice("sync","Time mode",{"Free","Sync"},0)};
    }
    void prepare(double sr, int) override {
        sampleRate = sr;
        const int n = static_cast<int>(sr * 8)+1;
        for (auto& d : buf)
            d.assign(n, 0.f);
        w = 0;
        cap = n;
    }
    void process(AudioBuffer& a, MidiBuffer&) override {
        if (effectivelyBypassed() || cap <= 0)
            return;
        const DelayTime time(at(0),at(3)>=.5f,tempo.load(std::memory_order_relaxed));
        int delaySamp = static_cast<int>(time.ms * 0.001 * sampleRate);
        delaySamp = std::clamp(delaySamp, 1, cap - 1);
        const float fb = at(1);
        const float mix = at(2);
        for (int i = 0; i < a.frames; ++i) {
            const int r = (w - delaySamp + cap) % cap;
            for (int c = 0; c < std::min(2, a.channels); ++c) {
                float* x = a.ch(c);
                const float wet = buf[c][r];
                buf[c][w] = x[i] + wet * fb;
                x[i] = x[i] * (1.f - mix) + wet * mix;
            }
            w = (w + 1) % cap;
        }
    }
    double sampleRate = 48000;
    std::vector<float> buf[2];
    int w = 0, cap = 0;
};

class Reverb : public Device {
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes()+(comb[0].capacity()+comb[1].capacity()+comb[2].capacity()+comb[3].capacity()+ap[0].capacity()+ap[1].capacity())*sizeof(float); }
    Reverb() {
        type = "reverb";
        name = "Reverb";
        params = {P("size", "Size", 0.2f, 1.f, 0.7f), P("damp", "Damp", 0, 1, 0.4f),
                  P("mix", "Mix", 0, 1, 0.25f)};
    }
    void prepare(double sr, int) override {
        sampleRate = sr;
        const int lens[4] = {1557, 1617, 1491, 1422};
        for (int i = 0; i < 4; ++i) {
            comb[i].assign(lens[i], 0.f);
            cw[i] = 0;
        }
        ap[0].assign(225, 0.f);
        ap[1].assign(556, 0.f);
        aw[0] = aw[1] = 0;
        dampState = 0.f;
    }
    void process(AudioBuffer& a, MidiBuffer&) override {
        if (effectivelyBypassed() || a.channels < 1)
            return;
        const float mix = at(2);
        const float feedback = 0.55f + 0.4f * at(0);
        const float damp = at(1);
        float* l = a.ch(0);
        float* r = a.channels > 1 ? a.ch(1) : l;
        for (int i = 0; i < a.frames; ++i) {
            const float in = 0.5f * (l[i] + r[i]);
            float s = 0.f;
            for (int k = 0; k < 4; ++k) {
                const int n = static_cast<int>(comb[k].size());
                const float y = comb[k][cw[k]];
                dampState = y * (1.f - damp) + dampState * damp;
                comb[k][cw[k]] = in + dampState * feedback;
                cw[k] = (cw[k] + 1) % n;
                s += y;
            }
            s *= 0.25f;
            for (int k = 0; k < 2; ++k) {
                const int n = static_cast<int>(ap[k].size());
                const float buf = ap[k][aw[k]];
                ap[k][aw[k]] = s + buf * 0.5f;
                s = buf - s * 0.5f;
                aw[k] = (aw[k] + 1) % n;
            }
            l[i] = l[i] * (1.f - mix) + s * mix;
            if (a.channels > 1)
                r[i] = r[i] * (1.f - mix) + s * 0.97f * mix;
        }
    }
    double sampleRate = 48000;
    std::vector<float> comb[4], ap[2];
    int cw[4] {}, aw[2] {};
    float dampState = 0.f;
};

class ModDelay : public Device {
    std::atomic<float> phase01{0};
    // Optional ARC ensemble. Keep the original chorus and its delay memory intact.
    std::vector<float> stereo[2];
    float tone[2]{}, dc[2]{}, lp=0, hp=0;
    int head=0;
    void ensemble(AudioBuffer& a,float rate,float depth,float mix) {
        const int count=int(stereo[0].size());
        const float ms=float(sampleRate)*.001f;
        for(int i=0;i<a.frames;++i) {
            phase+=2.f*kPi*rate/float(sampleRate);
            if(phase>=2.f*kPi) phase-=2.f*kPi;
            // Opposed triangle sweeps keep the pitch centre stable. Read the
            // two delay taps at fractional sample positions to avoid zipper noise.
            const float cycle=phase/(2*kPi);
            for(int c=0;c<2;++c) {
                const float x=a.ch(std::min(c,a.channels-1))[i];
                auto& line=stereo[c];
                line[head]=x;
                const float lag=ms*arcEnsembleMs(cycle,depth,c);
                const int whole=int(lag);
                const int tap=(head+count-whole)%count;
                const float wet=std::lerp(line[tap],line[tap?tap-1:count-1],lag-whole);
                tone[c]+=lp*(wet-tone[c]);
                dc[c]+=hp*(tone[c]-dc[c]);
            }
            if(++head==count) head=0;
            for(int c=0;c<std::min(2,a.channels);++c) {
                auto& dry=a.ch(c)[i];
                const float wet=a.channels>1 ? tone[c]-dc[c] : .5f*(tone[0]+tone[1]-dc[0]-dc[1]);
                dry=std::lerp(dry,wet,mix);
            }
        }
        phase01.store(phase/(2*kPi),std::memory_order_relaxed);
    }
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes()+(buf.capacity()+stereo[0].capacity()+stereo[1].capacity())*sizeof(float); }
    float reading(int index) const {
        return index==0 && !effectivelyBypassed()?phase01.load(std::memory_order_relaxed):0.f;
    }
    enum Kind { Chorus, Flanger, Phaser } kind;
    explicit ModDelay(Kind k) : kind(k) {
        if (k == Chorus) {
            type = "chorus";
            name = "Chorus";
            params = {P("rate", "Rate", 0.05f, 5, 0.4f), P("depth", "Depth", 0, 1, 0.4f), P("mix", "Mix", 0, 1, 0.4f)};
        } else if (k == Flanger) {
            type = "flanger";
            name = "Flanger";
            params = {P("rate", "Rate", 0.05f, 8, 0.25f), P("depth", "Depth", 0, 1, 0.6f),
                      P("feedback", "Feedback", 0, 0.9f, 0.4f), P("mix", "Mix", 0, 1, 0.45f)};
        } else {
            type = "phaser";
            name = "Phaser";
            params = {P("rate", "Rate", 0.05f, 8, 0.3f), P("depth", "Depth", 0, 1, 0.7f), P("mix", "Mix", 0, 1, 0.5f)};
        }
    }
    void prepare(double sr, int) override {
        sampleRate = sr;
        phase = 0.f;
        phase01.store(0,std::memory_order_relaxed);
        if(kind==Chorus && params.size()>3) {
            for(auto& line:stereo) line.assign(int(sr*.010)+3,0);
            head=0;
            tone[0]=tone[1]=dc[0]=dc[1]=0;
            lp=1-std::exp(-2*kPi*7200.f/float(sr));
            hp=1-std::exp(-2*kPi*45.f/float(sr));
        }
        buf.assign(static_cast<int>(sr * 0.1), 0.f);
        w = 0;
        for (auto& s : ap)
            s.reset();
    }
    void process(AudioBuffer& a, MidiBuffer&) override {
        if (effectivelyBypassed())
            return;
        const float rate = at(0);
        const float depth = at(1);
        const float mix = at(kind == Flanger ? 3 : 2);
        if(!stereo[0].empty() && at(3)>.5f && a.channels>0) {
            ensemble(a,rate,depth,mix);
            return;
        }
        const float fb = kind == Flanger ? at(2) : 0.f;
        for (int i = 0; i < a.frames; ++i) {
            phase += 2.f * kPi * rate / static_cast<float>(sampleRate);
            if (phase > 2.f * kPi)
                phase -= 2.f * kPi;
            const float lfo = 0.5f + 0.5f * std::sin(phase);
            for (int c = 0; c < std::min(2, a.channels); ++c) {
                float* x = a.ch(c);
                float wet = x[i];
                if (kind == Phaser) {
                    const float f = 200.f + lfo * depth * 2000.f;
                    ap[c] = Biquad::allPass(sampleRate, f, 0.7f);
                    // keep state by ticking a persistent filter: rebuild loses state.
                    // Use a one-pole allpass instead.
                    const float g = std::tan(kPi * f / static_cast<float>(sampleRate));
                    const float a = (g - 1.f) / (g + 1.f);
                    const float y = a * x[i] + apMem[c];
                    apMem[c] = x[i] - a * y;
                    wet = y;
                } else {
                    const float ms = kind == Chorus ? (7.f + lfo * depth * 12.f) : (0.5f + lfo * depth * 6.f);
                    int d = std::clamp(static_cast<int>(ms * 0.001f * sampleRate), 1, static_cast<int>(buf.size()) - 1);
                    const int r = (w - d + static_cast<int>(buf.size())) % static_cast<int>(buf.size());
                    wet = buf[r];
                    if (c == 0)
                        buf[w] = x[i] + wet * fb;
                }
                x[i] = x[i] * (1.f - mix) + wet * mix;
            }
            if (kind != Phaser)
                w = (w + 1) % static_cast<int>(buf.size());
        }
        phase01.store(phase/(2.f*kPi),std::memory_order_relaxed);
    }
    double sampleRate = 48000;
    float phase = 0.f;
    std::vector<float> buf;
    int w = 0;
    Biquad ap[2];
    float apMem[2] {};
};

class MidiFx : public Device {
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    enum Kind { Arp, Chord, Vel } kind;
    explicit MidiFx(Kind k) : kind(k) {
        if (k == Arp) {
            type = "arpeggiator";
            name = "Arpeggiator";
            params = {P("rate", "Rate", 1, 16, 8), P("octaves", "Octaves", 1, 4, 1)};
        } else if (k == Chord) {
            type = "chord";
            name = "Chord";
            params = {Choice("mode", "Mode", {"Major", "Minor", "Fifth"}, 0)};
        } else {
            type = "velocity";
            name = "Velocity";
            params = {P("scale", "Scale", 0, 2, 1), P("offset", "Offset", -64, 64, 0)};
        }
    }
    void prepare(double sr, int) override {
        sampleRate=sr;
        if(kind==Arp) {held.reserve(128); input.reserve(1024);}
        allNotesOff();
    }
    void process(AudioBuffer& audio, MidiBuffer& midi) override {
        if (effectivelyBypassed())
            return;
        if (kind == Vel) {
            const float scale = at(0);
            const int off = static_cast<int>(at(1));
            for (auto& e : midi.events) {
                if (e.isNoteOn() || e.isNoteOff()) {
                    int v = std::clamp(static_cast<int>(e.data2 * scale + off), 1, 127);
                    if (e.isNoteOff())
                        v = 0;
                    e.data2 = static_cast<uint8_t>(v);
                }
            }
            return;
        }
        if (kind == Chord) {
            const int mode = static_cast<int>(at(0));
            const int iv[3][2] = {{4, 7}, {3, 7}, {7, 12}};
            std::vector<MidiEvent> extra;
            for (const auto& e : midi.events) {
                if (e.isNoteOn() || e.isNoteOff()) {
                    for (int k = 0; k < 2; ++k) {
                        MidiEvent n = e;
                        n.data1 = static_cast<uint8_t>(std::clamp(e.data1 + iv[mode][k], 0, 127));
                        extra.push_back(n);
                    }
                }
            }
            midi.events.insert(midi.events.end(), extra.begin(), extra.end());
            return;
        }
        if(audio.frames<=0) return;
        const double quarters=4./std::max(1.f,at(0));
        const int duration=std::max(2,int(std::round(quarters*sampleRate*60./tempo.load(std::memory_order_relaxed))));
        const int octaves=std::clamp(int(at(1)),1,4);
        input.assign(midi.events.begin(),midi.events.end());
        midi.clear();
        // Keep simultaneous presses in their original order. Chord can append
        // notes to a buffer which already contains later timestamps.
        for(size_t i=1;i<input.size();++i) if(input[i].sample<input[i-1].sample) {
            const auto ev=input[i];
            size_t j=i;
            while(j && input[j-1].sample>ev.sample) {input[j]=input[j-1];--j;}
            input[j]=ev;
        }
        size_t event=0;
        int pos=0;
        while(pos<audio.frames) {
            while(event<input.size() && input[event].sample<=pos) {
                const auto& ev=input[event++];
                if(ev.isNoteOn()) {
                    if(std::find(held.begin(),held.end(),ev.data1)==held.end()) held.push_back(ev.data1);
                } else if(ev.isNoteOff()) std::erase(held,ev.data1);
                else {
                    if((ev.status&0xf0)==0xb0 && (ev.data1==120 || ev.data1==123)) held.clear();
                    midi.events.push_back(ev);
                }
            }
            if(active>=0 && (releaseIn<=0 || held.empty() || countdown<=0)) {
                midi.add(pos,0x80,uint8_t(active),0);active=-1;
            }
            if(held.empty()) {
                step=0; countdown=0;
            } else if(countdown<=0) {
                const int size=int(held.size());
                const int idx=step%(size*octaves);
                active=std::min(127,held[idx%size]+12*(idx/size));
                midi.add(pos,0x90,uint8_t(active),100);
                step=(idx+1)%(size*octaves);
                countdown=duration;
                releaseIn=duration/2;
            }
            int delta=audio.frames-pos;
            if(event<input.size() && input[event].sample<audio.frames) delta=std::min(delta,input[event].sample-pos);
            if(!held.empty()) delta=std::min(delta,countdown);
            if(active>=0) delta=std::min(delta,releaseIn);
            pos+=delta;
            if(!held.empty()) countdown-=delta;
            if(active>=0) releaseIn-=delta;
        }
    }
    void allNotesOff() override {
        held.clear();active=-1;releaseIn=step=countdown=0;
    }
    std::atomic<float> tempo{120.f};
    double sampleRate = 48000;
    std::vector<int> held;
    std::vector<MidiEvent> input;
    int step=0,countdown=0,releaseIn=0,active=-1;
};

struct Voice {
    float progress=0, releaseLevel=0;
    bool on = false;
    int note = 60;
    float vel = 0.f;
    float phase = 0.f;
    float phase2 = 0.f;
    float env = 0.f;
    int stage = 0; // 0 atk 1 dec 2 sus 3 rel
    float f1 = 0, f2 = 0;
};

class Wavetable : public Device {
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes()+voices.capacity()*sizeof(Voice); }
    Wavetable() {
        type = "wavetable";
        name = "Wavetable";
        params = {P("position", "Position", 0, 1, 0.25f), P("wave", "Wave", 0, 1, 0.2f),
                  P("unison", "Unison", 1, 8, 2), P("cutoff", "Cutoff", 40, 18000, 4000, 0.3f),
                  P("resonance", "Reso", 0.2f, 6, 0.7f), P("attack", "Attack", 0.001f, 2, 0.01f),
                  P("decay", "Decay", 0.01f, 2, 0.2f), P("sustain", "Sustain", 0, 1, 0.7f),
                  P("release", "Release", 0.01f, 3, 0.3f), P("level", "Level", 0, 1, 0.8f),
                  P("attackCurve","Attack bend",-1,1,0), P("decayCurve","Decay bend",-1,1,0), P("releaseCurve","Release bend",-1,1,0)};
    }
    void prepare(double sr, int) override { sampleRate = sr; voices.clear(); voices.resize(8); }
    std::atomic<bool> panic{false};
    void allNotesOff() override { panic.store(true); }
    void process(AudioBuffer& a, MidiBuffer& midi) override {
        if (panic.exchange(false)) for (auto& v : voices) v={};
        if (a.channels < 1)
            return;
        for (const auto& e : midi.events) {
            if (e.isNoteOn())
                noteOn(e.data1, e.data2 / 127.f);
            else if (e.isNoteOff())
                noteOff(e.data1);
        }
        if (effectivelyBypassed()) {
            midi.clear();
            return;
        }
        a.clear();
        const float level = at(9);
        const float ac=at(10),dc=at(11),rc=at(12);
        const float cut = at(3);
        const float q = at(4);
        Biquad filt = Biquad::lowPass(sampleRate, cut, q);
        const float atk = std::max(0.001f, at(5));
        const float dec = std::max(0.01f, at(6));
        const float sus = at(7);
        const float rel = std::max(0.01f, at(8));
        const int uni = std::clamp(static_cast<int>(std::round(at(2))), 1, 7);
        const float pos = at(0);
        const float wave = at(1);
        float* l = a.ch(0);
        float* r = a.channels > 1 ? a.ch(1) : nullptr;
        for (int i = 0; i < a.frames; ++i) {
            float s = 0.f;
            for (auto& v : voices) {
                if (!v.on && v.env < 1.0e-4f)
                    continue;
                if (v.stage == 0) {
                    v.progress=std::min(1.f,v.progress+1.f/(atk*float(sampleRate)));
                    v.env=automationShape(v.progress,ac);
                    if (v.progress>=1) {v.progress=0;v.stage=1;}
                } else if (v.stage == 1) {
                    v.progress+=(1-v.progress)/(dec*float(sampleRate));
                    v.env=1-(1-sus)*automationShape(v.progress,dc);
                } else if (v.stage == 3) {
                    v.progress=std::min(1.f,v.progress+1.f/std::max(1.f,v.releaseLevel*rel*float(sampleRate)));
                    v.env=v.releaseLevel*(1-automationShape(v.progress,rc));
                    if (v.env<=0) v.on=false;
                }
                const float freq = 440.f * std::pow(2.f, (v.note - 69) / 12.f);
                float acc = 0.f;
                for (int u = 0; u < uni; ++u) {
                    const float det = 1.f + (u - (uni - 1) * 0.5f) * 0.006f * (0.3f + pos);
                    float& ph = (u == 0 ? v.phase : v.phase2);
                    if (u > 1)
                        ph = v.phase * (1.f + 0.01f * u);
                    ph += freq * det / static_cast<float>(sampleRate);
                    ph -= std::floor(ph);
                    const float sine = std::sin(2.f * kPi * ph);
                    const float saw = 2.f * ph - 1.f;
                    const float sq = ph < 0.5f ? 1.f : -1.f;
                    const float tri = ph < 0.5f ? (4.f * ph - 1.f) : (3.f - 4.f * ph);
                    float w0 = sine * (1.f - wave) + saw * wave;
                    if (wave > 0.66f)
                        w0 = sq * (wave - 0.66f) * 3.f + tri * (1.f - (wave - 0.66f) * 3.f);
                    acc += w0;
                }
                s += (acc / static_cast<float>(uni)) * v.env * v.vel;
            }
            s *= level * 0.4f;
            filt.z1 = fState.z1;
            filt.z2 = fState.z2;
            s = filt.tick(s);
            fState = filt;
            l[i] = s;
            if (r)
                r[i] = s;
        }
        midi.clear();
    }
    void noteOn(int note, float vel) {
        Voice* slot = &voices[0];
        for (auto& v : voices)
            if (!v.on) { slot = &v; break; }
        slot->on = true;
        slot->note = note;
        slot->vel = std::max(0.05f, vel);
        slot->stage = 0;
        slot->env = 0.f;
        slot->progress = 0;
    }
    void noteOff(int note) {
        for (auto& v : voices)
            if (v.on && v.note == note && v.stage != 3)
                {v.stage=3; v.progress=0; v.releaseLevel=v.env;}
    }
    double sampleRate = 48000;
    std::vector<Voice> voices;
    Biquad fState;
};

#include "dsp/Sampler.inc"

#include "dsp/DrumMachine.inc"
#include "dsp/Tape.inc"
#include "dsp/Analog.inc"
#include "dsp/PeakEffects.inc"
#include "dsp/ShapeEffects.inc"
#include "dsp/StereoEffects.inc"

class DrumRack : public Device {
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    DrumRack() {
        type = "drumrack";
        name = "Drum Rack";
        params = {P("level", "Level", 0, 1, 0.9f), P("tone", "Tone", 0, 1, 0.5f)};
    }
    void prepare(double sr, int) override { sampleRate = sr; for (auto& p : pads) p = {}; }
    std::atomic<bool> panic{false};
    void allNotesOff() override { panic.store(true); }
    void process(AudioBuffer& a, MidiBuffer& midi) override {
        if (panic.exchange(false)) for (auto& v : pads) v={};
        if (a.channels < 1)
            return;
        for (const auto& e : midi.events) {
            if (e.isNoteOn() && e.data1 >= 36 && e.data1 < 44) {
                auto& p = pads[e.data1 - 36];
                p.on = true;
                p.pos = 0;
                p.vel = e.data2 / 127.f;
            }
        }
        if (effectivelyBypassed())
            return;
        a.clear();
        const float level = at(0);
        const float tone = 80.f + at(1) * 200.f;
        float* l = a.ch(0);
        float* r = a.channels > 1 ? a.ch(1) : nullptr;
        for (int i = 0; i < a.frames; ++i) {
            float s = 0.f;
            for (int k = 0; k < 8; ++k) {
                auto& p = pads[k];
                if (!p.on)
                    continue;
                const float t = p.pos / static_cast<float>(sampleRate);
                float y = 0.f;
                if (k == 0 || k == 4)
                    y = std::sin(2.f * kPi * (tone * 1.5f) * t) * std::exp(-18.f * t);
                else if (k == 1 || k == 7)
                    y = (static_cast<float>(std::rand()) / RAND_MAX * 2.f - 1.f) * std::exp(-12.f * t);
                else
                    y = std::sin(2.f * kPi * (180.f + k * 40.f) * t) * std::exp(-8.f * t);
                s += y * p.vel;
                p.pos++;
                if (t > 0.5f)
                    p.on = false;
            }
            s *= level * 0.6f;
            l[i] = s;
            if (r) r[i] = s;
        }
        midi.clear();
    }
    struct Pad { bool on = false; int pos = 0; float vel = 0; };
    double sampleRate = 48000;
    Pad pads[8];
};

class EqDevice : public Device {
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes()+spec.capacity()*sizeof(std::complex<float>)+(fir.capacity()+hist[0].capacity()+hist[1].capacity())*sizeof(float); }
    static constexpr int kBands = 8;
    EqDevice() {
        type = "eq";
        name = "EQ Eight";
        const char* names[kBands] = {"HP", "Low Shelf", "Bell", "Bell", "Bell", "Bell", "High Shelf", "LP"};
        const float freqs[kBands] = {40, 120, 400, 1000, 2500, 5000, 8000, 14000};
        const int types[kBands] = {5, 1, 0, 0, 0, 0, 2, 6};
        for (int i = 0; i < kBands; ++i) {
            const std::string n = std::to_string(i + 1);
            params.push_back(P(("on" + n).c_str(), names[i], 0, 1, (i == 2 || i == 6) ? 1.f : 0.f));
            params.push_back(Choice(("type" + n).c_str(), "Type",
                                    {"Bell", "Low Shelf", "High Shelf", "Notch", "Band Pass", "HP", "LP"},
                                    static_cast<float>(types[i])));
            params.push_back(P(("freq" + n).c_str(), "Freq", 20, 20000, freqs[i], 0.3f));
            params.push_back(P(("gain" + n).c_str(), "Gain", -18, 18, i == 2 ? 3.f : (i == 6 ? 1.5f : 0.f)));
            params.push_back(P(("q" + n).c_str(), "Q", 0.1f, 10.f, 0.7f));
        }
        params.push_back(Choice("phase", "Phase", {"Min", "Linear"}, 0));
        params.push_back(P("side", "SideCheck", 0, 1, 0));
        params.push_back(P("sideAmt", "Amount", 0, 1, 0.5f));
        params.push_back(P("sideHp", "Side HP", 20, 2000, 80, 0.4f));
        params.push_back(P("sideLp", "Side LP", 200, 18000, 8000, 0.4f));
        params.push_back(P("lfoRate", "LFO Rate", 0.01f, 8, 0.2f));
        params.push_back(P("lfoDepth", "LFO Depth", 0, 1, 0));
        designed = false;
    }
    void prepare(double sr, int block) override {
        sampleRate = sr;
        for (auto& ch : filters)
            for (auto& b : ch)
                b.reset();
        lat = get("phase") >= 0.5f ? 512 : 0;
        fir.resize(1024);spec.resize(1024);
        hist[0].assign(1024, 0.f);
        hist[1].assign(1024, 0.f);
        histPos[0] = histPos[1] = 0;
        lfoPhase = 0.f;
        band3Hz.store(0.f,std::memory_order_relaxed);
        (void)block;
        designed = false;
    }
    int latency() const override { return lat; }
    void process(AudioBuffer& a, MidiBuffer&) override {
        if (effectivelyBypassed() || a.channels < 1)
            return;
        design();
        lfoPhase=std::fmod(lfoPhase+2.f*kPi*at(45)*float(a.frames/sampleRate),2.f*kPi);
        const bool linear = at(40) >= 0.5f;
        lat = linear ? 512 : 0;
        const bool side = at(41) >= 0.5f;
        const float amt = at(42);
        if (side && a.channels > 1)
            encodeSide(a, amt, true);
        if (linear)
            processLinear(a);
        else
            processMin(a);
        if (side && a.channels > 1)
            encodeSide(a, amt, false);
    }
    void design() {
        const float lfoDepth = at(46);
        const float lfo = lfoDepth > 0.001f ? std::sin(lfoPhase) * lfoDepth : 0.f;
        for (int i = 0; i < kBands; ++i) {
            const int base = i * 5;
            const bool on = at(base) >= 0.5f;
            const int ty = static_cast<int>(at(base + 1));
            float freq = at(base + 2);
            if (i == 2)
                freq = std::clamp(freq * std::pow(2.f, lfo), 20.f, float(sampleRate*.49));
            if(i==2) band3Hz.store(on?freq:0.f,std::memory_order_relaxed);
            const float g = at(base + 3);
            const float q = std::max(0.1f, at(base + 4));
            Biquad b;
            if (!on)
                b = Biquad{};
            else if (ty == 1)
                b = Biquad::lowShelf(sampleRate, freq, q, g);
            else if (ty == 2)
                b = Biquad::highShelf(sampleRate, freq, q, g);
            else if (ty == 3)
                b = Biquad::notch(sampleRate, freq, q);
            else if (ty == 4)
                b = Biquad::bandPass(sampleRate, freq, q);
            else if (ty == 5)
                b = Biquad::highPass(sampleRate, freq, q);
            else if (ty == 6)
                b = Biquad::lowPass(sampleRate, freq, q);
            else
                b = Biquad::peak(sampleRate, freq, q, g);
            proto[i] = b;
        }
        if (at(40) >= 0.5f)
            buildIr();
        designed = true;
    }
    void processMin(AudioBuffer& a) {
        for (int c = 0; c < std::min(2, a.channels); ++c) {
            float* x = a.ch(c);
            for (int i = 0; i < a.frames; ++i) {
                float y = x[i];
                for (int b = 0; b < kBands; ++b) {
                    filters[c][b].b0 = proto[b].b0;
                    filters[c][b].b1 = proto[b].b1;
                    filters[c][b].b2 = proto[b].b2;
                    filters[c][b].a1 = proto[b].a1;
                    filters[c][b].a2 = proto[b].a2;
                    y = filters[c][b].tick(y);
                }
                x[i] = y;
            }
        }
    }
    void buildIr() {
        constexpr int N = 1024;
        std::array<Biquad,kBands> chain{};
        for (int i = 0; i < kBands; ++i)
            chain[i] = proto[i];
        std::array<float,N> ir{};
        ir[0] = 1.f;
        for (int n = 0; n < N; ++n) {
            float y = ir[n];
            for (auto& b : chain)
                y = b.tick(y);
            ir[n] = y;
        }

        for (int n = 0; n < N; ++n)
            spec[n] = ir[n];
        fftRadix2(spec, false);
        constexpr int delay = 512;
        for (int k = 0; k < N; ++k) {
            const float mag = std::abs(spec[k]);
            const float ang = -2.f * kPi * k * delay / static_cast<float>(N);
            spec[k] = std::polar(mag, ang);
        }
        fftRadix2(spec, true);
        fir.resize(N);
        for (int n = 0; n < N; ++n)
            fir[n] = spec[n].real();
    }
    void processLinear(AudioBuffer& a) {
        if (fir.empty())
            buildIr();
        const int N = static_cast<int>(fir.size());
        for (int c = 0; c < std::min(2, a.channels); ++c) {
            float* x = a.ch(c);
            auto& h = hist[c];
            if (static_cast<int>(h.size()) != N)
                h.assign(N, 0.f);
            int pos = histPos[c];
            for (int i = 0; i < a.frames; ++i) {
                h[pos] = x[i];
                float y = 0.f;
                int idx = pos;
                for (int k = 0; k < N; ++k) {
                    y += fir[k] * h[idx];
                    if (--idx < 0)
                        idx = N - 1;
                }
                x[i] = y;
                pos = (pos + 1) % N;
            }
            histPos[c] = pos;
        }
    }
    void encodeSide(AudioBuffer& a, float amount, bool into) {
        float* l = a.ch(0);
        float* r = a.ch(1);
        if (into) {
            for (int i = 0; i < a.frames; ++i) {
                const float mid = 0.5f * (l[i] + r[i]);
                const float side = 0.5f * (l[i] - r[i]);
                l[i] = mid;
                r[i] = side;
            }
            return;
        }
        const float hpHz = at(43);
        const float lpHz = at(44);
        const bool color = amount > 0.001f && (hpHz > 21.f || lpHz < 17900.f);
        if (color) {
            Biquad hp = Biquad::highPass(sampleRate, hpHz, 0.7f);
            Biquad lp = Biquad::lowPass(sampleRate, lpHz, 0.7f);
            sideHpF.b0 = hp.b0; sideHpF.b1 = hp.b1; sideHpF.b2 = hp.b2; sideHpF.a1 = hp.a1; sideHpF.a2 = hp.a2;
            sideLpF.b0 = lp.b0; sideLpF.b1 = lp.b1; sideLpF.b2 = lp.b2; sideLpF.a1 = lp.a1; sideLpF.a2 = lp.a2;
        }
        for (int i = 0; i < a.frames; ++i) {
            const float mid = l[i];
            float side = r[i];
            if (color) {
                const float filtered = sideLpF.tick(sideHpF.tick(side));
                side = side * (1.f - amount) + filtered * amount;
            }
            l[i] = mid + side;
            r[i] = mid - side;
        }
    }

    double sampleRate = 48000;
    int lat = 0;
    bool designed = false;
    std::atomic<float> band3Hz{0.f};
    float lfoPhase = 0.f;
    int histPos[2] {};
    Biquad proto[kBands];
    Biquad filters[2][kBands];
    std::vector<std::complex<float>> spec;
    std::vector<float> fir;
    std::vector<float> hist[2];
    Biquad sideHpF, sideLpF;
};

class DynDevice : public Device {
    std::atomic<float> meters[12]{};
    void clearReadings() {
        for(auto& meter:meters) meter.store(0,std::memory_order_relaxed);
    }
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes(); }
    float reading(int index) const {
        return index>=0 && index<12 && !effectivelyBypassed()?
            meters[index].load(std::memory_order_relaxed):0.f;
    }
    DynDevice() {
        type = "dyn";
        name = "MB Dynamics";
        params = {P("bands", "Bands", 1, 6, 3),
                  P("f1", "Split 1", 40, 2000, 120, 0.4f),
                  P("f2", "Split 2", 80, 8000, 2000, 0.4f),
                  P("f3", "Split 3", 200, 12000, 4000, 0.4f),
                  P("f4", "Split 4", 400, 16000, 8000, 0.4f),
                  P("f5", "Split 5", 800, 18000, 12000, 0.4f),
                  P("threshold", "Threshold", -60, 0, -18),
                  P("ratio", "Ratio", 1, 20, 4),
                  P("attack", "Attack", 0.1f, 200, 12),
                  P("release", "Release", 5, 2000, 180),
                  // The original detector used a hard knee regardless of
                  // the displayed value. Preserve that curve by default.
                  P("knee", "Knee", 0, 24, 0),
                  P("makeup", "Makeup", -12, 24, 0),
                  P("mix", "Mix", 0, 1, 1),
                  P("amount", "Amount", 0, 1, 1),
                  P("upThreshold", "Up threshold", -80, 0, -40),
                  P("upRatio", "Up ratio", 1, 20, 1),
                  P("maxBoost", "Max boost", 0, 36, 18),
                  P("floor", "Noise floor", -100, -40, -80)};
        for (const std::string prefix : {"low","mid","high"}) {
            const std::string title = prefix=="low" ? "Low " : prefix=="mid" ? "Mid " : "High ";
            auto add = [&](const char* suffix,const char* label,float low,float high,float value) {
                params.push_back(P((prefix+suffix).c_str(),(title+label).c_str(),low,high,value));
            };
            add("Down", "down dB", -24, 24, 0);
            add("Up", "up dB", -24, 24, 0);
            add("Gain", "gain dB", -24, 24, 0);
            add("Attack", "attack x", .1f, 4, 1);
            add("Release", "release x", .1f, 4, 1);
            add("Depth", "depth", 0, 1, 1);
        }
    }
    void prepare(double sr, int) override {
        sampleRate = sr;
        clearReadings();
        for (auto& row : env)
            for (auto& e : row)
                e = {};
        for (auto& row : split)
            for (auto& f : row)
                f.reset();
    }
    void process(AudioBuffer& a, MidiBuffer&) override {
        if (effectivelyBypassed() || a.channels < 1)
            return;
        const int bands = std::clamp(static_cast<int>(std::lround(at(0))), 1, 6);
        float freq[5] = {at(1), at(2), at(3), at(4), at(5)};
        for (int s = 1; s < 5; ++s)
            freq[s] = std::max(freq[s], freq[s - 1] * 1.2f);
        const float threshold = at(6);
        const float downSlope = 1.f - 1.f / std::max(1.f, at(7));
        const float attack = at(8), release = at(9);
        const float knee = std::clamp(at(10),0.f,24.f);
        const float amount = std::clamp(at(13),0.f,1.f);
        const float makeup = dbToGain(amount * at(11));
        const float mix = std::clamp(at(12),0.f,1.f);
        const float upThreshold = at(14);
        const float upSlope = 1.f - 1.f / std::max(1.f, at(15));
        const float ceiling = std::clamp(at(16),0.f,36.f);
        const float floor = std::clamp(at(17),-100.f,-40.f);
        struct Band {
            float down, up, gain, attack, release, depth;
        } settings[3];
        for (int i=0; i<3; ++i) {
            const int k = 18 + i*6;
            auto& b = settings[i];
            b.down = threshold + at(k);
            // Keep the nominal upward knee below the downward threshold.
            b.up = std::min(b.down,upThreshold + at(k+1));
            b.gain = amount * at(k+2);
            b.attack = coeff(attack * at(k+3),sampleRate);
            b.release = coeff(release * at(k+4),sampleRate);
            b.depth = amount * std::clamp(at(k+5),0.f,1.f);
        }
        if (amount == 0 || mix == 0) {clearReadings();return;}
        // Track both detector peaks across the two channels, excluding trims.
        float peaks[12]{};
        for (int c = 0; c < std::min(2, a.channels); ++c) {
            for (int s = 0; s < bands - 1; ++s) {
                Biquad lp = Biquad::lowPass(sampleRate, freq[s], 0.707f);
                split[c][s].b0 = lp.b0;
                split[c][s].b1 = lp.b1;
                split[c][s].b2 = lp.b2;
                split[c][s].a1 = lp.a1;
                split[c][s].a2 = lp.a2;
            }
            float* x = a.ch(c);
            for (int i = 0; i < a.frames; ++i) {
                const float dry = x[i];
                float rest = dry;
                float parts[6] {};
                for (int b = 0; b < bands - 1; ++b) {
                    const float low = split[c][b].tick(rest);
                    parts[b] = low;
                    rest -= low;
                }
                parts[bands - 1] = rest;
                float sum = 0.f;
                for (int b = 0; b < bands; ++b) {
                    const float peak = std::abs(parts[b]);
                    // For 4-6 bands retain the outer low/high controls and
                    // share the mid controls between the interior splits.
                    const Band& band = settings[b==0 ? 0 : b==bands-1 ? 2 : 1];
                    auto& state = env[c][b];
                    const float cf = peak > state.down ? band.attack : band.release;
                    state.down += cf * (peak - state.down);
                    const float reduction = kneeOver(gainToDb(state.down)-band.down,knee) * downSlope;
                    float boost = 0;
                    if (upSlope>0 && ceiling>0) {
                        // A separate peak follower prevents quiet passages'
                        // upward gain from overshooting the next transient.
                        state.up = std::max(peak,state.up + band.release*(peak-state.up));
                        const float level = gainToDb(state.up);
                        const float gate = std::clamp((level-floor)/12.f,0.f,1.f);
                        const float weight = gate*gate*(3.f-2.f*gate);
                        const float target = weight * std::min(ceiling,kneeOver(band.up-level,knee)*upSlope);
                        state.boost += band.attack*(target-state.boost);
                        boost = state.boost = std::min(state.boost,target);
                    } else {
                        state.up = state.boost = 0;
                    }
                    peaks[b]=std::max(peaks[b],reduction);
                    peaks[b+6]=std::max(peaks[b+6],boost);
                    sum += parts[b] * dbToGain(band.gain + band.depth*(boost-reduction));
                }
                sum *= makeup;
                x[i] = dry * (1.f - mix) + sum * mix;
            }
        }
        for(int b=0;b<6;++b) {
            const float depth=settings[b==0?0:b==bands-1?2:1].depth;
            meters[b].store(depth*peaks[b],std::memory_order_relaxed);
            meters[b+6].store(depth*peaks[b+6],std::memory_order_relaxed);
        }
    }
    static float kneeOver(float delta,float width) {
        const float half = width*.5f;
        if (delta <= -half) return 0.f;
        if (delta >= half) return delta;
        const float x = delta + half;
        return x*x / (2.f*width);
    }
    struct Detector { float down=0, up=0, boost=0; };
    double sampleRate = 48000;
    Detector env[2][6] {};
    Biquad split[2][5];
};

class Analyzer : public Device {
public:
    size_t workingBytes() const override { return sizeof(*this)+controlBytes()+spec.capacity()*sizeof(std::complex<float>)+(acc.capacity()+moment.capacity())*sizeof(float); }
    Analyzer() {
        type = "analyzer";
        name = "Analyzer";
        params = {P("gain", "Gain", -24, 24, 0)};
    }
    void prepare(double sr, int) override {
        sampleRate = sr;
        accCount = 0;
        acc.resize(2048);
        scopePos = 0;
        k1 = Biquad::highShelf(sr, 1682.f, 0.7f, 4.f);
        k2 = Biquad::highPass(sr, 38.f, 0.5f);
        momentCap = std::max(8, static_cast<int>(sr * 0.4));
        moment.assign(static_cast<size_t>(momentCap), 0.f);
        momentPos = 0;
        momentFill = 0;
        spec.assign(2048, {});
        for (auto& s : slots)
            s = {};
    }
    void process(AudioBuffer& a, MidiBuffer&) override {
        if (a.channels < 1)
            return;
        if (acc.size() < 2048)
            acc.resize(2048);
        if (spec.size() < 2048)
            spec.resize(2048);
        const float g = effectivelyBypassed() ? 1.f : dbToGain(at(0));
        float* l = a.ch(0);
        float* r = a.channels > 1 ? a.ch(1) : l;
        float peak = 0.f;
        double corrN = 0, corrL = 0, corrR = 0;
        for (int i = 0; i < a.frames; ++i) {
            l[i] *= g;
            if (a.channels > 1)
                r[i] *= g;
            const float mid = 0.5f * (l[i] + (a.channels > 1 ? r[i] : l[i]));
            acc[static_cast<size_t>(accCount++)] = mid;
            scope[scopePos] = mid;
            scopePos = (scopePos + 1) % 512;
            peak = std::max(peak, std::max(std::abs(l[i]), std::abs(a.channels > 1 ? r[i] : l[i])));
            const float kw = k2.tick(k1.tick(mid));
            if (momentCap > 0) {
                moment[static_cast<size_t>(momentPos)] = kw * kw;
                momentPos = (momentPos + 1) % momentCap;
                if (momentFill < momentCap)
                    ++momentFill;
            }
            if (a.channels > 1) {
                corrN += l[i] * r[i];
                corrL += l[i] * l[i];
                corrR += r[i] * r[i];
            }
            if (accCount >= 2048) {
                for (int n = 0; n < 2048; ++n) {
                    const float w = 0.5f * (1.f - std::cos(2.f * kPi * n / 2047.f));
                    spec[static_cast<size_t>(n)] = acc[static_cast<size_t>(n)] * w;
                }
                fftRadix2(spec, false);
                int slot = (published.load() + 1) % 3;
                if (slot == reading.load()) slot = (slot+1)%3;
                AnalyzerSnapshot& next = slots[slot];
                for (int b = 0; b < 256; ++b) {
                    const float f0 = 20.f * std::pow(1000.f, b / 256.f);
                    const float f1 = 20.f * std::pow(1000.f, (b + 1) / 256.f);
                    int i0 = std::clamp(static_cast<int>(f0 * 2048 / sampleRate), 1, 1023);
                    int i1 = std::clamp(static_cast<int>(f1 * 2048 / sampleRate), i0 + 1, 1024);
                    float m = 0.f;
                    for (int k = i0; k < i1; ++k)
                        m = std::max(m, std::abs(spec[static_cast<size_t>(k)]));
                    const float db = gainToDb(m / 512.f);
                    next.spectrum[b] = std::clamp((db + 72.f) / 72.f, 0.f, 1.f);
                }
                for (int s = 0; s < 512; ++s)
                    next.scope[s] = scope[(scopePos + s) % 512];
                const double den = std::sqrt(std::max(1e-12, corrL * corrR));
                next.correlation = a.channels > 1 ? static_cast<float>(corrN / den) : 1.f;
                double ms = 0;
                for (int s = 0; s < momentFill; ++s)
                    ms += moment[static_cast<size_t>(s)];
                ms /= std::max(1, momentFill);
                next.momentaryLufs = -0.691f + 10.f * std::log10(static_cast<float>(std::max(1e-12, ms)));
                next.peakDb = gainToDb(peak);
                published.store(slot);
                accCount = 0;
            }
        }
    }
    AnalyzerSnapshot copy() const {
        int slot;
        do { slot=published.load(); reading.store(slot); } while (slot!=published.load());
        AnalyzerSnapshot data=slots[slot];
        reading.store(-1);
        return data;
    }
    double sampleRate = 48000;
    std::vector<float> acc;
    int accCount = 0;
    std::vector<float> moment;
    int momentCap = 0, momentPos = 0, momentFill = 0;
    std::vector<std::complex<float>> spec;
    float scope[512] {};
    int scopePos = 0;
    Biquad k1, k2;
    AnalyzerSnapshot slots[3];
    mutable std::atomic<int> reading {-1};
    std::atomic<int> published {0};
};

class Missing : public Device {
public:
    Missing() { type = "missing"; name = "Missing"; }
    void prepare(double, int) override {}
    void process(AudioBuffer&, MidiBuffer&) override {}
};

} // namespace

std::unique_ptr<Device> createArcChorus() {
    auto device=std::make_unique<ModDelay>(ModDelay::Chorus);
    device->params.push_back(Choice("style","Chorus style",{"Standard","Ensemble"},0));
    return device;
}

std::unique_ptr<Device> projectSampler(const std::string& directory) {
    return std::make_unique<Sampler>(directory);
}
const std::vector<float>* customSamplerAudio(const Device& device) {
    if(auto* sampler=dynamic_cast<const Sampler*>(&device))return sampler->customAudio();
    return nullptr;
}
std::unique_ptr<Device> createDevice(const std::string& type) {
    if (isLayerRack(type)) return makeLayerRack(type,defaultRack(type=="instrumentrack"));
    if (type == "arc") return createArc();
    if (type == "utility") return std::make_unique<Utility>();
    if (type == "filter") return std::make_unique<FilterDevice>();
    if (type == "compressor") return std::make_unique<Dynamics>(Dynamics::Comp);
    if (type == "limiter") return std::make_unique<Dynamics>(Dynamics::Lim);
    if (type == "gate") return std::make_unique<Dynamics>(Dynamics::Gate);
    if (type == "tape") return std::make_unique<TapeDevice>();
    if (type == "analog") return std::make_unique<AnalogDevice>();
    if (type == "deesser") return std::make_unique<DeEsserDevice>();
    if (type == "transient") return std::make_unique<TransientDevice>();
    if (type == "autopan") return std::make_unique<AutoPanDevice>();
    if (type == "imager") return std::make_unique<ImagerDevice>();
    if (type == "clipper") return std::make_unique<ClipperDevice>();
    if (type == "crusher") return std::make_unique<CrusherDevice>();
    if (type == "saturator") return std::make_unique<Saturator>();
    if (type == "delay") return std::make_unique<DelayDevice>();
    if (type == "reverb") return std::make_unique<Reverb>();
    if (type == "chorus") return std::make_unique<ModDelay>(ModDelay::Chorus);
    if (type == "flanger") return std::make_unique<ModDelay>(ModDelay::Flanger);
    if (type == "phaser") return std::make_unique<ModDelay>(ModDelay::Phaser);
    if (type == "arpeggiator") return std::make_unique<MidiFx>(MidiFx::Arp);
    if (type == "chord") return std::make_unique<MidiFx>(MidiFx::Chord);
    if (type == "velocity") return std::make_unique<MidiFx>(MidiFx::Vel);
    if (type == "wavetable") return std::make_unique<Wavetable>();
    if (type == "sampler") return std::make_unique<Sampler>();
    if (type == "drumrack") return std::make_unique<DrumRack>();
    if (type == "beatbox") return std::make_unique<DrumMachine>();
    if (type == "eq") return std::make_unique<EqDevice>();
    if (type == "dyn") return std::make_unique<DynDevice>();
    if (type == "analyzer") return std::make_unique<Analyzer>();
    if (type == "tuner") return createTuner();
    return std::make_unique<Missing>();
}

std::vector<std::string> nativeDeviceTypes() {
    return {"utility", "eq", "dyn", "compressor", "limiter", "gate", "saturator", "filter",
            "delay", "reverb", "chorus", "flanger", "phaser", "analyzer",
            "wavetable", "sampler", "drumrack", "arpeggiator", "chord", "velocity", "arc", "beatbox", "tape", "analog",
            "deesser", "transient", "imager", "autopan", "clipper", "crusher", "effectrack", "instrumentrack", "tuner"};
}

std::string deviceDisplayName(const std::string& type) {
    if (type == "effectrack") return "Effect Rack";
    if (type == "instrumentrack") return "Instrument Rack";
    if (type == "eq") return "EQ Eight";
    if (type == "compressor") return "Glue";
    if (type == "dyn") return "MB Dynamics";
    if (type == "drumrack") return "Drum Rack";
    if (type == "arpeggiator") return "Arpeggiator";
    auto d = createDevice(type);
    return d ? d->name : type;
}

std::vector<float> eqMagnitudeDb(const Device& eq, double sampleRate, const std::vector<float>& freqs) {
    std::vector<float> out(freqs.size(), 0.f);
    if (eq.type != "eq")
        return out;
    for (size_t i = 0; i < freqs.size(); ++i) {
        float mag = 1.f;
        for (int b = 0; b < 8; ++b) {
            const std::string n = std::to_string(b + 1);
            if (eq.get("on" + n) < 0.5f)
                continue;
            const int ty = static_cast<int>(eq.get("type" + n));
            const float f = eq.get("freq" + n);
            const float g = eq.get("gain" + n);
            const float q = std::max(0.1f, eq.get("q" + n));
            Biquad bi;
            if (ty == 1) bi = Biquad::lowShelf(sampleRate, f, q, g);
            else if (ty == 2) bi = Biquad::highShelf(sampleRate, f, q, g);
            else if (ty == 3) bi = Biquad::notch(sampleRate, f, q);
            else if (ty == 4) bi = Biquad::bandPass(sampleRate, f, q);
            else if (ty == 5) bi = Biquad::highPass(sampleRate, f, q);
            else if (ty == 6) bi = Biquad::lowPass(sampleRate, f, q);
            else bi = Biquad::peak(sampleRate, f, q, g);
            mag *= bi.magnitude(sampleRate, freqs[i]);
        }
        out[i] = 20.f * std::log10(std::max(mag, 1.0e-6f));
    }
    return out;
}

void setEffectBpm(Device& device,double bpm) {
    if(isLayerRack(device.type)) {setRackTempo(device,bpm);return;}
    const auto rate=float(std::clamp(bpm,1.,999.));
    if(auto* d=dynamic_cast<DelayDevice*>(&device)) d->tempo.store(rate,std::memory_order_relaxed);
    if(auto* d=dynamic_cast<MidiFx*>(&device)) d->tempo.store(rate,std::memory_order_relaxed);
}

float shapeReading(const Device& device,int index) {
    if(auto* d=dynamic_cast<const DeEsserDevice*>(&device)) return d->reading(index);
    if(auto* d=dynamic_cast<const TransientDevice*>(&device)) return d->reading(index);
    return 0;
}
float stereoReading(const Device& device,int index) {
    if(auto* d=dynamic_cast<const ImagerDevice*>(&device)) return d->reading(index);
    if(auto* d=dynamic_cast<const AutoPanDevice*>(&device)) return d->reading(index);
    return 0;
}
float effectReading(const Device& device,int index) {
    if(auto* d=dynamic_cast<const EqDevice*>(&device)) return index==0?d->band3Hz.load(std::memory_order_relaxed):0;
    if(auto* d=dynamic_cast<const Dynamics*>(&device)) return d->reading(index);
    if(auto* d=dynamic_cast<const DynDevice*>(&device)) return d->reading(index);
    if(auto* d=dynamic_cast<const Utility*>(&device)) return d->reading(index);
    if(auto* d=dynamic_cast<const ModDelay*>(&device)) return d->reading(index);
    if(auto* d=dynamic_cast<const ClipperDevice*>(&device)) return d->reading(index);
    return 0;
}

float analogCurve(const Device& device,int band,int channel,float input) {
    if(const auto* analog=dynamic_cast<const AnalogDevice*>(&device))
        return analog->curve(band,channel,input);
    return input;
}

float drumPadLevel(const Device& device,int pad) {
    if(const auto* machine=dynamic_cast<const DrumMachine*>(&device))
        return machine->padLevel(pad);
    return 0;
}

AnalyzerSnapshot readAnalyzer(const Device& device) {
    if (const auto* a = dynamic_cast<const Analyzer*>(&device))
        return a->copy();
    return {};
}

} // namespace ghovlz
