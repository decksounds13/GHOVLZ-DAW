// The drum mask often loses the ringing part of a cymbal. Use its attack
// timing, but measure the length and stereo spread in the unmasked signal.
void detectCymbals(const AnalysisAudio& drums,const AnalysisAudio& original,
                   const Spectra& data,const Spectra& reference,std::vector<Hit>& hits) {
    const int n=int(data.env.size());
    const float airPeak=reference.peak[Air];
    if(n<24 || airPeak<.00002f || data.peak[Air]<.000002f) return;
    const float sensitivity=std::clamp(drums.sensitivity,0.f,1.f);
    auto mean=[&](int i,int from,int to,bool wide=false) {
        float sum=0;
        for(int k=std::max(0,i+from);k<=std::min(n-1,i+to);++k)
            sum+=wide?reference.side[k][1]:reference.env[k][Air];
        return sum/(to-from+1);
    };
    std::vector<Hit> cymbals;
    // A sharp attack followed by at least 120 ms of sustained high
    // frequencies separates single crashes from the short ticks of hats.
    for(auto& h:hits) {
        if(h.voice!=V::ClosedHat && h.voice!=V::OpenHat && h.voice!=V::Crash && h.voice!=V::Ride) continue;
        const int i=h.index;
        const float attack=mean(i,1,5), tail=mean(i,12,21), end=mean(i,22,31);
        const float before=mean(i,-12,-4);
        const bool ring=attack>airPeak*(.4f-.22f*sensitivity) && before<.35f*attack &&
            tail>.50f*attack && end>.36f*attack && end>.54f*tail && end<1.3f*tail && tail<1.2f*attack &&
            attack>reference.env[std::min(n-1,i+3)][Wire]*.9f;
        if(ring) h.voice=attack>.70f*airPeak?V::Crash:V::Ride;
        else {
            // A steady guitar or cymbal wash can keep the raw air band loud
            // between closed hats. Measure the hit above that local floor.
            // Use two short windows so the next stroke cannot extend this one.
            const float decay=std::min(mean(i,11,15),mean(i,16,20));
            const float body=std::max(0.f,attack*attack-before*before);
            const float residual=decay*decay-before*before;
            h.voice=body>0 && residual>.035f*body && decay>before*1.1f
                ?V::OpenHat:V::ClosedHat;
        }
    }
    // Riding a cymbal repeatedly raises the background. Each individual
    // pulse may be too soft for the main onset gate. Require a ringing
    // tail on each actual pulse and rhythmic support from nearby hits.
    // We never create a note from a subdivision without an attack.
    // The third sample difference emphasizes the octave above the FFT
    // air band. Limit the timbre comparison to calibrated sample rates.
    const int step=std::max(1,int(std::round(original.rate/44100.)));
    const bool calibrated=original.rate/step>=40000 && original.rate/step<=50000;
    auto brightness=[&](int from,int to) {
        const int64_t frames=original.pcm.size()/original.channels;
        float total=0;
        for(int k=from;k<=to;++k) {
            const int64_t first=int64_t(k)*data.hop-data.hop/2;
            float energy=0;
            for(auto t=std::max<int64_t>(first,3*step);t<std::min(first+data.hop,frames);t+=step)
                for(int c=0;c<original.channels;++c) {
                    auto x=[&](int lag){return sample(original.pcm[(t-step*lag)*original.channels+c]);};
                    const float d=x(0)-3*x(1)+3*x(2)-x(3);
                    energy+=d*d;
                }
            total+=std::sqrt(energy*step/(data.hop*original.channels));
        }
        return total/(to-from+1);
    };
    struct Pulse {int frame;float level,tail;bool ringing,metallic;};
    std::vector<Pulse> rides;
    auto rise=[&](int i){return mean(i,0,3)-mean(i,-5,-3);};
    int previous=-16;
    for(int i=0;i+24<n;++i) {
        if(i%256==0 && drums.cancelled()) return;
        if(i-previous<16) continue;
        const float delta=rise(i);
        if(delta<airPeak*(.04f-.03f*sensitivity) || delta<mean(i,0,3)*(.26f-.16f*sensitivity)) continue;
        bool peak=true;
        for(int j=std::max(0,i-11);j<=i+11;++j)
            if(rise(j)>delta) {peak=false;break;}
        if(!peak) continue;
        previous=i;
        float level=0,wire=0;
        for(int k=i;k<=i+6;++k) level=std::max(level,reference.env[k][Air]);
        for(int k=i+5;k<=i+16;++k) wire+=reference.env[k][Wire];
        const float tail=mean(i,13,24)/level;
        const float prior=mean(i,-22,-9)/level;
        const bool narrow=reference.side.empty() || mean(i,3,10,true)<.08f*mean(i,3,10);
        const bool ringing=narrow && tail>.40f && tail<.88f && prior>.12f && prior<.90f &&
                           mean(i,5,16)>.15f*wire/12;
        // Swung rides need not repeat at equal intervals. Also test for a
        // recurring stick tone with a centred onset and a metallic tail.
        bool metallic=false;
        if(calibrated && delta>.30f*level && tail>=.25f && tail<=1 && prior<.70f) {
            float dry=0,side=0,mids=0,wireTail=0;
            for(int k=i;k<=i+6;++k) {
                dry=std::max(dry,data.env[k][Air]);
                if(!data.side.empty()) side=std::max(side,data.side[k][1]);
            }
            for(int k=i;k<=i+4;++k) mids+=reference.env[k][Core];
            for(int k=i+2;k<=i+12;++k) wireTail+=reference.env[k][Wire];
            if(dry>0 && side<=.30f*dry && mean(i,2,12)>=.25f*wireTail/11 && mean(i,0,4)>=.1f*mids/5) {
                const float high=brightness(i+4,i+15),air=mean(i,4,15);
                metallic=high>1.15f*air && high<1.90f*air;
            }
        }
        rides.push_back({i,level,tail,ringing,metallic});
    }
    for(int k=0;k<int(rides.size());++k) {
        if(k%128==0 && drums.cancelled()) return;
        const auto& pulse=rides[k];
        if(pulse.metallic) {
            int similar=0;
            for(int j=std::max(0,k-7);j<std::min(k+8,int(rides.size()));++j)
                if(rides[j].metallic && std::abs(rides[j].frame-pulse.frame)<600) ++similar;
            if(similar>=4) {
                cymbals.push_back({pulse.frame,V::Ride,pulse.level*data.peak[Air]/airPeak});
                continue;
            }
        }
        if(pulse.tail<.32f || pulse.tail>1.12f) continue;
        const int first=std::max(0,k-5),last=std::min(int(rides.size()),k+6);
        for(int j=first;j<last;++j) {
            const int period=std::abs(rides[j].frame-pulse.frame);
            if(!rides[j].ringing || period<22 || period>110) continue;
            int aligned=0;
            for(int m=first;m<last;++m) {
                if(!rides[m].ringing) continue;
                const float distance=float(std::abs(rides[m].frame-pulse.frame))/period;
                if(distance<5.2f && std::abs(distance-std::round(distance))<.16f) ++aligned;
            }
            if(aligned>=4) {
                cymbals.push_back({pulse.frame,V::Ride,pulse.level*data.peak[Air]/airPeak});
                break;
            }
        }
    }
    float sidePeak=0;
    for(auto& v:reference.side) sidePeak=std::max(sidePeak,v[1]);
    if(sidePeak>=.012f*airPeak) {
        // An isolated crash can build gradually across many frames even
        // when the percussive mask found no attack in the top band. Look
        // for the transition from quiet to a wide, steady wash.
        for(int i=0;i+33<n;++i) {
            if(i%256==0 && drums.cancelled()) return;
            const float wide=mean(i,4,12,true), attack=mean(i,2,8);
            if(wide<sidePeak*(.48f-.18f*sensitivity) || wide<attack*.05f ||
               attack<airPeak*.14f || mean(i,-30,-8,true)>.16f*wide ||
               mean(i,-30,-8)>.25f*attack || mean(i,-14,-4,true)>wide/3 ||
               mean(i,-12,-4)>attack*.36f) continue;
            const float spread=mean(i,12,30,true), tail=mean(i,12,28);
            if(spread<.80f*wide || spread>1.6f*wide || mean(i,25,33,true)<wide*.70f ||
               tail<std::max(attack*.75f,airPeak*.16f)) continue;
            // The lookahead window can open before the audible attack.
            // Anchor the event where the wide high end starts to rise.
            int onset=i;
            while(onset<i+8 && reference.side[onset][1]<wide*.5f) ++onset;
            // A delayed snare or opening hat can also widen abruptly.
            // A crash should still be ringing 150-220 ms after onset.
            if(mean(onset,30,44,true)<spread*.70f || mean(onset,30,44)<tail*.60f) continue;
            cymbals.push_back({onset,V::Crash,wide/sidePeak*data.peak[Air]});
            i+=34;
        }
        // In a compressed stereo mix a coincident kick can duck the centre
        // while the cymbal wash stays loud on the sides. Look for repeated
        // increases in width, retaining only attacks with a sustained tail.
        auto width=[&](int i) {return mean(i,-2,3,true)/(.05f*airPeak+mean(i,-2,3));};
        std::vector<int> pulses;
        for(int i=0;i<n-20;++i) {
            if(i%256==0 && drums.cancelled()) return;
            const float loud=mean(i,-2,3,true);
            if(loud<sidePeak*(.65f-.20f*sensitivity) || mean(i,8,18,true)<sidePeak*.30f ||
               mean(i,9,24)<airPeak*.18f || mean(i,-12,-5)<1.60f*mean(i,-2,3)) continue;
            const float w=width(i);
            if(w<.07f || (!pulses.empty() && i-pulses.back()<20)) continue;
            bool peak=true;
            for(int j=std::max(0,i-9);j<=i+9;++j) if(width(j)>w) {peak=false;break;}
            if(!peak) continue;
            // Reject very bright hat ticks. A third sample difference at
            // roughly 44 kHz emphasizes the octave above the air band.
            if(original.rate>=40000 && brightness(i+6,i+20)>1.85f*mean(i,6,20)) continue;
            pulses.push_back(i);
        }
        for(size_t k=0;k<pulses.size();++k) {
            const int i=pulses[k];
            if((k==0 || i-pulses[k-1]>90) && (k+1==pulses.size() || pulses[k+1]-i>90)) continue;
            const float strength=mean(i,-2,3,true)/sidePeak;
            cymbals.push_back({std::max(0,i-3),strength>.85f?V::Crash:V::Ride,strength*data.peak[Air]});
        }
    }
    if(cymbals.empty()) return;
    std::stable_sort(cymbals.begin(),cymbals.end(),[](const Hit& a,const Hit& b){return a.index<b.index;});
    // Avoid doubling a masked hat or a crash detected by both passes.
    std::erase_if(hits,[&](const Hit& h){
        if(h.voice!=V::ClosedHat && h.voice!=V::OpenHat && h.voice!=V::Crash && h.voice!=V::Ride) return false;
        auto it=std::lower_bound(cymbals.begin(),cymbals.end(),h.index-10,[](const Hit& a,int b){return a.index<b;});
        return it!=cymbals.end() && it->index<=h.index+10;
    });
    int last=-20;
    for(const auto& c:cymbals) if(c.index-last>=12 && c.energy>0) {
        last=c.index;
        hits.push_back(c);
    }
}