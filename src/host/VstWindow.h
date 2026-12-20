#pragma once

#include "host/VstController.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstplugview.h"
#include "pluginterfaces/base/keycodes.h"
#include <windows.h>

namespace ghovlz {

// The application's SDL pump dispatches regular Win32 messages too. Keep
// this window on the same UI thread as the edit controller and its owner.
class VstWindow final : public Steinberg::IPlugFrame {
    using Rect=Steinberg::ViewRect;
    using View=Steinberg::IPlugView;
    using Result=Steinberg::tresult;
    std::atomic<Steinberg::uint32> refs{1};
    Steinberg::IPtr<View> view;
    Steinberg::IPtr<VstController> handler;
    HWND window=nullptr;
    bool attached=false, resizing=false, sizedByEditor=false;
    DWORD style=WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN|WS_CLIPSIBLINGS;
    static constexpr UINT listenCommand=0x6170;
    static constexpr auto className=L"GHOVLZ.VST3.Editor";

    static bool valid(const Rect& r) {
        const auto w=int64_t(r.right)-r.left, h=int64_t(r.bottom)-r.top;
        return w>0 && h>0 && w<=16384 && h<=16384;
    }
    RECT outer(const Rect& size) const {
        RECT r{0,0,size.getWidth(),size.getHeight()};
        AdjustWindowRectEx(&r,style,FALSE,0);
        return r;
    }
    void detach() {
        if (!view) return;
        handler->setAttached(false);
        auto saved=std::move(view);
        if (attached) saved->removed();
        attached=false;
        saved->setFrame(nullptr);
        saved.reset();
        handler->finish();
    }
    static LRESULT CALLBACK dispatch(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
        auto* self=reinterpret_cast<VstWindow*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        if (msg==WM_NCCREATE) {
            self=static_cast<VstWindow*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
            self->window=hwnd;
        }
        if (self) {
            if (msg==WM_DESTROY) {
                self->window=nullptr;
                self->detach();
                SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);
            } else if (self->attached && self->view && self->handle(msg,w,l)) return 0;
        }
        return DefWindowProcW(hwnd,msg,w,l);
    }
    bool handle(UINT msg,WPARAM w,LPARAM l) {
        switch (msg) {
            case WM_INITMENUPOPUP:
                if(HIWORD(l))CheckMenuItem(reinterpret_cast<HMENU>(w),listenCommand,
                    MF_BYCOMMAND|(handler->listening()?MF_CHECKED:MF_UNCHECKED));
                break;
            case WM_SYSCOMMAND:
                if((w&0xfff0)==listenCommand){handler->toggleListen();return true;}
                break;
            case WM_PARENTNOTIFY:
                if(LOWORD(w)!=WM_LBUTTONDOWN)break;
                [[fallthrough]];
            case WM_LBUTTONDOWN: {
                // WM_PARENTNOTIFY supplies the click in this parent's client
                // coordinates, including nested views. Never swallow the click.
                if(!handler->listening())break;
                POINT pt{short(LOWORD(l)),short(HIWORD(l))};
                RECT bounds{};
                if(!GetClientRect(window,&bounds) || !PtInRect(&bounds,pt))break;
                Steinberg::FUnknownPtr<Steinberg::Vst::IParameterFinder> finder(view);
                Steinberg::Vst::ParamID id{};
                if(finder && finder->findParameter(pt.x,pt.y,id)==Steinberg::kResultTrue)
                    handler->touch(id);
                break;
            }
            case WM_SIZING: {
                auto& bounds=*reinterpret_cast<RECT*>(l);
                const auto frame=outer(Rect{});
                Rect target{0,0,int(bounds.right-bounds.left-frame.right+frame.left),
                                int(bounds.bottom-bounds.top-frame.bottom+frame.top)};
                if (view->checkSizeConstraint(&target)!=Steinberg::kResultTrue || !valid(target)) break;
                const auto r=outer(target);
                if (w==WMSZ_LEFT || w==WMSZ_TOPLEFT || w==WMSZ_BOTTOMLEFT)
                    bounds.left=bounds.right-r.right+r.left;
                else bounds.right=bounds.left+r.right-r.left;
                if (w==WMSZ_TOP || w==WMSZ_TOPRIGHT || w==WMSZ_TOPLEFT)
                    bounds.top=bounds.bottom-r.bottom+r.top;
                else bounds.bottom=bounds.top+r.bottom-r.top;
                return true;
            }
            case WM_SIZE:
                if (!resizing && w!=SIZE_MINIMIZED) {
                    Rect next{0,0,LOWORD(l),HIWORD(l)};
                    if (valid(next)) {
                        resizing=true;
                        view->onSize(&next);
                        resizing=false;
                    }
                }
                return true;
            case WM_SETFOCUS: case WM_KILLFOCUS:
                view->onFocus(msg==WM_SETFOCUS);
                break;
            case WM_MOUSEWHEEL:
                return view->onWheel(float(GET_WHEEL_DELTA_WPARAM(w))/WHEEL_DELTA)==Steinberg::kResultTrue;
            case WM_KEYDOWN: case WM_KEYUP: {
                using namespace Steinberg;
                int16 mods=0;
                if (GetKeyState(VK_SHIFT)<0) mods|=kShiftKey;
                if (GetKeyState(VK_CONTROL)<0) mods|=kCommandKey;
                if (GetKeyState(VK_MENU)<0) mods|=kAlternateKey;
                int16 code=0;
                switch (w) {
                    case VK_ESCAPE: code=KEY_ESCAPE; break;
                    case VK_SPACE: code=KEY_SPACE; break;
                    case VK_RETURN: code=KEY_RETURN; break;
                    case VK_BACK: code=KEY_BACK; break;
                    case VK_TAB: code=KEY_TAB; break;
                    case VK_DELETE: code=KEY_DELETE; break;
                    case VK_LEFT: code=KEY_LEFT; break;
                    case VK_RIGHT: code=KEY_RIGHT; break;
                    case VK_UP: code=KEY_UP; break;
                    case VK_DOWN: code=KEY_DOWN; break;
                }
                char16 ch=0;
                if (w>='A' && w<='Z') ch=char16(w+((mods&kShiftKey)?0:32));
                if (w>='0' && w<='9') ch=char16(w);
                return (msg==WM_KEYDOWN ? view->onKeyDown(ch,code,mods)
                                        : view->onKeyUp(ch,code,mods))==kResultTrue;
            }
        }
        return false;
    }
public:
    explicit VstWindow(VstController* h):handler(h) {}
    Result PLUGIN_API queryInterface(const Steinberg::TUID iid,void** obj) override {
        if (!obj) return Steinberg::kInvalidArgument;
        if (Steinberg::FUnknownPrivate::iidEqual(iid,Steinberg::IPlugFrame_iid) ||
            Steinberg::FUnknownPrivate::iidEqual(iid,Steinberg::FUnknown_iid)) {
            *obj=static_cast<Steinberg::IPlugFrame*>(this);
            addRef();
            return Steinberg::kResultOk;
        }
        *obj=nullptr;
        return Steinberg::kNoInterface;
    }
    Steinberg::uint32 PLUGIN_API addRef() override { return ++refs; }
    Steinberg::uint32 PLUGIN_API release() override {
        const auto n=--refs;
        if (!n) delete this;
        return n;
    }
    Result PLUGIN_API resizeView(View* requester,Rect* desired) override {
        if (requester!=view.get() || !window || !desired || !valid(*desired))
            return Steinberg::kInvalidArgument;
        if (resizing) return Steinberg::kResultFalse;
        const auto r=outer(*desired);
        resizing=true;
        const bool ok=SetWindowPos(window,nullptr,0,0,r.right-r.left,r.bottom-r.top,
                                   SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOZORDER);
        if (ok && view) {
            sizedByEditor=true;
            view->onSize(desired);
        }
        resizing=false;
        return ok?Steinberg::kResultOk:Steinberg::kResultFalse;
    }
    bool isOpen() const { return window && attached; }
    void activate() {
        if (!window) return;
        if (auto owner=GetWindow(window,GW_OWNER); owner && !IsWindowVisible(owner)) return;
        ShowWindow(window,SW_RESTORE);
        SetForegroundWindow(window);
    }
    void close() {
        if (window) DestroyWindow(window);
        detach();
    }
    bool open(Steinberg::IPtr<View> candidate,HWND owner,const std::string& name,std::string& error) {
        if (candidate->isPlatformTypeSupported(Steinberg::kPlatformTypeHWND)!=Steinberg::kResultTrue) {
            error="This plug-in does not provide a Windows editor";
            return false;
        }
        // Some views, including Kontakt, need their parent HWND before they
        // know their dimensions. Keep the provisional frame hidden until then.
        Rect size{};
        const bool deferred=candidate->getSize(&size)!=Steinberg::kResultOk || !valid(size);
        if (deferred) size={0,0,960,640};
        sizedByEditor=false;
        if (candidate->canResize()==Steinberg::kResultTrue) style|=WS_THICKFRAME;
        WNDCLASSW wc{};
        wc.lpfnWndProc=dispatch;
        wc.hInstance=GetModuleHandleW(nullptr);
        wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
        wc.lpszClassName=className;
        if (!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) {
            error="Could not register the VST3 editor window";
            return false;
        }
        wchar_t caption[256]{};
        if (!MultiByteToWideChar(CP_UTF8,0,name.c_str(),-1,caption,256)) caption[0]=0;
        const auto r=outer(size);
        if (!CreateWindowExW(0,className,caption[0]?caption:L"VST3",style,CW_USEDEFAULT,CW_USEDEFAULT,
                              r.right-r.left,r.bottom-r.top,owner,nullptr,wc.hInstance,this)) {
            error="Could not open the VST3 editor window";
            return false;
        }
        view=std::move(candidate);
        view->setFrame(this);
        if (view->attached(window,Steinberg::kPlatformTypeHWND)!=Steinberg::kResultOk || !window) {
            error="The plug-in could not attach its editor";
            close();
            return false;
        }
        attached=true;
        if (deferred && !sizedByEditor) {
            Rect preferred{};
            if (view->getSize(&preferred)!=Steinberg::kResultOk || !valid(preferred)) {
                preferred=size;
                if (view->checkSizeConstraint(&preferred)!=Steinberg::kResultTrue || !valid(preferred))
                    preferred=size;
            }
            // A resizeView callback during attachment or a size query takes
            // priority. A later asynchronous resize is also always accepted.
            if (!sizedByEditor && view && window) resizeView(view.get(),&preferred);
        }
        if (!isOpen()) {
            error="The plug-in closed its editor during initialization";
            return false;
        }
        if(auto menu=GetSystemMenu(window,FALSE)){
            AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            AppendMenuW(menu,MF_STRING,listenCommand,L"Automation &Listen");
        }
        handler->setAttached(true);
        activate();
        return true;
    }
};

} // namespace ghovlz
