#include "dsp/LayerRack.h"
#include "dsp/WaveData.h"
#include "dsp/Chains.h"
#include "dsp/Devices.h"
#include "dsp/Presets.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace ghovlz {
bool allowedRackStage(const std::string& type,bool instrument) {
    return isChainEffect(type) || (instrument &&
        (type=="arc" || type=="wavetable" || type=="beatbox" || type=="drumrack"));
}

RackLayout defaultRack(bool instrument) {
    RackLayout result;
    auto& layer=result.layers.emplace_back();
    layer.uid=result.nextUid++;
    layer.name=instrument?"ARC":"Dry";
    if(instrument) layer.stages.push_back({result.nextUid++,"arc"});
    return result;
}

namespace {
using Json=nlohmann::json;
namespace fs=std::filesystem;
constexpr size_t maxBytes=66*1024*1024;
constexpr int maxUid=std::numeric_limits<int>::max()-64;

Json parse(const std::string& bytes) {
    if(bytes.empty() || bytes.size()>maxBytes || bytes.find('\0')!=std::string::npos)
        throw std::runtime_error("Empty, invalid or oversized rack");
    std::array<std::set<std::string>,10> keys;
    return Json::parse(bytes,[&](int depth,Json::parse_event_t event,Json& token) {
        using E=Json::parse_event_t;
        if(depth>8) throw std::runtime_error("Invalid rack structure");
        if(event==E::object_start) keys[depth+1].clear();
        if(event==E::key && !keys[depth].insert(token.get<std::string>()).second)
            throw std::runtime_error("Duplicate rack property");
        return true;
    });
}
int integer(const Json& j,int lo,int hi) {
    if(!j.is_number_integer() || j.get<double>()<lo || j.get<double>()>hi)
        throw std::runtime_error("Invalid rack index");
    return j.get<int>();
}
float number(const Json& j,float lo,float hi,bool discrete=false) {
    if(!j.is_number()) throw std::runtime_error("Expected a numeric rack parameter");
    const double value=j.get<double>();
    if(!std::isfinite(value) || value<lo || value>hi || (discrete && std::trunc(value)!=value))
        throw std::runtime_error("Rack parameter is outside its range");
    return static_cast<float>(value);
}
std::string title(const Json& j) {
    auto name=j.get<std::string>();
    if(name.size()>240 || name.find_first_not_of(' ')==std::string::npos ||
       std::any_of(name.begin(),name.end(),[](unsigned char c){return c<32 || c==127;}))
        throw std::runtime_error("Invalid rack or layer name");
    return name;
}

Json layoutJson(const RackLayout& rack) {
    Json layers=Json::array(),mappings=Json::array();
    for(const auto& layer:rack.layers) {
        Json stages=Json::array();
        for(const auto& s:layer.stages) {
            Json stage={{"uid",s.uid},{"type",s.type}};
            if(!s.tables.empty()) stage["tables"]=s.tables;
            stages.push_back(std::move(stage));
        }
        layers.push_back({{"uid",layer.uid},{"name",layer.name},{"stages",std::move(stages)}});
    }
    for(const auto& m:rack.mappings)
        mappings.push_back({{"macro",m.macro},{"target",m.target},{"low",m.low},{"high",m.high}});
    return {{"version",1},{"nextUid",rack.nextUid},{"layers",std::move(layers)},{"mappings",std::move(mappings)}};
}

RackLayout readLayout(const Json& j,bool instrument) {
    if(!j.is_object() || j.size()!=4 || integer(j.at("version"),1,1)!=1 ||
       !j.at("layers").is_array() || j.at("layers").empty() || j.at("layers").size()>8 ||
       !j.at("mappings").is_array() || j.at("mappings").size()>4096)
        throw std::runtime_error("Invalid rack layout, expected 1–8 layers");
    RackLayout rack;
    rack.nextUid=integer(j.at("nextUid"),2,maxUid);
    std::set<int> seen;
    auto uid=[&](const Json& node) {
        const int value=integer(node.at("uid"),1,rack.nextUid-1);
        if(!seen.insert(value).second) throw std::runtime_error("Duplicate rack ID");
        return value;
    };
    size_t count=0;
    for(const auto& item:j.at("layers")) {
        if(!item.is_object() || item.size()!=3 || !item.at("stages").is_array() ||
           item.at("stages").size()>8 || (count+=item.at("stages").size())>32)
            throw std::runtime_error("A rack allows 8 devices per layer and 32 devices total");
        auto& layer=rack.layers.emplace_back();
        layer.uid=uid(item);
        layer.name=title(item.at("name"));
        for(const auto& s:item.at("stages")) {
            if(!s.is_object() || s.size()!=(s.contains("tables")?3:2)) throw std::runtime_error("Invalid rack stage");
            auto type=s.at("type").get<std::string>();
            if(!allowedRackStage(type,instrument && layer.stages.empty()))
                throw std::runtime_error("Only native effects or a single leading instrument can go here");
            auto tables=s.value("tables",std::string{});
            if(!tables.empty()) {
                WaveSet bank;
                if(type!="arc" || !decodeWaveTables(tables,bank)) throw std::runtime_error("Invalid ARC table in rack");
            }
            layer.stages.push_back({uid(s),std::move(type),std::move(tables)});
        }
    }
    if(j.at("mappings").empty()) return rack;
    // Resolve by stable stage ID and the actual device schema. A layout can
    // reorder and remove stages without ever renumbering a surviving target.
    // Cache only immutable control IDs, never DSP instances. A layout can
    // have thousands of controls even when just one of them is mapped.
    static thread_local std::map<std::string,std::set<std::string>> schemas;
    std::map<std::string,std::string> stageTypes;
    for(const auto& layer:rack.layers) for(const auto& stage:layer.stages)
        stageTypes.emplace("d"+std::to_string(stage.uid),stage.type);
    std::set<std::string> targets;
    for(const auto& item:j.at("mappings")) {
        if(!item.is_object() || item.size()!=4) throw std::runtime_error("Invalid rack mapping");
        auto target=item.at("target").get<std::string>();
        const auto dot=target.find('.');
        const auto stage=stageTypes.find(target.substr(0,dot));
        if(dot==std::string::npos || stage==stageTypes.end())
            throw std::runtime_error("Unknown macro target device");
        const auto& type=stage->second;
        if(!schemas.contains(type)) {
            const auto device=createDevice(type);
            if(!device) throw std::runtime_error("Unknown rack device");
            std::set<std::string> controls{"@input","@output","@bypass"};
            for(const auto& p:device->params) controls.insert(p.id);
            schemas.emplace(type,std::move(controls));
        }
        if(!schemas.at(type).contains(target.substr(dot+1)) || !targets.insert(target).second)
            throw std::runtime_error("Unknown or repeated macro target");
        rack.mappings.push_back({integer(item.at("macro"),0,7),std::move(target),
            number(item.at("low"),0,1),number(item.at("high"),0,1)});
    }
    return rack;
}

DeviceState readRack(const Json& j,bool defaults) {
    if(!j.is_object() || j.size()!=8 || integer(j.at("version"),1,1)!=1 ||
       !j.at("params").is_object() || !j.at("bypass").is_boolean())
        throw std::runtime_error("Unsupported rack format");
    DeviceState d;
    d.type=j.at("type").get<std::string>();
    if(!isLayerRack(d.type)) throw std::runtime_error("Expected a native rack");
    d.name=title(j.at("name"));
    d.inputTrim=number(j.at("inputTrim"),-36,18);
    d.outputTrim=number(j.at("outputTrim"),-36,18);
    d.bypass=j.at("bypass").get<bool>();
    const auto layout=readLayout(j.at("layout"),d.type=="instrumentrack");
    d.state=encodeRack(layout);
    const auto rack=makeLayerRack(d.type,layout);
    if(!rack) throw std::runtime_error("Cannot create rack");
    const auto& params=j.at("params");
    std::set<std::string> legacy;
    for(auto& layer:layout.layers) for(auto& child:layer.stages)
        if(child.type=="arc" && !params.contains(stageKey(child.uid,"osc1table")))
            for(int i=1;i<=3;++i) for(auto tag:{"table","pos","wtEnv","wtLfo","warp","amount"})
                legacy.insert(stageKey(child.uid,"osc"+std::to_string(i)+tag));
    size_t matched=0;
    for(const auto& p:rack->params) {
        const auto it=params.find(p.id);
        if(it==params.end()) {
            if(!defaults && !legacy.count(p.id)) throw std::runtime_error("Incomplete rack parameters");
            d.params.emplace(p.id,p.target.load());
        } else {
            ++matched;
            d.params.emplace(p.id,number(*it,p.minV,p.maxV,p.steps()>0));
        }
    }
    if(matched!=params.size()) throw std::runtime_error("Unknown rack parameter");
    for(const auto& l:layout.layers) {
        const auto value=[&](const char* key){return d.params.at(layerKey(l.uid,key));};
        if(value("keyLow")>value("keyHigh") || value("velLow")>value("velHigh"))
            throw std::runtime_error("Inverted key or velocity zone");
    }
    return d;
}

void writeFile(const fs::path& path,const std::string& bytes) {
    if(bytes.size()>maxBytes) throw std::runtime_error("Rack file exceeds 1 MiB");
    auto temp=path;
    temp+="."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".tmp";
    FILE* out=nullptr;
#ifdef _WIN32
    _wfopen_s(&out,temp.c_str(),L"wbx");
#else
    out=std::fopen(temp.c_str(),"wbx");
#endif
    if(!out) throw std::runtime_error("Cannot write to this folder");
    const auto written=std::fwrite(bytes.data(),1,bytes.size(),out);
    std::error_code ec;
    if(std::fclose(out)==0 && written==bytes.size()) {
        fs::rename(temp,path,ec);
        if(!ec) return;
    }
    fs::remove(temp,ec);
    throw std::runtime_error("Could not replace rack file");
}
} // namespace

