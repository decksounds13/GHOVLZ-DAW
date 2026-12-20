#include "app/LocalControl.h"
#include "ui/Studio.h"
#include "dsp/Devices.h"
#include "dsp/Chains.h"
#include "dsp/Presets.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <set>
#include <string_view>
#ifdef _WIN32
#include <windows.h>
#include <sddl.h>
#endif

namespace ghovlz {
namespace {
using Json=nlohmann::json;
constexpr size_t maxRequest=4096,maxReply=128*1024;
struct Invalid {const char* why;};
void require(bool ok,const char* reason) {if(!ok) throw Invalid{reason};}

std::string word(const Json& j,const char* key,size_t limit=256) {
    require(j.contains(key) && j.at(key).is_string(),"string field required");
    auto value=j.at(key).get<std::string>();
    require(!value.empty() && value.size()<=limit && std::none_of(value.begin(),value.end(),
        [](unsigned char c){return c<32;}),"invalid string");
    return value;
}
double number(const Json& j,const char* key,double lo,double hi) {
    require(j.contains(key) && j.at(key).is_number(),"numeric field required");
    const double n=j.at(key).get<double>();
    require(std::isfinite(n) && n>=lo && n<=hi,"number outside permitted range");
    return n;
}
bool flag(const Json& j,const char* key) {
    require(j.contains(key) && j.at(key).is_boolean(),"boolean field required");
    return j.at(key).get<bool>();
}
void fields(const Json& j,std::initializer_list<std::string_view> allowed) {
    for(auto it=j.begin();it!=j.end();++it) {
        const auto& k=it.key();
        require(k=="id" || k=="op" || k=="revision" || k=="generation" ||
            std::find(allowed.begin(),allowed.end(),k)!=allowed.end(),"unexpected field");
    }
}
template<class F> Json page(const Json& j,size_t count,F item) {
    const double start=j.contains("offset")?number(j,"offset",0,double(count)):0;
    require(start==std::floor(start),"integer offset required");
    const size_t end=std::min(count,size_t(start)+32);
    auto rows=Json::array();
    for(size_t i=size_t(start);i<end;++i) rows.push_back(item(i));
    return {{"items",rows},{"count",count},{"next",end<count?Json(end):Json(nullptr)}};
}
Json deviceInfo(const DeviceState& d) {
    return {{"id",d.id},{"name",d.name},{"type",d.type},{"bypass",d.bypass}};
}
Json trackInfo(const Track& t) {
    return {{"id",t.id},{"name",t.name},{"mute",t.mute},{"solo",t.solo},{"db",t.volumeDb},
            {"pan",t.pan},{"devices",t.devices.size()},{"output",t.output},{"arm",t.arm}};
}
Json transport(Studio& s) {
    return {{"name",s.p.name},{"playing",s.e.playing()},{"recording",s.e.recording()},
        {"q",s.e.playhead()},{"bpm",s.p.bpm},{"loop",s.p.loop},{"start",s.p.loopStart},{"end",s.p.loopEnd}};
}
bool native(const DeviceState& d) {
    const auto types=nativeDeviceTypes();
    return d.pluginPath.empty() && std::find(types.begin(),types.end(),d.type)!=types.end();
}
// publishRack reuses the existing processors. Do not invite it to retry a
// missing plug-in or instantiate a project entry that is not currently live.
void checkGraph(Studio& s) {
    for(int row=0;row<=int(s.p.tracks.size());++row)
        for(auto& d:s.track(row)->devices) {
            auto* live=s.e.device(d.id);
            require(live && live->type==d.type,"unavailable device in project");
        }
}
struct Edit {
    std::string op,track,id;
    std::map<std::string,float> manual;
};
}

struct LocalControl::State {
    std::deque<Edit> edits;
    uint64_t generation=0,revision=0;
    std::deque<std::string> seen;

