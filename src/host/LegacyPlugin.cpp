#include "model/DevicePlacement.h"
#include "host/LegacyPlugin.h"
#include "host/LegacyAbi.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <filesystem>
#include <array>
#include <bit>
#include <charconv>
#include <deque>
#include <cstring>

namespace ghovlz {
namespace {
namespace fs=std::filesystem;
namespace v=legacy;

v::Create entryPoint(HMODULE module) {
    FARPROC fn=GetProcAddress(module,"VSTPluginMain");
    if(!fn) fn=GetProcAddress(module,"main");
    return reinterpret_cast<v::Create>(fn);
}

struct Legacy final : Device {
    HMODULE module=nullptr;
    v::Effect* fx=nullptr;
    DWORD uiThread=GetCurrentThreadId();
    HWND window=nullptr;
    bool editor=false, powered=false;
    mutable bool restoring=false;
    std::atomic<bool> panic{false};
    std::atomic<int> rate{48000},block{256};
    int inputs=0, outputs=0;
    int selectedProgram=-1;
    std::vector<float> audio, previous;
    std::array<float*,64> in{},out{};
    std::array<v::Event,512> notes{};
    v::Events events;
    std::deque<PluginEdit> edits;

    intptr_t send(int op,int index=0,intptr_t value=0,void* ptr=nullptr,float f=0) const {
        return fx->dispatch(fx,op,index,value,ptr,f);
    }
    std::string label(int op,int i=0) const {
        char s[512]{};
        send(op,i,0,s);
        s[sizeof(s)-1]=0;
        if(!*s || MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s,-1,nullptr,0)) return s;
        for(auto& c:s) if(static_cast<unsigned char>(c)>=128) c='?';
        return s;
    }
    bool sizeEditor(int w,int h) {
        if(!window || w<=0 || w>8192 || h<=0 || h>8192) return false;
        RECT r{0,0,w,h};
        AdjustWindowRectEx(&r,GetWindowLongW(window,GWL_STYLE),FALSE,GetWindowLongW(window,GWL_EXSTYLE));
        return SetWindowPos(window,nullptr,0,0,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOMOVE|SWP_NOACTIVATE);
    }
    static intptr_t callback(v::Effect* e,int32_t op,int32_t i,intptr_t value,void* ptr,float f) {
        if(op==v::Version) return 2400;
        if(op==v::HostVersion) return 800;
        if(op==v::HostVendor || op==v::HostProduct) {
            if(!ptr) return 0;
            std::strcpy(static_cast<char*>(ptr),op==v::HostVendor?"Decksounds":"GHOVLZ DAW");
            return 1;
        }
        if(op==v::CanDo && ptr) {
            const auto* s=static_cast<char*>(ptr);
            return !std::strcmp(s,"sendVstEvents") || !std::strcmp(s,"sendVstMidiEvent") || !std::strcmp(s,"sizeWindow");
        }
        auto* self=e?static_cast<Legacy*>(e->host):nullptr;
        if(op==v::GetRate) return self?self->rate.load():48000;
        if(op==v::GetBlock) return self?self->block.load():256;
        if(op==v::ProcessLevel) return self && self->uiThread!=GetCurrentThreadId()?2:1;
        if(!self || self->uiThread!=GetCurrentThreadId()) return 0;
        if(op==v::Resize) return self->sizeEditor(i,int(value));
        if(self->restoring || (op!=v::Begin && op!=v::End && op!=v::Automate)) return 0;
        if(i<0 || i>=int(self->params.size()) || !std::isfinite(f) || self->edits.size()>=2048) return 0;
        using Phase=PluginEdit::Phase;
        const auto phase=op==v::Begin?Phase::Begin:op==v::End?Phase::End:Phase::Perform;
        self->edits.push_back({phase,self->id,self->params[i].id,std::clamp(f,0.f,1.f)});
        return 1;
    }
    bool load(const std::string& path,std::string& error,PluginInfo* info) {
        auto file=fs::absolute(fs::u8path(path));
        error="not a plugin";
        if(info) {
            // Check exports inside the helper without running DLL initialization
            // for unrelated libraries found beside plug-ins.
            auto peek=LoadLibraryExW(file.c_str(),nullptr,DONT_RESOLVE_DLL_REFERENCES);
            if(!peek) return false;
            const bool candidate=entryPoint(peek)!=nullptr;
            FreeLibrary(peek);
            if(!candidate) return false;
        }
        module=LoadLibraryExW(file.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if(!module) {error="Cannot load VST2 module or dependency";return false;}
        auto entry=entryPoint(module);
        if(!entry) return false;
        auto* effect=entry(callback);
        if(!effect || effect->tag!=v::magic || !effect->dispatch) return false;
        fx=effect;
        fx->host=this;
        send(v::Open);
        inputs=fx->inputs;
        outputs=fx->outputs;
        if(inputs<0 || inputs>64 || outputs<1 || outputs>64 || (!fx->render && !fx->add) ||
           fx->parameters<0 || fx->parameters>32768 || (fx->parameters && (!fx->get || !fx->set))) {
            error="Unsupported VST2 configuration";
            return false;
        }
        type="vst2";
        name=label(v::Name);
        if(name.empty()) name=label(v::Product);
        if(name.empty()) {
            const auto u=file.stem().u8string();
            name.assign(u.begin(),u.end());
        }
        const auto category=send(v::Category);
        if(category==10) {error="VST2 shells are unsupported";return false;}
        if(info) {
            info->name=name;
            info->vendor=label(v::Vendor);
            info->category=(category==2 || category==11 || (fx->flags&256) || !inputs)?"Instrument":
                category==3?"Analyzer":category==4?"Fx|Mastering":category==6?"Fx|Reverb":"Fx";
        }
        params.reserve(fx->parameters);
        for(int i=0;i<fx->parameters;++i) {
            Param p;
            p.id="p"+std::to_string(i);
            p.name=label(v::ParamName,i);
            if(p.name.empty()) p.name="Parameter "+std::to_string(i+1);
            auto val=fx->get(fx,i);
            p.value=p.smoothed=std::isfinite(val)?std::clamp(val,0.f,1.f):0.f;
            p.target.store(p.value);
            params.push_back(p);
        }
        error.clear();
        return true;
    }
    void suspend() {
        if(!powered) return;
        send(v::Stop);
        send(v::Power);
        powered=false;
    }
    void prepare(double sr,int n) override {
        suspend();
        rate=int(sr);
        block=std::max(1,n);
        audio.resize(size_t(inputs+outputs)*block.load());
        for(int i=0;i<inputs;++i) in[i]=audio.data()+i*block.load();
        for(int i=0;i<outputs;++i) out[i]=audio.data()+(inputs+i)*block.load();
        previous.assign(params.size(),-1.f);
        send(v::Rate,0,0,nullptr,float(sr));
        send(v::Block,0,block.load());
        send(v::Power,0,1);
        send(v::Start);
        powered=true;
    }
    void allNotesOff() override {panic.store(true);}
    std::string chunkPrefix() const {return "V2:"+std::to_string(fx->id)+":";}
    std::string programPrefix() const {return "V2P:"+std::to_string(fx->id)+":";}
    void refreshControls() {
        for (size_t i=0;i<params.size();++i) {
            auto& p=params[i];
            const auto value=fx->get(fx,int(i));
            if (!std::isfinite(value)) continue;
            p.value=p.smoothed=std::clamp(value,0.f,1.f);
            p.target.store(p.value);
        }
        std::fill(previous.begin(),previous.end(),-1.f);
    }
    bool selectProgram(int index) {
        if (index<0 || index>=std::min(fx->programs,4096) || GetCurrentThreadId()!=uiThread) return false;
        restoring=true;
        send(v::BeginSetProgram);
        send(v::SetProgram,0,index);
        send(v::EndSetProgram);
        selectedProgram=index;
        refreshControls();
        restoring=false;
        return true;
    }
    std::string pluginState() const override {
        if (!fx || GetCurrentThreadId()!=uiThread) return {};
        // Older processors store their patch number and host parameters only.
        auto fallback=[&] {return selectedProgram<0?std::string{}:programPrefix()+std::to_string(selectedProgram);};
        if (!(fx->flags&32)) return fallback();
        void* data=nullptr;
        // Index 1 requests just the current preset. The plug-in owns the
        // returned pointer and may invalidate it at the next dispatcher call.
        const auto count=send(v::GetChunk,1,0,&data);
        if (count<=0 || !data) return fallback();
        auto text=encodePluginState(static_cast<const char*>(data),size_t(count));
        return text.empty()?std::string{}:chunkPrefix()+text;
    }
    void setPluginState(const std::string& state) override {
        if (!fx || GetCurrentThreadId()!=uiThread) return;
        if (const auto p=programPrefix();state.starts_with(p)) {
            int index=-1;
            auto end=state.data()+state.size();
            const auto parsed=std::from_chars(state.data()+p.size(),end,index);
            if(parsed.ec==std::errc{} && parsed.ptr==end) selectProgram(index);
            return;
        }
        if (!(fx->flags&32)) return;
        const auto prefix=chunkPrefix();
        if (!state.starts_with(prefix)) return;
        auto bytes=decodePluginState(state.substr(prefix.size()));
        if (bytes.empty()) return;
        restoring=true;
        // Some VST2 plug-ins return zero even after accepting a chunk.
        send(v::SetChunk,1,intptr_t(bytes.size()),bytes.data());
        selectedProgram=-1;
        refreshControls();
        restoring=false;
    }
    int latency() const override {return std::max(0,fx->latency);}
    void process(AudioBuffer& a,MidiBuffer& midi) override {
        const int n=a.frames;
        if(!powered || n>block.load() || n<=0 || a.channels<1) return;
        for(int i=0;i<int(params.size());++i) {
            const float value=params[i].effectiveTarget();
            if(previous[i]!=value) {
                previous[i]=value;
                fx->set(fx,i,value);
            }
        }
        for(int i=0;i<inputs;++i) {
            if(inputs==1 && a.channels>1) {
                for(int j=0;j<n;++j) in[i][j]=(a.ch(0)[j]+a.ch(1)[j])*.5f;
            } else if(i<2) std::copy_n(a.ch(std::min(i,a.channels-1)),n,in[i]);
            else std::fill_n(in[i],n,0.f);
        }
        for(int i=0;i<outputs;++i) std::fill_n(out[i],n,0.f);
        events.count=0;
        auto push=[&](int sample,uint8_t status,uint8_t d1,uint8_t d2) {
            auto& note=notes[events.count];
            note.offset=std::clamp(sample,0,n-1);
            note.data[0]=status; note.data[1]=d1; note.data[2]=d2;
            events.pointers[events.count++]=&note;
            if(events.count==int(notes.size())) {
                send(v::SendEvents,0,0,&events);
                events.count=0;
            }
        };
        if(panic.exchange(false)) for(int i=0;i<16;++i) push(0,uint8_t(0xb0|i),123,0);
        for(auto& m:midi.events) push(m.sample,m.status,m.data1,m.data2);
        if(events.count) send(v::SendEvents,0,0,&events);
        const auto render=fx->render && ((fx->flags&16) || !fx->add)?fx->render:fx->add;
        render(fx,in.data(),out.data(),n);
        for(int i=0;i<std::min(2,a.channels);++i) std::copy_n(out[std::min(i,outputs-1)],n,a.ch(i));
    }

    void closeWindow() {
        if(editor) {editor=false; send(v::EditorClose);}
        if(auto hwnd=window) {
            window=nullptr;
            DestroyWindow(hwnd);
        }
    }
    static LRESULT CALLBACK procedure(HWND hwnd,UINT message,WPARAM w,LPARAM l) {
        if(message==WM_NCCREATE)
            SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams));
        auto* self=reinterpret_cast<Legacy*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        if(self && message==WM_CLOSE) {self->closeWindow();return 0;}
        if(self && message==WM_DESTROY) {
            self->window=nullptr;
            self->closeWindow();
        }
        return DefWindowProcW(hwnd,message,w,l);
    }
    bool open(HWND owner,std::string& error) {
        if(window) {SetForegroundWindow(window);return true;}
        if(!(fx->flags&1)) {error="No native editor. Use rack parameters.";return false;}
        WNDCLASSW wc{};
        wc.hInstance=GetModuleHandleW(nullptr);
        wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
        wc.lpfnWndProc=procedure;
        wc.lpszClassName=L"GHOVLZ.LegacyEditor";
        RegisterClassW(&wc);
        const auto title=fs::u8path(name).wstring();
        window=CreateWindowExW(0,wc.lpszClassName,title.c_str(),WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,
            CW_USEDEFAULT,CW_USEDEFAULT,650,470,owner,nullptr,wc.hInstance,this);
        if(!window) {error="Could not create editor window";return false;}
        v::Bounds* bounds=nullptr;
        send(v::EditorRect,0,0,&bounds);
        if(bounds) sizeEditor(bounds->right-bounds->left,bounds->bottom-bounds->top);
        if(!send(v::EditorOpen,0,0,window) || !window) {
            closeWindow();
            error="Plug-in did not open its editor";
            return false;
        }
        editor=true;
        bounds=nullptr;
        send(v::EditorRect,0,0,&bounds);
        if(bounds) sizeEditor(bounds->right-bounds->left,bounds->bottom-bounds->top);
        ShowWindow(window,SW_SHOW);
        return true;
    }
    ~Legacy() override {
        closeWindow();
        suspend();
        if(fx) send(v::Close);
        if(module) FreeLibrary(module);
    }
};
}
bool isLegacyPlugin(const std::string& path) {
    return path.size()>4 && !_stricmp(path.c_str()+path.size()-4,".dll");
}
bool probeLegacyPlugin(const std::string& path,PluginInfo& info,std::string& error) {
    Legacy plugin;
    return plugin.load(path,error,&info);
}
std::shared_ptr<Device> loadLegacyPlugin(const std::string& path,std::string& error,bool effectsOnly) {
    auto plugin=std::make_shared<Legacy>();
    PluginInfo info;
    if(!plugin->load(path,error,effectsOnly?&info:nullptr)) return {};
    if(effectsOnly && instrumentCategory(info.category)) {error=instrumentWarning;return {};}
    return plugin;
}
std::vector<std::string> legacyPrograms(Device& device) {
    auto* self=dynamic_cast<Legacy*>(&device);
    if(!self || self->uiThread!=GetCurrentThreadId()) return {};
    const int count=std::clamp(self->fx->programs,0,4096);
    std::vector<std::string> result;
    const auto current=self->send(v::GetProgram);
    for(int i=0;i<count;++i) {
        auto name=self->label(v::GetProgramNameIndexed,i);
        if(name.empty() && current==i) name=self->label(v::GetProgramName);
        if(name.empty() && count==1) break;
        if(name.empty()) name="Program "+std::to_string(i+1);
        result.push_back(std::move(name));
    }
    return result;
}
bool selectLegacyProgram(Device& device,int index,std::string& error) {
    auto* self=dynamic_cast<Legacy*>(&device);
    if(self && self->selectProgram(index)) return true;
    error="VST2 program unavailable";
    return false;
}
bool loadLegacyPreset(Device& device,std::string& bytes,std::string& error) {
    auto* self=dynamic_cast<Legacy*>(&device);
    error="Invalid VST2 preset";
    if(!self || self->uiThread!=GetCurrentThreadId() || bytes.size()<56 || !bytes.starts_with("CcnK")) return false;
    auto big=[&](size_t off) {
        uint32_t word=0;
        for(size_t i=0;i<4;++i) word=(word<<8)|uint8_t(bytes[off+i]);
        return word;
    };
    if(big(4) && big(4)!=bytes.size()-8) return false;
    if(big(16)!=uint32_t(self->fx->id)) {
        error="Preset belongs to another VST2 plug-in";
        return false;
    }
    if(bytes.compare(8,4,"FPCh")==0) {
        if(!(self->fx->flags&32) || bytes.size()<=60 || big(56)!=bytes.size()-60) return false;
        self->restoring=true;
        const auto result=self->send(v::SetChunk,1,intptr_t(bytes.size()-60),bytes.data()+60);
        self->restoring=false;
        if(result<0) {error="VST2 plug-in rejected this preset";return false;}
    } else if(bytes.compare(8,4,"FxCk")==0) {
        const auto count=big(24);
        if(!count || count!=self->params.size() || bytes.size()!=56+count*4) return false;
        std::vector<float> values;
        for(size_t i=0;i<count;++i) {
            auto value=std::bit_cast<float>(big(56+4*i));
            if(!std::isfinite(value) || value<0 || value>1) return false;
            values.push_back(value);
        }
        self->restoring=true;
        for(size_t i=0;i<count;++i) self->fx->set(self->fx,int(i),values[i]);
        self->restoring=false;
    } else return false;
    self->selectedProgram=-1;
    self->refreshControls();
    error.clear();
    return true;
}
bool openLegacyEditor(Device& device,std::string& error,void* owner) {
    auto* self=dynamic_cast<Legacy*>(&device);
    return self && self->open(static_cast<HWND>(owner),error);
}
void closeLegacyEditor(Device& device) {
    if(auto* self=dynamic_cast<Legacy*>(&device)) self->closeWindow();
}
bool legacyEditorOpen(const Device& device) {
    auto* self=dynamic_cast<const Legacy*>(&device);
    return self && self->editor;
}
bool pollLegacyEdit(Device& device,PluginEdit& edit) {
    auto* self=dynamic_cast<Legacy*>(&device);
    if(!self) return false;
    if(self->edits.empty()) {
        if(self->editor) self->send(v::EditorIdle);
        return false;
    }
    edit=std::move(self->edits.front());
    self->edits.pop_front();
    return true;
}
} // namespace ghovlz
