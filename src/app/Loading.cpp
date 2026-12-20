#include "app/Loading.h"
#include "model/LoadProgress.h"
#include "ui/Canvas.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>
#include <thread>
#include <condition_variable>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

namespace ghovlz {
namespace {
struct Info {
    std::string project,phase,item;
    size_t done=0,total=0;
};
constexpr int W=536,H=264;
static void render(Canvas& c,const Info& s,double time) {
    const Color paper{243,244,246},mid{171,178,187},amber{255,157,68};
    const bool project=!s.project.empty();
    c.clear({17,18,21});
    for(int y=0;y<H;++y){
        int a=int(13*std::exp(-y/95.));
        c.fillRect({0,float(y),W,1},{255,251,246,uint8_t(a)});
    }
    c.strokeRect({.5f,.5f,W-1,H-1},{69,70,74},1);
    c.fillRect({8,1,W-16,1},{255,255,255,32});
    auto text=[&](std::string value,float x,float y,int size,Color ink,bool strong=false,float room=470) {
        if(value.size()>256)value.resize(256);
        if(c.textWidth(value,size,strong)>room) {
            while(!value.empty() && c.textWidth(value+"...",size,strong)>room) {
                size_t n=value.size()-1;while(n && (value[n]&0xc0)==0x80)--n;value.resize(n);
            }
            value+="...";
        }
        c.drawText(value,x,y,float(size),ink,strong);
    };
    // Five bars form the same compact crest on both loading surfaces.
    const float heights[]={9,21,31,17,8};
    for(int i=0;i<5;++i)c.fillRoundRect({30.f+6*i,37-heights[i]/2,4,heights[i]},2,amber);
    text("GHOVLZ",70,20,26,paper,true);
    text("DAW",85+c.textWidth("GHOVLZ",26,true),28,15,mid,true);
    c.fillRoundRect({444,23,62,25},6,{43,44,48});
    c.glass({444,23,62,25},6,.55f);
    text("0.52",461,26,14,paper,true);
    for(int j=0;j<3;++j)c.fillRect({30,99.f+j,476,1},{173,180,188,uint8_t(j==1?26:6)});
    for(int i=0;i<159;++i) {
        const double x=i/158.,t=2*x-1;
        double env=.38*std::exp(-std::pow((t+.57)*6,2))+.99*std::exp(-std::pow((t+.12)*5,2))+
            .56*std::exp(-std::pow((t-.32)*6,2))+.18*std::exp(-std::pow((t-.69)*8,2));
        double carrier=std::abs(std::cos(t*35+std::sin(t*9)+.4*time)*.65+.35*std::cos(t*75-.35*time));
        const float h=float(1+env*(7+carrier*34));
        auto ink=amber;ink.a=uint8_t(80+170*std::min(1.,env+.32*carrier));
        c.fillRoundRect({30.f+i*3,100-h,1.65f,2*h},.8f,ink);
    }
    text(project?s.project:"Studio starting",30,144,23,paper,true);
    text(s.phase,30,181,15,mid,true,342);
    if(s.total) {
        auto n=std::to_string(s.done)+" / "+std::to_string(s.total);
        text(n,506-c.textWidth(n,15,true),181,15,amber,true);
    }
    c.fillRoundRect({30,209,476,4},2,{57,58,63});
    if(s.total) {
        const float length=float(476.*std::min(s.done,s.total)/s.total);
        if(length>0)c.fillRoundRect({30,209,length,4},2,amber);
    } else {
        c.fillRoundRect({30+393.f*float(.5-.5*std::cos(time*3.4)),209,83,4},2,amber);
    }
    text(s.item.empty()?(project?"Opening project":"Windows x64"):s.item,30,223,14,mid);
}

#ifdef _WIN32
struct LoadingState {
    std::mutex mutex;
    std::condition_variable cv;
    Info info;
    bool done=false;
    std::thread thread;
    void end(){
        LoadProgress::callback=nullptr;
        {std::lock_guard lock(mutex);done=true;}
        cv.notify_all();
        if(thread.joinable())thread.join();
    }
    ~LoadingState(){end();}
};
LoadingState state;
void report(const char* phase,const std::string& item,size_t done,size_t total) {
    std::lock_guard lock(state.mutex);
    state.info.phase=phase;state.info.item=item;state.info.done=done;state.info.total=total;
}
void windowLoop(HWND parent) {
    using namespace std::chrono;
    auto start=steady_clock::now();
    {
        std::unique_lock lock(state.mutex);
        if(state.cv.wait_for(lock,milliseconds(parent?135:75),[]{return state.done;}))return;
    }
    auto c=makeSoftwareCanvas(W,H);
    RECT area{};
    if(!parent || !GetWindowRect(parent,&area))SystemParametersInfoW(SPI_GETWORKAREA,0,&area,0);
    auto user=GetModuleHandleW(L"user32.dll");
    auto perWindow=reinterpret_cast<UINT (WINAPI*)(HWND)>(GetProcAddress(user,"GetDpiForWindow"));
    auto system=reinterpret_cast<UINT (WINAPI*)()>(GetProcAddress(user,"GetDpiForSystem"));
    const auto dpi=parent && perWindow?perWindow(parent):system?system():96u;
    const int w=MulDiv(W,dpi,96),h=MulDiv(H,dpi,96);
    int x=(area.left+area.right-w)/2,y=(area.top+area.bottom-h)/2;
    // No owner or synchronous calls into the main thread. A plug-in can
    // create a modal window there while this worker continues to paint.
    HWND win=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TRANSPARENT,L"STATIC",L"",WS_POPUP,
        x,y,w,h,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!win)return;
    struct Guard {HWND w;~Guard(){DestroyWindow(w);}} guard{win};
    HRGN region=CreateRoundRectRgn(0,0,w+1,h+1,20,20);
    if(region && !SetWindowRgn(win,region,FALSE))DeleteObject(region);
    std::vector<unsigned char> bgra(W*H*4);
    BITMAPINFO bi{};
    bi.bmiHeader={sizeof(BITMAPINFOHEADER),W,-H,1,32,BI_RGB};
    bool shown=false;
    while(true) {
        Info snap;
        {std::lock_guard lock(state.mutex);if(state.done)break;snap=state.info;}
        MSG msg{};while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE))DispatchMessageW(&msg);
        if(!parent || (GetForegroundWindow()==parent && !IsIconic(parent))) {
            render(*c,snap,duration<double>(steady_clock::now()-start).count());
            const auto* src=softwarePixels(*c);
            for(int j=0;j<W*H*4;j+=4) {
                bgra[j]=src[j+2];bgra[j+1]=src[j+1];bgra[j+2]=src[j];
            }
            {std::lock_guard lock(state.mutex);if(state.done)break;}
            if(!shown) {ShowWindow(win,SW_SHOWNOACTIVATE);UpdateWindow(win);shown=true;}
            auto dc=GetDC(win);
            SetStretchBltMode(dc,HALFTONE);
            StretchDIBits(dc,0,0,w,h,0,0,W,H,bgra.data(),&bi,DIB_RGB_COLORS,SRCCOPY);
            ReleaseDC(win,dc);
        } else if(shown) {ShowWindow(win,SW_HIDE);shown=false;}
        std::unique_lock lock(state.mutex);
        if(state.cv.wait_for(lock,milliseconds(42),[]{return state.done;}))break;
    }
}
#endif
}
void endLoading(){
#ifdef _WIN32
    state.end();
#endif
}
void beginLoading(void* window,const std::string& name) {
#ifdef _WIN32
    endLoading();
    // The splash worker can create the first HWND before SDL initializes.
    // Use SDL's default awareness from the outset, respecting any override.
    if(!window && !GetEnvironmentVariableW(L"SDL_WINDOWS_DPI_AWARENESS",nullptr,0)) {
        auto setDpi=reinterpret_cast<BOOL (WINAPI*)(HANDLE)>(
            GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetProcessDpiAwarenessContext"));
        if(setDpi)setDpi(reinterpret_cast<HANDLE>(-4)); // per-monitor V2
    }
    state.info={name,name.empty()?"Preparing audio engine":"Reading project",{},0,0};
    state.done=false;
    LoadProgress::callback=report;
    try {state.thread=std::thread([window]{try{windowLoop(static_cast<HWND>(window));}catch(...){}});}
    catch(...){LoadProgress::callback=nullptr;}
#endif
}
bool captureLoading(const std::string& path,bool project) {
    auto c=makeSoftwareCanvas(W,H);
    render(*c,project?Info{"Night Signal","Loading audio","Guitar L - Take 03.wav",11,18}:
                      Info{"","Preparing audio engine","",0,0},.74);
    return c->savePng(path);
}
}