    void remember(Studio& s,Edit edit) {
        if(edits.size()>=48) edits.pop_front();
        edits.push_back(std::move(edit));
        s.checkpoint();
        revision=s.editRevision;
        generation=s.documentGeneration;
    }
    // Never walk past an intervening GUI edit, reload a project or rebuild
    // vendor instances just to undo a local command.
    void undo(Studio& s) {
        require(!edits.empty() && !s.past.empty(),"no consecutive local edit to undo");
        const auto& change=edits.back();
        auto& previous=s.past.back();
        auto* track=s.p.findTrack(change.track);
        auto* before=previous.findTrack(change.track);
        auto* d=s.p.findDevice(change.id);
        auto* saved=previous.findDevice(change.id);
        if(change.op=="loop" || change.op=="add") checkGraph(s);
        if(change.op=="add")
            require(track && !track->devices.empty() && track->devices.back().id==change.id,"rack changed");
        else if(change.op=="track") require(track && before,"track changed");
        else if(change.op!="loop") require(d && saved && s.e.device(change.id),"device changed");
        s.future.push_back(s.p);
        if(change.op=="loop") {
            s.p.loop=previous.loop;s.p.fixedLoop=previous.fixedLoop;
            s.p.loopStart=previous.loopStart;s.p.loopEnd=previous.loopEnd;
            s.refresh(true);
        } else if(change.op=="track") {
            s.e.setVolumeDb(change.track,before->volumeDb);
            s.e.setPan(change.track,before->pan);
            s.e.setMute(change.track,before->mute);
            s.e.setSolo(change.track,before->solo);
        } else if(change.op=="add") {
            track->devices.pop_back();
            s.refresh(true);
        } else if(change.op=="bypass") s.e.setBypass(change.id,saved->bypass);
        else {
            for(auto& [key,value]:change.manual) s.e.setDeviceParam(change.id,key,value);
            d->params=saved->params;
        }
        edits.pop_back();s.past.pop_back();s.markEdited();revision=s.editRevision;
    }

