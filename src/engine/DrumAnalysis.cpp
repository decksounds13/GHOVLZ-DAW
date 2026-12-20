#include "engine/Transcribe.h"
#include "dsp/Fft.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace ghovlz {
namespace {
// Approximately 44 ms of Hann-windowed stereo with a 5 ms hop. Packing
// L+iR lets the sum of mirrored bin energies recover stereo power without
// cancelling hard-panned or opposite-polarity sounds.
enum Band { Sub, Floor, Body, Core, Wire, Air, Bands };
using Levels=std::array<float,Bands>;
using V=DrumVoice;
float sample(float v) {return std::isfinite(v)?std::clamp(v,-8.f,8.f):0.f;}

struct Spectra {
    std::vector<Levels> env;
    Levels peak{};
    std::vector<std::array<float,2>> side;
    int hop;
    explicit Spectra(const AnalysisAudio& a,float start=0,float weight=.9f,bool measureSide=false) {
        const int stride=std::max(1,a.rate/22050);
        const float rate=float(a.rate)/stride;
        const int size=rate>32000?2048:rate<15000?512:1024;
        hop=std::max(1,int(std::round(.005*a.rate)));
        const auto count=a.pcm.size()/a.channels;
        std::vector<std::complex<float>> fft(size);
        std::vector<float> window(size);
        for(int j=0;j<size;++j)
            window[j]=(1.f-std::cos(j*(6.28318531f/size)))/(size*stride);
        std::vector<int> band(size/2);
        Levels bins{};
        for(int k=1;k<size/2;++k) {
            const float hz=rate*k/size;
            int b=hz<84?Sub:hz<136?Floor:hz<290?Body:hz<1500?Core:
                  hz<std::min(5400.f,rate*.30f)?Wire:Air;
            band[k]=b;
            ++bins[b];
        }
        for(size_t pos=0;pos<count;pos+=hop) {
            if(a.cancelled()) return;
            if(env.size()%32==0) a.update(start+weight*float(pos)/count);
            auto idx=static_cast<int64_t>(pos)-size/2*stride;
            for(int j=0;j<size;++j) {
                float l=0,r=0;
                for(int n=0;n<stride;++n,++idx) {
                    if(idx<0 || size_t(idx)>=count) continue;
                    const size_t i=size_t(idx)*a.channels;
                    l+=sample(a.pcm[i]);
                    if(a.channels>1) r+=sample(a.pcm[i+1]);
                }
                fft[j]={l*window[j],r*window[j]};
            }
            fftRadix2(fft,false);
            Levels x{};
            std::array<float,2> width{};
            for(int k=1;k<size/2;++k) {
                const float power=std::norm(fft[k])+std::norm(fft[size-k]);
                // Broadband attacks are stronger than single partials with
                // equal total energy in the three noise bands.
                const int b=band[k];
                x[b]+=b<Core?power:std::sqrt(power);
                if(b>=Wire && measureSide && a.channels==2) {
                    // Reconstruct the side channel from the packed transform.
                    const auto mirrored=std::conj(fft[size-k]);
                    auto diff=fft[k]+mirrored+std::complex<float>(0,1)*(fft[k]-mirrored);
                    width[b-Wire]+=.5f*std::abs(diff);
                }
            }
            for(int b=0;b<Bands;++b) {
                x[b]=b<Core?std::sqrt(x[b]):x[b]/std::sqrt(std::max(1.f,bins[b]));
                peak[b]=std::max(peak[b],x[b]);
            }
            if(measureSide && a.channels==2) {
                width[0]/=std::sqrt(std::max(1.f,bins[Wire]));
                width[1]/=std::sqrt(std::max(1.f,bins[Air]));
                side.push_back(width);
            }
            env.push_back(x);
        }
    }
};

struct Hit {int index; V voice; float energy;};
#include "engine/TomDetection.inc"
#include "engine/CymbalDetection.inc"

// A crash can bloom after the drum mask has already decayed. Monitor the
// original stereo high band for a sustained rise that outlasts the strike.
// Requiring quieter mids on the sides rejects many broad guitar swells.
void detectCrashSwells(const AnalysisAudio& a,const Spectra& mix,std::vector<Hit>& hits) {
    if(mix.side.empty() || mix.peak[Air]<.00002f) return;
    const int n=int(mix.side.size());
    float peak=0;
    for(const auto& side:mix.side) peak=std::max(peak,side[1]);
    if(peak<mix.peak[Air]*.012f) return;
    const float gate=.53f-.22f*std::clamp(a.sensitivity,0.f,1.f);
    std::vector<Hit> crashes;
    int last=-100;
    for(auto h:hits) {
        if(h.voice!=V::Kick && h.voice!=V::Snare) continue;
        const int i=h.index;
        if(i-last<60 || i+60>=n) continue;
        if(a.cancelled()) return;
        auto level=[&](int start,int end,int band) {
            float sum=0;
            for(int k=std::max(0,i+start);k<i+end;++k)
                sum+=band==2?mix.env[k][Air]:mix.side[k][band];
            return sum/(end-start);
        };
        const float before=level(-26,-6,1),tail=level(40,60,1);
        if(tail<gate*peak || tail<2.0f*before || tail<1.48f*level(0,12,1)) continue;
        const float early=level(10,20,1),mid=level(22,34,1);
        // Require either a large initial change or a continuing long rise.
        // A snare's brief splash of noise alone is not a separate crash.
        const float previous=level(-20,-5,2);
        const bool attack=level(0,12,2)>1.8f*previous && level(0,12,2)>.22f*mix.peak[Air];
        if((!attack && tail<2.12f*early) || mid<1.08f*early || tail<1.1f*mid || mid<tail*.44f ||
           level(40,60,2)<1.32f*previous || level(38,58,0)>1.6f*level(0,15,0)) continue;
        int at=i;
        float best=0;
        for(int k=std::max(3,i-14);k<=i+2;++k) {
            const float delta=mix.env[k+2][Air]-mix.env[k-3][Air];
            if(delta>best) {best=delta; at=k;}
        }
        if(best<mix.peak[Air]*.03f) continue;
        crashes.push_back({at,V::Crash,level(30,54,2)});
        last=i;
    }
    if(crashes.empty()) return;
    std::erase_if(hits,[&](auto h){
        if(h.voice!=V::OpenHat && h.voice!=V::ClosedHat && h.voice!=V::Crash && h.voice!=V::Ride) return false;
        auto it=std::lower_bound(crashes.begin(),crashes.end(),h.index-13,[](auto a,int i){return a.index<i;});
        return it!=crashes.end() && it->index<=h.index+13;
    });
    hits.insert(hits.end(),crashes.begin(),crashes.end());
}
} // namespace