std::string encodeRack(const RackLayout& rack) {return layoutJson(rack).dump();}

bool decodeRack(const std::string& bytes,bool instrument,RackLayout& out,std::string& error) {
    error.clear();
    try {
        auto rack=readLayout(parse(bytes),instrument);
        out=std::move(rack);
        return true;
    } catch(const Json::exception&) {error="Invalid rack layout JSON";}
      catch(const std::exception& e) {error=e.what();}
    return false;
}

bool saveRackFile(const fs::path& path,const DeviceState& d,std::string& error) {
    error.clear();
    try {
        if(!isLayerRack(d.type) || !d.pluginPath.empty()) throw std::runtime_error("Select a native rack");
        auto layout=d.state.empty()?layoutJson(defaultRack(d.type=="instrumentrack")):parse(d.state);
        Json j{{"version",1},{"type",d.type},{"name",d.name},{"inputTrim",d.inputTrim},
            {"outputTrim",d.outputTrim},{"bypass",d.bypass},{"params",d.params},{"layout",std::move(layout)}};
        j["params"]=readRack(j,true).params;
        writeFile(path,j.dump(2)+'\n');
        return true;
    } catch(const Json::exception&) {error="Invalid rack data";}
      catch(const std::exception& e) {error=e.what();}
    return false;
}

