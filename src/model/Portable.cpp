#include "model/Portable.h"
#include "core/Assets.h"
#include "dsp/LayerRack.h"
#include "host/LegacyPlugin.h"
#include "io/WavFile.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace ghovlz {
namespace fs=std::filesystem;

// The VST3 controller chunk is independent of the component. Preserve it,
// the signature prefix, version and all trailing bytes exactly as received.
bool NamFiles::read(const std::string& state) {
    *this={};
    size_t start=state.starts_with("V3:")?3:0;
    auto split=start?state.find(':',start):std::string::npos;
    if(start && split==std::string::npos)return false;
    if(start)controller=state.substr(split);
    auto bytes=decodePluginState(state.substr(start,split-start));
    constexpr std::string_view signature="###NeuralAmpModeler###";
    size_t pos=bytes.find(signature);
    if(pos==std::string::npos)return false;
    pos+=signature.size();
    auto next=[&](std::string& s){
        if(bytes.size()-pos<4)return false;
        uint32_t n=0;
        for(int i=0;i<4;++i)n|=uint32_t(uint8_t(bytes[pos++]))<<(8*i);
        if(n>32768 || n>bytes.size()-pos)return false;
        s.assign(bytes,pos,n);pos+=n;
        return s.find('\0')==std::string::npos;
    };
    if(!next(version))return false;
    prefix=bytes.substr(0,pos);
    if(!next(model)||!next(ir))return false;
    tail=bytes.substr(pos);
    return true;
}
std::string NamFiles::replace(const std::string& amp,const std::string& cab) const {
    if(prefix.empty() || version!="0.8.2" || amp.size()>32768 || cab.size()>32768)return {};
    std::string bytes=prefix;
    for(auto* field:{&amp,&cab}){
        for(int i=0;i<4;++i)bytes.push_back(char((field->size()>>(8*i))&255));
        bytes+=*field;
    }
    bytes+=tail;
    auto encoded=encodePluginState(bytes.data(),bytes.size());
    if(encoded.empty() || controller.empty())return encoded;
    return "V3:"+encoded+controller;
}

namespace {
using S=std::string;
constexpr std::string_view token="@GHOVLZ/Devices/";
constexpr const char* maps[]={"Bridge-Clean.wav","Bridge-DI.wav","Spanish-Nylon.wav"};
S utf(const fs::path& p){auto b=p.u8string();return S(b.begin(),b.end());}
S lower(S s){for(char& c:s)c=char(std::tolower(static_cast<unsigned char>(c)));return s;}
bool nam(const DeviceState& d) {
    if(d.type!="vst3")return false;
    auto stem=lower(utf(fs::u8path(d.pluginPath).stem()));
    std::erase_if(stem,[](char c){return c==' ' || c=='-' || c=='_';});
    return stem=="neuralampmodeler" || stem=="neuralampmodeller";
}
bool plain(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(fs::symlink_status(p,ec)) && !ec;
}
bool localFile(const fs::path& root,const fs::path& path) {
    std::error_code ec;
    if(!plain(path) || fs::is_symlink(path.parent_path(),ec) || ec)return false;
    auto base=fs::canonical(root,ec);
    if(ec)return false;
    auto resolved=fs::canonical(path,ec);
    return !ec && resolved.parent_path()==base/path.parent_path().filename();
}
bool assetName(const S& name,const char* ext){
    return name.size()<144 && !name.empty() && name.find_first_of("/\\:") == S::npos &&
           name.front()!='.' && lower(utf(fs::u8path(name).extension()))==ext;
}
bool validSource(const fs::path& file,bool amp){
    if(!file.is_absolute() || utf(file).starts_with("\\\\") ||
       utf(file).starts_with("//") || !plain(file) || !assetName(utf(file.filename()),amp?".nam":".wav") ||
       fs::file_size(file)>128*1024*1024)return false;
    if(!amp){
        WavData header;int n=0;
        return readWavPrefix(utf(file),header,0,n) && n>0;
    }
    std::ifstream stream(file,std::ios::binary);
    auto j=nlohmann::json::parse(stream,nullptr,false);
    return j.is_object() && j.contains("version") && j.contains("architecture") && j.contains("weights");
}
S clean(S v){
    for(auto& c:v)if(static_cast<unsigned char>(c)<32 || S("/\\:*?\"<>|").find(c)!=S::npos)c='_';
    if(v.size()>72){
        size_t n=72;while(n && (v[n]&192)==128)--n;
        v.resize(n);
    }
    while(!v.empty() && (v.back()=='.'||v.back()==' '))v.pop_back();
    return v.empty()?"Project":v;
}
bool sameBytes(const fs::path& a,const fs::path& b){
    if(fs::file_size(a)!=fs::file_size(b))return false;
    std::ifstream x(a,std::ios::binary),y(b,std::ios::binary);
    char u[16384],v[16384];
    while(x && y){
        x.read(u,sizeof u);y.read(v,sizeof v);
        if(x.gcount()!=y.gcount() || !std::equal(u,u+x.gcount(),v))return false;
    }
    return x.eof() && y.eof() && !x.bad() && !y.bad();
}
template<class F> void devices(Project& p,F f){
    for(auto& t:p.tracks)for(auto& d:t.devices)f(d);
    for(auto& d:p.master.devices)f(d);
}
}