static std::vector<Note> detect(const AnalysisAudio& a,const DrumMap& map,const AnalysisAudio* original) {
    if(a.cancelled() || (a.channels!=1 && a.channels!=2) || a.rate<8000 || a.rate>384000 ||
       !(a.bpm>0) || !std::isfinite(a.bpm) || a.pcm.size()/a.channels<size_t(a.rate/100)) return {};
    a.update(0);
    Spectra data(a,0,original?.45f:.90f,original!=nullptr);
    if(a.cancelled()) return {};
    std::optional<Spectra> reference;
    if(original) {
        auto fullAudio=*original;
        fullAudio.cancel=a.cancel;
        fullAudio.progress=a.progress;
        reference.emplace(fullAudio,.45f,.4f,true);
    }
    if(a.cancelled()) return {};
    const auto& env=data.env;
    const int count=int(env.size());
    const auto& max=data.peak;
    const float full=*std::max_element(max.begin(),max.end());
    const float sens=std::clamp(a.sensitivity,0.f,1.f);
    const float gate=.035f+.23f*(1-sens)*(1-sens);
    const float noise=std::max(.00002f,full*(.024f-.021f*sens));
    // Each band gets its own onset test, so a simultaneous hat and kick
    // need not compete. Suppress the slow rise of sustained instruments.
    auto rise=[&](int i,int b) {
        float before=i<3?0.f:env[i-3][b];
        return env[std::min(count-1,i+2)][b]-before;
    };
    auto onset=[&](int i,int b) {
        const float d=rise(i,b);
        if(d<noise || d<max[b]*gate || d<env[std::min(count-1,i+2)][b]*(.58f-.42f*sens)) return false;
        for(int j=std::max(0,i-4);j<=std::min(count-1,i+4);++j)
            if(rise(j,b)>d || (j<i && rise(j,b)==d)) return false;
        return true;
    };
    std::vector<Hit> hits;
    int lastKick=-100,lastShell=-100,lastCymbal=-100;
    auto hit=[&](int i,V voice,float energy,int& last) {
        if(i-last<8 || energy<=noise) return;
        hits.push_back({i,voice,energy});
        last=i;
    };
    for(int i=0;i<count;++i) {
        if(i%32==0) {
            if(a.cancelled()) return {};
            a.update(original?.85f+.06f*i/count:.9f+.09f*i/count);
        }
        const bool low=onset(i,Sub), floor=onset(i,Floor), body=onset(i,Body);
        const bool snare=onset(i,Wire) || onset(i,Core), high=onset(i,Air);
        if(!low && !floor && !body && !snare && !high) continue;
        auto local=[&](int b,int from,int to) {
            float v=0;
            for(int j=std::max(0,i+from);j<=std::min(count-1,i+to);++j) v=std::max(v,env[j][b]);
            return v;
        };
        auto burst=[&](int b) {return std::max(0.f,local(b,1,5)-local(b,-10,-4)*.88f);};
        auto decays=[&](int b) {
            const float attack=local(b,1,5);
            for(int j=i+7;j<std::min(i+18,count-3);++j)
                if(env[j][b]<attack*(.72f+.18f*sens)) return true;
            return false;
        };
        const float bass=burst(Sub), tom=burst(Floor), skin=burst(Body);
        const float core=burst(Core), wires=burst(Wire), air=burst(Air);
        const bool backbeat=core>noise && wires>noise && core>.26f*wires &&
            wires>.22f*core && wires>.58f*air && core>.13f*air &&
            (decays(Wire) || decays(Core));
        if(reference) {
            auto raw=[&](int b,int from=0,int to=5) {
                float v=0;
                for(int j=std::max(0,i+from);j<=std::min(count-1,i+to);++j)
                    v=std::max(v,reference->env[j][b]);
                return v;
            };
            // Separation can place the brief knock and the tonal tail of
            // a kick in different stems. Check the downward pitch motion
            // in the original mix. A bass pluck often retains a large
            // midrange harmonic where the kick knock has died away.
            const float knock=local(Floor,0,5), fundamental=local(Sub,0,5);
            const float lowEnd=raw(Sub,5,10);
            const bool falling=lowEnd>raw(Floor,5,10)*.82f && lowEnd>raw(Floor)*.36f;
            const bool click=raw(Air)>raw(Air,-7,-3)+noise;
            const float mids=local(Body,0,5);
            const bool isolated=knock>1.65f*mids;
            const float contrast=(isolated?.36f:.51f)-.18f*sens;
            const bool punch=floor && knock>noise && knock>mids*(click?1.f:1.72f-.36f*sens)
                && (falling || isolated || knock>mids*1.35f)
                && knock>core*1.6f && knock>raw(Floor)*contrast && decays(Floor);
            // The sub can peak a second time after the initial knock.
            // Require a fresh attack or a strong, isolated fundamental.
            const bool thump=low && fundamental>raw(Sub)*(.56f-.21f*sens)
                && (click || fundamental>raw(Body)*1.12f)
                && bass>tom*.94f && bass>skin*.77f && bass>core*.8f && decays(Sub);
            // Require a meaningful fraction of the song's low-frequency
            // peaks. Bass and guitar bleed often pass the onset gate on
            // their own, especially between repeated strong kicks.
            const float cut=.40f-.21f*sens;
            const bool strongLow=fundamental>max[Sub]*(cut+.10f) || knock>max[Floor]*(cut+.18f)
                || ((isolated || click) && knock>max[Floor]*cut && knock>mids*1.3f);
            if(strongLow && i-lastKick>=11 && (punch || thump))
                hit(i,V::Kick,std::max(bass,tom),lastKick);

            // Compare the snare wire band with the brighter hat shimmer.
            // A weak snare body can blend into a guitar in the original
            // mix yet retain a clear broadband attack in the drum stem.
            const float midPeak=local(Core,-1,5), wirePeak=local(Wire,-1,5);
            const bool bodyAttack=midPeak>max[Core]*(cut+.05f) && mids>max[Body]*(cut+.05f);
            const bool wireAttack=(wirePeak>max[Wire]*(cut+.25f) && wires>.8f*core)
                || (wirePeak>max[Wire]*cut && wires>2*core && midPeak>max[Core]*cut*.5f);
            const bool skinAttack=midPeak>max[Core]*(cut+.15f) && mids>max[Body]*(cut+.08f) &&
                wirePeak>max[Wire]*.18f && wirePeak>.58f*local(Air,0,5);
            const bool crack=snare && (skinAttack || ((bodyAttack || wireAttack) && wires>noise &&
                wires>.18f*core && wires>.63f*air && raw(Core)>.20f*wires)) &&
                (decays(Wire) || decays(Core));
            if(crack && i-lastShell>=12)
                hit(i,V::Snare,std::sqrt(std::max(core,.2f*wires)*wires),lastShell);
            // Search the sides when a snare masks the centre. Only accept
            // a separate high-frequency attack with its own steep decay.
            if(crack && !data.side.empty()) {
                auto side=[&](int from,int to,int b) {
                    float peak=0;
                    for(int j=std::max(0,i+from);j<=std::min(count-1,i+to);++j)
                        peak=std::max(peak,data.side[j][b]);
                    return peak;
                };
                const float bright=side(0,4,1);
                if(bright>std::max(noise*.55f,air*.045f) && bright>1.45f*side(0,4,0) &&
                    bright>3*side(-8,-3,1) && bright>4*side(9,12,1))
                    hit(i,V::ClosedHat,bright*2,lastCymbal);
            }
            // In a dense mix the hats may be quieter than the midrange
            // at every instant. Compare high-band attack against its own
            // running background as well as timbre.
            const bool darkMix=max[Air]<.90f*max[Wire];
            const bool shimmer=darkMix && air>max[Air]*cut*.45f && air>.14f*wires &&
                (air>.08f*core || local(Air,0,5)>max[Air]*.35f);
            if(high && ((air>wires*1.30f && air>.49f*core) || shimmer) && decays(Air)) {
                // The dry mix preserves cymbal tails that separation
                // sometimes splits off into the harmonic component.
                const float attack=raw(Air), tail=raw(Air,12,16);
                const bool sustained=tail>.52f*attack && raw(Air,19,22)>.38f*attack &&
                    (!darkMix || (air>.70f*max[Air] && raw(Air,-7,-3)<attack*.25f));
                auto voice=sustained?(air>max[Air]*.78f?V::Crash:V::Ride):
                    tail>attack*.17f?V::OpenHat:V::ClosedHat;
                hit(i,voice,air,lastCymbal);
            }
            continue;
        }
        // A kick may begin in the floor tom band and only drop into the
        // sub band after 20 ms. Compare the bands again during its decay.
        const float lateBass=local(Sub,5,9);
        const bool sweep=lateBass>local(Floor,5,9)*.85f && lateBass>tom*.45f
            && lateBass>noise;
        if((floor && sweep && decays(Floor) && tom>skin && tom>core) ||
           (low && (bass>tom*.93f || sweep) && bass>skin*.29f && bass>core*.38f && decays(Sub)))
            hit(i,V::Kick,std::max(bass,tom),lastKick);
        if(snare && backbeat)
            hit(i,V::Snare,std::sqrt(core*wires),lastShell);
        else if(!backbeat && !sweep && tom>1.28f*bass && tom>skin*.8f && tom>core*1.75f && floor && decays(Floor))
            hit(i,V::Floor,tom,lastShell);
        else if(!backbeat && body && skin>2*tom && skin>2*bass && skin>2*core && decays(Body))
            hit(i,V::Rack,skin,lastShell);
        if(high && air>core*(backbeat?2.9f:1.05f) && air>wires*(backbeat?1.45f:.85f) && decays(Air)) {
            const float tail=local(Air,12,17), attack=local(Air,1,5);
            const bool sustained=tail>attack*.50f && local(Air,20,27)>attack*.35f;
            V voice=sustained?(air>max[Air]*.78f?V::Crash:V::Ride):
                    tail>attack*.16f?V::OpenHat:V::ClosedHat;
            hit(i,voice,air,lastCymbal);
        }
    }
    if(reference) {
        if(a.cancelled() || original->cancelled()) return {};
        detectToms(a,*original,data,*reference,hits);
        if(a.cancelled() || original->cancelled()) return {};
        a.update(.95f);
        detectCymbals(a,*original,data,*reference,hits);
        // Kick and snare candidates still follow the order of the original scan.
        detectCrashSwells(a,*reference,hits);
        if(a.cancelled() || original->cancelled()) return {};
        a.update(.98f);
        std::stable_sort(hits.begin(),hits.end(),[](const Hit& l,const Hit& r){return l.index<r.index;});
    }
    // Recalculate dynamics after reclassification, including layered strokes.
    std::array<float,8> strongest{};
    for(const auto& h:hits) strongest[int(h.voice)]=std::max(strongest[int(h.voice)],h.energy);
    std::vector<Note> notes;
    const double quantum=a.bpm/(60.*a.rate);
    const double length=double(a.pcm.size()/a.channels)*quantum;
    notes.reserve(hits.size());
    std::array<int,128> previous{};
    previous.fill(-1);
    for(const auto& h:hits) {
        if(a.cancelled()) return {};
        const int v=int(h.voice), pitch=map[v];
        if(pitch<0 || pitch>127 || !(h.energy>0)) continue;
        int64_t frame=int64_t(h.index)*data.hop;
        if(reference) {
            // The centred FFT can anticipate an attack. Locate the steepest
            // rise in sample differences on the original stereo transient.
            const int hop=std::max(2,a.rate/1500);
            const auto countFrames=int64_t(a.pcm.size()/a.channels);
            float best=0,previousEnergy=0;
            int64_t refined=frame;
            for(int j=-22;j<=19;++j) {
                const auto k=frame+j*hop;
                if(k+hop>=countFrames) break;
                float energy=0;
                for(int64_t t=std::max<int64_t>(1,k);t<k+hop;++t)
                    for(int ch=0;ch<a.channels;++ch) {
                        const auto pos=t*a.channels+ch;
                        const auto delta=sample(original->pcm[pos])-sample(original->pcm[pos-a.channels]);
                        energy+=delta*delta;
                    }
                if(j>-22 && energy-previousEnergy>best && energy>previousEnergy*2.5f) {
                    best=energy-previousEnergy;
                    refined=k;
                }
                previousEnergy=energy;
            }
            frame=std::max<int64_t>(0,refined);
        }
        const double start=double(frame)*quantum;
        const float vel=.22f+.75f*std::sqrt(h.energy/strongest[v]);
        int& prev=previous[pitch];
        if(prev>=0) {
            if(start<=notes[prev].startQ) continue;
            notes[prev].lengthQ=std::min(notes[prev].lengthQ,start-notes[prev].startQ);
        }
        prev=int(notes.size());
        notes.push_back({start,std::min(length-start,.055*a.bpm/60.),pitch,vel});
    }
    if(reference) std::stable_sort(notes.begin(),notes.end(),[](auto& l,auto& r){return l.startQ<r.startQ;});
    a.update(1);
    return notes;
}
std::vector<Note> analyzeDrums(const AnalysisAudio& a,const DrumMap& map) {
    return detect(a,map,nullptr);
}
std::vector<Note> analyzeDrumStem(const AnalysisAudio& drums,const AnalysisAudio& original,const DrumMap& map) {
    if(original.cancelled() || drums.pcm.size()!=original.pcm.size() || drums.channels!=original.channels ||
        drums.rate!=original.rate || drums.bpm!=original.bpm) return {};
    return detect(drums,map,&original);
}
} // namespace ghovlz