bool loadRackFile(const fs::path& path,DeviceState& out,std::string& error) {
    error.clear();
    try {
        if(!fs::is_regular_file(path)) throw std::runtime_error("Cannot open rack file");
        const auto size=fs::file_size(path);
        if(!size || size>maxBytes) throw std::runtime_error("Empty or oversized rack file");
        std::ifstream in(path,std::ios::binary);
        std::string bytes(static_cast<size_t>(size),'\0');
        if(!in.read(bytes.data(),static_cast<std::streamsize>(size)) || in.peek()!=EOF || in.bad())
            throw std::runtime_error("Cannot read rack file");
        auto rack=readRack(parse(bytes),false);
        out=std::move(rack);
        return true;
    } catch(const Json::exception&) {error="Invalid rack file JSON";}
      catch(const std::exception& e) {error=e.what();}
    return false;
}

namespace {
// Presets below use natural units (Hz, dB, ms). Convert each macro range
// through the same parameter skew as the editor, including inverse ranges.
struct Recipe {
    DeviceState d;
    RackLayout layout;
    struct Range {int macro;std::string key;float low,high;};
    std::vector<Range> ranges;
    Recipe(const char* name,bool instrument) {
        d.name=name;
        d.type=instrument?"instrumentrack":"effectrack";
    }
    void layer(const char* name,float gain,float pan=0,int keyLo=0,int keyHi=127,int velLo=1,int velHi=127) {
        const int id=layout.nextUid++;
        layout.layers.push_back({id,name,{}});
        d.params[layerKey(id,"gain")]=gain;
        d.params[layerKey(id,"pan")]=pan;
        d.params[layerKey(id,"keyLow")]=float(keyLo);
        d.params[layerKey(id,"keyHigh")]=float(keyHi);
        d.params[layerKey(id,"velLow")]=float(velLo);
        d.params[layerKey(id,"velHigh")]=float(velHi);
    }
    int add(const char* type,const char* patch) {
        const int uid=layout.nextUid++;
        layout.layers.back().stages.push_back({uid,type});
        const auto& bank=factoryPresets(type);
        const auto found=std::find_if(bank.begin(),bank.end(),[&](const auto& p){return p.name==patch;});
        if(found==bank.end()) throw std::logic_error(std::string("Unknown rack preset ")+patch);
        for(const auto& [key,value]:found->params) d.params.emplace(stageKey(uid,key),value);
        return uid;
    }
    void map(int macro,int stage,const char* control,float lo,float hi) {
        ranges.push_back({macro-1,stageKey(stage,control),lo,hi});
    }
    DeviceState finish() {
        const auto device=makeLayerRack(d.type,layout);
        if(!device) throw std::logic_error("Invalid factory rack "+d.name);
        for(const auto& p:device->params) d.params.try_emplace(p.id,p.target.load());
        for(const auto& r:ranges) {
            auto* target=device->find(r.key);
            if(!target) throw std::logic_error("Unknown rack mapping "+r.key);
            Param p=*target;
            p.value=r.low;
            const float a=p.norm();
            p.value=r.high;
            const float b=p.norm();
            layout.mappings.push_back({r.macro,r.key,a,b});
            d.params.at(macroKey(r.macro))=.5f;
            p.setNorm(.5f*(a+b));
            d.params.at(r.key)=p.value;
        }
        d.state=encodeRack(layout);
        return std::move(d);
    }
};

std::vector<DeviceState> buildRacks() {
    std::vector<DeviceState> result;
    {
        Recipe r("808 Rave Split",true);
        r.layer("Sub to B2",-1,0,0,47);
        const auto sub=r.add("arc","South Slide");
        r.layer("Stabs from C3",-3,0,48);
        const auto stab=r.add("arc","Warehouse Hit");
        const auto echo=r.add("delay","Vocal Repeat");
        r.map(1,sub,"glide",12,240);
        r.map(2,sub,"ampR",45,560);
        r.map(3,sub,"drive1",0,12);
        r.map(3,sub,"@output",1,-3);
        r.map(4,stab,"cut1",700,7600);
        r.map(5,stab,"detune",2,26);
        r.map(6,stab,"ampR",50,760);
        r.map(7,echo,"feedback",.04f,.54f);
        r.map(8,echo,"mix",0,.32f);
        result.push_back(r.finish());
    }
    {
        Recipe r("Velvet Glass",true);
        r.layer("PWM strings",-4,-.12f);
        const auto pad=r.add("arc","June Strings");
        r.layer("Glass at 70+",-8,.15f,0,127,70);
        const auto hit=r.add("wavetable","Glass Pluck");
        const auto hall=r.add("reverb","Dark Hall");
        r.map(1,pad,"cut1",460,3550);
        r.map(1,hit,"cutoff",2700,13200);
        r.map(2,pad,"ampA",40,780);
        r.map(3,pad,"ampR",280,3450);
        r.map(4,pad,"fx1mix",.06f,.78f);
        r.map(5,hit,"position",0,.55f);
        r.map(6,hit,"decay",.06f,.46f);
        r.map(7,hit,"@output",-16,4);
        r.map(8,hall,"mix",.06f,.66f);
        result.push_back(r.finish());
    }
    {
        Recipe r("Pocket Machines",true);
        r.layer("808 shells",-3,0,0,41);
        const auto body=r.add("beatbox","Deep 808");
        r.layer("909 tops",-5,0,42);
        const auto metal=r.add("beatbox","Warehouse 909");
        const auto room=r.add("reverb","Small Room");
        r.map(1,body,"decay",.52f,1.82f);
        r.map(2,body,"snap",.05f,.85f);
        r.map(3,body,"drive",.02f,.64f);
        r.map(4,metal,"decay",.38f,1.48f);
        r.map(5,metal,"color",.21f,.97f);
        r.map(6,metal,"width",0,1);
        r.map(7,metal,"@output",-8,2);
        r.map(8,room,"mix",0,.36f);
        result.push_back(r.finish());
    }
    {
        Recipe r("Touch Keys",true);
        r.layer("Mist 1 to 81",-3,0,0,127,1,81);
        const auto soft=r.add("arc","Mist Keys");
        r.layer("Flame 82+",-4,0,0,127,82);
        const auto bright=r.add("arc","Flame Keys");
        const auto repeat=r.add("delay","Slapback");
        r.map(1,soft,"cut1",540,4700);
        r.map(1,bright,"cut1",1100,9000);
        r.map(2,soft,"ampR",100,1750);
        r.map(2,bright,"ampR",60,840);
        r.map(3,soft,"fx1depth",.1f,.95f);
        r.map(4,soft,"fx1mix",0,.68f);
        r.map(5,bright,"drive1",0,9);
        r.map(6,bright,"@output",-7,2);
        r.map(7,repeat,"timeMs",65,195);
        r.map(8,repeat,"mix",0,.28f);
        result.push_back(r.finish());
    }
    {
        Recipe r("Parallel Drum Crush",false);
        r.layer("Direct",-2);
        r.layer("Crush",-10);
        const auto comp=r.add("compressor","Parallel Drums");
        r.d.params.at(stageKey(comp,"mix"))=1;
        const auto grit=r.add("saturator","Drum Crunch");
        r.map(1,grit,"@output",-12,5);
        r.map(2,comp,"threshold",-14,-42);
        r.map(3,comp,"attack",.4f,18);
        r.map(4,comp,"release",35,168);
        r.map(5,comp,"ratio",2,14);
        r.map(6,grit,"drive",3,25);
        r.map(6,grit,"output",-2,-9);
        r.map(7,grit,"tone",-.58f,.72f);
        r.map(8,grit,"mix",0,.86f);
        result.push_back(r.finish());
    }
    {
        Recipe r("Dub Space",false);
        r.layer("Direct",-1);
        r.layer("Echo",-11,-.3f);
        const auto hp=r.add("filter","Cut Rumble");
        const auto echo=r.add("delay","Echo Send");
        r.layer("Hall",-13,.3f);
        const auto lp=r.add("filter","Muffled Piano");
        const auto hall=r.add("reverb","Hall Send");
        r.map(1,echo,"@output",-12,5);
        r.map(2,echo,"timeMs",125,625);
        r.map(3,echo,"feedback",.12f,.78f);
        r.map(4,hp,"cutoff",80,460);
        r.map(5,hall,"@output",-13,6);
        r.map(6,lp,"cutoff",1300,12400);
        r.map(7,hall,"size",.43f,.99f);
        r.map(8,hall,"damp",.12f,.88f);
        result.push_back(r.finish());
    }
    {
        Recipe r("Vocal Doubles",false);
        r.layer("Centre",-1.5f);
        r.layer("Left",-14,-.82f);
        const auto left=r.add("delay","Echo Send");
        const auto chorus=r.add("chorus","Light Double");
        r.layer("Right",-14,.82f);
        const auto right=r.add("delay","Echo Send");
        const auto wobble=r.add("chorus","Tape Flutter");
        r.map(1,left,"@output",-10,6);
        r.map(1,right,"@output",-10,6);
        r.map(2,left,"timeMs",12,37);
        r.map(2,right,"timeMs",22,56);
        r.map(3,left,"feedback",0,.12f);
        r.map(3,right,"feedback",0,.09f);
        r.map(4,chorus,"depth",0,.48f);
        r.map(5,chorus,"rate",.08f,.81f);
        r.map(6,wobble,"depth",.01f,.13f);
        r.map(7,wobble,"rate",1.6f,4.6f);
        r.map(8,chorus,"mix",.08f,.68f);
        r.map(8,wobble,"mix",.16f,.81f);
        result.push_back(r.finish());
    }
    {
        Recipe r("Parallel Colour",false);
        r.layer("Clean",-5);
        r.layer("Tape",-12);
        const auto tape=r.add("tape","Studio 15");
        r.layer("Circuit",-13);
        const auto console=r.add("analog","Moving Console");
        r.map(1,tape,"@output",-8,3);
        r.map(1,console,"@output",3,-8);
        r.map(2,tape,"drive",1,12);
        r.map(3,tape,"loss",.05f,.58f);
        r.map(4,tape,"wow",0,.17f);
        r.map(5,console,"midDrive",1,11);
        r.map(6,console,"highDrive",0,9);
        r.map(7,console,"drift",.03f,.85f);
        r.map(8,console,"tolerance",.05f,.74f);
        result.push_back(r.finish());
    }
    return result;
}
} // namespace

const std::vector<DeviceState>& factoryRacks() {
    static const auto bank=buildRacks();
    return bank;
}
} // namespace ghovlz
