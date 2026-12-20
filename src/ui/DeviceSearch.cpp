#include "ui/DeviceSearch.h"
#include "dsp/Devices.h"
#include "dsp/Presets.h"
#include "dsp/Arc.h"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <tuple>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <codecvt>
#include <locale>
#endif

namespace ghovlz {
namespace {
using S=std::string;
using List=std::vector<S>;
using Json=nlohmann::json;
namespace fs=std::filesystem;
constexpr std::string_view spaces=" \t\r\n\f\v";
constexpr size_t maxFile=8*1024*1024, maxItems=4096, maxTags=16, maxLength=24;

// The usual case is entirely ASCII. Preserve UTF-8 code point boundaries
// when lowercasing non-English manufacturer names or user labels.
S fold(S text) {
    bool wide=false;
    for (auto& c:text) {
        if (c>='A' && c<='Z') c+=32;
        wide|=static_cast<unsigned char>(c)>=128;
    }
    if (!wide) return text;
#ifdef _WIN32
    std::wstring input(text.size(),0);
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),input.data(),int(input.size()));
    if (!n) return {};
    std::wstring lower(n*2,0);
    n=LCMapStringEx(LOCALE_NAME_INVARIANT,LCMAP_LOWERCASE,input.data(),n,lower.data(),int(lower.size()),nullptr,nullptr,0);
    if (!n) return {};
    S result(n*4,0);
    int m=WideCharToMultiByte(CP_UTF8,0,lower.data(),n,result.data(),int(result.size()),nullptr,nullptr);
    result.resize(m);
    return result;
#else
    try {
        static const std::locale locale("");
        std::wstring_convert<std::codecvt_utf8<wchar_t>> codec;
        auto chars=codec.from_bytes(text);
        if (codec.converted()!=text.size()) return {};
        for (auto& c:chars) c=std::tolower(c,locale);
        return codec.to_bytes(chars);
    } catch (const std::exception&) {return {};}
#endif
}

List split(std::string_view text,std::string_view separators=spaces) {
    List out;
    for (size_t i=text.find_first_not_of(separators); i!=S::npos;) {
        const auto end=text.find_first_of(separators,i);
        out.emplace_back(text.substr(i,end-i));
        i=text.find_first_not_of(separators,end);
    }
    return out;
}

void append(List& list,const S& value) {
    if (!value.empty() && std::find(list.begin(),list.end(),value)==list.end()) list.push_back(value);
}

