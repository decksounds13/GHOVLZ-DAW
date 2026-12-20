// A shell resonance can be much clearer after the attack than at the
// instant of a simultaneous kick or snare. Inspect the unmasked decay
// as well as the broadband attack in the separated percussion.
void detectToms(const AnalysisAudio& drums,const AnalysisAudio& original,const Spectra& data,
                const Spectra& reference,std::vector<Hit>& hits) {
    const auto& e=data.env;
    const int count=int(e.size());
    const float sensitivity=std::clamp(drums.sensitivity,0.f,1.f);
    const float peak=*std::max_element(data.peak.begin(),data.peak.end());
    const float noise=std::max(.00002f,peak*(.030f-.024f*sensitivity));
    if(peak<noise) return;
    auto scaled=[&](float value,int band) {return value/std::max(data.peak[band],noise);};
    auto strength=[&](int i) {
        return scaled(e[i][Core],Core)+scaled(e[i][Wire],Wire)
            +.5f*(scaled(e[i][Floor],Floor)+scaled(e[i][Body],Body));
    };
    struct Stroke {int index; V voice; float power; bool layered;};
    std::vector<Stroke> strokes;
    std::vector<Hit> toms;
    std::vector<bool> isolated(count);
    for(int i=0;i<count;++i) {
        if((i%256)==0 && (drums.cancelled() || original.cancelled())) return;
        auto local=[&](const Spectra& src,int band,int lo,int hi) {
            float result=0;
            for(int j=std::max(0,i+lo);j<=std::min(count-1,i+hi);++j)
                result=std::max(result,src.env[j][band]);
            return result;
        };
        // Isolated shell: the drum attack is followed by a low pitched
        // ring. A kick slides into the sub band, and a plucked bass or
        // held guitar typically persists much longer than the drum.
        for(int b:{Floor,Body}) {
            const float v=e[i][b];
            if(v<noise*3 || v<data.peak[b]*(.38f-.2f*sensitivity) ||
               v<=local(data,b,-7,-1) || v<local(data,b,1,7)) continue;
            const float ring=local(reference,b,6,10), start=local(reference,b,-2,3);
            if(start<noise || v<.32f*start || ring<.30f*start ||
               local(reference,b,-14,-8)>.34f*start || local(reference,b,23,29)>.43f*start ||
               local(reference,Sub,4,10)>.55f*ring || local(reference,b==Floor?Body:Floor,4,10)>.67f*ring ||
               local(data,Wire,-4,5)>.21f*v || local(data,Core,-4,5)>.48f*v) continue;
            if(local(data,Wire,-4,4)>noise && scaled(local(data,Wire,-4,4),Wire)>.28f &&
               scaled(local(data,Air,-4,4),Air)>.36f) continue;
            // Without a distinct thump or wire burst the resonance alone
            // can fool the kick and snare detectors. Suppress only these
            // collisions, never the independent hits in a layered fill.
            if(local(reference,Sub,-4,6)<.6f*start && local(data,Wire,-4,6)<.08f*v)
                for(int j=std::max(0,i-7);j<std::min(count,i+8);++j) isolated[j]=true;
            toms.push_back({i,b==Floor?V::Floor:V::Rack,v});
        }
        // Damped toms can retain a stick click while the tonal part of
        // their decay leaks into the music stem. Look for a brief click
        // followed by a new, sustained low resonance in the original.
        const float click=e[i][Wire];
        if(click>noise*2 && scaled(click,Wire)>.31f-.14f*sensitivity &&
           click>1.7f*local(data,Wire,-8,-5) &&
           click>local(data,Wire,-5,-1) && click>=local(data,Wire,1,5)) {
            float ring=local(reference,Floor,2,6);
            const float core=local(data,Core,-3,3), skin=local(data,Body,-3,3);
            const float bright=scaled(local(data,Air,-3,3),Air);
            if(ring>.20f*reference.peak[Floor] && ring>noise*3 &&
               local(reference,Floor,-10,-5)<.9f*ring &&
               std::min(local(reference,Floor,6,13),local(reference,Floor,14,22))>.33f*ring &&
               local(reference,Sub,-3,12)<.56f*ring &&
               skin>.4f*core && scaled(skin,Body)>.2f && scaled(core,Core)>.19f &&
               click>.35f*core && (bright<.84f*scaled(click,Wire) || ring>7.f*click) &&
               local(data,Wire,3,5)<.8f*click) {
                toms.push_back({i,V::Floor,ring});
                // A second attack within a flam can sit on top of the
                // previous note's decay. Require a renewed stick click
                // or a new low pulse accompanied by a midrange rise.
                int next=i;
                float best=0;
                for(int j=i+8;j<=std::min(i+14,count-1);++j) {
                    float rise=e[j][Wire]-e[j-4][Wire];
                    float mids=e[j][Core]-e[j-4][Core];
                    float pulse=e[j][Floor]-e[j-4][Floor];
                    if((rise>.07f*click && e[j][Wire]>.41f*click) ||
                       (pulse>.24f*ring && mids>.1f*core && rise>0)) {
                        float score=rise+.25f*std::max(0.f,pulse)+.25f*std::max(0.f,mids);
                        if(score>best) {next=j;best=score;}
                    }
                }
                if(next>i) {
                    const float second=local(reference,Floor,next-i,next-i+5);
                    if(second>noise) toms.push_back({next,V::Floor,second});
                    else next=i;
                }
                for(int j=std::max(0,i-5);j<std::min(count,next+6);++j) isolated[j]=true;
            }
        }
        // Look for a run of similar dark attacks. Keep simultaneous kick
        // and snare events when there is evidence of a layered fill.
        const float score=strength(i);
        if(score<.47f) continue;
        bool strongest=true;
        for(int j=std::max(0,i-6);j<=std::min(count-1,i+6);++j)
            if(strength(j)>score || (j<i && strength(j)==score)) {strongest=false;break;}
        if(!strongest) continue;
        auto level=[&](int b){return scaled(local(data,b,-4,6),b);};
        const float sub=level(Sub),floor=level(Floor),body=level(Body);
        const float core=level(Core),wire=level(Wire),air=level(Air);
        if(air>.22f+.16f*sensitivity || core<.16f || body<.19f || wire>.88f ||
           std::max(body,floor)<.26f || local(data,Core,-4,6)<noise) continue;
        bool layered=sub>.74f && floor>.42f && body>.34f && core>.17f && wire>.23f;
        if(!layered && (sub>.66f || wire>.51f || core>.65f)) continue;
        float low=local(reference,Floor,3,12),high=local(reference,Body,3,12);
        if(std::max(low,high)<noise*2) continue;
        strokes.push_back({i,low>high?V::Floor:V::Rack,std::max(low,high),layered});
    }
    // Fast rolls often change pitch between hits. Allow one weak stroke
    // to disappear. Require a longer steady run for slower layered rolls
    // to avoid interpreting alternating kick and snare as a tom pattern.
    for(size_t j=0;j<strokes.size();++j) {
        const auto& s=strokes[j];
        const int needed=s.layered?5:4;
        for(int n=1;n<needed && j+n<strokes.size();++n) {
            int gap=strokes[j+n].index-s.index;
            if(gap>(s.layered?62:28)) break;
            if(gap<13 || strokes[j+n].layered!=s.layered) continue;
            int matches=1;
            size_t group[5]={j};
            int last=s.index;
            for(size_t k=j+n;k<strokes.size() && matches<needed;++k) {
                int delta=strokes[k].index-last;
                if(delta>gap*2+4) break;
                if(strokes[k].layered!=s.layered) continue;
                if(std::abs(delta-gap)<=4 || (!s.layered && std::abs(delta-2*gap)<=4)) {
                    group[matches++]=k;
                    last=strokes[k].index;
                }
            }
            if(matches<needed) continue;
            for(int m=0;m<matches;++m) {
                auto& x=strokes[group[m]];
                toms.push_back({x.index,x.voice,x.power});
            }
            break;
        }
    }
    std::erase_if(hits,[&](auto h){
        return (h.voice==V::Kick || h.voice==V::Snare) && isolated[h.index];
    });
    std::sort(toms.begin(),toms.end(),[](auto a,auto b){return a.index<b.index;});
    int last=-100;
    for(auto t:toms) if(t.index-last>=8) {hits.push_back(t); last=t.index;}
}

