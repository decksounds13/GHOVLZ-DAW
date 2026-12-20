#include "ui/Rebuild.h"
#include "dsp/Devices.h"
#include "dsp/LayerRack.h"
#include "dsp/Presets.h"
#include "engine/Engine.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace ghovlz {
namespace {
using Notes=std::vector<Note>;
using Settings=std::map<std::string,float>;

const FactoryPreset* preset(const std::string& type,const std::string& name) {
    const auto& bank=factoryPresets(type);
    const auto i=std::find_if(bank.begin(),bank.end(),[&](const auto& p){return p.name==name;});
    return i==bank.end()?nullptr:&*i;
}
bool validSource(const RebuildInput& in) {
    return in.bpm>=1 && in.bpm<=999 && in.lengthQ>0 && in.lengthQ<=1'000'000 &&
           in.numerator>=1 && in.numerator<=32 && in.denominator>=1 && in.denominator<=32 &&
           !(in.denominator&(in.denominator-1));
}
struct Meter {
    double beat;
    int pulses;
    explicit Meter(const RebuildInput& input) {
        const bool compound=input.denominator==8 && input.numerator>=6 && input.numerator%3==0;
        beat=(compound?12.:4.)/input.denominator;
        pulses=input.numerator/(compound?3:1);
    }
};
void sortNotes(Notes& notes) {
    std::stable_sort(notes.begin(),notes.end(),[](const auto& a,const auto& b){
        return a.startQ==b.startQ?a.pitch<b.pitch:a.startQ<b.startQ;
    });
}
void tidy(Notes& notes,double length) {
    sortNotes(notes);
    // Match repeated note releases to the next attack. Keep the stronger
    // strike when two detections snap to the exact same pad and time.
    std::array<int,128> last;
    last.fill(-1);
    size_t count=0;
    for(auto n:notes) {
        if(n.startQ>=length) continue;
        n.lengthQ=std::min(n.lengthQ,length-n.startQ);
        auto& index=last[n.pitch];
        if(index>=0) {
            auto& previous=notes[index];
            if(n.startQ==previous.startQ) {
                previous.velocity=std::max(n.velocity,previous.velocity);
                previous.lengthQ=std::max(n.lengthQ,previous.lengthQ);
                continue;
            }
            previous.lengthQ=std::min(previous.lengthQ,n.startQ-previous.startQ);
        }
        index=int(count);
        notes[count++]=n;
    }
    notes.resize(count);
}
double snap(double t,double grid,double amount,double length) {
    const double target=std::round(t/grid)*grid;
    return target>=length?t:std::lerp(t,target,amount);
}
struct Groove {
    std::set<int> bars;
    bool floor=false;
};
Groove rebuildDrums(Notes& drums,const RebuildInput& in,const RebuildRecipe& recipe,const Meter& meter) {
    const int kick=in.map[0],snare=in.map[1];
    const bool kicks=std::any_of(drums.begin(),drums.end(),[&](auto& n){return n.pitch==kick;});
    const bool snares=std::any_of(drums.begin(),drums.end(),[&](auto& n){return n.pitch==snare;});
    Groove groove;
    groove.floor=kicks && recipe.fourFloor;
    const bool backbeat=recipe.backbeat && snares;
    std::map<int,int> evidence;
    std::set<int> foundKicks,foundSnares;
    for(auto& n:drums) {
        const double pulse=n.startQ/meter.beat;
        const int nearest=int(std::round(pulse));
        const bool close=std::abs(nearest-pulse)<=.2 && nearest*meter.beat<in.lengthQ;
        const int bar=(close?nearest:int(pulse))/meter.pulses;
        // An isolated quiet kick leak in a breakdown is not a new drop.
        // Hat patterns and snare rolls alone never restart a missing kick.
        if(n.pitch==(kicks?kick:snare) && n.velocity>=.30f) {
            evidence[bar]+=n.velocity>=.55f?2:1;
            if(evidence[bar]>=2) groove.bars.insert(bar);
        }
        const bool anchor=close && ((n.pitch==kick && groove.floor) ||
                          (n.pitch==snare && backbeat && (nearest%meter.pulses)%2==1));
        if(anchor) {
            (n.pitch==kick?foundKicks:foundSnares).insert(nearest);
            n.startQ=std::lerp(n.startQ,nearest*meter.beat,double(recipe.quantize));
        } else {
            // Preserve fast subdivisions in rolls and cymbal fills.
            n.startQ=snap(n.startQ,meter.beat/8,recipe.quantize,in.lengthQ);
        }
    }
    for(int bar:groove.bars) for(int step=0;step<meter.pulses;++step) {
        const int index=bar*meter.pulses+step;
        const double at=index*meter.beat;
        if(at>=in.lengthQ) break;
        const double gate=std::min(.1,.25*meter.beat);
        if(groove.floor && !foundKicks.contains(index)) drums.push_back({at,gate,kick,step?.87f:.95f});
        if(backbeat && step%2==1 && !foundSnares.contains(index)) drums.push_back({at,gate,snare,.89f});
    }
    tidy(drums,in.lengthQ);
    return groove;
}

Notes subLine(const Notes& bass,const Meter& meter,const Groove& groove,double length) {
    Notes notes;
    std::map<int,Note> accents;
    for(auto note:bass) {
        note.pitch=24+note.pitch%12;
        const int beat=int(note.startQ/meter.beat);
        if(!groove.floor || !groove.bars.contains(beat/meter.pulses)) {
            notes.push_back(note);
            continue;
        }
        // Leave the downbeat free for the kick. Carry long bass notes only
        // to pulses actually covered by the original gate.
        const double end=note.startQ+note.lengthQ;
        for(int i=beat;i*meter.beat<end && groove.bars.contains(i/meter.pulses);++i) {
            auto [it,fresh]=accents.try_emplace(i,note);
            if(!fresh && note.velocity>it->second.velocity) it->second=note;
        }
    }
    for(const auto& [beat,source]:accents) {
        const double at=(beat+.164)*meter.beat;
        notes.push_back({at,.74*meter.beat,source.pitch,std::clamp(source.velocity,.5f,.87f)});
    }
    tidy(notes,length);
    return notes;
}

// All identifiers belong to this detached project. The worker never uses
// the editor's global ID counter or reads the active project's graph.
struct Builder {
    const RebuildInput& input;
    RebuildPlan plan;
    int serial=0;
    std::string id(const char* kind) {return std::string("rebuilt-")+kind+"-"+std::to_string(++serial);}
    Track& add(std::string name,float db,uint32_t color,Notes notes) {
        auto& t=plan.tracks.emplace_back();
        t.id=id("track");t.name=std::move(name);t.type=TrackType::Midi;t.output="master";
        t.color=color;t.volumeDb=std::clamp(db,-100.f,12.f);
        auto& clip=t.clips.emplace_back();
        clip.id=id("clip");clip.name=t.name;clip.lengthQ=input.lengthQ;clip.color=color;
        clip.notes=std::move(notes);
        return t;
    }
    DeviceState& voice(Track& t,const std::string& type,const std::string& patch,const Settings& edits={}) {
        auto& d=t.devices.emplace_back();
        d.id=id("device");d.type=type;d.name=deviceDisplayName(type)+" / "+patch;
        d.params=preset(type,patch)->params;
        for(const auto& [key,v]:edits) d.params.at(key)=v;
        return d;
    }
};

// Capture both timbres and macro ranges in a normal editable rack.
DeviceState bassRack(const RebuildRecipe& r,double bpm) {
    DeviceState bass;
    bass.type="instrumentrack";
    bass.name=r.bass+" / Growl stack";
    RackLayout layout;
    layout.layers={{1,r.bass,{{2,"arc"}}},{3,"Chatter",{{4,"arc"}}}};
    layout.nextUid=5;
    const auto rack=makeLayerRack(bass.type,layout);
    for(const auto& p:rack->params) bass.params.emplace(p.id,p.target.load());
    auto layer=[&](int uid,const std::string& name,const Settings& edits) {
        for(const auto& [key,value]:preset("arc",name)->params) bass.params.at(stageKey(uid,key))=value;
        for(const auto& [key,value]:edits) bass.params.at(stageKey(uid,key))=value;
    };
    const float hz=std::clamp(float(bpm/60.),.1f,6.f);
    Settings main;
    if(r.bass=="Gargoyle")
        main={{"output",-6},{"ampA",3},{"ampR",48},{"ampS",.92f},{"modA",45},{"modD",184},
              {"fm21",4.25f},{"fm32",2.3f},{"osc2semi",24},{"osc3semi",36},{"lfoRate",hz},
              {"lfoCut",.35f},{"glide",0},{"legato",0},{"cut1",620},{"cut2",2450},
              {"env1",2.75f},{"env2",-.64f},{"fx0mix",.52f},{"noise",.044f}};
    if(r.sub) main["sublevel"]=0;
    layer(2,r.bass,main);
    layer(4,"Gridlock",{{"output",-7},{"ampA",5},{"ampR",29},{"osc1semi",12},{"osc2semi",31},
                        {"osc3semi",19},{"cut1",3000},{"lfoRate",4*hz},{"lfoCut",1.55f},
                        {"lfoAmp",.76f},{"drive1",6},{"sublevel",0},{"fx2mix",.12f},
                        {"legato",0},{"glide",0},{"noise",.066f},{"fx1on",1},{"fx1mix",.28f}});
    bass.params.at(layerKey(3,"gain"))=-12.f+7*r.movement;
    auto map=[&](int macro,int stage,const char* key,float lo,float hi) {
        const auto dest=stageKey(stage,key);
        Param p=*rack->find(dest);
        const auto norm=[&](float v) {p.value=std::clamp(v,p.minV,p.maxV);return p.norm();};
        const float a=norm(lo),b=norm(hi),home=norm(bass.params.at(dest));
        layout.mappings.push_back({macro,dest,a,b});
        bass.params.at(macroKey(macro))=a==b?0:std::clamp((home-a)/(b-a),0.f,1.f);
    };
    const float cutoff=bass.params.at(stageKey(2,"cut1"));
    map(0,2,"cut1",.32f*cutoff,2.9f*cutoff);
    map(1,2,"fm21",0,7.9f);
    map(2,2,"modA",.5f,200);
    map(3,2,"env1",-1,5);
    map(4,4,"lfoRate",hz,7*hz);
    map(5,4,"lfoAmp",0,1);
    map(6,4,"fx2mix",0,.45f);
    map(7,4,"output",-24,-3);
    bass.state=encodeRack(layout);
    return bass;
}

void movement(Track& t,const Meter& meter,float amount,bool bass) {
    if(!(amount>0)) return;
    auto& clip=t.clips.front();
    const auto& d=t.devices.front();
    std::set<int> beats;
    for(const auto& note:clip.notes) beats.insert(int(note.startQ/meter.beat));
    auto lane=[&](const std::string& key,float lo,float peak,float tail) {
        const auto home=d.params.at(key);
        Lane automation;
        automation.id="device:"+d.id+":"+key;
        auto point=[&](double time,float to,float curve) {
            if(time<clip.lengthQ) automation.points.push_back({time,std::lerp(home,to,amount),curve});
        };
        for(const int beat:beats) {
            const bool accent=beat%meter.pulses==0;
            point(beat*meter.beat,lo,.2f);
            point((beat+.48)*meter.beat,accent?peak:std::lerp(home,peak,.78f),-.25f);
            point((beat+.89)*meter.beat,tail,0);
        }
        if(!automation.points.empty()) clip.automation.push_back(std::move(automation));
    };
    if(bass) {
        lane("macro1",.05f,.8f,.11f);
        lane("macro2",.28f,.8f,.57f);
        lane("macro6",.44f,.74f,.21f);
    } else {
        const float cutoff=d.params.at("cut1");
        lane("cut1",std::max(20.f,cutoff*.72f),std::min(20000.f,cutoff*2.4f),cutoff);
    }
}
} // namespace

