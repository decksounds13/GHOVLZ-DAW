#include "ui/PreviewBank.h"
#include "ui/PluginPatch.h"
#include "ui/Studio.h"
#include <cmath>
#include <chrono>
#include "host/AuditionWorker.h"
#include "dsp/Chains.h"
#include "dsp/Devices.h"
#include "dsp/LayerRack.h"
#include "dsp/PresetFile.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>

namespace ghovlz {
namespace {
using S=std::string;
using Json=nlohmann::json;
namespace fs=std::filesystem;
using Bank=PreviewBank;
S utf8(const fs::path& p) {
    auto bytes=p.u8string();
    return {bytes.begin(),bytes.end()};
}
fs::path pathOf(const S& text) {return fs::path(std::u8string(text.begin(),text.end()));}
S lower(S s) {
    for(auto& c:s) if(c>='A' && c<='Z') c+=32;
    return s;
}
bool usable(const S& p) {
    return !p.empty() && p.size()<=16000 && p.find_first_of("\r\n\0",0,3)==S::npos;
}
S fileKey(const fs::path& file) {
    auto path=utf8(file.lexically_normal().make_preferred());
#ifdef _WIN32
    path=lower(path);
#endif
    return "bank:file:"+path;
}
Bank::Entry chainRow(const EffectChain& chain,const S& name,const S& key,bool user) {
    S types;
    for(const auto& d:chain.devices) types+=" "+deviceDisplayName(d.type);
    return {{key,name,user?"User":"GHOVLZ",std::to_string(chain.devices.size())+" effects","Chain",types},chain.devices};
}
Bank::Entry rackRow(DeviceState state,const S& name,const S& key,bool user) {
    RackLayout layout;
    S error;
    const bool instrument=state.type=="instrumentrack";
    if(!isLayerRack(state.type) || !decodeRack(state.state,instrument,layout,error))
        throw std::runtime_error("Invalid rack layout");
    S details=state.type+" "+state.name;
    if(layout.layers.size()>1) details+=" parallel";
    auto custom=[&](const RackLayer& layer,const char* key,float normal) {
        const auto p=state.params.find(layerKey(layer.uid,key));
        return p!=state.params.end() && p->second!=normal;
    };
    for(const auto& layer:layout.layers) {
        details+=" "+layer.name;
        if(instrument && (custom(layer,"keyLow",0) || custom(layer,"keyHigh",127))) details+=" split key";
        if(instrument && (custom(layer,"velLow",1) || custom(layer,"velHigh",127))) details+=" split velocity";
        for(const auto& stage:layer.stages) details+=" "+stage.type+" "+deviceDisplayName(stage.type);
    }
    return {{key,name,user?"User":"GHOVLZ",deviceDisplayName(state.type),"Rack",std::move(details)},
            {std::move(state)},instrument};
}
Bank::Entry nativeFile(const fs::path& path) {
    const auto key=fileKey(path);
    const int kind=Bank::fileKind(utf8(path));
    S error;
    if(kind==Bank::Racks) {
        DeviceState rack;
        if(!loadRackFile(path,rack,error)) throw std::runtime_error(error);
        return rackRow(std::move(rack),utf8(path.stem()),key,true);
    }
    const auto name=utf8(path.stem().stem());
    if(kind==Bank::Chains) {
        EffectChain chain;
        if(!loadChainFile(path,chain,error)) throw std::runtime_error(error);
        return chainRow(chain,name,key,true);
    }
    const bool arc=lower(utf8(path)).ends_with(".arc.json");
    S type="arc";
    if(!arc) {
        if(fs::file_size(path)>16*1024*1024) throw std::runtime_error("Oversize preset");
        std::ifstream in(path,std::ios::binary);
        const auto data=Json::parse(in,[](int depth,Json::parse_event_t,Json&){
            if(depth>2) throw std::runtime_error("Invalid structure");
            return true;
        });
        type=data.at("type").get<S>();
        if(data.at("version")==2 && (type=="vst2" || type=="vst3")) {
            DeviceState state;
            state.type=type;
            state.pluginPath=data.at("pluginPath").get<S>();
            state.state=data.at("state").get<S>();
            state.params=data.at("params").get<std::map<S,float>>();
            if(!usable(state.pluginPath) || state.state.starts_with("file:") ||
               state.state.starts_with("program:") || state.params.size()>16384 ||
               (state.params.empty() && state.state.empty())) throw std::runtime_error("Invalid plug-in snapshot");
            for(const auto& [id,value]:state.params) if(!usable(id) || !std::isfinite(value) || value<0 || value>1)
                throw std::runtime_error("Invalid plug-in parameter");
            auto title=utf8(pathOf(state.pluginPath).stem());
            state.name=title+" / "+name;
            return {{key,name,"User",title,"User",type},{std::move(state)},data.value("instrument",false)};
        }
    }
    static const auto native=nativeDeviceTypes();
    if(isLayerRack(type) || std::find(native.begin(),native.end(),type)==native.end())
        throw std::runtime_error("Unknown native preset");
    auto device=createDevice(type);
    DeviceState state;
    state.type=type;
    const S title=deviceDisplayName(type);
    state.name=title+" / "+name;
    if(!device || !loadPresetFile(path,*device,state.params,error,arc,&state.state)) throw std::runtime_error(error);
    return {{key,name,"User",title,"User",type},{std::move(state)}};
}
}

bool savePluginPatch(Studio& s,const fs::path& file,const S& id,S& error) {
    try {
        const auto* device=s.p.findDevice(id);
        if(!device || !s.e.device(id) || s.e.recording() || !s.approvedPlugin(device->pluginPath))
            throw std::runtime_error("Stop recording and select a scanned plug-in");
        DeviceState copy=*device;
        s.e.snapshotDevice(copy);
        if(copy.state.empty() && copy.params.empty()) throw std::runtime_error("Plug-in exposes no state");
        bool instrument=false;
        for(const auto& item:s.plugins->entries) if(item.path==copy.pluginPath) {
            instrument=instrumentCategory(item.category);
        }
        const S data=Json{{"version",2},{"type",copy.type},{"pluginPath",copy.pluginPath},{"state",copy.state},
                          {"params",copy.params},{"instrument",instrument}}.dump();
        if(data.size()>16*1024*1024) throw std::runtime_error("Plug-in preset exceeds 16 MiB");
        auto temp=file;
        temp+="."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".tmp";
        std::ofstream out(temp,std::ios::binary);
        out<<data;
        out.close();
        std::error_code ec;
        if(out) fs::rename(temp,file,ec);
        if(!out || ec) {fs::remove(temp,ec);throw std::runtime_error("Cannot save plug-in preset");}
        return true;
    } catch(const std::exception& ex) {error=ex.what();return false;}
}

int PreviewBank::fileKind(const S& path) {
    const auto text=lower(path);
    if(text.ends_with(".ghrack")) return Racks;
    if(text.ends_with(".ghchain.json")) return Chains;
    if(text.ends_with(".arc.json") || text.ends_with(".ghpreset.json")) return User;
    if(text.ends_with(".fxp") || text.ends_with(".vstpreset")) return Vst;
    return -1;
}

void PreviewBank::read(const S& file) {
    config=file;
    locations.clear();
    try {
        const auto path=pathOf(file);
        if(!fs::is_regular_file(path) || fs::file_size(path)>1024*1024) return;
        std::ifstream input(path,std::ios::binary);
        const auto doc=Json::parse(input,[](int depth,Json::parse_event_t,Json&){
            if(depth>3) throw std::runtime_error("Invalid preset list");
            return true;
        });
        if(doc.at("version")!=1 || !doc.at("locations").is_array()) return;
        for(const auto& row:doc.at("locations")) {
            if(locations.size()>=1024) break;
            if(!row.is_object()) continue;
            Location l{row.value("path",S{}),row.value("plugin",S{})};
            if(usable(l.path) && pathOf(l.path).is_absolute() && (l.plugin.empty() || usable(l.plugin)))
                locations.push_back(std::move(l));
        }
    } catch(...) {locations.clear();}
}

bool PreviewBank::remember(Location location) {
    if(!usable(location.path)) return false;
    if(std::find(locations.begin(),locations.end(),location)!=locations.end()) return true;
    if(locations.size()>=1024) return false;
    locations.push_back(std::move(location));
    if(config.empty()) return true;
    try {
        auto entries=Json::array();
        for(const auto& l:locations) entries.push_back({{"path",l.path},{"plugin",l.plugin}});
        const auto bytes=Json{{"version",1},{"locations",entries}}.dump(2);
        if(bytes.size()>1024*1024) return false;
        const auto temp=pathOf(config+".tmp");
        std::ofstream out(temp,std::ios::binary|std::ios::trunc);
        out<<bytes;
        out.close();
        if(!out) return false;
        fs::rename(temp,pathOf(config));
        return true;
    } catch(...) {return false;}
}

PreviewBank::Results PreviewBank::collect(int source,std::vector<Location> paths,PluginEntry plugin,
                                         S scanner,std::stop_token stop) {
    Results result;
    auto& rows=result.rows;
    if(source==Racks) for(const auto& rack:factoryRacks())
        rows.push_back(rackRow(rack,rack.name,"bank:rack:"+rack.type+":"+rack.name,false));
    if(source==Chains) for(const auto& chain:factoryChains())
        rows.push_back(chainRow(chain,chain.name,"bank:factory:"+chain.name,false));
    const auto meta=pluginSearchItem(plugin);
    const bool vst=source==Vst,legacy=meta.format=="VST2";
    const bool instrument=instrumentCategory(plugin.category);
    auto program=[&](const S& title,const S& key,const S& state) {
        DeviceState d;
        d.name=plugin.name+" / "+title;
        d.pluginPath=plugin.path;
        d.type=legacy?"vst2":"vst3";
        d.state=state;
        rows.push_back({{"bank:"+meta.key+"|"+key,title,plugin.vendor,plugin.name,meta.format,plugin.path},
                        {std::move(d)},instrument});
    };
    if(vst) {
        if(plugin.path.empty() || plugin.blocked || stop.stop_requested()) return result;
        auto names=queryPluginPrograms(scanner,plugin.path,stop,result.warning);
        if(stop.stop_requested()) return {};
        if(!result.warning.empty()) return result;
        program("Default","default","");
        for(size_t i=0;i<names.size();++i) {
            const S state="program:"+std::to_string(i);
            program(names[i].empty()?"Program "+std::to_string(i+1):names[i],state,state);
        }
    }
    const auto fixed=rows.size();
    std::set<S> seen;
    size_t remaining=64*1024*1024;
    auto visit=[&](const fs::path& file) {
        try {
            const auto path=utf8(file);
            if(fileKind(path)!=source || !usable(path) || !seen.insert(fileKey(file)).second) return;
            if(!fs::is_regular_file(file)) return;
            if(vst) {
                if(lower(path).ends_with(".fxp")!=legacy) return;
                program(utf8(file.stem()),fileKey(file),"file:"+path);
            } else {
                // Limit the cost of large plug-in snapshots across a folder.
                const auto size=fs::file_size(file);
                if(size>remaining) {++result.skipped;return;}
                auto row=nativeFile(file);
                remaining-=size;
                rows.push_back(std::move(row));
            }
        } catch(...) {++result.skipped;}
    };
    int budget=20000;
    for(const auto& l:paths) {
        if(stop.stop_requested()) return {};
        if(l.plugin!=(vst?plugin.path:S{})) continue;
        try {
            const auto file=pathOf(l.path);
            if(!fs::is_directory(file)) {visit(file);continue;}
            if(file==file.root_path()) continue;
            std::error_code ec;
            for(fs::recursive_directory_iterator it(file,fs::directory_options::skip_permission_denied,ec),end;
                !ec && it!=end;it.increment(ec)) {
                if(stop.stop_requested()) return {};
                if(--budget<=0 || rows.size()-fixed>=2048) break;
                if(it.depth()>=6 || it->is_symlink(ec)) it.disable_recursion_pending();
                visit(it->path());
            }
            if(budget<=0 || rows.size()-fixed>=2048) {
                result.warning="Preset folder limit reached   /   Choose a smaller folder";
                break;
            }
        } catch(...) {++result.skipped;}
    }
    std::sort(rows.begin()+fixed,rows.end(),[](const auto& a,const auto& b){
        return a.item.name==b.item.name?a.item.key<b.item.key:a.item.name<b.item.name;
    });
    return result;
}
} // namespace ghovlz