// On ordinary re-save only references already inside this project's
// Devices directory become portable. Never search for a matching basename.
std::string storedDeviceState(const DeviceState& d,const std::string& folder) {
    if(!nam(d))return d.state;
    NamFiles n;
    if(!n.read(d.state) || n.version!="0.8.2")return d.state;
    auto root=fs::absolute(fs::u8path(folder)).lexically_normal();
    auto relative=[&](const S& raw,const char* ext){
        if(raw.empty() || raw.starts_with(token))return raw;
        auto path=fs::u8path(raw).lexically_normal();
        if(path.parent_path()!=root/"Devices" || !assetName(utf(path.filename()),ext))return raw;
        return S(token)+utf(path.filename());
    };
    auto a=relative(n.model,".nam"),b=relative(n.ir,".wav");
    if(a==n.model && b==n.ir)return d.state;
    auto state=n.replace(a,b);
    return state.empty()?d.state:state;
}
bool resolvePortable(Project& p,const std::string& folder,bool banks,std::vector<std::string>* missing) {
    const auto root=fs::absolute(fs::u8path(folder)).lexically_normal();
    bool ok=true;
    auto fail=[&](const S& name){ok=false;if(missing)missing->push_back(name);};
    p.samplerDirectory.clear();
    if(banks){
        for(auto name:maps)if(!localFile(root,root/"Samples"/name))fail(S("Samples/")+name);
        p.samplerDirectory=utf(root/"Samples");
    }
    devices(p,[&](DeviceState& d){
        if(d.type=="sampler" && d.state.starts_with(samplerMediaPrefix) &&
           !p.media.count(d.state.substr(samplerMediaPrefix.size())))fail("Sampler audio");
        if(!nam(d))return;
        NamFiles n;
        if(!n.read(d.state) || n.version!="0.8.2")return;
        auto absolute=[&](const S& raw,const char* ext){
            if(!raw.starts_with(token))return raw;
            const auto file=raw.substr(token.size());
            if(!assetName(file,ext)){fail("Invalid device reference");return S{};}
            auto target=root/"Devices"/fs::u8path(file);
            if(!localFile(root,target)){fail("Devices/"+file);return S{};}
            return utf(target);
        };
        auto a=absolute(n.model,".nam"),b=absolute(n.ir,".wav");
        if(ok && (a!=n.model || b!=n.ir)){
            auto full=n.replace(a,b);
            if(full.empty())fail("NAM path too long");
            else d.state=std::move(full);
        }
    });
    return ok;
}

