#include "model/LoadProgress.h"
#include "model/Project.h"
#include "model/Portable.h"
#include "engine/VocalPitch.h"
#include "dsp/AnalogCompatibility.h"
#include "dsp/Arc.h"
#include "dsp/Devices.h"
#include "io/WavFile.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>

namespace ghovlz {

void Project::setTempo(double newBpm) {
    if (!(newBpm>0 && bpm>0) || !std::isfinite(newBpm) || newBpm==bpm) return;
    const double scale=newBpm/bpm;
    // Arrangement starts and MIDI stay on beats. Unwarped audio uses the
    // same source samples, including local envelopes, at any project tempo.
    auto retime=[scale](Clip& clip) {
        if (clip.mediaId.empty()) return;
        clip.offsetQ*=scale;
        clip.lengthQ*=scale;
        clip.fadeInQ*=scale;
        clip.fadeOutQ*=scale;
        clip.linkIn.restoreQ*=scale;
        clip.linkOut.restoreQ*=scale;
        for (auto& lane:clip.automation)
            for (auto& point:lane.points) point.quarter*=scale;
    };
    auto visit=[&](Track& t) {
        // Keep slices at the same position within their unwarped take.
        for (auto& clip:t.clips) {
            if(!clip.takeId.empty() && !clip.mediaId.empty())
                for(const auto& source:t.takes) if(source.id==clip.takeId) {
                    const double offset=clip.offsetQ-source.offsetQ;
                    if(std::abs(clip.startQ-source.startQ-offset)<1e-7)
                        clip.startQ=source.startQ+offset*scale;
                    break;
                }
            retime(clip);
        }
        for(auto& source:t.takes) retime(source);
        t.syncCrossfades();
        for (auto& slot:t.slots) if (slot) retime(*slot);
    };
    for (auto& track:tracks) visit(track);
    visit(master);
    bpm=newBpm;
}

void Clip::normalizeFades() {
    const double length = std::isfinite(lengthQ) ? std::max(0., lengthQ) : 0.;
    auto bound = [length](double q) {
        return std::isfinite(q) ? std::clamp(q, 0., length) : 0.;
    };
    fadeInQ = bound(fadeInQ);
    fadeOutQ = bound(fadeOutQ);
    if (fadeInQ + fadeOutQ > length) {
        fadeInQ *= length / (fadeInQ + fadeOutQ);
        fadeOutQ = length - fadeInQ;
    }
    if (fadeInQ == 0) powerIn = false;
    if (fadeOutQ == 0) powerOut = false;
}

bool crossfadeClips(Clip& a, Clip& b) {
    if (a.mediaId.empty() || b.mediaId.empty() || !a.notes.empty() || !b.notes.empty())
        return false;
    Clip& early = a.startQ < b.startQ ? a : b;
    Clip& late = a.startQ < b.startQ ? b : a;
    const double earlyEnd = early.startQ + early.lengthQ;
    const double lateEnd = late.startQ + late.lengthQ;
    if (!std::isfinite(early.startQ) || !std::isfinite(late.startQ) ||
        !std::isfinite(earlyEnd) || !std::isfinite(lateEnd) ||
        !(early.startQ < late.startQ && late.startQ < earlyEnd && earlyEnd < lateEnd))
        return false;

    // Reserve the entire intersection first. Only shorten an existing outer
    // fade if it would otherwise intrude on the new crossfade.
    const double overlap = earlyEnd - late.startQ;
    early.fadeInQ = std::min(early.fadeInQ, early.lengthQ - overlap);
    late.fadeOutQ = std::min(late.fadeOutQ, late.lengthQ - overlap);
    early.fadeOutQ = late.fadeInQ = overlap;
    late.bendIn=-early.bendOut;
    early.powerOut = late.powerIn = true;
    early.normalizeFades();
    late.normalizeFades();
    return true;
}

namespace {

void restoreEdge(Clip& c,bool incoming) {
    auto& edge=incoming?c.linkIn:c.linkOut;
    if(edge.peer.empty()) return;
    (incoming?c.fadeInQ:c.fadeOutQ)=edge.restoreQ;
    (incoming?c.powerIn:c.powerOut)=edge.restorePower;
    edge={};
}

bool intersects(const Clip& early,const Clip& late) {
    const auto end=early.startQ+early.lengthQ;
    return early.startQ<late.startQ && late.startQ<end && end<late.startQ+late.lengthQ;
}
} // namespace

bool Track::linkCrossfade(Clip& a,Clip& b) {
    auto& early=a.startQ<b.startQ?a:b;
    auto& late=a.startQ<b.startQ?b:a;
    if(early.id.empty() || late.id.empty() || early.id==late.id ||
       !early.linkOut.peer.empty() || !late.linkIn.peer.empty() || !intersects(early,late)) return false;
    // An automatic pair must never shorten a manual fade at the opposite
    // edge, or invalidate a second crossfade in a chain of clips.
    const double overlap=early.startQ+early.lengthQ-late.startQ;
    if(early.fadeInQ+overlap>early.lengthQ+1.e-9 || late.fadeOutQ+overlap>late.lengthQ+1.e-9)
        return false;
    FadeLink out{late.id,early.fadeOutQ,early.powerOut};
    FadeLink in{early.id,late.fadeInQ,late.powerIn};
    if(!crossfadeClips(early,late)) return false;
    early.linkOut=std::move(out);
    late.linkIn=std::move(in);
    return true;
}

void Track::unlinkFade(Clip& c,bool incoming) {
    const auto& id=(incoming?c.linkIn:c.linkOut).peer;
    if(id.empty()) return;
    for(auto& other:clips) {
        if(other.id==id && (incoming?other.linkOut:other.linkIn).peer==c.id) {
            restoreEdge(other,!incoming);
            other.normalizeFades();
            break;
        }
    }
    restoreEdge(c,incoming);
    c.normalizeFades();
}

void Track::syncCrossfades(const Track* before) {
    if(!before && std::none_of(clips.begin(),clips.end(),[](const Clip& c){
        return !c.linkIn.peer.empty() || !c.linkOut.peer.empty();
    })) return;
    std::map<std::string,Clip*> byId;
    std::vector<Clip*> audio;
    for(auto& c:clips) if(!c.mediaId.empty() && !c.id.empty()) {
        byId.emplace(c.id,&c);
        audio.push_back(&c);
    }
    std::vector<std::pair<Clip*,Clip*>> links;
    for(auto* c:audio) if(!c->linkOut.peer.empty()) {
        auto other=byId.find(c->linkOut.peer);
        if(other!=byId.end() && other->second->linkIn.peer==c->id)
            links.emplace_back(c,other->second);
    }
    // A copied clip cannot inherit a link back to the original's neighbour.
    // Moving apart, changing lanes and deletion all restore both free edges.
    for(auto* c:audio) {
        restoreEdge(*c,true);
        restoreEdge(*c,false);
        c->normalizeFades();
    }
    for(auto [early,late]:links)
        if(intersects(*early,*late)) linkCrossfade(*early,*late);
    if(!before) return;
    std::map<std::string,const Clip*> old;
    for(const auto& c:before->clips) old.emplace(c.id,&c);
    std::sort(audio.begin(),audio.end(),[](auto* a,auto* b){return a->startQ<b->startQ;});
    double precedingEnd=0;
    for(size_t i=1;i<audio.size();++i) {
        auto& a=*audio[i-1];
        auto& b=*audio[i];
        const auto end=a.startQ+a.lengthQ;
        const bool ambiguous=precedingEnd>b.startQ || (i+1<audio.size() && audio[i+1]->startQ<end);
        precedingEnd=std::max(precedingEnd,end);
        if(ambiguous || a.fadeOutQ>0 || b.fadeInQ>0 || !intersects(a,b)) continue;
        auto x=old.find(a.id),y=old.find(b.id);
        if(x!=old.end() && y!=old.end() && intersects(*x->second,*y->second)) continue;
        linkCrossfade(a,b);
    }
}

namespace {
using json = nlohmann::json;

std::string colorHex(uint32_t c) {
    char b[16];
    std::snprintf(b, sizeof(b), "#%06X", static_cast<unsigned>(c & 0xFFFFFFu));
    return b;
}
uint32_t parseColor(const std::string& s, uint32_t fallback) {
    if (s.size() >= 7 && s[0] == '#')
        return static_cast<uint32_t>(std::strtoul(s.c_str() + 1, nullptr, 16)) | 0xFF000000u;
    return fallback;
}

json lanesJson(const std::vector<Lane>& automation) {
    json lanes=json::array();
    for (const auto& lane:automation) {
        json pts=json::array();
        for (const auto& pt:lane.points) {
            json item={{"q",pt.quarter},{"v",pt.value}};
            if (pt.curve!=0) item["curve"]=pt.curve;
            pts.push_back(std::move(item));
        }
        lanes.push_back({{"id",lane.id},{"points",std::move(pts)}});
        if (!lane.enabled) lanes.back()["enabled"]=false;
    }
    return lanes;
}
std::vector<Lane> readLanes(const json& source) {
    std::vector<Lane> lanes;
    if (!source.contains("automation")) return lanes;
    for (const auto& lane:source["automation"]) {
        Lane result;
        result.id=lane.value("id","");
        result.enabled=lane.value("enabled",true);
        if (!lane.contains("points") || result.id.empty()) continue;
        for (const auto& pt:lane["points"]) {
            AutoPoint p{pt.value("q",0.),pt.value("v",0.f),pt.value("curve",0.f)};
            if (!std::isfinite(p.quarter) || !std::isfinite(p.value) || !std::isfinite(p.curve)) continue;
            p.curve=std::clamp(p.curve,-1.f,1.f);
            result.points.push_back(p);
        }
        std::stable_sort(result.points.begin(),result.points.end(),[](const auto& a,const auto& b){
            return a.quarter<b.quarter;
        });
        if (!result.points.empty()) lanes.push_back(std::move(result));
    }
    return lanes;
}

const char* sourceName(InputSource source) {
    return source==InputSource::Left?"left":source==InputSource::Right?"right":
           source==InputSource::Sum?"sum":"stereo";
}
InputSource readSource(const json& j,const char* key) {
    auto it=j.find(key);
    if(it==j.end()) return InputSource::Stereo;
    return *it=="left"?InputSource::Left:*it=="right"?InputSource::Right:
           *it=="sum"?InputSource::Sum:InputSource::Stereo;
}
json clipJson(const Clip& c) {
    json notes = json::array();
    for (const auto& n : c.notes) {
        notes.push_back({{"start", n.startQ}, {"length", n.lengthQ}, {"pitch", n.pitch}, {"vel", n.velocity}});
        if(n.hiddenHeadQ>0) {notes.back()["before"]=n.hiddenHeadQ;notes.back()["cropped"]=n.hiddenLengthQ;}
    }
    json result = {{"id", c.id}, {"name", c.name}, {"start", c.startQ}, {"length", c.lengthQ},
            {"offset", c.offsetQ}, {"media", c.mediaId}, {"color", colorHex(c.color)}, {"notes", notes}};
    if(c.vocal) {
        auto& parts=result["pitchNotes"]=json::array();
        for(auto& n:c.vocal->notes)
            parts.push_back({n.first,n.end,n.center,n.cents,n.steady,n.line,n.blendMs});
        result["pitchBypass"]=c.vocalBypass;
    }
    if(c.bendIn) result["bendIn"]=c.bendIn;
    if(c.bendOut) result["bendOut"]=c.bendOut;
    if(c.disabled) result["disabled"]=true;
    if(!c.takeId.empty()) result["takeId"]=c.takeId;
    if(!c.passId.empty()) result["passId"]=c.passId;
    if (!c.automation.empty()) result["automation"]=lanesJson(c.automation);
    if(c.recordedSource!=InputSource::Stereo) result["recordedSource"]=sourceName(c.recordedSource);
    auto saveLink=[&](const char* key,const FadeLink& link) {
        if(!link.peer.empty())
            result[key]={{"peer",link.peer},{"restoreQ",link.restoreQ},{"restorePower",link.restorePower}};
    };
    saveLink("linkIn",c.linkIn);
    saveLink("linkOut",c.linkOut);
    if (c.fadeInQ != 0 || c.fadeOutQ != 0) {
        // Normalize a lightweight copy without mutating the editor's clip.
        Clip fades;
        fades.lengthQ = c.lengthQ;
        fades.fadeInQ = c.fadeInQ;
        fades.fadeOutQ = c.fadeOutQ;
        fades.normalizeFades();
        if (fades.fadeInQ > 0) result["fadeInQ"] = fades.fadeInQ;
        if (fades.fadeOutQ > 0) result["fadeOutQ"] = fades.fadeOutQ;
        if (fades.fadeInQ > 0 && c.powerIn) result["powerIn"] = true;
        if (fades.fadeOutQ > 0 && c.powerOut) result["powerOut"] = true;
    }
    return result;
}
Clip clipFrom(const json& j) {
    Clip c;
    c.id = j.value("id", "");
    c.name = j.value("name", "");
    c.startQ = j.value("start", 0.0);
    c.lengthQ = j.value("length", 4.0);
    c.offsetQ = j.value("offset", 0.0);
    c.fadeInQ = j.value("fadeInQ", 0.0);
    c.fadeOutQ = j.value("fadeOutQ", 0.0);
    c.powerIn = j.value("powerIn", false);
    c.powerOut = j.value("powerOut", false);
    auto readLink=[&](const char* key) {
        if(!j.contains(key) || !j[key].is_object()) return FadeLink{};
        const auto& l=j[key];
        return FadeLink{l.value("peer",""),l.value("restoreQ",0.),l.value("restorePower",false)};
    };
    c.linkIn=readLink("linkIn");
    c.linkOut=readLink("linkOut");
    c.normalizeFades();
    c.automation=readLanes(j);
    c.mediaId = j.value("media", "");
    if(!c.mediaId.empty() && j.contains("pitchNotes") && j["pitchNotes"].is_array()) {
        auto layer=std::make_shared<VocalLayer>();
        int boundary=0;
        for(const auto& a:j["pitchNotes"]) {
            if(!a.is_array() || (a.size()!=6 && a.size()!=7) || !a[5].is_array() || a[5].empty())continue;
            VocalNote n;
            n.first=a[0].get<int>();n.end=a[1].get<int>();n.center=a[2].get<float>();
            n.cents=a[3].get<float>();n.steady=a[4].get<float>();
            if(a.size()==7)n.blendMs=std::clamp(a[6].get<float>(),0.f,500.f);
            if(n.first<boundary || n.end<=n.first || !(n.center>=30 && n.center<=90) ||
               !(std::abs(n.cents)<=600) || !(n.steady>=0 && n.steady<=1) ||
               a[5].size()>size_t(n.end-n.first))continue;
            n.line=a[5].get<std::vector<float>>();
            if(!std::all_of(n.line.begin(),n.line.end(),[](float v){return v>=30&&v<=90;}))continue;
            boundary=n.end;
            layer->notes.push_back(std::move(n));
        }
        if(!layer->notes.empty()) {c.vocal=layer;c.vocalBypass=j.value("pitchBypass",false);}
    }
    c.bendIn=std::clamp(j.value("bendIn",0.f),-1.f,1.f);
    c.bendOut=std::clamp(j.value("bendOut",0.f),-1.f,1.f);
    c.disabled=j.value("disabled",false);
    c.takeId = j.value("takeId","");
    c.passId = j.value("passId","");
    c.recordedSource=readSource(j,"recordedSource");
    c.color = parseColor(j.value("color", "#B49637"), 0xFFB49637);
    if (j.contains("notes")) {
        for (const auto& n : j["notes"])
            c.notes.push_back(Note{n.value("start", 0.0), n.value("length", 1.0), n.value("pitch", 60), n.value("vel", 0.8f),n.value("before",0.),n.value("cropped",0.)});
    }
    return c;
}
json deviceJson(const DeviceState& d,const std::string& folder) {
    json params = json::object();
    for (const auto& kv : d.params)
        params[kv.first] = kv.second;
    // Project maps can be completely empty for untouched devices. Persist
    // the current default explicitly to distinguish them from 0.19 files.
    if (d.type=="analog" && !params.contains("bands")) params["bands"]=1;
    return {{"id", d.id}, {"type", d.type}, {"name", d.name}, {"bypass", d.bypass},
            {"inputTrim", d.inputTrim}, {"outputTrim", d.outputTrim},
            {"pluginPath", d.pluginPath}, {"state", storedDeviceState(d,folder)}, {"params", params}};
}
DeviceState deviceFrom(const json& j) {
    DeviceState d;
    d.id = j.value("id", "");
    d.type = j.value("type", "missing");
    d.name = j.value("name", d.type);
    if (d.type=="dyn" && d.name=="DYN") d.name="MB Dynamics";
    d.bypass = j.value("bypass", false);
    d.inputTrim = std::clamp(j.value("inputTrim",0.f),-36.f,18.f);
    d.outputTrim = std::clamp(j.value("outputTrim",0.f),-36.f,18.f);
    d.pluginPath = j.value("pluginPath", "");
    d.state = j.value("state", "");
    if (j.contains("params")) {
        for (auto it = j["params"].begin(); it != j["params"].end(); ++it)
            d.params[it.key()] = it.value().get<float>();
    }
    if (d.type=="analog" && std::all_of(d.params.begin(),d.params.end(),
            [](const auto& p){return classicAnalogControl(p.first);}))
        d.params["bands"]=0;
    return d;
}
json trackJson(const Track& t,const std::string& folder) {
    json clips = json::array();
    for (const auto& c : t.clips) clips.push_back(clipJson(c));
    json takes=json::array();
    for(const auto& source:t.takes) takes.push_back(clipJson(source));
    json slots = json::array();
    for (const auto& s : t.slots) slots.push_back(s ? clipJson(*s) : json(nullptr));
    json devices = json::array();
    for (const auto& d : t.devices) devices.push_back(deviceJson(d,folder));
    json sends = json::array();
    for (const auto& s : t.sends)
        sends.push_back({{"target", s.target}, {"db", s.levelDb}, {"pre", s.pre}});
    return {{"id", t.id}, {"name", t.name}, {"type", trackTypeName(t.type)}, {"output", t.output},
            {"volumeDb", t.volumeDb}, {"pan", t.pan}, {"mute", t.mute}, {"solo", t.solo}, {"arm", t.arm},
            {"offsetMs",t.boundedOffsetMs()},{"editLink",t.editLink},{"folded",t.folded},
            {"takeLanesEnabled",t.takeLanesEnabled},{"midiChannel",t.midiChannel},
            {"inputSource",sourceName(t.inputSource)},
            {"pluginSource",t.pluginSource},{"pluginBus",t.pluginBus},
            {"monitoring",t.monitoring==Monitoring::In?"in":t.monitoring==Monitoring::Off?"off":"auto"},
            {"color", colorHex(t.color)}, {"devices", devices}, {"clips", clips}, {"takes",takes}, {"slots", slots}, {"sends", sends}};
}
Track trackFrom(const json& j) {
    Track t;
    t.id = j.value("id", "");
    t.name = j.value("name", "Track");
    t.type = trackTypeFromName(j.value("type", "audio"));
    if (auto it=j.find("offsetMs");it!=j.end() && it->is_number()) {
        t.offsetMs=it->get<double>();
        t.offsetMs=t.boundedOffsetMs();
    }
    t.output = j.value("output", "");
    t.folded=t.type==TrackType::Group && j.value("folded",false);
    if(t.type==TrackType::Audio || t.type==TrackType::Midi) t.editLink=j.value("editLink","");
    t.volumeDb = j.value("volumeDb", 0.f);
    t.pan = j.value("pan", 0.f);
    t.mute = j.value("mute", false);
    t.solo = j.value("solo", false);
    t.arm = j.value("arm", false);
    t.inputSource=readSource(j,"inputSource");
    if(t.type==TrackType::Midi) t.midiChannel=std::clamp(j.value("midiChannel",0),0,16);
    if(t.type==TrackType::Audio) {
        t.pluginSource=j.value("pluginSource","");
        t.pluginBus=j.value("pluginBus",0);
        if(t.pluginBus<0 || t.pluginBus>=64) {t.pluginSource.clear();t.pluginBus=0;}
        if(!t.pluginSource.empty()) t.arm=false;
    }
    if(auto it=j.find("monitoring");it!=j.end())
        t.monitoring=*it=="in"?Monitoring::In:*it=="off"?Monitoring::Off:Monitoring::Auto;
    t.color = parseColor(j.value("color", "#3C3732"), 0xFF3C3732);
    if (j.contains("devices"))
        for (const auto& d : j["devices"]) t.devices.push_back(deviceFrom(d));
    if (j.contains("clips"))
        for (const auto& c : j["clips"]) t.clips.push_back(clipFrom(c));
    if(j.contains("takes") && j["takes"].is_array()) {
        std::set<std::string> ids;
        for(const auto& item:j["takes"]) {
            auto source=clipFrom(item);
            if(source.id.empty() || source.startQ<0 || !(source.lengthQ>0) || source.offsetQ<0 ||
               !std::isfinite(source.startQ+source.lengthQ+source.offsetQ) || !ids.insert(source.id).second) continue;
            source.takeId.clear();
            source.linkIn={}; source.linkOut={};
            t.takes.push_back(std::move(source));
        }
        for(auto& clip:t.clips) if(!ids.contains(clip.takeId)) clip.takeId.clear();
    } else for(auto& clip:t.clips) clip.takeId.clear();
    t.takeLanesEnabled=j.value("takeLanesEnabled",false);
    t.syncCrossfades();
    if (j.contains("slots"))
        for (const auto& s : j["slots"]) {
            if (s.is_null()) t.slots.push_back(std::nullopt);
            else t.slots.push_back(clipFrom(s));
        }
    if (j.contains("sends"))
        for (const auto& s : j["sends"])
            t.sends.push_back(SendState{s.value("target", ""), s.value("db", -100.f), s.value("pre", false)});
    return t;
}

MediaPtr makeTone(const std::string& id, int rate, int frames, const std::function<float(int)>& fn) {
    auto m = std::make_shared<Media>();
    m->id = id;
    m->sampleRate = rate;
    m->channels = 2;
    m->interleaved.resize(static_cast<size_t>(frames) * 2);
    for (int i = 0; i < frames; ++i) {
        const float s = fn(i);
        m->interleaved[static_cast<size_t>(i) * 2] = s;
        m->interleaved[static_cast<size_t>(i) * 2 + 1] = s;
    }
    return m;
}

} // namespace

const char* trackTypeName(TrackType t) {
    switch (t) {
        case TrackType::Audio: return "audio";
        case TrackType::Midi: return "midi";
        case TrackType::Group: return "group";
        case TrackType::Return: return "return";
        case TrackType::Master: return "master";
    }
    return "audio";
}
double Track::boundedOffsetMs() const {
    if ((type!=TrackType::Audio && type!=TrackType::Midi) || !std::isfinite(offsetMs)) return 0.;
    return std::clamp(offsetMs,-500.,500.);
}

TrackType trackTypeFromName(const std::string& s) {
    if (s == "midi") return TrackType::Midi;
    if (s == "group") return TrackType::Group;
    if (s == "return") return TrackType::Return;
    if (s == "master") return TrackType::Master;
    return TrackType::Audio;
}

Track* Project::findTrack(const std::string& id) {
    if (master.id == id) return &master;
    for (auto& t : tracks) if (t.id == id) return &t;
    return nullptr;
}
const Track* Project::findTrack(const std::string& id) const {
    if (master.id == id) return &master;
    for (const auto& t : tracks) if (t.id == id) return &t;
    return nullptr;
}
bool Project::canRoute(const Track& source,const std::string& destination,bool wrap) const {
    if(source.type!=TrackType::Audio && source.type!=TrackType::Midi && source.type!=TrackType::Group) return false;
    if(source.id.empty() || source.id=="master") return false;
    // Match the engine's maximum ancestry. Check both the new parents
    // and existing children when moving a whole subtree.
    constexpr int limit=16;
    int depth=wrap?1:0;
    const auto* id=&destination;
    while(!id->empty() && *id!="master") {
        if(*id==source.id || ++depth>limit) return false;
        const auto* parent=findTrack(*id);
        if(!parent || parent->type!=TrackType::Group) return false;
        if(std::count_if(tracks.begin(),tracks.end(),[&](auto& t){return t.id==*id;})!=1) return false;
        id=&parent->output;
    }
    if(source.type!=TrackType::Group || depth==0) return true;
    if(depth>=limit) return false;
    for(const auto& child:tracks) {
        if(child.type!=TrackType::Group || child.id==source.id) continue;
        const Track* at=&child;
        for(int steps=1;steps<=limit && at && !at->output.empty() && at->output!="master";++steps) {
            if(at->output==source.id) {
                if(steps+depth>=limit) return false;
                break;
            }
            at=findTrack(at->output);
        }
    }
    return true;
}
DeviceState* Project::findDevice(const std::string& id) {
    return const_cast<DeviceState*>(static_cast<const Project&>(*this).findDevice(id));
}
const DeviceState* Project::findDevice(const std::string& id) const {
    auto search = [&](const Track& t) -> const DeviceState* {
        for (const auto& d : t.devices) if (d.id == id) return &d;
        return nullptr;
    };
    if (auto* d = search(master)) return d;
    for (auto& t : tracks) if (auto* d = search(t)) return d;
    return nullptr;
}

namespace {
bool validBinding(const Project& project, const MidiBinding& b) {
    if (b.channel < 0 || b.channel > 15 || b.cc < 0 || b.cc >= 120 || b.id.size() > 1024 ||
        std::any_of(b.id.begin(), b.id.end(), [](unsigned char c){ return c < 32; })) return false;
    const bool track = b.id.starts_with("track:");
    if (!track && !b.id.starts_with("device:")) return false;
    const size_t first = track ? 6 : 7;
    const auto end = b.id.find(':', first);
    if (end == first || end == std::string::npos || end+1 >= b.id.size()) return false;
    const auto owner = b.id.substr(first, end-first);
    const auto key = b.id.substr(end+1);
    if (track) return project.findTrack(owner) && (key == "gain" || key == "pan");
    const auto* d = project.findDevice(owner);
    if (!d) return false;
    if (key == "@input" || key == "@output" || key == "@bypass") return true;
    // Plug-in titles can contain colons. Resolve the full key on the live
    // instance later, without loading third-party code just to read a project.
    if (d->type == "vst3" || d->type=="vst2") return true;
    static const auto keys = [] {
        std::map<std::string, std::set<std::string>> result;
        for (const auto& type : nativeDeviceTypes()) {
            auto device = createDevice(type);
            for (const auto& p : device->params) result[type].insert(p.id);
        }
        return result;
    }();
    const auto it = keys.find(d->type);
    return it != keys.end() && it->second.contains(key);
}

// Preserve the first valid assignment when reading malformed duplicate data.
struct BindingFilter {
    bool used[16][120]{};
    std::set<std::string> ids;
    bool accept(const Project& p, const MidiBinding& b) {
        if (!validBinding(p,b) || used[b.channel][b.cc] || !ids.insert(b.id).second) return false;
        used[b.channel][b.cc] = true;
        return true;
    }
};
}

bool Project::bindMidi(int channel, int cc, const std::string& id) {
    MidiBinding binding{channel, cc, id};
    if (!validBinding(*this, binding) ||
        std::find(midiBindings.begin(), midiBindings.end(), binding) != midiBindings.end()) return false;
    std::erase_if(midiBindings, [&](const MidiBinding& b) {
        return b.id == binding.id || (b.channel == channel && b.cc == cc);
    });
    midiBindings.push_back(std::move(binding));
    return true;
}

bool Project::unbindMidi(const std::string& id) {
    const auto key = id;
    return std::erase_if(midiBindings, [&](const MidiBinding& b){ return b.id == key; }) != 0;
}

std::string Project::newId(const char* prefix) {
    static int n = 1;
    for (;;) {
        const auto id = std::string(prefix) + std::to_string(n++);
        if (media.count(id) || findTrack(id) || findDevice(id)) continue;
        bool used = false;
        for (const auto& t : tracks) {
            used |= t.editLink==id;
            for (const auto& c : t.clips) used |= c.id == id;
            for (const auto& c : t.takes) used |= c.id == id || c.passId == id;
            for (const auto& slot : t.slots) used |= slot && slot->id == id;
        }
        if (!used) return id;
    }
}

bool Project::saveToFolder(const std::string& folder) const try {
    namespace fs = std::filesystem;
    if(folder.empty()) return false;
    const fs::path dir=fs::u8path(folder);
    const fs::path manifest=dir/"project.json", backup=dir/"project.previous.json";
    fs::create_directories(dir);
    if(fs::exists(manifest) && !fs::is_regular_file(manifest)) return false;
    if(fs::is_symlink(dir/"audio")) return false;
    for(const auto& [key,m]:media) {
        if(!m) continue;
        if(key.empty() || key.find_first_of("/\\:")!=std::string::npos || key.find('\0')!=std::string::npos ||
           m->channels<1 || m->channels>2 || m->sampleRate<1 || m->sampleRate>768000 ||
           m->interleaved.empty() || m->interleaved.size()%m->channels || m->interleaved.size()>500000000/3) return false;
    }
    // Nothing referenced by the active manifest may be overwritten in place.
    const auto scratch=dir/(".save-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if(!fs::create_directory(scratch)) return false;
    struct Cleanup {
        fs::path dir;
        ~Cleanup() {
            std::error_code ec;
            for(auto name:{"audio.wav","next.json","old.json"}) fs::remove(dir/name,ec);
            fs::remove(dir,ec);
        }
    } cleanup{scratch};
    auto utf8=[](const fs::path& path) {
        auto u=path.u8string();
        return std::string(u.begin(),u.end());
    };
    std::error_code ec;
    fs::create_directories(dir/"audio",ec);
    if(ec) return false;
    json mediaList = json::array();
    for (const auto& kv : media) {
        const auto& m = kv.second;
        if (!m) continue;
        if (kv.first.empty() || kv.first.find_first_of("/\\:") != std::string::npos) return false;
        std::string rel;
        const int frames = static_cast<int>(m->interleaved.size() / std::max(1, m->channels));
        for(int n=1;;++n) {
            rel="audio/"+kv.first+(n==1?std::string{}:"-"+std::to_string(n))+".wav";
            const auto target=dir/fs::u8path(rel);
            if(fs::is_symlink(target)) return false;
            if(fs::exists(target)) {
                if(!fs::is_regular_file(target)) return false;
                if(matchesWav24(utf8(target),m->interleaved.data(),m->channels,frames,m->sampleRate)) break;
                continue;
            }
            const auto tmp=scratch/"audio.wav";
            if(!writeWav24(utf8(tmp),m->interleaved.data(),m->channels,frames,m->sampleRate)) return false;
            fs::rename(tmp,target);
            break;
        }
        mediaList.push_back({{"id", kv.first}, {"file", rel}, {"frames", frames}, {"sampleRate", m->sampleRate}, {"channels", m->channels}});
    }
    json markersJ = json::array();
    for (const auto& m : markers)
        markersJ.push_back({{"name", m.name}, {"quarter", m.quarter}, {"color", colorHex(m.color)}});
    auto lanes=lanesJson(automation);
    json bindings = json::array();
    BindingFilter filter;
    for (const auto& b : midiBindings)
        if (filter.accept(*this,b)) bindings.push_back({{"channel", b.channel}, {"cc", b.cc}, {"id", b.id}});
    json tracksJ = json::array();
    for (const auto& t : tracks) tracksJ.push_back(trackJson(t,folder));
    json macrosJ = json::array();
    for (float m : macros) macrosJ.push_back(m);
    json root = {{"format", format}, {"name", name}, {"bpm", bpm},
                 {"timeSignature", {numerator, denominator}}, {"loop", loop},
                 {"punchIn",punchIn},{"punchOut",punchOut},
                 {"arrangeHeight",arrangeHeight},{"laneWeights",laneWeights},
                 {"loopStart", loopStart}, {"loopEnd", loopEnd}, {"fixedLoop",fixedLoop}, {"playhead", playhead},
                 {"metronome", metronome}, {"metronomeLevel", metronomeLevel},
                 {"scenes", scenes}, {"markers", markersJ}, {"macros", macrosJ},
                 {"master", trackJson(master,folder)}, {"tracks", tracksJ},
                 {"midiBindings", bindings},
                 {"automation", lanes}, {"media", mediaList}};
    if(!samplerDirectory.empty() && fs::absolute(fs::u8path(samplerDirectory)).lexically_normal()==
       fs::absolute(dir/"Samples").lexically_normal())root["portableSampler"]=true;
    std::ofstream o(scratch/"next.json",std::ios::binary);
    if (!o) return false;
    o << root.dump(2);
    o.close();
    if(!o) return false;
    if(fs::exists(manifest)) {
        fs::copy_file(manifest,scratch/"old.json");
        fs::rename(scratch/"old.json",backup);
    }
    fs::rename(scratch/"next.json",manifest);
    return true;
} catch(const std::exception&) {
    return false;
}

bool Project::loadFromFolder(const std::string& folder,bool previous,const std::string& alternateAudio,
                             std::vector<std::string>* missing) {
    if(missing) missing->clear();
    std::ifstream in(std::filesystem::u8path(folder)/(previous?"project.previous.json":"project.json"));
    if (!in) return false;
    json root;
    try { in >> root; } catch (...) { return false; }
    format = root.value("format", 1);
    name = root.value("name", "Untitled");
    bpm = root.value("bpm", 120.0);
    if (root.contains("timeSignature") && root["timeSignature"].size() == 2) {
        numerator = root["timeSignature"][0].get<int>();
        denominator = root["timeSignature"][1].get<int>();
    }
    loop = root.value("loop", true);
    arrangeHeight=0;laneWeights.clear();
    if(auto v=root.find("arrangeHeight");v!=root.end() && v->is_number()){
        const float value=v->get<float>();if(value>=12 && value<=1024)arrangeHeight=value;
    }
    if(auto m=root.find("laneWeights");m!=root.end() && m->is_object()){
        for(auto it=m->begin();it!=m->end() && laneWeights.size()<32768;++it){
            if(it.key().size()>2048 || !it->is_number())continue;
            float v=it->get<float>();if(v>=.01f && v<=64)laneWeights.emplace(it.key(),v);
        }
    }
    loopStart = root.value("loopStart", 0.0);
    loopEnd = root.value("loopEnd", 16.0);
    fixedLoop=root.value("fixedLoop",loopStart>0.);
    punchIn=root.value("punchIn",false);
    punchOut=root.value("punchOut",false);
    playhead = root.value("playhead", 0.0);
    metronome = root.value("metronome", true);
    metronomeLevel = root.value("metronomeLevel", 0.35f);
    scenes.clear();
    if (root.contains("scenes"))
        for (const auto& s : root["scenes"]) scenes.push_back(s.get<std::string>());
    markers.clear();
    if (root.contains("markers"))
        for (const auto& m : root["markers"])
            markers.push_back(Marker{m.value("name", ""), m.value("quarter", 0.0), parseColor(m.value("color", "#DAA520"), 0xFFDAA520)});
    for (float& m : macros) m = 0.f;
    if (root.contains("macros")) {
        int i = 0;
        for (const auto& m : root["macros"]) if (i < 8) macros[i++] = m.get<float>();
    }
    master = root.contains("master") ? trackFrom(root["master"]) : Track{};
    tracks.clear();
    if (root.contains("tracks"))
        for (const auto& t : root["tracks"]) tracks.push_back(trackFrom(t));
    for(auto& t:tracks) {
        if(!t.output.empty() && t.output!="master" && !canRoute(t,t.output)) t.output="master";
    }
    automation=readLanes(root);
    midiBindings.clear();
    if (root.contains("midiBindings") && root["midiBindings"].is_array()) {
        BindingFilter filter;
        for (const auto& b : root["midiBindings"]) {
            if (!b.is_object() || !b.contains("channel") || !b.contains("cc") || !b.contains("id") ||
                !b["channel"].is_number_integer() || !b["cc"].is_number_integer() || !b["id"].is_string() ||
                b["channel"] < 0 || b["channel"] > 15 || b["cc"] < 0 || b["cc"] >= 120) continue;
            MidiBinding binding{b["channel"].get<int>(), b["cc"].get<int>(), b["id"].get<std::string>()};
            if (filter.accept(*this, binding)) midiBindings.push_back(std::move(binding));
            if (midiBindings.size() == 16 * 120) break;
        }
    }
    media.clear();
    if (root.contains("media")) {
        size_t done=0;
        for (const auto& m : root["media"]) {
            WavData wav;
            const auto filename=m.value("file", "");
            const auto rel = std::filesystem::u8path(filename);
            if(rel.has_root_path() || rel.parent_path()!="audio" || !rel.has_filename() ||
               rel.filename()=="." || rel.filename()==".." || filename.find_first_of(":\0",0,2)!=std::string::npos)
                return false;
            LoadProgress::report("Loading audio",filename,done++,root["media"].size());
            if(!readWav(folder+"/"+filename,wav)) {
                // Only look for the original basename in an explicitly chosen folder.
                const auto file=rel.filename();
                bool matched=false;
                if(!alternateAudio.empty()) {
                    const auto candidate=std::filesystem::u8path(alternateAudio)/file;
                    const auto bytes=candidate.u8string();
                    std::error_code ec;
                    matched=std::filesystem::is_regular_file(std::filesystem::symlink_status(candidate,ec)) &&
                            readWav(std::string(bytes.begin(),bytes.end()),wav) &&
                            wav.channels==m.value("channels",wav.channels) &&
                            wav.sampleRate==m.value("sampleRate",wav.sampleRate) &&
                            wav.interleaved.size()/wav.channels==m.value("frames",wav.interleaved.size()/wav.channels);
                }
                if(!matched) {
                    if(!missing) return false;
                    const auto bytes=file.u8string();
                    missing->emplace_back(bytes.begin(),bytes.end());
                    continue;
                }
            }
            auto mediaObj = std::make_shared<Media>();
            mediaObj->id = m.value("id", "");
            mediaObj->sampleRate = wav.sampleRate;
            mediaObj->channels = wav.channels;
            mediaObj->interleaved = std::move(wav.interleaved);
            media[mediaObj->id] = mediaObj;
        }
    }
    if(!resolvePortable(*this,folder,root.value("portableSampler",false),missing))return false;
    // Rebuild only edited segments, after resolving original immutable audio.
    auto restorePitch=[&](Clip& c){
        if(!c.vocal)return;
        auto it=media.find(c.mediaId);
        if(it==media.end() || !it->second)return;
        auto layer=std::make_shared<VocalLayer>(*c.vocal);
        if(!renderVoiceEdits(*it->second,*layer))layer->notes.clear();
        c.vocal=layer->notes.empty()?nullptr:layer;
    };
    for(auto& track:tracks){
        for(auto& c:track.clips)restorePitch(c);
        for(auto& c:track.takes)restorePitch(c);
        for(auto& c:track.slots)if(c)restorePitch(*c);
    }
    return !missing || missing->empty();
}

Project Project::makeEmpty() {
    Project p;
    p.name = "Empty";
    p.master.id = "master";
    p.master.name = "Master";
    p.master.type = TrackType::Master;
    p.scenes = {"Intro", "Verse", "Build", "Drop", "Break", "Drop 2", "Outro", "End"};
    return p;
}

Project Project::makeShowcase() {
    Project p = makeEmpty();
    p.name = "GHOVLZ Showcase";
    p.bpm = 128;
    p.loop = true;
    p.loopStart = 0;
    p.loopEnd = 128;
    p.playhead = 64;
    p.metronome = false;
    const float macrosIn[8] = {0.62f, 0.48f, 0.55f, 0.40f, 0.33f, 0.58f, 0.70f, 0.46f};
    for (int i = 0; i < 8; ++i) p.macros[i] = macrosIn[i];
    p.markers = {Marker{"Intro", 0, 0xFFFF821E}, Marker{"Verse", 32, 0xFFDAA520},
                 Marker{"Drop", 64, 0xFFFF6E00}, Marker{"Break", 96, 0xFFB49637}};
    const int rate = 48000;
    const double spq = rate * 60.0 / p.bpm;
    auto addMedia = [&](const std::string& id, int frames, const std::function<float(int)>& fn) {
        p.media[id] = makeTone(id, rate, frames, fn);
    };
    const int bar = static_cast<int>(spq * 4);
    constexpr float tau = 6.2831853f;
    const int beat = int(spq);
    uint32_t seed = 0x93AC42;
    auto noise = [&]() {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        return float(seed >> 8) / 8388608.f - 1.f;
    };
    addMedia("kick", bar, [&](int i) {
        float t = float(i % beat) / rate;
        return .80f * std::sin(tau*(49*t+2.75f*(1-std::exp(-64*t)))) * std::exp(-15*t);
    });
    float previous = 0;
    addMedia("drums", bar * 2, [&](int i) {
        const int step = beat/4;
        const float t = float(i % step) / rate;
        constexpr float accents[] = {.08f,.06f,.24f,.09f,.09f,.05f,.2f,.11f};
        float white = noise(), high = white - previous;
        previous = white;
        return high * accents[(i/step)%8] * std::exp(-t*((i/step)%4==2?36.f:94.f));
    });
    addMedia("snare", bar, [&](int i) {
        if ((i/beat)%2==0) return 0.f;
        float t = float(i % beat) / rate;
        return .52f*std::exp(-20*t)*noise()+.36f*std::sin(tau*191*t)*std::exp(-34*t);
    });
    addMedia("bass", bar * 2, [&](int i) {
        constexpr float roots[] = {41.20f,82.41f,61.74f,73.42f,41.20f,49.f,55.f,36.71f};
        float t = float(i % beat) / rate, phase = tau*roots[(i/beat)%8]*t;
        return .40f*(std::sin(phase)+.24f*std::sin(phase*2))*(1-std::exp(-58*t))*std::exp(-8*t);
    });
    addMedia("vox", bar * 2, [&](int i) {
        constexpr float tones[] = {329.63f,392.f,493.88f,587.33f,523.25f,392.f,440.f,329.63f};
        float t = float(i % beat) / rate, phase = tau*tones[(i/beat)%8]*t;
        return .14f*(std::sin(phase)+.32f*std::sin(phase*3.01f))*std::exp(-12*t);
    });
    addMedia("riser", static_cast<int>(spq * 8), [&](int i) {
        const float t = i / static_cast<float>(spq * 8.0);
        return .12f * std::sin(tau*(210+800*t)*i/rate)*t;
    });
    auto audioClip = [](const std::string& id, const std::string& name, double start, double len,
                        const std::string& mediaId, uint32_t col) {
        Clip c; c.id = id; c.name = name; c.startQ = start; c.lengthQ = len; c.mediaId = mediaId; c.color = col; return c;
    };
    struct Spec { const char* id; const char* name; TrackType type; float vol; uint32_t color; };
    const Spec specs[] = {
        {"kick", "Kick", TrackType::Audio, -3, 0xFF8A5A28},
        {"drums", "Drums", TrackType::Audio, -4, 0xFF6E4A2E},
        {"snare", "Snare", TrackType::Audio, -5, 0xFF7A5340},
        {"bass", "Bass", TrackType::Audio, -4, 0xFF5C4632},
        {"lead", "Synth Lead", TrackType::Midi, -6, 0xFFB49637},
        {"pads", "Pads", TrackType::Midi, -8, 0xFF6A5438},
        {"vox", "Glass Pluck", TrackType::Audio, -5, 0xFF8C6230},
        {"fx", "FX", TrackType::Audio, -2, 0xFFAA6A22},
        {"retA", "A Reverb", TrackType::Return, -4, 0xFF3C3732},
        {"retB", "B Delay", TrackType::Return, -6, 0xFF3C3732},
    };
    for (const auto& s : specs) {
        Track t; t.id = s.id; t.name = s.name; t.type = s.type; t.volumeDb = s.vol; t.color = s.color; t.output = "master";
        p.tracks.push_back(std::move(t));
    }
    auto* kick = p.findTrack("kick");
    auto* drums = p.findTrack("drums");
    auto* snare = p.findTrack("snare");
    auto* bass = p.findTrack("bass");
    auto* lead = p.findTrack("lead");
    auto* pads = p.findTrack("pads");
    auto* vox = p.findTrack("vox");
    auto* fx = p.findTrack("fx");
    auto* retA = p.findTrack("retA");
    auto* retB = p.findTrack("retB");
    kick->clips.push_back(audioClip("c-kick", "Kick Loop", 0, 128, "kick", 0xFF8A5A28));
    drums->clips.push_back(audioClip("c-drums", "Drum Loop", 0, 128, "drums", 0xFF6E4A2E));
    snare->clips.push_back(audioClip("c-snare", "Snare", 0, 128, "snare", 0xFF7A5340));
    bass->clips.push_back(audioClip("c-bass", "Bass Loop", 0, 128, "bass", 0xFF5C4632));
    vox->clips.push_back(audioClip("c-vox", "Pluck", 32, 64, "vox", 0xFF8C6230));
    fx->clips.push_back(audioClip("c-fx", "Riser", 56, 8, "riser", 0xFFFF6E00));
    Clip leadClip;
    leadClip.id = "c-lead"; leadClip.name = "Lead"; leadClip.startQ = 64; leadClip.lengthQ = 32; leadClip.color = 0xFFDAA520;
    const int pitches[] = {64, 67, 71, 74, 72, 67, 69, 64};
    for (int i = 0; i < 16; ++i) leadClip.notes.push_back(Note{i * 2.0, 1.5, pitches[i % 8], 0.85f});
    lead->clips.push_back(leadClip);
    Clip padClip;
    padClip.id = "c-pad"; padClip.name = "Pad Chords"; padClip.startQ = 32; padClip.lengthQ = 64; padClip.color = 0xFFB49637;
    padClip.notes = {Note{0, 16, 48, 0.5f}, Note{0, 16, 55, 0.45f}, Note{0, 16, 60, 0.4f}, Note{16, 16, 50, 0.5f}, Note{16, 16, 57, 0.4f}};
    pads->clips.push_back(padClip);
    auto dev = [](const char* id, const char* type, const char* name) {
        DeviceState d; d.id = id; d.type = type; d.name = name; return d;
    };
    drums->devices.push_back(dev("d-deq", "eq", "EQ Eight"));
    drums->devices.push_back(dev("d-glue", "compressor", "Glue"));
    bass->devices.push_back(dev("d-satb", "saturator", "Saturator"));
    lead->devices.push_back(dev("d-wt", "arc", "ARC"));
    lead->devices.back().params = arcPresets()[0].params;
    lead->devices.push_back(dev("d-flt", "filter", "Filter"));
    lead->devices.back().params = {{"cutoff", 1800.f}, {"reso", 1.4f}, {"mix", 0.85f}};
    lead->devices.push_back(dev("d-sat", "saturator", "Saturator"));
    lead->devices.back().params = {{"drive", 12.f}, {"tone", 0.15f}, {"mix", 0.7f}};
    lead->devices.back().outputTrim = -8.f;
    pads->devices.push_back(dev("d-pad", "wavetable", "Wavetable"));
    vox->devices.push_back(dev("d-veq", "eq", "EQ Eight"));
    retA->devices.push_back(dev("d-rev", "reverb", "Reverb"));
    retB->devices.push_back(dev("d-del", "delay", "Delay"));
    p.master.devices.push_back(dev("d-meq", "eq", "EQ Eight"));
    p.master.devices.push_back(dev("d-mdyn", "dyn", "MB Dynamics"));
    p.master.devices.push_back(dev("d-lim", "limiter", "Limiter"));
    p.master.devices.push_back(dev("d-an", "analyzer", "Analyzer"));
    p.master.volumeDb = -1.f;
    lead->sends.push_back(SendState{"retA", -8.f, false});
    pads->sends.push_back(SendState{"retA", -10.f, false});
    vox->sends.push_back(SendState{"retA", -12.f, false});
    vox->sends.push_back(SendState{"retB", -14.f, true});
    const char* sceneNames[] = {"Intro", "Verse", "Build", "Drop", "Break", "Drop 2", "Outro", "End"};
    for (Track* t : {kick, drums, snare, bass, lead, pads, vox, fx}) {
        t->slots.resize(8);
        for (int s = 0; s < 8; ++s) {
            if (t->clips.empty()) continue;
            Clip slot = t->clips.front();
            slot.id = t->id + std::string("-s") + std::to_string(s);
            slot.name = sceneNames[s];
            slot.startQ = 0;
            slot.lengthQ = 4;
            t->slots[static_cast<size_t>(s)] = slot;
        }
    }
    // Sections are independent edits, even where the source media loops.
    for (Track* t : {kick, drums, snare, bass, vox}) {
        Clip source=t->clips.front();
        t->clips.clear();
        const double length=t == drums ? 16 : 32;
        for (double q=source.startQ;q<source.startQ+source.lengthQ;q+=length) {
            auto c=source;
            c.id += "-"+std::to_string(int(q));
            c.startQ=q; c.lengthQ=length; c.offsetQ=q-source.startQ;
            t->clips.push_back(c);
        }
    }
    return p;
}

} // namespace ghovlz
