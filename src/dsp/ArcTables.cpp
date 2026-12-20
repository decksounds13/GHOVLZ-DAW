#include "dsp/ArcTables.h"
#include "dsp/Fft.h"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <complex>

namespace ghovlz {
namespace {
constexpr int factories=16;
constexpr float tau=6.283185307179586f;
constexpr int cycle=2048;
using Complex=std::complex<float>;
using Spectrum=std::vector<Complex>;

float peak(float x,float center,float width) {
    const float d=(x-center)/width;
    return std::exp(-.5f*d*d);
}

// Each source is an editable set of single cycles. Moving resonances are
// expressed in harmonics so the character follows the played pitch.
WaveFrame factoryFrame(int bank,float t) {
    WaveFrame wave{};
    if(bank<=3 || bank>=10) {
        Spectrum bins(cycle);
        const auto vowel=[&](const std::array<float,5>& frequencies) {
            const int i=std::min(3,int(t*4));
            return std::lerp(frequencies[i],frequencies[i+1],t*4-i);
        };
        const float first=vowel({3.1f,5.2f,8.2f,5.3f,2.8f});
        const float second=vowel({7.5f,8.7f,12.8f,18.2f,23.8f});
        for(int k=1;k<=384;++k) {
            const float h=float(k);
            const bool odd=k%2!=0;
            float gain=0,angle=0;
            switch(bank) {
                case 0: {
                    // Sine, triangle, ramp, square and narrow pulse.
                    const float triangle=odd?(k%4==1?1.f:-1.f)/(h*h):0;
                    if(t<.25f) gain=std::lerp(k==1?1.f:0.f,triangle,t*4);
                    else if(t<.5f) gain=std::lerp(triangle,1/h,t*4-1);
                    else if(t<.75f) gain=std::lerp(1/h,odd?1/h:0.f,t*4-2);
                    else {
                        const float width=.5f-(t-.75f)*1.55f;
                        gain=std::sin(h*tau*.5f*width)/h;
                        angle=h*tau*(.5f-width)*.5f+(odd && k%4==3?tau*.5f:0);
                    }
                    break;
                }
                case 1: {
                    const float center=2.7f+18*t*t;
                    gain=(k==1?.29f:0.f)+(odd?1.f:.17f)*
                         (peak(h,center,.92f+1.25f*t)+.26f*peak(h,center*2.65f,2.8f));
                    break;
                }
                case 2:
                    gain=(k==1?.45f:0.f)+peak(h,first,1.05f)+.74f*peak(h,second,1.45f)+
                         .23f*peak(h,27+3*t,2.1f);
                    angle=.14f*h;
                    break;
                case 3:
                    gain=(k==1?.38f:0.f)+(k%3==0?.28f:1.f)*
                         (peak(h,3+9*t,1.3f)+.86f*peak(h,23-12*t,2.5f)+.37f*peak(h,47-20*t,4));
                    angle=.45f*std::sin(.21f*h*h);
                    break;
                case 10:
                    gain=(odd?1.f:.12f*t)*std::exp(-h/(3+24*t))*(1+4*peak(h,4+13*t,1.4f))/h;
                    break;
                case 13: case 14: case 15: {
                    // Phase-coherent at the start, increasingly noisy through the sweep.
                    // Hash each partial independently to keep the factory data repeatable.
                    unsigned seed=k*0x9e3779b9u+bank*0x7f4a7c15u;
                    seed^=seed>>16;seed*=0x7feb352du;seed^=seed>>15;
                    const float jitter=float(seed&0xffffu)/65535.f;
                    angle=tau*(jitter-.5f)*(.24f+.76f*t)+t*(int(seed>>28)-8);
                    if(bank==13) {
                        gain=(.15f+.85f*jitter)*(peak(h,5+15*t,1+6*t)+.7f*peak(h,14+46*t,2+13*t)+
                             .36f*peak(h,84+65*t,27)*t+.018f*std::exp(-h/110));
                    } else if(bank==14) {
                        gain=.16f*peak(h,6.5f,1.25f)+peak(h,10+9*t,1.65f)+.58f*peak(h,12+10*t,2.8f)+
                            .34f*peak(h,36+30*t,7.2f)+(.025f+.12f*t)*jitter*std::exp(-h/185);
                        angle=.56f*angle;
                    } else {
                        gain=((odd?.26f:1.f)*(.12f+.88f*jitter)*std::exp(-h/(6.f+70*t))+
                              .75f*peak(h,8+42*t,3.5f))*(1+.85f*std::sin(h*.89f+12*t));
                    }
                    break;
                }
                case 11:
                    gain=odd?std::exp(-h/(1.6f+60*t*t))/std::sqrt(h):0;
                    angle=.8f*t*std::sin(h*.62f);
                    break;
            }
            bins[k]=Complex(gain*std::sin(angle),-gain*std::cos(angle));
            bins[cycle-k]=std::conj(bins[k]);
        }
        fftRadix2(bins,true);
        for(int i=0;i<cycle;++i) wave[i]=bins[i].real();
    } else {
        const float steps=std::round(2+26*(1-t)*(1-t));
        for(int i=0;i<cycle;++i) {
            const float x=float(i)/cycle,p=tau*x;
            switch(bank) {
                case 4: wave[i]=std::sin(p+(1.1f+9*t)*std::sin(2*p+.48f*t*std::sin(5*p)));break;
                case 5: wave[i]=.28f*std::sin(p)+std::sin(3*p+3.6f*t*std::sin(7*p))
                                  +.26f*std::sin(5*p+1.7f*t*std::sin(13*p));break;
                case 6: wave[i]=std::round(steps*(.77f*std::sin(p)+.23f*std::sin(3*p+.5f*t)))/steps;break;
                case 7: wave[i]=.3f*std::sin(p)+std::sin(p*(1+9*t))*(.5f-.5f*std::cos(p));break;
                case 8: wave[i]=std::tanh((1+2*t)*(2*x-1)+.6f*t*std::sin(2*p));break;
                case 9: wave[i]=std::tanh((std::cos(p)-std::cos(tau*(.24f-.21f*t)))*(8+24*t));break;
            }
        }
    }
    double dc=0;
    for(float x:wave) dc+=x;
    float top=0;
    for(auto& x:wave) {x-=float(dc/cycle);top=std::max(top,std::abs(x));}
    for(auto& x:wave) x*=.96f/std::max(top,1.e-7f);
    return wave;
}

// Mip level zero retains 512 harmonics. Each octave removes the upper
// half, shrinking the cycle as well. A guard sample wraps interpolation.
constexpr int levels=10;
constexpr int sizeAt(int level) {return std::max(64,cycle>>level);}
constexpr auto offsets=[] {
    std::array<int,levels+1> values{};
    for(int i=0;i<levels;++i) values[i+1]=values[i]+sizeAt(i)+1;
    return values;
}();
struct Frame {
    std::array<float,offsets.back()> data;
    void build(const WaveFrame& source,Spectrum& bins,Spectrum& partial) {
        for(int i=0;i<cycle;++i) bins[i]=source[i];
        fftRadix2(bins,false);
        for(int level=0;level<levels;++level) {
            const int n=sizeAt(level),harmonics=512>>level;
            partial.assign(n,Complex{});
            // No DC or Nyquist component. Shorter inverse transforms need
            // a matching gain correction to preserve the fundamental.
            const float scale=float(n)/cycle;
            for(int k=1;k<=harmonics;++k) {
                partial[k]=bins[k]*scale;
                partial[n-k]=std::conj(partial[k]);
            }
            fftRadix2(partial,true);
            auto* samples=data.data()+offsets[level];
            for(int i=0;i<n;++i) samples[i]=partial[i].real();
            samples[n]=samples[0];
        }
    }
    float at(int level,float phase) const {
        const float x=phase*sizeAt(level);
        const int i=std::min(int(x),sizeAt(level)-1);
        const auto* s=data.data()+offsets[level]+i;
        return s[0]+(x-i)*(s[1]-s[0]);
    }
};
struct Span {
    int first=0,second=0;
    float start=0,scale=0;
};
struct Table {
    std::vector<Frame> frames;
    std::array<Span,256> intervals{};
    void build(const WaveTable& source) {
        Spectrum bins(cycle),partial;
        partial.reserve(cycle);
        std::vector<int> keys;
        // Linear and hold modes can use the sparse keyframes directly.
        // Spectral transforms are baked at each integer frame off-thread.
        const bool spectral=source.morph>=2 && source.keys.size()>1;
        if(spectral) {
            for(int i=source.keys.begin()->first;i<=source.keys.rbegin()->first;++i) keys.push_back(i);
        } else for(const auto& [k,_]:source.keys) keys.push_back(k);
        frames.resize(keys.size());
        for(size_t i=0;i<keys.size();++i) {
            const int k=keys[i];
            if(spectral) frames[i].build(sampleWaveFrame(source,k),bins,partial);
            else frames[i].build(source.keys.at(k),bins,partial);
        }
        int a=0;
        for(int i=0;i<256;++i) {
            while(a+1<int(keys.size()) && i>=keys[a+1]) ++a;
            if(source.morph==0 || i<keys.front() || a+1==int(keys.size()))
                intervals[i]={a,a,0,0};
            else intervals[i]={a,a+1,float(keys[a]),1.f/(keys[a+1]-keys[a])};
        }
    }
    size_t bytes() const {return sizeof(*this)+frames.capacity()*sizeof(Frame);}
    float at(float position,float phase,float speed) const {
        // ARC takes two oscillator steps per output sample. Start the
        // crossfade one octave before a level would reach output Nyquist.
        if(speed>=.25f) return 0;
        const float ratio=speed*2048.f;
        int level=0;
        float fade=0;
        if(ratio>.5f) {
            const auto bits=std::bit_cast<uint32_t>(ratio);
            level=int(bits>>23)-126;
            fade=float(bits&0x7fffffu)*(1.f/8388608.f);
        }
        const float key=position*255.f;
        const auto& s=intervals[int(key)];
        const float mix=(key-s.start)*s.scale;
        auto read=[&](int mip) {
            const float a=frames[s.first].at(mip,phase);
            if(s.first==s.second) return a;
            return a+mix*(frames[s.second].at(mip,phase)-a);
        };
        const float low=read(level);
        if(level==levels-1) return low*std::min(1.f,(.25f-speed)*40.f);
        return fade>0?low+fade*(read(level+1)-low):low;
    }
};

struct Catalog {
    std::array<WaveTable,factories> sources;
    std::array<Table,factories> playback;
    Catalog() {
        for(int bank=0;bank<factories;++bank) {
            if(bank==arcCustomTable) continue;
            const int steps=bank>arcCustomTable?24:bank==1 || bank==2 || bank==3 || bank==7?16:8;
            for(int i=0;i<=steps;++i) {
                const float t=float(i)/steps;
                sources[bank].keys.emplace(int(std::round(255*t)),factoryFrame(bank,t));
            }
            playback[bank].build(sources[bank]);
        }
    }
};
const Catalog& catalog() {
    static const Catalog cache;
    return cache;
}

struct Custom {
    std::string encoded;
    WaveSet source;
    std::array<std::shared_ptr<const Table>,3> compiled;
    size_t bytes() const {
        size_t total=sizeof(*this)+encoded.capacity();
        for(int i=0;i<3;++i) if(compiled[i])
            total+=(source[i].keys.size()+source[i].sourceKeys.size())*sizeof(WaveFrame)+
                   source[i].modifiers.capacity()*sizeof(WaveModifier)+compiled[i]->bytes();
        return total;
    }
};
} // namespace

struct ArcTablePlayback::State {
    const Catalog* factory=nullptr;
    const Table* selected[3]{};
    // The editor owns both allocations, including reclamation. Only the
    // bank currently being read can outlive publication of its successor.
    std::unique_ptr<Custom> current,retired;
    std::atomic<const Custom*> published{nullptr},reading{nullptr};
    std::atomic<size_t> memory{0};
};
ArcTablePlayback::ArcTablePlayback():state(std::make_unique<State>()) {}
ArcTablePlayback::~ArcTablePlayback()=default;
void ArcTablePlayback::prepare() {state->factory=&catalog();}
std::string ArcTablePlayback::encoded() const {return state->current?state->current->encoded:std::string{};}
size_t ArcTablePlayback::bytes() const {return sizeof(State)+state->memory.load(std::memory_order_relaxed);}
bool ArcTablePlayback::replace(const std::string& text) {
    auto& s=*state;
    if(s.current?s.current->encoded==text:text.empty()) return true;
    std::unique_ptr<Custom> next;
    if(!text.empty()) {
        next=std::make_unique<Custom>();
        if(!decodeWaveTables(text,next->source)) return false;
        next->encoded=text;
        for(int i=0;i<3;++i) {
            const auto& source=next->source[i];
            if(source.keys.empty()) continue;
            if(s.current && s.current->source[i].morph==source.morph &&
               s.current->source[i].keys==source.keys) {
                next->compiled[i]=s.current->compiled[i];
            } else {
                auto compiled=std::make_shared<Table>();
                compiled->build(source);
                next->compiled[i]=std::move(compiled);
            }
        }
    }
    s.published.store(next.get());
    const auto* reader=s.reading.load();
    if(reader && reader==s.current.get()) s.retired=std::move(s.current);
    else if(reader!=s.retired.get()) s.retired.reset();
    s.current=std::move(next);
    s.memory.store((s.current?s.current->bytes():0)+(s.retired?s.retired->bytes():0),std::memory_order_relaxed);
    return true;
}
void ArcTablePlayback::begin(int first,int second,int third) {
    auto& s=*state;
    const int index[]{first,second,third};
    const Custom* user=nullptr;
    if(first==arcCustomTable || second==arcCustomTable || third==arcCustomTable) {
        // Claim first, then verify ownership before touching any memory.
        // A racing edit can retry once. Never wait for the writer.
        for(int i=0;i<2;++i) {
            user=s.published.load();
            s.reading.store(user);
            if(user==s.published.load()) break;
            user=nullptr;
        }
    }
    for(int i=0;i<3;++i) {
        const int n=index[i];
        s.selected[i]=n==arcCustomTable && user && user->compiled[i]?user->compiled[i].get():
                      &s.factory->playback[n>=0 && n<factories && n!=arcCustomTable?n:0];
    }
}
void ArcTablePlayback::end() {state->reading.store(nullptr);}

float ArcTablePlayback::read(int oscillator,float phase,float increment,float position,int warp,float amount) const {
    const auto& table=*state->selected[oscillator];
    float speed=std::abs(increment);
    auto wrap=[](float p){return p-std::floor(p);};
    if(amount>0) switch(warp) {
        case 1:case 2:
            phase+=(warp==1?-amount:amount)*phase*(1-phase);
            speed*=1+amount;
            break;
        case 3: {
            const float split=.5f+.38f*amount;
            phase=phase<split?.5f*phase/split:.5f+.5f*(phase-split)/(1-split);
            speed*=.5f/(1-split);
            break;
        }
        case 4: {
            // Morph between integer hard-sync ratios so a fractional knob
            // position never leaves a discontinuity at the end of the cycle.
            const float ratio=1+5*amount;
            const int n=int(ratio);
            const float a=table.at(position,wrap(phase*n),speed*n);
            return a+(ratio-n)*(table.at(position,wrap(phase*(n+1)),speed*(n+1))-a);
        }
        case 5:
            phase+=.28f*amount*std::sin(2*tau*phase);
            speed*=1+.56f*tau*amount;
            break;
    }
    return table.at(position,wrap(phase),speed);
}

const std::vector<std::string>& arcTableNames() {
    static const std::vector<std::string> names{
        "Prism","Hollow BP","Vowel Run","Iron Throat","Sidebands","Glass FM",
        "Bit Stairs","Sync Teeth","Saw Bloom","Pulse Drift","Reed Pipe","Odd Stack","Custom","Sand Choir","Throat Dust","Rusted Reed"};
    return names;
}
const WaveTable& arcFactoryTable(int index) {
    return catalog().sources[index>=0 && index<factories && index!=arcCustomTable?index:0];
}
void primeArcTable(int) {(void)catalog();}

const ArcPreset& arcWobblePatch() {
    return arcPresets().at(arcBankSlots(int(ArcBank::Waves)).front());
}
} // namespace ghovlz