    Json handle(Studio& s,const Json& j,bool busy) {
        const auto op=word(j,"op",24);
        if(generation!=s.documentGeneration || revision!=s.editRevision) edits.clear();
        for(auto key:{"generation","revision"}) if(j.contains(key)) {
            const auto value=key==std::string_view("revision")?s.editRevision:s.documentGeneration;
            require(j[key].is_number_unsigned() && j[key]==value,"project or revision changed");
        }
        auto track=[&] {
            auto* t=s.p.findTrack(word(j,"track"));
            require(t,"unknown track");return t;
        };
        if(op=="status") {fields(j,{});return transport(s);}
        if(op=="tracks") {
            fields(j,{"offset"});
            return page(j,s.p.tracks.size()+1,[&](size_t i){return trackInfo(*s.track(int(i)));});
        }
        if(op=="meter") {
            fields(j,{"track"});
            auto* t=track();const auto m=s.e.stripMeter(t->id);
            return {{"track",t->id},{"left",m.left},{"right",m.right},{"peak",m.peak},{"input",m.inputPeak}};
        }
        if(op=="devices") {
            fields(j,{"track","offset"});auto& list=track()->devices;
            return page(j,list.size(),[&](size_t i){return deviceInfo(list[i]);});
        }
        if(op=="effects") {
            fields(j,{});
            Json result=Json::array();
            for(auto& type:nativeDeviceTypes()) if(isChainEffect(type))
                result.push_back({{"type",type},{"name",deviceDisplayName(type)}});
            return result;
        }
        auto device=[&] {
            auto* d=s.p.findDevice(word(j,"device"));
            require(d && s.e.device(d->id),"unknown or missing device");return d;
        };
        if(op=="params" || op=="presets") {
            fields(j,{"device","offset"});
            auto* d=device();
            if(op=="presets") {
                require(native(*d),"factory presets require a native device");
                const auto& presets=factoryPresets(d->type);
                return page(j,presets.size(),[&](size_t i){return presets[i].name;});
            }
            const auto& list=s.e.device(d->id)->params;
            return page(j,list.size(),[&](size_t i) {
                const auto& p=list[i];
                return Json{{"id",p.id},{"name",p.name},{"min",p.minV},{"max",p.maxV},{"steps",p.steps()},
                    {"value",p.target.load()},{"effective",p.effectiveTarget()},{"automated",p.automated()}};
            });
        }
        require(!busy && !s.e.recording() && !s.writing() && !s.recordingControls() &&
            s.drag.action==Action::None && !s.renaming && !s.exportOpen && !s.analysis.open &&
            !s.picking && !s.tagOpen && !s.pluginBrowserOpen && !s.midiBindingsOpen,
            "busy or recording; only queries are available");
        if(op=="play" || op=="stop" || op=="seek") {
            if(op=="seek") {fields(j,{"q"});s.e.seek(number(j,"q",0,1000000));}
            else {
                fields(j,{});
                if(op=="play" && !s.e.playing()) s.e.play();
                if(op=="stop" && s.e.playing()) s.stop();
            }
            return transport(s);
        }
        if(op=="undo") {fields(j,{});undo(s);return "undone";}
        if(op=="loop") {
            fields(j,{"enabled","start","end"});
            const bool on=flag(j,"enabled");
            const bool range=j.contains("start") || j.contains("end");
            auto a=range?number(j,"start",0,1000000):s.p.loopStart;
            auto b=range?number(j,"end",0,1000000):s.p.loopEnd;
            require(!range || b-a>=1./64,"invalid loop range");
            if(range || s.p.loop!=on) {
                checkGraph(s);remember(s,{op,{},{},{}});
                if(range) {s.p.loopStart=a;s.p.loopEnd=b;s.p.fixedLoop=true;}
                s.p.loop=on;s.refresh(true);
            }
            return transport(s);
        }
        if(op=="track") {
            fields(j,{"track","db","pan","mute","solo"});
            auto* t=track();
            require(j.contains("db") || j.contains("pan") || j.contains("mute") || j.contains("solo"),"no track edit");
            const bool mute=j.contains("mute")?flag(j,"mute"):t->mute;
            const bool solo=j.contains("solo")?flag(j,"solo"):t->solo;
            require(!j.contains("solo") || (t->type!=TrackType::Master && t->type!=TrackType::Return),"strip has no solo");
            const float db=j.contains("db")?float(number(j,"db",-60,6)):t->volumeDb;
            const float pan=j.contains("pan")?float(number(j,"pan",-1,1)):t->pan;
            if(db!=t->volumeDb || pan!=t->pan || mute!=t->mute || solo!=t->solo) {
                remember(s,{op,t->id,{},{}});
                s.e.setVolumeDb(t->id,db);s.e.setPan(t->id,pan);
                s.e.setMute(t->id,mute);s.e.setSolo(t->id,solo);
            }
            return trackInfo(*t);
        }
        if(op=="add") {
            fields(j,{"track","type"});auto* t=track();
            const auto type=word(j,"type",48);
            require(acceptsNative(t->type,type),instrumentWarning);
            require(isChainEffect(type),"only native effects may be added");
            require(t->devices.size()<64,"device limit reached");
            checkGraph(s);remember(s,{op,t->id,{},{}});
            s.e.addDevice(t->id,type);s.targets.clear();s.editorTargets.clear();
            edits.back().id=t->devices.back().id;
            return deviceInfo(t->devices.back());
        }
        if(op=="bypass") {
            fields(j,{"device","value"});auto* d=device();
            const bool bypass=flag(j,"value");
            if(d->bypass!=bypass) {
                remember(s,{op,{},d->id,{}});
                s.e.setBypass(d->id,bypass);
            }
            return deviceInfo(*d);
        }
        require(op=="set" || op=="preset","unknown operation");
        auto* d=device();auto* live=s.e.device(d->id);
        require(native(*d),"parameter edits require a native device");
        std::map<std::string,float> changes;
        if(op=="set") {
            fields(j,{"device","param","value"});
            const auto key=word(j,"param");
            const auto* p=live->find(key);require(p,"unknown parameter");
            float v=float(number(j,"value",p->minV,p->maxV));
            if(p->steps()>0 && p->maxV>p->minV) {
                const float step=(p->maxV-p->minV)/p->steps();
                v=p->minV+std::round((v-p->minV)/step)*step;
            }
            changes.emplace(key,v);
        } else {
            fields(j,{"device","name"});
            const auto name=word(j,"name");
            const auto& bank=factoryPresets(d->type);
            auto it=std::find_if(bank.begin(),bank.end(),[&](const auto& p){return p.name==name;});
            require(it!=bank.end(),"unknown factory preset");
            changes=it->params;
        }
        Edit change{op,{},d->id,{}};
        for(auto& [key,v]:changes) {
            const auto* p=live->find(key);require(p,"unknown preset parameter");
            if(v!=p->target.load()) change.manual.emplace(key,p->target.load());
        }
        if(!change.manual.empty()) {
            remember(s,std::move(change));
            for(auto& [key,value]:changes) s.e.setDeviceParam(d->id,key,value);
        }
        return deviceInfo(*d);
    }

#ifdef _WIN32
    HANDLE pipe=INVALID_HANDLE_VALUE;
    bool connected=false,written=false;
    ULONGLONG connectedAt=0;
    ~State() {if(pipe!=INVALID_HANDLE_VALUE) CloseHandle(pipe);}
    void disconnect() {
        DisconnectNamedPipe(pipe);
        connected=written=false;
        // A disconnected PIPE_NOWAIT instance reports ERROR_PIPE_BUSY until
        // ConnectNamedPipe moves it back to listening. Do that in this tick
        // so clients may issue the next command even while minimized.
        ConnectNamedPipe(pipe,nullptr);
    }
#endif
};

LocalControl::LocalControl():state(std::make_unique<State>()) {}
LocalControl::~LocalControl()=default;

std::string LocalControl::dispatch(Studio& s,const std::string& request,bool busy) {
    std::string id;
    Json out;
    try {
        require(!request.empty() && request.size()<=maxRequest,"request size");
        std::set<std::string> names;
        auto j=Json::parse(request,[&](int depth,Json::parse_event_t event,Json& parsed) {
            require(depth<=1 && event!=Json::parse_event_t::array_start &&
                !(depth && event==Json::parse_event_t::object_start),"flat JSON object required");
            if(event==Json::parse_event_t::key)
                require(names.insert(parsed.get<std::string>()).second,"duplicate key");
            return true;
        });
        require(j.is_object(),"JSON object required");
        id=word(j,"id",64);
        auto& seen=state->seen;
        require(std::find(seen.begin(),seen.end(),id)==seen.end(),"duplicate request id");
        if(seen.size()>=128) seen.pop_front();
        seen.push_back(id);
        out={{"ok",true},{"data",state->handle(s,j,busy)}};
    } catch(const Invalid& ex) {out={{"ok",false},{"error",ex.why}};}
    catch(...) {out={{"ok",false},{"error","invalid command"}};}
    out["id"]=id;out["generation"]=s.documentGeneration;out["revision"]=s.editRevision;
    auto reply=out.dump(-1,' ',false,Json::error_handler_t::replace);
    if(reply.size()>maxReply) reply=Json{{"ok",false},{"id",id},{"error","response too large"}}.dump();
    return reply;
}

bool LocalControl::start() {
#ifdef _WIN32
    if(state->pipe!=INVALID_HANDLE_VALUE) return false;
    HANDLE token=nullptr;
    if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)) return false;
    alignas(TOKEN_USER) std::array<unsigned char,sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE> data{};
    DWORD used=0;
    BOOL ok=GetTokenInformation(token,TokenUser,data.data(),DWORD(data.size()),&used);
    CloseHandle(token);
    LPWSTR sid=nullptr;
    if(!ok || !ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(data.data())->User.Sid,&sid)) return false;
    const std::wstring acl=L"D:P(A;;GA;;;"+std::wstring(sid)+L")";
    LocalFree(sid);
    PSECURITY_DESCRIPTOR security=nullptr;
    if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(acl.c_str(),SDDL_REVISION_1,&security,nullptr)) return false;
    SECURITY_ATTRIBUTES attr{sizeof(SECURITY_ATTRIBUTES),security,FALSE};
    const auto name=L"\\\\.\\pipe\\GHOVLZ.DAW."+std::to_wstring(GetCurrentProcessId())+L".v1";
    state->pipe=CreateNamedPipeW(name.c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE,
        PIPE_TYPE_MESSAGE|PIPE_READMODE_MESSAGE|PIPE_NOWAIT|PIPE_REJECT_REMOTE_CLIENTS,
        1,DWORD(maxReply),DWORD(maxRequest),1000,&attr);
    LocalFree(security);
    return state->pipe!=INVALID_HANDLE_VALUE;