struct Description {const char* category; const char* tags; const char* aliases;};
constexpr auto audio="Audio Effect", instrument="Instrument", midi="MIDI Effect";
const std::map<S,Description> descriptions{
    {"utility",{audio,"gain stereo","level volume balance width mono imaging"}},
    {"eq",{audio,"eq equalizer","equaliser parametric frequency tone eight band 8 linear phase"}},
    {"dyn",{audio,"dynamics multiband compression","multi-band compressor upward downward ott mb"}},
    {"compressor",{audio,"dynamics compressor","glue compression bus punch parallel"}},
    {"limiter",{audio,"dynamics limiter mastering","limiting lookahead peak ceiling loudness"}},
    {"gate",{audio,"dynamics gate","noise gating expander threshold"}},
    {"deesser",{audio,"dynamics vocal deesser","de ess de-esser sibilance split band detector cymbal harshness"}},
    {"transient",{audio,"dynamics transient drums","attack body punch snap sustain envelope shaper"}},
    {"imager",{audio,"stereo imaging width","imager correlation phase mono bass mid side balance vectorscope"}},
    {"autopan",{audio,"modulation pan stereo","auto pan panner movement tremolo lfo sweep"}},
    {"clipper",{audio,"dynamics clipping distortion","clipper peak shave hard soft ceiling oversampling loudness"}},
    {"crusher",{audio,"distortion digital bitcrusher","crusher lo-fi bit depth sample rate redux dither alias decimate"}},
    {"tape",{audio,"tape saturation modulation","reel cassette magnetic bias hysteresis wear noise hiss wow flutter drive speed warmth"}},
    {"analog",{audio,"analog multiband distortion saturation stereo","analogue transformer tube console diode drift movement motion drive harmonics nonlinear tolerance"}},
    {"saturator",{audio,"distortion saturation drive","overdrive warmth harmonics waveshaper clipping"}},
    {"filter",{audio,"filter","lowpass highpass bandpass low-pass high-pass band-pass cutoff resonance lp hp bp"}},
    {"delay",{audio,"delay echo","repeat time feedback space"}},
    {"reverb",{audio,"reverb space","room hall ambience verb decay"}},
    {"chorus",{audio,"modulation chorus","widen doubling stereo"}},
    {"flanger",{audio,"modulation flanger","flanging comb sweep"}},
    {"phaser",{audio,"modulation phaser","phase sweep allpass"}},
    {"analyzer",{audio,"meter analysis","analyser spectrum frequency oscilloscope scope loudness lufs correlation metering"}},
    {"tuner",{audio,"meter tuning","chromatic guitar bass tune pitch note cents intonation frequency A440"}},
    {"wavetable",{instrument,"synth wavetable","synthesizer synthesiser wave table oscillator pad lead"}},
    {"sampler",{instrument,"sampler sample","sampling one-shot playback multisample guitar nylon electric bridge strings dry direct DI clean NAM"}},
    {"beatbox",{instrument,"drums percussion","drum machine kit beat kick snare hats pads 808 909 606 rock metal"}},
    {"drumrack",{instrument,"drums percussion","drum rack kit beat kick snare hats pads"}},
    {"instrumentrack",{instrument,"rack layers macro","instrument stack parallel chains keys velocity split zones"}},
    {"effectrack",{audio,"rack parallel macro","audio effects layers chains wet dry split"}},
    {"arpeggiator",{midi,"arp sequence","arpeggio pattern sequencer notes"}},
    {"chord",{midi,"chord harmony","chords intervals notes"}},
    {"velocity",{midi,"velocity","note strength response"}},
    {"arc",{instrument,"synth analog fm va","synthesizer synthesiser analogue virtual oscillator sub bass pad lead frequency modulation"}}
};

const std::vector<SearchItem>& natives() {
    static const auto list=[] {
        std::vector<SearchItem> result;
        for (const auto& type:nativeDeviceTypes()) {
            auto it=descriptions.find(type);
            result.push_back({type,deviceDisplayName(type),"GHOVLZ",
                it==descriptions.end()?audio:it->second.category,"Native",""});
        }
        return result;
    }();
    return list;
}
bool nativeKey(const S& key) {
    if(key.starts_with("bank:")) return key.size()<=32768 && key.find_first_of("\r\n\0",0,3)==S::npos;
    if(key.starts_with("preset:")) {
        const auto& bank=presetLibrary();
        return std::any_of(bank.begin(),bank.end(),[&](const auto& p){return p.item.key==key;});
    }
    const auto& list=natives();
    return std::any_of(list.begin(),list.end(),[&](const auto& i){return i.key==key;});
}
bool validKey(const S& key) {
    return !key.empty() && key.size()<=32768 && key.find_first_of("\r\n\0",0,3)==S::npos;
}
S pluginKey(S path) {
    if (!validKey(path)) return {};
    std::replace(path.begin(),path.end(),'\\','/');
    try {
        auto normalized=fs::u8path(path).lexically_normal();
        if (!normalized.has_filename()) normalized=normalized.parent_path();
        auto u8=normalized.generic_u8string();
        path.assign(u8.begin(),u8.end());
    } catch (const std::exception&) {return {};}
#ifdef _WIN32
    path=fold(path);
#else
    if ((path.size()>1 && path[1]==':') || path.starts_with("//")) path=fold(path);
#endif
    return path.empty()?S{}:"plugin:"+path;
}

size_t lastTerm(const S& query) {
    auto i=query.find_last_of(spaces);
    return i==S::npos?0:i+1;
}
}

