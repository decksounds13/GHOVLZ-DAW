// The main window owns the modal surface, even for actions from a dock or
// floating editor. No second swapchain, Windows dialog theme or DPI context.
struct PromptHost {
    Display& display;
    Frame& frame;
    bool opening=true;
    static constexpr const char* property="ghovlz.studio.prompt";
    PromptHost(Display& d,Frame& f):display(d),frame(f){
        SDL_SetPointerProperty(SDL_GetWindowProperties(d.window),property,this);
    }
    ~PromptHost(){SDL_ClearProperty(SDL_GetWindowProperties(display.window),property);}
    bool fit(){
        display.meters=frame.studio->scope.visible;
        return display.resize(frame.studio->uiScale);
    }
    // The restored-size backing buffer is intentionally blank while the OS
    // changes the client rect. Present the workspace only at the settled size.
    bool curtain(StudioPrompt* prompt=nullptr){
        auto& c=*display.canvas;
        c.theme=frame.studio->theme;
        c.begin();
        if(prompt)prompt->paint(c,true);
        else c.clear({15,17,22});
        c.end();
        return display.present();
    }
    bool draw(StudioPrompt& prompt){
        if(opening)return curtain(&prompt);
        Frame layer=frame;
        layer.prompt=&prompt;
        return display.draw(layer);
    }
    bool show(StudioPrompt& p){
        auto* window=display.window;
        auto id=SDL_GetWindowID(window);
        if(!fit() || !draw(p))return false;
        const Uint64 shown=SDL_GetTicksNS();
        Cursor hand(SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER),SDL_DestroyCursor);
        SDL_SetCursor(SDL_GetDefaultCursor());
        // Preserve lifecycle events for detached DAW windows without leaking
        // prompt keystrokes, drops or clicks into the underlying project.
        struct Exit {
            SDL_Window* window;
            std::vector<SDL_Event> later;
            ~Exit(){
                SDL_SetCursor(SDL_GetDefaultCursor());
                for(auto& e:later)SDL_PushEvent(&e);
            }
        } exit{window,{}};
        bool redraw=false;
        for(;;){
            SDL_Event ev{};
            if(redraw) {
                p.offset=std::clamp(p.offset,0,p.scrollMax);
                if(!draw(p))return false;
                SDL_SetCursor(hand && p.hit(p.mx,p.my)>=0?hand.get():SDL_GetDefaultCursor());
                redraw=false;
            }
            if(!SDL_WaitEventTimeout(&ev,80))continue;
            if(ev.type==SDL_EVENT_QUIT)return false;
            if(ev.type==SDL_EVENT_RENDER_DEVICE_RESET || ev.type==SDL_EVENT_RENDER_TARGETS_RESET){
                display.texture.reset();if(!fit())return false;redraw=true;continue;
            }
            const bool lifecycle=ev.type>=SDL_EVENT_WINDOW_FIRST && ev.type<=SDL_EVENT_WINDOW_LAST;
            if(lifecycle && ev.window.windowID!=id) {
                if(ev.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || ev.type==SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED ||
                   ev.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED || ev.type==SDL_EVENT_WINDOW_FOCUS_LOST)
                    exit.later.push_back(ev);
                continue;
            }
            if(lifecycle){
                if(ev.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED)return false;
                if(ev.type==SDL_EVENT_WINDOW_FOCUS_LOST){
                    p.focus=0;p.pressed=-1;p.mx=p.my=-1;exit.later.push_back(ev);redraw=true;
                }
                if(ev.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || ev.type==SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED ||
                   ev.type==SDL_EVENT_WINDOW_RESTORED || ev.type==SDL_EVENT_WINDOW_MAXIMIZED ||
                   ev.type==SDL_EVENT_WINDOW_EXPOSED){
                    p.pressed=-1;
                    if(!fit())return false;
                    redraw=true;
                }
                continue;
            }
            if(auto* from=SDL_GetWindowFromEvent(&ev);from && from!=window)continue;
            // Never treat the click or key that opened a prompt as consent.
            if(ev.common.timestamp && ev.common.timestamp<shown)continue;
            if(ev.type==SDL_EVENT_KEY_DOWN){
                const auto key=ev.key.key;
                if(key==SDLK_ESCAPE)return false;
                if(key==SDLK_UP || key==SDLK_DOWN || key==SDLK_PAGEUP || key==SDLK_PAGEDOWN ||
                   key==SDLK_HOME || key==SDLK_END) {
                    p.offset=key==SDLK_HOME?0:key==SDLK_END?p.scrollMax:
                        p.offset+(key==SDLK_UP?-1:key==SDLK_DOWN?1:key==SDLK_PAGEUP?-6:6);
                    redraw=true;continue;
                }
                if(ev.key.repeat || (ev.key.mod&(SDL_KMOD_CTRL|SDL_KMOD_GUI|SDL_KMOD_ALT)))continue;
                if(key==SDLK_TAB || key==SDLK_LEFT || key==SDLK_RIGHT) {
                    if(!p.notice())p.focus=key==SDLK_TAB?1-p.focus:key==SDLK_RIGHT;
                    redraw=true;
                }
                if(key==SDLK_RETURN || key==SDLK_KP_ENTER || key==SDLK_SPACE)return p.notice() || p.focus==1;
            }else if(ev.type==SDL_EVENT_MOUSE_WHEEL){
                p.offset+=ev.wheel.y>0?-3:ev.wheel.y<0?3:0;redraw=true;
            }else if(ev.type==SDL_EVENT_MOUSE_MOTION || ev.type==SDL_EVENT_MOUSE_BUTTON_DOWN || ev.type==SDL_EVENT_MOUSE_BUTTON_UP) {
                const bool motion=ev.type==SDL_EVENT_MOUSE_MOTION;
                auto point=motion?display.point(ev.motion.x,ev.motion.y):display.point(ev.button.x,ev.button.y);
                int was=p.hit(p.mx,p.my);
                p.mx=point.x;p.my=point.y;
                const int target=p.hit(p.mx,p.my);
                if(motion){redraw=was!=target;continue;}
                if(ev.button.button!=SDL_BUTTON_LEFT)continue;
                if(ev.type==SDL_EVENT_MOUSE_BUTTON_DOWN)p.pressed=target;
                else {
                    int previous=std::exchange(p.pressed,-1);
                    if(previous>=0 && previous==target)return target==1;
                }
                redraw=true;
            }
        }
    }
};
bool ask(SDL_Window* window,StudioPrompt prompt){
    for(auto* w=window;w;w=SDL_GetWindowParent(w)){
        auto* host=static_cast<PromptHost*>(SDL_GetPointerProperty(SDL_GetWindowProperties(w),PromptHost::property,nullptr));
        if(host) {
            const bool accepted=host->show(prompt);
            // Remove the modal before the loader starts. A slow plug-in may
            // take several seconds to initialize before the next UI frame.
            if(host->opening)host->curtain();
            else host->display.draw(host->frame);
            return accepted;
        }
    }
    return false;
}
std::string projectLeaf(const std::string& path) {
    auto p=fs::u8path(path);
    if(p.filename()=="project.json" || p.filename().empty())p=p.parent_path();
    auto u=p.filename().u8string();
    return {u.begin(),u.end()};
}
StudioPrompt projectTrust(const std::string& folder,bool recovery=false) {
    return {PromptKind::Trust,recovery?"Open recovered project?":"Open project with plug-ins?",
        "This project uses third-party plug-ins. Opening it runs their code. Continue only if you trust the project and its plug-ins.",
        recovery?"Open snapshot":"Open project",projectLeaf(folder)};
}
bool replaceFile(SDL_Window* owner,const std::string& question,const std::string& path) {
    return ask(owner,{PromptKind::Discard,question,"The existing file will be overwritten.\n"+path,"Replace",{}});
}