#else
    return false;
#endif
}

void LocalControl::poll(Studio& s,bool busy) {
#ifdef _WIN32
    auto& st=*state;
    if(st.pipe==INVALID_HANDLE_VALUE) return;
    // Message mode + PIPE_NOWAIT. At most one command per GUI pump, with
    // no waiting for reads, writes, acknowledgements or a stalled peer.
    if(!st.connected) {
        if(!ConnectNamedPipe(st.pipe,nullptr)) {
            const DWORD error=GetLastError();
            if(error==ERROR_PIPE_LISTENING) return;
            if(error!=ERROR_PIPE_CONNECTED) {st.disconnect();return;}
        } else return; // Nonblocking pipe just entered the listening state.
        st.connected=true;
        st.connectedAt=GetTickCount64();
    }
    DWORD available=0;
    if(GetTickCount64()-st.connectedAt>3000 ||
       !PeekNamedPipe(st.pipe,nullptr,0,nullptr,&available,nullptr)) {st.disconnect();return;}
    if(available==0) return;
    if(st.written || available>maxRequest) {st.disconnect();return;}
    std::array<char,maxRequest> input{};
    DWORD count=0;
    if(!ReadFile(st.pipe,input.data(),DWORD(input.size()),&count,nullptr) || count!=available) {
        st.disconnect();return;
    }
    const auto reply=dispatch(s,std::string(input.data(),count),busy);
    if(!WriteFile(st.pipe,reply.data(),DWORD(reply.size()),&count,nullptr) || count!=reply.size())
        st.disconnect();
    else st.written=true; // Keep reply readable until client closes its handle.
#else
    (void)s;(void)busy;
#endif
}
} // namespace ghovlz