const std::vector<LibraryPreset>& presetLibrary() {
    static const auto bank=[] {
        std::vector<LibraryPreset> entries;
        const auto& devices=natives();
        for(int i=0;i<int(devices.size());++i) {
            const auto& d=devices[i];
            const auto& patches=factoryPresets(d.key);
            for(int j=0;j<int(patches.size());++j) {
                const auto& name=patches[j].name;
                if(name=="Default") continue;
                entries.push_back({{"preset:"+d.key+":"+name,name,d.vendor,d.name,"Preset",d.key},i,j});
            }
        }
        std::stable_sort(entries.begin(),entries.end(),[](const auto& a,const auto& b){
            return a.item.name<b.item.name;
        });
        return entries;
    }();
    return bank;
}
const LibraryPreset* libraryPreset(int id) {
    if(id<presetBase || id>=1000) return nullptr;
    const auto& list=presetLibrary();
    return id-presetBase<int(list.size())?&list[id-presetBase]:nullptr;
}
SearchItem nativeSearchItem(int index) {
    if(const auto* preset=libraryPreset(index)) return preset->item;
    auto& list=natives();
    return index>=0 && index<int(list.size())?list[index]:SearchItem{};
}
SearchItem pluginSearchItem(const PluginEntry& entry) {
    const auto& path=entry.path;
    const bool legacy=path.size()>=4 && fold(path.substr(path.size()-4))==".dll";
    return {pluginKey(path),entry.name,entry.vendor.empty()?"Unknown":entry.vendor,
            entry.category.empty()?"Other":entry.category,legacy?"VST2":"VST3",path};
}

S normalizeTag(const S& raw) {
    if (raw.size()>256) return {};
    auto start=raw.find_first_not_of(spaces);
    if (start==S::npos) return {};
    if (raw[start]=='#') ++start;
    const S lower=fold(raw.substr(start));
    S tag;
    bool gap=false;
    size_t count=0;
    for (unsigned char c:lower) {
        if (spaces.find(char(c))!=S::npos || c=='-') {gap=!tag.empty();continue;}
        if (c<128 && !(c>='a' && c<='z') && !(c>='0' && c<='9') && c!='_') return {};
        if (gap) {tag+='-'; ++count; gap=false;}
        if ((c&0xc0)!=0x80 && ++count>maxLength) return {};
        tag+=char(c);
    }
    return tag.find_first_not_of("_-")==S::npos?S{}:tag;
}

S completeQuery(const S& query,const S& suggestion) {
    if (suggestion.empty()) return query;
    const auto start=lastTerm(query);
    const bool tag=start<query.size() && query[start]=='#' && suggestion[0]!='#';
    return query.substr(0,start)+(tag?"#":"")+suggestion;
}

List DeviceSearch::tags(const S& key) const {
    auto i=custom.find(key);
    return i==custom.end()?List{}:i->second;
}
bool DeviceSearch::toggleTag(const S& key,const S& raw) {
    const auto tag=normalizeTag(raw);
    if (tag.empty() || !validKey(key) || (custom.size()>=maxItems && !custom.contains(key))) return false;
    auto& values=custom[key];
    if (std::erase(values,tag)) {
        if (values.empty()) custom.erase(key);
    } else {
        if (values.size()>=maxTags) return false;
        values.push_back(tag);
    }
    ++revision;
    return true;
}
List DeviceSearch::factoryTags(const SearchItem& item) const {
    List out;
    if (auto it=descriptions.find(item.format=="Preset"?item.path:item.key);it!=descriptions.end())
        out=split(it->second.tags);
    if(item.format=="Preset" || item.format=="User" || item.format=="Chain") append(out,"native");
    if(item.format=="Chain" && item.vendor=="User") append(out,"user");
    if(item.format=="Rack") {
        for(const auto& term:split(fold(item.path))) {
            if(term=="split" || term=="key" || term=="velocity" || term=="parallel") append(out,term);
            if(term=="instrumentrack" || term=="effectrack") continue;
            if(auto found=descriptions.find(term);found!=descriptions.end()) {
                append(out,term);
                for(const auto& tag:split(found->second.tags)) append(out,tag);
            }
        }
        append(out,item.vendor=="User"?"user":"factory");
        append(out,"native");
        append(out,"layers");
        append(out,"macro");
    }
    if(item.format=="Preset" && item.path=="arc") {
        for(const auto& patch:arcPresets()) if(patch.name==item.name) {
            if(patch.bank!=ArcBank::Core) append(out,modernArcBank(patch.bank)?"modern":"vintage");
            for(const auto& tag:split(patch.tags)) append(out,tag);
            break;
        }
    }
    append(out,normalizeTag(item.format));
    for (const auto& word:split(item.category,"|,;/ \t")) {
        const auto category=normalizeTag(word);
        if (category=="fx" || category=="effect") {
            append(out,"fx");
            append(out,"effect");
        } else if (category!="audio" && category!="other") append(out,category);
    }
    return out;
}

