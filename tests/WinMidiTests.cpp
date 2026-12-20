#include <catch2/catch_test_macros.hpp>
#include "midi/WinMidiInput.h"
#include <chrono>
#include <future>

namespace {
using namespace ghovlz;
using Callback=void (CALLBACK*)(HMIDIIN,UINT,DWORD_PTR,DWORD_PTR,DWORD_PTR);
struct Driver {
    struct Ticket {
        Callback proc;
        DWORD_PTR token;
        void send(UINT kind,DWORD_PTR data=0) const {
            proc(reinterpret_cast<HMIDIIN>(17),kind,token,data,0);
        }
    };
    inline static Ticket ticket;
    inline static bool unplugged,failStart,failCaps;
    inline static int opens,stops,resets,closes;
    inline static std::vector<std::wstring> names;
    inline static UINT index;
    static UINT WINAPI count(){return UINT(names.size());}
    static MMRESULT WINAPI caps(UINT_PTR n,LPMIDIINCAPSW info,UINT){
        if(n==17)n=index;
        if(n>=names.size()||failCaps)return MMSYSERR_BADDEVICEID;
        *info={};
        lstrcpynW(info->szPname,names[n].c_str(),MAXPNAMELEN);
        return MMSYSERR_NOERROR;
    }
    static MMRESULT WINAPI open(LPHMIDIIN h,UINT n,DWORD_PTR proc,DWORD_PTR token,DWORD){
        if(n>=names.size())return MMSYSERR_BADDEVICEID;
        index=n;ticket={reinterpret_cast<Callback>(proc),token};++opens;
        *h=reinterpret_cast<HMIDIIN>(17);
        ticket.send(MIM_OPEN);
        return MMSYSERR_NOERROR;
    }
    static MMRESULT WINAPI start(HMIDIIN){return failStart?MMSYSERR_ERROR:MMSYSERR_NOERROR;}
    static MMRESULT WINAPI id(HMIDIIN,UINT* result){*result=index;return unplugged?MMSYSERR_INVALHANDLE:MMSYSERR_NOERROR;}
    static MMRESULT WINAPI stop(HMIDIIN){++stops;ticket.send(MIM_DATA,0x7f4090);return unplugged?MMSYSERR_INVALHANDLE:MMSYSERR_NOERROR;}
    static MMRESULT WINAPI reset(HMIDIIN){++resets;ticket.send(MIM_CLOSE);return unplugged?MMSYSERR_INVALHANDLE:MMSYSERR_NOERROR;}
    static MMRESULT WINAPI close(HMIDIIN){++closes;ticket.send(MIM_DATA,0x7f4090);return unplugged?MMSYSERR_INVALHANDLE:MMSYSERR_NOERROR;}
    static WinMidiApi api(){
        names={L"M Series"};unplugged=failStart=failCaps=false;
        opens=closes=resets=stops=0;
        return {count,caps,open,start,id,stop,reset,close};
    }
};
struct Receiver {
    std::atomic<int> count{0};
    std::atomic<bool> pause{false},entered{false};
    unsigned last=0;
    static void receive(void* target,uint8_t status,uint8_t a,uint8_t b) noexcept {
        auto& s=*static_cast<Receiver*>(target);
        s.entered=true;
        while(s.pause.load())std::this_thread::yield();
        s.last=status+(a<<8)+(b<<16);
        ++s.count;
    }
};
using Change=WinMidiInput::Change;
}

TEST_CASE("Unplugged Windows MIDI stops once, rejects stale callbacks and reconnects by identity","[usb52]"){
    Receiver r;
    WinMidiInput port(Driver::api());
    REQUIRE(port.open(0,Receiver::receive,&r));
    auto first=Driver::ticket;
    for(auto data:{0x7f4090u,0x004080u,0x5f1fb7u,0x4020e2u,0x4110a1u,0x0070d0u}){
        first.send(MIM_DATA,data);CHECK(r.last==data);
    }
    first.send(MIM_LONGDATA,1);first.send(MIM_DATA,0x7ff890);
    first.send(MIM_DATA,0xf8);first.send(MIM_DATA,0xc1);
    REQUIRE(r.count.load()==6);
    Driver::unplugged=true;Driver::names={L"Different controller"};
    first.send(MIM_CLOSE);first.send(MIM_DATA,0x7f4090);
    CHECK(port.removalPending());CHECK(port.refresh()==Change::Lost);
    CHECK(port.index()==-1);CHECK(Driver::closes==1);
    Driver::unplugged=false;
    CHECK(port.refresh()==Change::None);CHECK_FALSE(port.connected());
    Driver::names={L"Other",L"M Series",L"M Series"};
    CHECK(port.refresh()==Change::None);
    Driver::names.pop_back();
    CHECK(port.refresh()==Change::Restored);CHECK(port.index()==1);
    CHECK(port.name()=="M Series 1");
    first.send(MIM_DATA,0x7f4090);first.send(MIM_CLOSE);
    CHECK_FALSE(port.removalPending());CHECK(r.count.load()==6);
    Driver::ticket.send(MIM_DATA,0x4001b0);CHECK(r.count.load()==7);
    port.close();port.close();CHECK(Driver::stops==2);CHECK(Driver::resets==2);CHECK(Driver::closes==2);
    Driver::failStart=true;CHECK_FALSE(port.open(1,Receiver::receive,&r));CHECK(Driver::closes==3);
    Driver::failCaps=true;CHECK(port.ports().empty());CHECK_FALSE(port.open(1,Receiver::receive,&r));
}
TEST_CASE("Windows MIDI drains a pending callback while closing, even when WinMM rejects reset","[usb52]"){
    using namespace std::chrono_literals;
    Receiver r;
    WinMidiInput port(Driver::api());
    for(int i=0;i<64;++i){
        Driver::unplugged=false;r.entered=false;r.pause=true;
        REQUIRE(port.open(0,Receiver::receive,&r));
        auto old=Driver::ticket;
        std::thread callback([old]{old.send(MIM_DATA,0x7f4090);});
        auto until=std::chrono::steady_clock::now()+2s;
        while(!r.entered.load() && std::chrono::steady_clock::now()<until)std::this_thread::yield();
        Driver::unplugged=true;
        auto closing=std::async(std::launch::async,[&]{port.close();});
        const bool waited=closing.wait_for(2ms)==std::future_status::timeout;
        r.pause=false;callback.join();closing.get();
        CHECK(waited);
        old.send(MIM_DATA,0x7f4090);
        port.close();
        CHECK(r.count.load()==i+1);CHECK(Driver::closes==i+1);
    }
}
TEST_CASE("Windows MIDI removal without close notification and stale driver handles","[usb52]"){
    Receiver r;
    auto api=Driver::api();
    for(int i=0;i<1000;++i){
        WinMidiInput port(api);
        Driver::unplugged=false;
        REQUIRE(port.open(0,Receiver::receive,&r));
        Driver::ticket.send(MIM_DATA,0x7f4090);
        Driver::unplugged=true;
        if(i%2==0)CHECK(port.refresh()==Change::Lost);
    }
    Driver::ticket.send(MIM_DATA,0x7f4090);
    CHECK(Driver::opens==1000);CHECK(Driver::closes==1000);CHECK(r.count.load()==1000);
}
