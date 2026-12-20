// All views share Studio::scope.analysis, drained once by the main surface.
// Independent swap chains avoid waiting for each child at vertical blank.
struct MeterWindows {
    using M=ScopeStrip;
    struct Surface {
        Window window{nullptr,SDL_DestroyWindow};
        std::unique_ptr<Display> view;
        bool full=false,resized=true;
        float mx=-1,my=-1,px=0,py=0;
        bool orbit=false,pan=false;
        int lastW=0,lastH=0,split=-1;
        void close() {
            view.reset();window.reset();
            full=false;resized=true;mx=my=-1;split=-1;orbit=false;
        }
    };
    std::array<Surface,M::Tiled+1> panels;

    bool dispatch(SDL_Window* source,const SDL_Event& ev,Studio& s) {
        if(!source) return false;
        for(int id=0;id<=M::Tiled;++id) {
            auto& panel=panels[id];
            if(source!=panel.window.get()) continue;
            auto& host=s.scope.hosts[id];
            auto expand=[&] {if(host.full) host.restore();else host.expand();};
            if(ev.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) host={};
            if(ev.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || ev.type==SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED ||
               ev.type==SDL_EVENT_WINDOW_ENTER_FULLSCREEN || ev.type==SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) panel.resized=true;
            if(ev.type==SDL_EVENT_KEY_DOWN && !ev.key.repeat) {
                if(ev.key.key==SDLK_ESCAPE) host.restore();
                else if(ev.key.key==SDLK_F11) expand();
                else if(ev.key.key==SDLK_SPACE && !s.picking) s.run(A::Play);
                else if(ev.key.key==SDLK_F8) s.run(A::Scope);
            }
            if(ev.type==SDL_EVENT_MOUSE_MOTION) {
                const auto pt=panel.view->point(ev.motion.x,ev.motion.y);
                panel.mx=pt.x;panel.my=pt.y;
            }
            if(ev.type==SDL_EVENT_WINDOW_MOUSE_LEAVE) panel.mx=panel.my=-1;
            if(id==M::Waterfall || id==M::Tiled) {
                auto& camera=s.scope.camera;
                const float w=float(panel.view->canvas->width()),h=float(panel.view->canvas->height());
                Rect area{5,37,w-10,h-42};
                if(id==M::Tiled) {
                    area=ScopeTiles(w,h,s.scope).panes[M::Waterfall];
                    area.x+=4;area.y+=4;area.w-=8;area.h-=8;
                }
                if(ev.type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
                    const auto p=panel.view->point(ev.button.x,ev.button.y);
                    if(area.contains(p.x,p.y)) {
                        if(ev.button.button==SDL_BUTTON_RIGHT && id==M::Waterfall) {camera={};return true;}
                        if(ev.button.button==SDL_BUTTON_LEFT && ev.button.clicks<2) {
                            panel.px=p.x;panel.py=p.y;
                            panel.orbit=true;panel.pan=(SDL_GetModState() & SDL_KMOD_SHIFT)!=0;
                            return true;
                        }
                    }
                }
                if(ev.type==SDL_EVENT_MOUSE_MOTION && panel.orbit) {
                    camera.drag((panel.mx-panel.px)/area.w,(panel.my-panel.py)/area.h,panel.pan);
                    panel.px=panel.mx;panel.py=panel.my;
                }
                if(ev.type==SDL_EVENT_MOUSE_BUTTON_UP || ev.type==SDL_EVENT_WINDOW_FOCUS_LOST) panel.orbit=false;
                if(ev.type==SDL_EVENT_MOUSE_WHEEL) {
                    auto p=panel.view->point(ev.wheel.mouse_x,ev.wheel.mouse_y);
                    if(area.contains(p.x,p.y)) camera.dolly(ev.wheel.y*(ev.wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-1:1));
                }
                if(ev.type==SDL_EVENT_KEY_DOWN && ev.key.key==SDLK_HOME) camera={};
            }
            if(id==M::Tiled) {
                const ScopeTiles tiles(float(panel.view->canvas->width()),float(panel.view->canvas->height()),s.scope);
                if(ev.type==SDL_EVENT_MOUSE_BUTTON_DOWN) {
                    const auto pt=panel.view->point(ev.button.x,ev.button.y);
                    const int grip=tiles.divider(pt.x,pt.y);
                    const int meter=tiles.pane(pt.x,pt.y);
                    if(grip>=0 && ev.button.button==SDL_BUTTON_LEFT) {
                        if(ev.button.clicks==2) s.scope.splits[grip]=M::defaultSplits[grip];
                        else panel.split=grip;
                        return true;
                    }
                    if(meter>=0 && ev.button.button==SDL_BUTTON_RIGHT) {
                        s.run(A::ScopeFloat,meter);return true;
                    }
                    if(meter>=0 && ev.button.clicks==2 && ev.button.button==SDL_BUTTON_LEFT) {
                        s.run(A::ScopeFull,meter);return true;
                    }
                }
                if(panel.split>=0 && ev.type==SDL_EVENT_MOUSE_MOTION)
                    s.scope.splits[panel.split]=tiles.splits[panel.split].fraction(panel.mx,panel.my);
                if(ev.type==SDL_EVENT_MOUSE_BUTTON_UP || ev.type==SDL_EVENT_WINDOW_FOCUS_LOST) panel.split=-1;
            }
            if(ev.type==SDL_EVENT_MOUSE_BUTTON_DOWN && ev.button.button==SDL_BUTTON_LEFT) {
                const auto pt=panel.view->point(ev.button.x,ev.button.y);
                if(pt.y>=37 && ev.button.clicks==2) expand();
                for(int k=0;k<4;++k) {
                    Rect button{float(panel.view->canvas->width()-240+59*k),5,55,27};
                    if(!button.contains(pt.x,pt.y)) continue;
                    if(k==0) s.run(A::ScopeHold);
                    if(k==1) s.run(A::ScopeReset);
                    if(k==2) expand();
                    if(k==3) host={};
                }
            }
            return true;
        }
        return false;
    }
    bool drawOne(int id,SDL_Window* parent,Frame& frame,bool hidden) {
        auto& s=*frame.studio;
        auto& panel=panels[id];
        auto& host=s.scope.hosts[id];
        if(!host.open || !s.scope.visible) {
            if(panel.window) panel.close();
            host={};return true;
        }
        if(!panel.window) {
            const bool tiled=id==M::Tiled;
            const auto monitor=SDL_GetDisplayForWindow(parent);
            SDL_Rect area{};
            if(!SDL_GetDisplayUsableBounds(monitor,&area)) area={0,0,1280,800};
            const float scale=std::max(1.f,SDL_GetWindowDisplayScale(parent));
            const int w=std::min(area.w*9/10,panel.lastW?panel.lastW:int(scale*(tiled?1020:680)));
            const int h=std::min(area.h*9/10,panel.lastH?panel.lastH:int(scale*(tiled?660:340)));
            const auto title=std::string("GHOVLZ   /   ")+M::names[id];
            panel.window.reset(SDL_CreateWindow(title.c_str(),w,h,
                SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY|SDL_WINDOW_HIDDEN));
            if(!panel.window) return false;
            auto* win=panel.window.get();
            SDL_SetWindowParent(win,parent);
            SDL_SetWindowMinimumSize(win,tiled?600:368,tiled?400:174);
            SDL_SetWindowPosition(win,area.x+(area.w-w)/2,area.y+(area.h-h)/2);
            panel.view=std::make_unique<Display>(win);
            panel.view->meterWindow=true;panel.view->tileWindow=tiled;
            if(!hidden) {SDL_ShowWindow(win);SDL_RaiseWindow(win);}
        }
        auto* win=panel.window.get();
        if(host.full!=panel.full) {
            if(!SDL_SetWindowFullscreen(win,host.full)) {
                host.full=panel.full;
                s.status="Meter fullscreen unavailable";
            } else {
                panel.full=host.full;panel.resized=true;
            }
        }
        if(SDL_GetWindowFlags(win)&SDL_WINDOW_MINIMIZED) return true;
        auto& view=*panel.view;
        if((panel.resized || view.requested!=s.uiScale) && !view.resize(s.uiScale)) return false;
        panel.resized=false;
        if(!host.full && !(SDL_GetWindowFlags(win)&(SDL_WINDOW_MAXIMIZED|SDL_WINDOW_FULLSCREEN)))
            SDL_GetWindowSize(win,&panel.lastW,&panel.lastH);
        paintScopeWindow(*view.canvas,frame,id,panel.mx,panel.my,host.full);
        return view.present();
    }
    bool draw(SDL_Window* parent,Frame& frame,bool hidden=false) {
        bool ok=true;
        for(int i=0;i<=M::Tiled;++i) if(!drawOne(i,parent,frame,hidden)) {
            panels[i].close();frame.studio->scope.hosts[i]={};
            frame.studio->status="Could not open meter window";
            ok=false;
        }
        return ok;
    }
};