bool DeviceSearch::matches(const SearchItem& item,const S& query) const {
    if (query.find_first_not_of(spaces)==S::npos) return true;
    const auto terms=split(fold(query));
    if (terms.empty()) return false;
    auto labels=factoryTags(item);
    if (auto i=custom.find(item.key);i!=custom.end())
        labels.insert(labels.end(),i->second.begin(),i->second.end());
    auto haystack=fold(item.name+" "+item.vendor+" "+item.category+" "+item.format+" "+item.path);
    if (auto i=descriptions.find(item.key);i!=descriptions.end())
        haystack+=" "+item.key+" "+i->second.aliases+" built-in stock";
    else if(item.format=="Preset") haystack+=" factory built-in stock";
    else if(item.format=="Rack") haystack+=" layer chains";
    else if(item.format=="Chain" || item.format=="User") haystack+=" native";
    else haystack+=" plugin plug-in";
    for (const auto& tag:labels) haystack+=" "+tag;
    std::replace(haystack.begin(),haystack.end(),'\\','/');
    for (auto term:terms) {
        if (term.starts_with('#')) {
            const std::string_view prefix=std::string_view(term).substr(1);
            if (std::none_of(labels.begin(),labels.end(),[&](const S& t){return t.starts_with(prefix);})) return false;
        } else {
            std::replace(term.begin(),term.end(),'\\','/');
            if (haystack.find(term)==S::npos) return false;
        }
    }
    return true;
}

List DeviceSearch::suggestions(const std::vector<SearchItem>& items,const S& query,bool tagsOnly) const {
    const auto start=lastTerm(query);
    const S before=fold(query.substr(0,start));
    const auto used=split(before);
    auto part=fold(query.substr(start));
    if (part.starts_with('#')) {tagsOnly=true; part.erase(0,1);}
    struct Choice { S text; int rank=99,count=0; size_t last=0; };
    std::map<S,Choice> choices;
    size_t index=0;
    auto add=[&](const S& token,int rank,bool tag=false) {
        if (token.empty() || token.size()>128 || (tagsOnly && !tag)) return;
        const auto word=fold(token);
        if (word.empty() || word.starts_with('#') || (tag && !word.starts_with(part))) return;
        if (!word.starts_with(part)) {
            if (word.find(part)==S::npos) return;
            rank+=10;
        }
        const auto key=tag?"#"+word:word;
        if (std::find(used.begin(),used.end(),key)!=used.end()) return;
        if (word==part && tag==tagsOnly) rank+=4;
        auto& choice=choices[key];
        if (choice.last!=index) {++choice.count;choice.last=index;}
        if (rank<choice.rank) {choice.rank=rank;choice.text=tag?key:token;}
    };
    auto labels=[&](const List& values) {
        for (const auto& tag:values) add(tag,tagsOnly?0:1,true);
    };
    if (tagsOnly && items.empty()) {
        for (const auto& [_,values]:custom) {++index;labels(values);}
    }
    for (const auto& item:items) {
        if (!before.empty() && !matches(item,before)) continue;
        ++index;
        if (auto it=custom.find(item.key);it!=custom.end()) labels(it->second);
        auto factory=factoryTags(item);
        for (const auto& t:factory) add(t,tagsOnly?1:5,true);
        if (tagsOnly) continue;
        auto words=[&](const S& value,int rank) {
            for (const auto& word:split(value," \t\r\n|,;()[]/\\"))
                if (word!="-") add(word,rank);
        };
        words(item.name,0);
        words(item.vendor,2);
        words(item.format,2);
        words(item.category,3);
        if (auto i=descriptions.find(item.key);i!=descriptions.end()) {
            add(item.key,2);
            words(i->second.aliases,4);
            words(i->second.tags,4);
        }
    }
    std::vector<const Choice*> ranked;
    ranked.reserve(choices.size());
    for (const auto& [_,choice]:choices) ranked.push_back(&choice);
    const auto count=std::min<size_t>(12,ranked.size());
    std::partial_sort(ranked.begin(),ranked.begin()+count,ranked.end(),[](const Choice* a,const Choice* b) {
        if (a->rank!=b->rank) return a->rank<b->rank;
        if (a->count!=b->count) return a->count>b->count;
        return a->text<b->text;
    });
    List result;
    for (size_t i=0;i<count;++i) result.push_back(ranked[i]->text);
    return result;
}

