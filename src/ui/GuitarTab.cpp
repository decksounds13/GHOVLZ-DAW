#include "ui/GuitarTab.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace ghovlz {
const std::vector<NeckSetup>& neckSetups(){
    static const std::vector<NeckSetup> library={
        {"Guitar 6  /  Standard",{40,45,50,55,59,64},0},
        {"Guitar 6  /  Drop D",{38,45,50,55,59,64},0},
        {"Guitar 7  /  B",{35,40,45,50,55,59,64},1},
        {"Guitar 7  /  Drop A",{33,40,45,50,55,59,64},1},
        {"Guitar 8  /  F#",{30,35,40,45,50,55,59,64},2},
        {"Guitar 8  /  Drop E",{28,35,40,45,50,55,59,64},2},
        {"Bass 4  /  Standard",{28,33,38,43},3},
        {"Bass 4  /  Drop D",{26,33,38,43},3},
        {"Bass 5  /  Low B",{23,28,33,38,43},4},
        {"Bass 5  /  High C",{28,33,38,43,48},4},
        {"Bass 6  /  B to C",{23,28,33,38,43,48},5},
        {"Bass VI  /  E to E",{28,33,38,43,47,52},5},
        {"Bass 7  /  Low F#",{18,23,28,33,38,43,48},6}
    };
    return library;
}
const Grip& GuitarTab::strings() const{
    if(!parts.empty()&&!parts[part].display.empty())return parts[part].display;
    return tuning;
}
int GuitarTab::setup() const{
    const auto& list=neckSetups();
    for(size_t i=0;i<list.size();++i)if(strings()==list[i].tuning)return int(i);
    return -1;
}
static Grip playable(const std::vector<int>& pitches,const Grip& tuning,int& hand){
    Grip chosen(tuning.size(),-1);
    int best=-100000,bestHand=hand;
    // Try compact positions. Score coverage first, then favor nearby strings and open notes.
    for(int pos=1;pos<=21;pos++){
        Grip g(tuning.size(),-1);
        int score=-std::abs(hand-pos)*3-pos, last=-1;
        for(auto pitch:pitches){
            int which=-1,quality=-100;
            for(int s=last+1;s<int(tuning.size());s++){
                int f=pitch-tuning[s];
                if(f!=0&&(f<pos||f>pos+3))continue;
                int merit=(f==0?4:-(f-pos))-s;
                if(merit>quality){quality=merit;which=s;}
            }
            if(which>=0){last=which;g[last]=pitch-tuning[last];score+=200+quality;}
        }
        if(score>best){best=score;chosen=g;bestHand=pos;}
    }
    if(best>0) hand=bestHand;
    return chosen;
}
bool GuitarTab::changeNeck(int id,std::string& info){
    if(id< -1 || id>=int(neckSetups().size()))return false;
    if(parts.empty()){
        tuning=neckSetups()[std::max(0,id)].tuning;
        return true;
    }
    auto& target=parts[part];
    if(target.source.empty())target.source=tuning;
    const Grip& desired=id<0?target.source:neckSetups()[id].tuning;
    if(target.original.empty())target.original=target.hits;
    if(desired==target.source){
        target.hits=target.original;target.display=target.source;
        info="Original fingering";return true;
    }
    std::vector<TabHit> next;
    int hand=2,missed=0;
    for(auto hit:target.original){
        std::vector<int> pitches;
        for(size_t i=0;i<hit.frets.size();i++)if(hit.frets[i]>=0)pitches.push_back(target.source[i]+hit.frets[i]);
        std::sort(pitches.begin(),pitches.end());
        hit.frets=playable(pitches,desired,hand);
        auto n=std::count_if(hit.frets.begin(),hit.frets.end(),[](int v){return v>=0;});
        missed+=int(pitches.size())-int(n);
        if(n)next.push_back(std::move(hit));
    }
    if(next.empty()){info="No playable pitches for this tuning";return false;}
    target.hits=std::move(next);target.display=desired;
    info=missed?std::to_string(missed)+" pitches outside playable shapes   /   Reset restores the chart":"Revoiced at original pitch";
    return true;
}
Grip TabHit::fingers() const {
    Grip tips(frets.size());
    int base=25;
    for(auto f:frets) if(f>0) base=std::min(base,f);
    for(int i=0;i<int(frets.size());i++) if(frets[i]>0)
        tips[i]=std::min(4,1+frets[i]-base);
    return tips;
}
int TabPart::active(double q) const {
    auto it=std::upper_bound(hits.begin(),hits.end(),q,[](double t,const TabHit& h){return t<h.q;});
    if(it==hits.begin()) return -1;
    --it;
    return q<it->q+it->length?int(it-hits.begin()):-1;
}
std::vector<TabStroke> GuitarTab::strokes() const {
    std::vector<TabStroke> out;
    if(part<0 || size_t(part)>=parts.size()) return out;
    const auto& open=strings();
    const auto& hits=parts[part].hits;
    out.reserve(hits.size());
    for(size_t i=0;i<hits.size();++i) {
        auto& h=hits[i];
        TabStroke s;
        s.q=h.q;
        const bool mute=h.touch.find("PM")!=std::string::npos;
        s.velocity=h.touch.find('>')!=std::string::npos?112:mute?76:94;
        const double duration=mute?std::min(h.length*.52,.19):h.touch=="cut"?h.length*.55:h.length;
        s.end=s.q+duration;
        if(i+1<hits.size()) s.end=std::min(s.end,hits[i+1].q);
        for(size_t j=0;j<std::min(open.size(),h.frets.size()) && s.count<8;++j) {
            const int pitch=open[j]+h.frets[j];
            if(h.frets[j]>=0 && pitch>=0 && pitch<=127) s.pitch[s.count++]=uint8_t(pitch);
        }
        if(s.count && s.end>s.q) out.push_back(s);
    }
    return out;
}
int GuitarTab::section(double q) const {
    return int(std::upper_bound(sections.begin(),sections.end(),q,
        [](double t,const auto& x){return t<x.first;})-sections.begin())-1;
}
bool GuitarTab::load(const std::string& path,std::string& error) {
    using J=nlohmann::json;
    error="Invalid guitar tab. Check tuning, event order and fret numbers.";
    try {
        auto file=std::filesystem::u8path(path);
        if(std::filesystem::file_size(file)>8*1024*1024) return false;
        std::ifstream in(file,std::ios::binary);
        auto j=J::parse(in,[](int depth,J::parse_event_t,J&){if(depth>12)throw 1;return true;});
        if(j.at("format")!="GHOVLZ-TAB-1")return false;
        auto text=[](const J& value,size_t max){
            auto s=value.get<std::string>();
            if(s.size()>max || s.find_first_of("\r\n\t")!=std::string::npos || s.find('\0')!=std::string::npos)throw 1;
            return s;
        };
        auto grip=[](const J& a,int lo,int hi){
            if(!a.is_array()||a.size()<4||a.size()>8)throw 1;
            Grip g(a.size());
            for(size_t i=0;i<a.size();i++){
                if(!a[i].is_number_integer()||a[i]<lo||a[i]>hi)throw 1;
                g[i]=a[i].get<int>();
            }
            return g;
        };
        GuitarTab next;
        next.sourceFile=path;
        next.title=text(j.at("title"),80);
        next.tuning=grip(j.at("tuning"),16,88);
        for(size_t i=1;i<next.tuning.size();i++)if(next.tuning[i]<=next.tuning[i-1])return false;
        auto& markers=j.at("sections");
        if(!markers.is_array()||markers.size()>2048)return false;
        for(auto& m:markers){
            auto t=m.at(0).get<double>();
            if(!(t>=0&&t<=1000000)||(!next.sections.empty()&&next.sections.back().first>=t))return false;
            next.sections.emplace_back(t,text(m.at(1),48));
        }
        auto& ps=j.at("parts");
        if(!ps.is_array()||ps.empty()||ps.size()>12)return false;
        for(auto& a:ps){
            TabPart p; p.name=text(a.at("name"),32);
            if(a.contains("trackId"))p.trackId=text(a.at("trackId"),128);
            auto& notes=a.at("events");
            if(p.name.empty()||!notes.is_array()||notes.empty()||notes.size()>32768)return false;
            for(auto& n:notes){
                TabHit h;
                h.q=n.at(0).get<double>(); h.length=n.at(1).get<double>();
                if(!(h.q>=0&&h.q<=1000000&&h.length>=.005&&h.length<=2048))return false;
                if(!p.hits.empty()&&p.hits.back().q+p.hits.back().length>h.q+1e-5)return false;
                h.frets=grip(n.at(2),-1,24);
                if(h.frets.size()!=next.tuning.size()||*std::max_element(h.frets.begin(),h.frets.end())<0)return false;
                h.chord=text(n.at(3),18);
                if(n.size()>4) h.touch=text(n.at(4),12);
                p.hits.push_back(std::move(h));
            }
            next.parts.push_back(std::move(p));
        }
        *this=std::move(next); error.clear();return true;
    }catch(...){return false;}
}
bool GuitarTab::phrase(const std::vector<Note>& notes,double start,double length,bool assistant,std::string& info){
    info="Select a guitar-range MIDI clip first.";
    if(notes.empty()||notes.size()>32768||!std::isfinite(start)||start<0||!std::isfinite(length)||length<=0)return false;
    const auto& tuning=strings();
    const std::string name=assistant?"Assistant":"MIDI clip";
    std::vector<Note> src;
    for(auto n:notes) if(n.startQ>=0&&n.startQ<length&&n.lengthQ>0&&std::isfinite(n.lengthQ)&&
        n.pitch>=tuning[0]&&n.pitch<=tuning.back()+24)src.push_back(n);
    if(src.empty())return false;
    std::sort(src.begin(),src.end(),[](auto& a,auto& b){return a.startQ<b.startQ;});
    TabPart dst;dst.name=name;dst.source=dst.display=tuning;
    int hand=2,used=0;
    for(size_t i=0;i<src.size();){
        size_t end=i+1;
        while(end<src.size()&&src[end].startQ-src[i].startQ<.035)end++;
        std::vector<int> pitches;
        double hold=0;
        for(auto k=i;k<end;k++){pitches.push_back(src[k].pitch);hold=std::max(hold,src[k].lengthQ);}
        std::sort(pitches.begin(),pitches.end());
        pitches.erase(std::unique(pitches.begin(),pitches.end()),pitches.end());
        TabHit h;
        h.q=start+src[i].startQ;
        h.length=std::min(hold,(end<src.size()?src[end].startQ:length)-src[i].startQ);
        h.frets=playable(pitches,tuning,hand);
        if(*std::max_element(h.frets.begin(),h.frets.end())>=0){
            used+=int(std::count_if(h.frets.begin(),h.frets.end(),[](int f){return f>=0;}));
            dst.hits.push_back(h);
        }
        i=end;
    }
    if(dst.hits.empty())return false;
    auto found=std::find_if(parts.begin(),parts.end(),[&](auto& p){return p.name==name&&p.generated;});
    dst.generated=true;part=int(found-parts.begin());
    if(found==parts.end())parts.push_back(std::move(dst));else *found=std::move(dst);
    info="Mapped "+std::to_string(used)+" of "+std::to_string(notes.size())+" notes   /   Session preview";
    return true;
}
}

