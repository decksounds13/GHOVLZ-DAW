#pragma once
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace ghovlz {

// GHOVLZ accepts channel messages, not SysEx. Don't submit any long-message
// headers to WinMM. Unplugged interfaces can reject unprepare requests, even
// while the application is shutting down. There are no such buffers to free.
struct WinMidiApi {
    decltype(&midiInGetNumDevs) count=midiInGetNumDevs;
    decltype(&midiInGetDevCapsW) caps=midiInGetDevCapsW;
    decltype(&midiInOpen) open=midiInOpen;
    decltype(&midiInStart) start=midiInStart;
    decltype(&midiInGetID) id=midiInGetID;
    decltype(&midiInStop) stop=midiInStop;
    decltype(&midiInReset) reset=midiInReset;
    decltype(&midiInClose) close=midiInClose;
};

class WinMidiInput {
public:
    using Receive=void (*)(void*,uint8_t,uint8_t,uint8_t) noexcept;
    enum class Change { None, Lost, Restored };
    explicit WinMidiInput(WinMidiApi api={}):api_(api){}
    ~WinMidiInput(){close();}
    WinMidiInput(const WinMidiInput&)=delete;
    WinMidiInput& operator=(const WinMidiInput&)=delete;

    std::vector<std::string> ports() const {
        std::vector<std::string> result;
        const UINT n=api_.count();
        for(UINT i=0;i<n;++i) {
            MIDIINCAPSW caps{};
            if(!get(i,caps))return {}; // list changed mid-enumeration
            result.push_back(label(caps,i));
        }
        return result;
    }
    bool open(unsigned index,Receive receive,void* target) {
        close();
        if(!receive || index>=api_.count() || !get(index,selected_))return false;
        receive_=receive;
        target_=target;
        return connect(index);
    }
    void close() noexcept {
        waiting_=false;
        disconnect();
    }
    bool connected() const {return handle_!=nullptr;}
    bool removalPending() const {return removed_.load();}
    int index() const {return connected()?int(index_):-1;}
    std::string name() const {return connected()?label(selected_,index_):"MIDI disconnected";}
    Change refresh() {
        if(connected()){
            UINT current=0;
            MIDIINCAPSW info{};
            if(!removed_.load() && api_.id(handle_,&current)==MMSYSERR_NOERROR &&
               current<api_.count() && get(current,info) && same(info)) {
                index_=current;
                return Change::None;
            }
            disconnect();
            waiting_=true;
            return Change::Lost;
        }
        if(waiting_){
            // Never follow a recycled device index to a different instrument.
            const auto n=api_.count();
            UINT match=n;
            for(UINT i=0;i<n;++i){
                MIDIINCAPSW info{};
                if(!get(i,info))return Change::None;
                if(!same(info))continue;
                if(match!=n)return Change::None; // ambiguous identical ports
                match=i;
            }
            if(match<n && connect(match)){
                waiting_=false;
                return Change::Restored;
            }
        }
        return Change::None;
    }

private:
    WinMidiApi api_;
    MIDIINCAPSW selected_{};
    UINT index_=0;
    HMIDIIN handle_=nullptr;
    Receive receive_=nullptr;
    void* target_=nullptr;
    bool waiting_=false;
    std::atomic<bool> removed_{false};
    DWORD_PTR token_=0;

    // One selected input in the DAW. Driver callbacks get a generation number,
    // never a pointer to a port object. A callback can arrive after close or
    // after WinMM reuses a handle. Enter the read side before looking up owner.
    inline static std::atomic<WinMidiInput*> active_{nullptr};
    inline static std::atomic<unsigned> readers_{0};
    inline static std::atomic<DWORD_PTR> serial_{0};
    static void CALLBACK callback(HMIDIIN port,UINT event,DWORD_PTR token,DWORD_PTR data,DWORD_PTR) noexcept {
        if(event!=MIM_DATA && event!=MIM_MOREDATA && event!=MIM_CLOSE)return;
        readers_.fetch_add(1);
        auto* self=active_.load();
        if(self && self->token_==token && self->handle_==port){
            if(event==MIM_CLOSE)self->removed_=true;
            else if(!self->removed_.load()){
                const uint8_t status=uint8_t(data),a=uint8_t(data>>8),b=uint8_t(data>>16);
                const int kind=status&0xf0;
                if(kind==0xd0 && a<128)self->receive_(self->target_,status,a,0);
                else if(status>=0x80 && status<0xf0 && kind!=0xc0 && kind!=0xd0 && a<128 && b<128)
                    self->receive_(self->target_,status,a,b);
            }
        }
        readers_.fetch_sub(1);
    }
    bool get(UINT_PTR index,MIDIINCAPSW& info) const {
        if(api_.caps(index,&info,sizeof(info))!=MMSYSERR_NOERROR)return false;
        info.szPname[MAXPNAMELEN-1]=0;
        return info.szPname[0]!=0;
    }
    bool same(const MIDIINCAPSW& info) const {
        return info.wMid==selected_.wMid && info.wPid==selected_.wPid &&
               std::wstring_view(info.szPname)==selected_.szPname;
    }
    static std::string label(const MIDIINCAPSW& info,UINT index) {
        char utf8[MAXPNAMELEN*4]{};
        WideCharToMultiByte(CP_UTF8,0,info.szPname,-1,utf8,sizeof(utf8),nullptr,nullptr);
        return std::string(utf8)+" "+std::to_string(index);
    }
    bool connect(UINT index){
        if(active_.load())return false;
        HMIDIIN newPort=nullptr;
        token_=++serial_;
        removed_=false;
        if(api_.open(&newPort,index,reinterpret_cast<DWORD_PTR>(callback),token_,CALLBACK_FUNCTION)!=MMSYSERR_NOERROR)
            return false;
        handle_=newPort;
        index_=index;
        MIDIINCAPSW actual{};
        WinMidiInput* empty=nullptr;
        if(!get(reinterpret_cast<UINT_PTR>(handle_),actual) || !same(actual) ||
           !active_.compare_exchange_strong(empty,this) || api_.start(handle_)!=MMSYSERR_NOERROR || removed_) {
            disconnect();
            return false;
        }
        return true;
    }
    void disconnect() noexcept {
        if(!handle_)return;
        auto* self=this;
        if(active_.compare_exchange_strong(self,nullptr)){
            // Only the control thread waits. The callback never waits, allocates,
            // or invokes the multimedia API. Detach before any driver call.
            while(readers_.load()!=0)std::this_thread::yield();
        }
        auto port=std::exchange(handle_,nullptr);
        api_.stop(port);
        api_.reset(port);
        api_.close(port);
        removed_=false;
    }
};
}
#endif