bool DeviceSearch::load(const S& file) {
    if (file.empty()) return false;
    try {
        const auto path=fs::u8path(file);
        std::error_code ec;
        if (!fs::is_regular_file(path,ec)) return false;
        const auto size=fs::file_size(path,ec);
        if (ec || !size || size>maxFile) return false;
        std::ifstream input(path,std::ios::binary);
        S data(size_t(size),'\0');
        if (!input.read(data.data(),std::streamsize(size))) return false;
        const auto doc=Json::parse(data,[](int depth,Json::parse_event_t,Json&) {
            if (depth>5) throw std::runtime_error("Device tags nested too deeply");
            return true;
        });
        if (!doc.is_object() || doc.value("version",0)!=1 ||
            !doc.at("favorites").is_array() || !doc.at("tags").is_object()) return false;
        DeviceSearch fresh;
        for (const auto& v:doc.at("favorites")) {
            if (!v.is_string()) continue;
            const auto key=v.get<S>();
            if (nativeKey(key)) fresh.favorites.insert(key);
        }
        for (const auto& [key,values]:doc.at("tags").items()) {
            if (!validKey(key) || !values.is_array()) continue;
            if (fresh.custom.size()>=maxItems) break;
            List tags;
            for (const auto& value:values) {
                if (value.is_string()) append(tags,normalizeTag(value.get<S>()));
                if (tags.size()>=maxTags) break;
            }
            if (!tags.empty()) fresh.custom.emplace(key,std::move(tags));
        }
        fresh.revision=revision+1;
        *this=std::move(fresh);
        return true;
    } catch (const std::exception&) {return false;}
}

bool DeviceSearch::save(const S& file) const {
    if (file.empty()) return false;
    try {
        const auto path=fs::u8path(file);
        List native;
        for (const auto& key:favorites) if (nativeKey(key)) native.push_back(key);
        const S data=Json{{"version",1},{"favorites",native},{"tags",custom}}.dump();
        if (data.size()>maxFile) return false;
        std::error_code ec;
        if (path.has_parent_path()) fs::create_directories(path.parent_path(),ec);
        if (ec) return false;
        static std::atomic<unsigned> sequence{};
        auto tmp=path;
        tmp+="."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+
             "."+std::to_string(++sequence)+".tmp";
        std::ofstream output(tmp,std::ios::binary);
        if (!output) return false;
        output.write(data.data(),std::streamsize(data.size()));
        output.close();
        if (output) {
#ifdef _WIN32
            if (MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return true;
#else
            fs::rename(tmp,path,ec);
            if (!ec) return true;
#endif
        }
        fs::remove(tmp,ec);
        return false;
    } catch (const std::exception&) {return false;}
}

} // namespace ghovlz