std::vector<std::string> rebuildPresets(int part) {
    switch(part) {
        case 0:return {"Warehouse 909","Deep 808","Pocket 606","Gated 80s","Steel Room"};
        case 1:return {"Gargoyle","Depth Charge","Sidewinder","Underpass","Speed Dial","Low Tide",
                       "Foundation 808","South Slide","Redline 808","Jump Start","Gridlock"};
        case 2:return {"Gridlock","Laser Choir","Hoover Lift","Warehouse Hit","Jump Start","Panic Siren",
                       "Euro Stack","Flashbulb","Flame Keys","Glass Keys","Silver Lining","Blue Hour"};
        default:return {};
    }
}

RebuildPlan makeRebuild(const RebuildInput& input,const RebuildRecipe& recipe) {
    if(!validSource(input) || !(recipe.quantize>=0 && recipe.quantize<=1) ||
       !(recipe.movement>=0 && recipe.movement<=1) || !std::isfinite(recipe.drumsDb) ||
       !std::isfinite(recipe.bassDb) || !std::isfinite(recipe.leadDb)) return {};
    const Meter meter(input);
    Builder builder{input,{}};
    Notes parts[3];
    for(int i=0;i<3;++i) {
        auto& part=parts[i];
        for(auto n:input.notes[i]) {
            if(!(n.startQ>=0 && n.startQ<input.lengthQ && n.lengthQ>0 && std::isfinite(n.lengthQ)) ||
               n.pitch<0 || n.pitch>127 || !(n.velocity>0 && std::isfinite(n.velocity))) continue;
            if(i==0 && std::find(input.map.begin(),input.map.end(),n.pitch)==input.map.end()) continue;
            if(i!=0) n.startQ=snap(n.startQ,meter.beat/4,recipe.quantize,input.lengthQ);
            n.velocity=std::min(n.velocity,1.f);
            part.push_back(n);
        }
        if(i!=0) tidy(part,input.lengthQ);
    }
    Groove groove;
    if(!parts[0].empty()) {
        std::set<int> keys;
        for(int key:input.map) if(key<0 || key>127 || !keys.insert(key).second) return {};
        if(!preset("beatbox",recipe.kit)) return {};
        groove=rebuildDrums(parts[0],input,recipe,meter);
        auto& drums=builder.add("Drums / "+recipe.kit,recipe.drumsDb,0xfff38246,std::move(parts[0]));
        Settings kit;
        if(recipe.kit=="Warehouse 909")
            kit={{"gain0",1.5f},{"gain1",.60f},{"gain4",1.08f},{"gain5",1.2f},{"gain6",1},
                 {"snap",.89f},{"decay",.84f},{"drive",.69f},{"tune",1.1f}};
        for(size_t i=0;i<input.map.size();++i) kit["note"+std::to_string(i)]=float(input.map[i]);
        builder.voice(drums,"beatbox",recipe.kit,kit);
        builder.voice(drums,"reverb","Small Room",{{"mix",.052f}});
        builder.voice(drums,"eq","Vocal Clarity",{{"freq1",26},{"gain3",-2},{"freq3",365},
                      {"freq5",2500},{"gain5",4.4f},{"q5",.72f},{"freq7",6500},{"gain7",2.5f}});
    }
    Notes sub;
    if(!parts[1].empty()) {
        if(!preset("arc",recipe.bass)) return {};
        if(recipe.sub) sub=subLine(parts[1],meter,groove,input.lengthQ);
        auto& bass=builder.add("Bass / "+recipe.bass,recipe.bassDb,0xff3bd2b4,std::move(parts[1]));
        auto voice=bassRack(recipe,input.bpm);
        voice.id=builder.id("device");
        bass.devices.push_back(std::move(voice));
        builder.voice(bass,"eq","Vocal Clarity",{{"freq1",sub.empty()?26.f:130.f},{"gain3",-6},
                      {"freq3",328},{"q3",.7f},{"freq5",3190},{"gain5",4},{"q5",.8f},{"gain7",2}});
        builder.voice(bass,"clipper","Soft Edge");
        movement(bass,meter,recipe.movement,true);
    }
    if(!parts[2].empty()) {
        if(!preset("arc",recipe.lead)) return {};
        auto& lead=builder.add("Lead / "+recipe.lead,recipe.leadDb,0xffeb7295,std::move(parts[2]));
        builder.voice(lead,"arc",recipe.lead);
        builder.voice(lead,"reverb","Small Room",{{"mix",.12f}});
        movement(lead,meter,recipe.movement,false);
    }
    if(!sub.empty()) {
        auto& track=builder.add("Sub / Low Tide",recipe.bassDb-1,0xff43a5cd,std::move(sub));
        builder.voice(track,"arc","Low Tide",{{"osc2level",.04f},{"ampA",12},{"ampR",24},{"ampS",.99f},
                      {"output",-7},{"velocity",.34f},{"lfoAmp",0},{"legato",0},{"glide",0}});
    }
    return std::move(builder.plan);
}