PortableResult savePortable(Project copy,const S& parent,const S& original,const S& chart) try {
    auto fail=[](const S& reason){return PortableResult{false,{},"Portable copy not saved. "+reason};};
    if(parent.empty() || !fs::is_directory(fs::u8path(parent)))return fail("Choose a destination folder.");
    auto base=fs::canonical(fs::u8path(parent));
    if(!original.empty() && fs::exists(fs::u8path(original))){
        auto src=fs::canonical(fs::u8path(original));
        for(auto p=base;;p=p.parent_path()){
            if(fs::equivalent(p,src))return fail("Choose a location outside the current project.");
            if(!p.has_parent_path() || p==p.parent_path())break;
        }
    }
    const auto name=clean(copy.name)+" - Portable";
    auto dest=base/fs::u8path(name);
    for(int i=2;fs::exists(dest);++i)dest=base/fs::u8path(name+" "+std::to_string(i));
    const auto staging=base/(".ghovlz-copy-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if(!fs::create_directory(staging))return fail("Could not create a temporary copy.");
    struct Scratch {
        fs::path root;
        ~Scratch(){if(!root.empty()){std::error_code ec;fs::remove_all(root,ec);}}
    } scratch{staging};

    std::set<S> plugins,warnings,missing;
    std::vector<std::pair<fs::path,S>> files;
    bool banks=false;
    auto collect=[&](const S& raw,bool amp)->S {
        if(raw.empty())return {};
        auto source=fs::u8path(raw);
        if(source.is_relative() && !original.empty())source=fs::absolute(fs::u8path(original))/source;
        if(!validSource(source,amp)){
            missing.insert(S(amp?"NAM model ":"Cab IR ")+utf(source.filename()));
            return {};
        }
        for(auto& [old,id]:files)if(lower(utf(old.extension()))==lower(utf(source.extension())) &&
           (fs::equivalent(old,source) || sameBytes(staging/"Devices"/fs::u8path(id),source)))return S(token)+id;
        auto id=std::to_string(files.size()+1)+"-"+clean(utf(source.stem()))+(amp?".nam":".wav");
        fs::create_directories(staging/"Devices");
        fs::copy_file(source,staging/"Devices"/fs::u8path(id));
        files.emplace_back(source,id);
        return S(token)+id;
    };
    devices(copy,[&](DeviceState& d){
        if(d.type=="sampler"){
            banks=true;
            // Legacy WAV sample references, if present, become ordinary media.
            auto path=d.pluginPath.empty()?d.state:d.pluginPath;
            if(!path.starts_with(samplerMediaPrefix) && lower(path).ends_with(".wav")){
                auto file=fs::u8path(path);
                if(file.is_relative() && !original.empty())file=fs::absolute(fs::u8path(original))/file;
                WavData wav;
                if(!validSource(file,false) || !readWav(utf(file),wav)){
                    missing.insert("Sampler "+utf(file.filename()));return;
                }
                auto audio=std::make_shared<Media>();audio->id=copy.newId("sample");
                audio->channels=wav.channels;audio->sampleRate=wav.sampleRate;
                audio->interleaved=std::move(wav.interleaved);
                copy.media[audio->id]=audio;
                d.pluginPath.clear();d.state=S(samplerMediaPrefix)+audio->id;
            }
        } else if(isLayerRack(d.type)){
            RackLayout layout;S error;
            if(decodeRack(d.state,d.type=="instrumentrack",layout,error))
                for(auto& l:layout.layers)for(auto& part:l.stages)if(part.type=="sampler")banks=true;
        }
        if(d.type!="vst3" && d.type!="vst2")return;
        const auto plugin=utf(fs::u8path(d.pluginPath).filename());
        S entry=plugin.empty()?clean(d.name):plugin;
        if(d.pluginPath.empty() || !fs::exists(fs::u8path(d.pluginPath)))entry+=" (not found on this computer)";
        plugins.insert(entry);
        if(!nam(d))return;
        NamFiles n;
        if(!n.read(d.state) || n.version!="0.8.2"){
            warnings.insert("NAM state unrecognized. Its model and IR remain external.");return;
        }
        auto model=collect(n.model,true),ir=collect(n.ir,false);
        auto revised=n.replace(model,ir);
        if(revised.empty())missing.insert("NAM state cannot be updated safely");
        else d.state=std::move(revised);
    });

    // Compare the full sample buffers before coalescing aliases. Take IDs,
    // offsets, channel choices, chart IDs and edits are all independent.
    std::map<S,S> aliases;
    for(auto i=copy.media.begin();i!=copy.media.end();){
        auto& m=i->second;
        if(!m){missing.insert("Audio "+i->first);++i;continue;}
        auto duplicate=std::find_if(copy.media.begin(),i,[&](const auto& pair){
            const auto& v=pair.second;
            return v && v->channels==m->channels && v->sampleRate==m->sampleRate &&
                   (v==m || v->interleaved==m->interleaved);
        });
        if(duplicate==i){++i;continue;}
        aliases[i->first]=duplicate->first;
        i=copy.media.erase(i);
    }
    auto update=[&](S& id){
        if(id.empty())return;
        if(auto it=aliases.find(id);it!=aliases.end())id=it->second;
        if(!copy.media.contains(id))missing.insert("Audio "+id);
    };
    auto visit=[&](Track& t){
        for(auto& c:t.clips)update(c.mediaId);
        for(auto& c:t.takes)update(c.mediaId);
        for(auto& c:t.slots)if(c)update(c->mediaId);
        for(auto& d:t.devices)if(d.type=="sampler" && d.state.starts_with(samplerMediaPrefix)){
            auto id=d.state.substr(samplerMediaPrefix.size());update(id);
            d.state=S(samplerMediaPrefix)+id;
        }
    };
    for(auto& t:copy.tracks)visit(t);
    visit(copy.master);
    auto tab=fs::u8path(chart);
    if(tab.empty() && !original.empty()){
        auto companion=fs::u8path(original)/"guitar.ghtab.json";
        if(fs::exists(companion))tab=companion;
    }
    if(!tab.empty()){
        bool valid=plain(tab) && fs::file_size(tab)<=8*1024*1024;
        if(valid){
            std::ifstream f(tab,std::ios::binary);
            auto j=nlohmann::json::parse(f,nullptr,false);
            valid=j.is_object() && j.contains("format") && j.at("format")=="GHOVLZ-TAB-1";
        }
        if(!valid)missing.insert("Guitar chart "+utf(tab.filename()));
        else fs::copy_file(tab,staging/"guitar.ghtab.json");
    }
    if(banks){
        const auto source=fs::u8path(copy.samplerDirectory.empty()?assetDirectory():copy.samplerDirectory);
        fs::create_directory(staging/"Samples");
        for(auto bank:maps){
            auto file=source/bank;
            if(!validSource(fs::absolute(file),false))missing.insert(S("Sampler bank ")+bank);
            else fs::copy_file(file,staging/"Samples"/bank);
        }
        auto credit=fs::u8path(assetDirectory())/"Guitar-Credits.txt";
        if(plain(credit))fs::copy_file(credit,staging/"Samples"/credit.filename());
        copy.samplerDirectory=utf(staging/"Samples");
    }else copy.samplerDirectory.clear();
    if(!missing.empty()){
        S reason="Missing or invalid media";
        for(auto& f:missing)reason+="\n"+f;
        return fail(reason);
    }
    if(!copy.saveToFolder(utf(staging)))return fail("Check the destination, available space and project media.");
    std::ostringstream summary;
    summary<<copy.media.size()<<" audio files, "<<files.size()<<" NAM assets";
    if(!tab.empty())summary<<", guitar chart";
    if(banks)summary<<", Sampler banks";
    if(!plugins.empty())summary<<"\nInstall "<<plugins.size()<<" external plug-in(s) and their licensed libraries separately.";
    for(auto& plugin:plugins)if(plugin.find("(not found")!=S::npos)summary<<"\n"<<plugin;
    for(auto& warning:warnings)summary<<"\n"<<warning;
    std::ofstream report(staging/"Portable Copy.txt",std::ios::binary);
    report<<"GHOVLZ DAW   /   "<<name<<"\n"<<summary.str()<<"\n";
    if(!plugins.empty()){
        report<<"\nExternal dependencies\n";
        for(auto& plugin:plugins)report<<"- "<<plugin<<"\n";
        report<<"\nNo plug-in binaries or licensed libraries were collected. Other plug-ins can reference external content in private state. Install and authorize those libraries on the destination. Kontakt instruments require their original libraries.\n";
    }
    if(!files.empty())report<<"\nNAM files\n";
    for(auto& file:files)report<<"- Devices/"<<file.second<<"\n";
    report.close();
    if(!report || fs::exists(dest))return fail("Could not finalize a separate copy.");
    fs::rename(staging,dest);scratch.root.clear();
    return {true,utf(dest),"Saved "+utf(dest)+"\n"+summary.str()+"\nSee Portable Copy.txt. The current project remains open."};
} catch(const std::exception&) {
    return {false,{},"Portable copy not saved. Check source files, destination permissions and disk space."};
}
}