std::shared_ptr<Media> renderRebuildPreview(const RebuildPlan& plan,const RebuildInput& in,int rate) {
    if(rate<8000 || rate>192000 || !validSource(in) || plan.tracks.empty() || plan.tracks.size()>4) return {};
    auto project=std::make_shared<Project>(Project::makeEmpty());
    project->bpm=in.bpm;project->numerator=in.numerator;project->denominator=in.denominator;
    project->metronome=project->loop=false;
    project->loopEnd=in.lengthQ;
    double first=in.lengthQ;
    for(const auto& t:plan.tracks) {
        if(t.type!=TrackType::Midi || t.clips.size()!=1 || t.devices.empty()) return {};
        for(const auto& d:t.devices)
            if(!d.pluginPath.empty() || (d.type!="beatbox" && d.type!="arc" && d.type!="instrumentrack" &&
               d.type!="reverb" && d.type!="eq" && d.type!="clipper")) return {};
        for(const auto& n:t.clips.front().notes) first=std::min(first,n.startQ);
    }
    if(!(first>=0 && first<in.lengthQ)) return {};
    // Skip long empty count-ins, but retain a short lead-in to the first hit.
    project->playhead=std::max(0.,first-.5);
    const double duration=(in.lengthQ-project->playhead)*60/in.bpm;
    const int total=int(std::ceil(rate*std::min(30.,duration+.25)));
    constexpr int block=256;
    project->tracks=plan.tracks;
    auto engine=std::make_unique<Engine>();
    engine->prepare(rate,block);
    engine->setProject(std::move(project));
    engine->play();
    auto clip=std::make_shared<Media>();
    clip->sampleRate=rate;clip->channels=2;
    clip->interleaved.resize(size_t(total)*2);
    float peak=0;
    for(int pos=0;pos<total;pos+=block) {
        const int frames=std::min(block,total-pos);
        auto* out=clip->interleaved.data()+2*pos;
        engine->process(out,nullptr,frames);
        for(int i=0;i<2*frames;++i) {
            if(!std::isfinite(out[i])) return {};
            peak=std::max(peak,std::abs(out[i]));
        }
    }
    if(peak<.000001f) return {};
    const float trim=std::min(.8f,.68f/peak);
    for(int i=0;i<total;++i) {
        const float fade=std::min({1.f,i/(rate*.001f),(total-1-i)/(rate*.025f)});
        clip->interleaved[2*i]*=trim*fade;
        clip->interleaved[2*i+1]*=trim*fade;
    }
    return clip;
}
} // namespace ghovlz
