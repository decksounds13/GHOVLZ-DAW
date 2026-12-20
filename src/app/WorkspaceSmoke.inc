// --window-smoke with GHOVLZ_WORKFLOW_TEST set runs synthetic native input.
// No audio, MIDI, saved preferences, user projects or plug-in scans.
bool workflowSmoke(Frame& frame,Display& display,Input& input) {
    auto& s=*frame.studio;
    auto& p=s.p;
    const auto dir=fs::u8path(SDL_getenv("GHOVLZ_WORKFLOW_TEST"));
    fs::create_directories(dir);
    auto check=[](bool ok,int line){if(!ok)std::cerr<<"Workspace check failed at "<<line<<"\n";return ok;};
#define VERIFY45(...) do { if(!check(bool(__VA_ARGS__),__LINE__))return false; }while(0)
    auto draw=[&](std::string name="") {
        auto file=(dir/(name+".png")).string();
#ifdef _WIN32
        if(!name.empty() && !display.renderer)captureNextDirect2DFrame(*display.canvas,file);
#endif
        if(!display.draw(frame))return false;
        if(!name.empty() && display.renderer)return display.canvas->savePng(file);
        return name.empty() || fs::exists(file);
    };
    auto key=[&](SDL_Keycode code,SDL_Keymod mods=SDL_KMOD_NONE) {
        SDL_Event ev{};ev.type=SDL_EVENT_KEY_DOWN;ev.key.key=code;ev.key.mod=mods;
        input.dispatch(ev,s,display);
    };
    auto mouse=[&](int action,float x,float y,SDL_Keymod mods=SDL_KMOD_NONE,int clicks=1) {
        int w=0,h=0;SDL_GetWindowSize(display.window,&w,&h);
        x*=float(w)/display.canvas->width();y*=float(h)/display.canvas->height();
        SDL_Event ev{};ev.type=action;
        if(action==SDL_EVENT_MOUSE_MOTION) {ev.motion.x=x;ev.motion.y=y;}
        else if(action==SDL_EVENT_MOUSE_WHEEL){ev.wheel.mouse_x=x;ev.wheel.mouse_y=y;ev.wheel.y=1;}
        else {ev.button.x=x;ev.button.y=y;ev.button.button=SDL_BUTTON_LEFT;ev.button.clicks=clicks;}
        SDL_SetModState(mods);input.dispatch(ev,s,display);SDL_SetModState(SDL_KMOD_NONE);
    };
    constexpr auto down=SDL_EVENT_MOUSE_BUTTON_DOWN,up=SDL_EVENT_MOUSE_BUTTON_UP,motion=SDL_EVENT_MOUSE_MOTION;
    auto find=[&](A action,int r=-2,int j=-2,int k=-2){
        for(auto& h:s.targets)if(h.action==action && (r==-2||h.row==r) && (j==-2||h.index==j) && (k==-2||h.sub==k))return h.box;
        return Rect{};
    };
    auto click=[&](Rect b,int n=1){
        float x=b.x+.5f*b.w,y=b.y+.5f*b.h;
        mouse(down,x,y,SDL_KMOD_NONE,n);mouse(up,x,y);
    };
    VERIFY45(captureLoading((dir/"Startup.png").string(),false));
    VERIFY45(captureLoading((dir/"Project.png").string(),true));
    if(SDL_getenv("GHOVLZ_PROMPT_AUDIT")){
        auto* host=static_cast<PromptHost*>(SDL_GetPointerProperty(SDL_GetWindowProperties(display.window),PromptHost::property,nullptr));
        VERIFY45(host && host->opening);
        s.reset(Project::makeShowcase());s.scope.visible=true;s.showLibrary=true;
        s.panel=0;s.navigate(View::Arrangement);s.left=7;s.span=48;s.mx=s.my=-1;
        auto size=[&](int w,int h,float dpi,int scale) {
            if(!SDL_SetWindowSize(display.window,w,h))return false;
            SDL_SyncWindow(display.window);SDL_PumpEvents();
            s.uiScale=scale;display.meters=true;
            return display.resize(scale,dpi);
        };
        auto capture=[&](StudioPrompt& p,const std::string& name){
            auto file=(dir/(name+".png")).string();
#ifdef _WIN32
            if(!display.renderer)captureNextDirect2DFrame(*display.canvas,file);
#endif
            if(!host->draw(p))return false;
            if(display.renderer)return display.canvas->savePng(file);
            return fs::exists(file);
        };
        auto trust=projectTrust("Projects/Softer - Aligned 0.50");
        VERIFY45(size(1050,710,1.f,100) && host->curtain());
        for(auto [w,h,dpi,scale]:{std::tuple{960,710,1.f,100},std::tuple{1680,980,1.25f,100},
                std::tuple{2560,1440,1.5f,100},std::tuple{2560,1440,2.f,85}}){
            VERIFY45(size(w,h,dpi,scale));
            auto label=std::to_string(int(dpi*100));
            const int logical=display.canvas->width();
            VERIFY45(std::abs(logical-std::floor(w/(dpi*scale/100.f)))<18);
            host->opening=true;VERIFY45(capture(trust,"Open"+label));
            VERIFY45(std::abs(2*trust.panel.x+trust.panel.w-logical)<=2);
            host->opening=false;
            VERIFY45(draw("After"+label));
            VERIFY45(logical==display.canvas->width());
        }
        VERIFY45(size(1480,920,1.f,100));s.theme=UiTheme::NeutralDark;
        StudioPrompt warning{PromptKind::Discard,"Discard unsaved changes?",
            "Changes made since the last save will be lost. Cancel to go back and save your work.","Discard changes","Night Signal"};
        VERIFY45(capture(warning,"Discard"));
        StudioPrompt missing{PromptKind::Confirm,"Locate missing audio?",
            "Two audio files are missing.\nGuitar L - Take 03.wav\nGuitar R - Take 04.wav\n\nChoose the folder that contains these files. Your current project will stay open until every file is found.","Locate audio","Night Signal"};
        s.theme=UiTheme::WarmDark;VERIFY45(capture(missing,"Missing"));
        s.theme=UiTheme::CoolDark;
        StudioPrompt recover{PromptKind::Restore,"Recover the interrupted session?",
            "A local recovery copy is available. Open it as an unsaved project, or cancel to keep it available in Settings.","Recover session",{}};
        VERIFY45(capture(recover,"Recovery"));s.theme=UiTheme::NeutralDark;
        VERIFY45(draw());
        const float x=s.timeline.x+s.timeline.w*.44f,y=s.timeline.y-12;
        auto target=s.hit(x,y);VERIFY45(target.action==A::Seek && target.sub==1);
        auto before=s.e.playhead();const auto span=s.span,left=s.left;
        Pointers pointers;
        mouse(motion,x,y);pointers.update(s,false);
        if(SDL_strcmp(SDL_GetCurrentVideoDriver(),"dummy")!=0)VERIFY45(pointers.lens && SDL_GetCursor()==pointers.lens.get());
        VERIFY45(draw("Lens"));mouse(down,x,y);mouse(motion,x+9,y+1);mouse(motion,x+2,y+105);
        VERIFY45(s.span==span*.5 && std::abs((s.left-left)-.44*span*.5)<.01 && draw("Zoom"));
        mouse(up,x+2,y+105);VERIFY45(before==s.e.playhead() && s.past.empty());
        key(SDLK_X);VERIFY45(s.span==span && s.left==left && draw());
        mouse(down,x,y);mouse(motion,x,y-58);VERIFY45(s.span>span);
        key(SDLK_ESCAPE);VERIFY45(s.span==span && s.left==left);mouse(up,x,y);
        VERIFY45(host->fit() && host->draw(trust));
        int windowW=0,windowH=0;SDL_GetWindowSize(display.window,&windowW,&windowH);
        auto post=[&](Uint32 type,SDL_Keycode k=0,Rect rect=Rect{}){
            SDL_Event ev{};ev.type=type;
            ev.common.timestamp=SDL_GetTicksNS()+30*SDL_NS_PER_SECOND;
            ev.window.windowID=SDL_GetWindowID(display.window);
            if(type==SDL_EVENT_KEY_DOWN)ev.key.key=k;
            else if(type==SDL_EVENT_MOUSE_BUTTON_DOWN || type==SDL_EVENT_MOUSE_BUTTON_UP){
                ev.button.button=SDL_BUTTON_LEFT;
                ev.button.x=(rect.x+rect.w*.5f)*windowW/display.canvas->width();
                ev.button.y=(rect.y+rect.h*.5f)*windowH/display.canvas->height();
            }
            return SDL_PushEvent(&ev);
        };
        SDL_FlushEvents(SDL_EVENT_FIRST,SDL_EVENT_LAST);
        auto press=[&](SDL_Keycode k){return post(SDL_EVENT_KEY_DOWN,k);};
        host->opening=true;
        VERIFY45(press(SDLK_RETURN) && !ask(display.window,trust));
        VERIFY45(press(SDLK_TAB) && press(SDLK_RETURN) && ask(display.window,trust));
        host->opening=false;
        VERIFY45(press(SDLK_ESCAPE) && !ask(display.window,warning));
        VERIFY45(post(down,0,trust.cancelBox) && post(up,0,trust.acceptBox) &&
                 press(SDLK_ESCAPE) && !ask(display.window,trust));
        VERIFY45(post(down,0,trust.acceptBox) && post(up,0,trust.acceptBox) && ask(display.window,trust));
        VERIFY45(post(SDL_EVENT_WINDOW_CLOSE_REQUESTED) && !ask(display.window,warning));
        VERIFY45(s.e.playhead()==before && s.past.empty());
        std::cout<<"Startup checks OK | 100/125/150/200% | 3 themes | trust, cancel, tab, close, mouse, zoom and pan | "<<display.canvas->backendName()<<"\n";
        return true;
    }
    if(SDL_getenv("GHOVLZ_GRID_AUDIT")){
        auto project=Project::makeShowcase();
        project.tracks[0].clips.resize(1);
        project.tracks[0].clips[0].startQ=1.013;
        project.tracks[0].clips[0].lengthQ=2.;
        s.reset(std::move(project));s.showLibrary=s.scope.visible=true;s.select(0,0);
        s.navigate(View::Arrangement);s.panel=0;s.mx=s.my=-1;
        auto resize=[&](int w,int h){
            if(!SDL_SetWindowSize(display.window,w,h))return false;
            SDL_SyncWindow(display.window);display.meters=true;
            if(!display.resize(100))return false;
#ifdef _WIN32
            if(!display.renderer)setDirect2DDpi(*display.canvas,96);
#endif
            return draw();
        };
        VERIFY45(resize(1680,980));
        s.left=0;s.span=256;VERIFY45(draw("Overview"));
        auto coarse=s.step();
        VERIFY45(s.arrangeGrid().adaptive && coarse>=4);
        s.span=16;VERIFY45(draw("Normal") && s.step()<coarse);
        auto mode=find(A::Grid,5);VERIFY45(mode.w>=40);
        click(mode);VERIFY45(!s.arrangeGrid().adaptive);
        double unit=s.step();s.span=4;VERIFY45(draw("Fixed") && s.step()==unit);
        key(SDLK_5,SDL_KMOD_CTRL);VERIFY45(s.arrangeGrid().adaptive && s.step()<unit);
        key(SDLK_3,SDL_KMOD_CTRL);VERIFY45(s.gridTriplet && draw("Triplet"));
        key(SDLK_4,SDL_KMOD_CTRL);VERIFY45(s.step()==0 && draw("Off"));
        key(SDLK_4,SDL_KMOD_CTRL);key(SDLK_3,SDL_KMOD_CTRL);VERIFY45(!s.gridTriplet);
        auto at=[&](double q){return s.timeline.x+float((q-s.left)/s.span*s.timeline.w);};
        auto h=find(A::MoveClip,0,0,-1);float y=h.y+8;
        auto slide=[&](float x,double delta){
            const float dest=x+float(delta*s.timeline.w/s.span);
            mouse(down,x,y);mouse(motion,dest,y);mouse(up,dest,y);
        };
        unit=s.step();slide(at(1.5),unit*3.3);
        VERIFY45(s.selected() && std::abs(s.selected()->startQ-1.013-unit*3)<1.e-5);
        key(SDLK_Z,SDL_KMOD_CTRL);VERIFY45(draw());
        auto lead=find(A::MoveClip,0,0,1);VERIFY45(lead.w>0);
        slide(lead.x+lead.w*.5f,unit*3.3);
        VERIFY45(s.selected() && std::abs(s.selected()->startQ-s.snap(1.013+unit*3.3))<1.e-5);
        key(SDLK_Z,SDL_KMOD_CTRL);VERIFY45(draw());
        const float anchor=at(2);
        for(int i=0;i<20;++i)mouse(SDL_EVENT_MOUSE_WHEEL,anchor,y,SDL_KMOD_CTRL);
        VERIFY45(s.step()==ArrangeGrid::finest && std::abs(at(2)-anchor)<1);
        s.left=1.7361;s.span=.75;VERIFY45(draw("Deep"));
        mouse(down,at(2),y);mouse(up,at(2),y);
        s.e.seek(2.026);key(SDLK_E,SDL_KMOD_CTRL);
        VERIFY45(p.tracks[0].clips.size()==2 && std::abs(p.tracks[0].clips[1].startQ-2.03125)<.00001 && draw("Split"));
        slide(at(2.03125)-1,.0462);
        VERIFY45(std::abs(p.tracks[0].clips[1].startQ-2.078125)<.00001 && draw("Roll"));
        key(SDLK_Z,SDL_KMOD_CTRL);key(SDLK_Z,SDL_KMOD_CTRL);
        key(SDLK_5,SDL_KMOD_CTRL);VERIFY45(!s.arrangeGrid().adaptive);
        key(SDLK_5,SDL_KMOD_CTRL);VERIFY45(s.arrangeGrid().adaptive);
        s.span=6.5;s.left=.719;s.automationOpen=true;
        VERIFY45(resize(960,710) && draw("Narrow"));
        mode=find(A::Grid,5);VERIFY45(s.hit(mode.x+5,mode.y+5).action==A::Grid);
        s.automationOpen=false;
        auto file=find(A::FileMenu);VERIFY45(file.w>5);click(file);VERIFY45(draw("Portable"));
        auto copy=find(A::PortableCopy);VERIFY45(copy.w>60);click(copy);
        VERIFY45(s.request==A::PortableCopy && !s.fileMenu);s.request=A::None;
        VERIFY45(resize(2560,1440) && draw("Wide"));
        std::cout<<"Adaptive grid OK: 3 widths, wheel, lock, triplets, off, body, align, split, roll, undo\n";
        return true;
    }
    if(SDL_getenv("GHOVLZ_LISTEN_AUDIT")){
        auto project=Project::makeShowcase();
        auto& list=project.tracks[0].devices;
        list={{"glue49","compressor","Glue"},{"eq49","eq","EQ Eight"},{"tape49","tape","Tape"}};
        project.automation.clear();
        s.reset(std::move(project));
        s.showLibrary=s.scope.visible=true;s.select(0,0);
        s.navigate(View::Device);s.mx=s.my=-1;
        auto resize=[&](int w,int h){
            if(!SDL_SetWindowSize(display.window,w,h))return false;
            SDL_SyncWindow(display.window);display.meters=true;
            if(!display.resize(100))return false;
#ifdef _WIN32
            if(!display.renderer)setDirect2DDpi(*display.canvas,96);
#endif
            return draw();
        };
        VERIFY45(resize(1680,980));
        auto toggle=find(A::AutomationListen);VERIFY45(toggle.w>=60);
        click(toggle);VERIFY45(s.automationListen && draw("ListenDevices"));
        auto* glue=s.e.device("glue49");VERIFY45(glue);
        auto threshold=glue->get("threshold");
        auto knob=find(A::Parameter,0,0,0);VERIFY45(knob.w>8);
        click(knob);
        VERIFY45(draw("FirstTouch") && s.view==View::Arrangement && s.automationOpen);
        VERIFY45(s.automationDevice=="glue49" && s.automationKey=="threshold");
        VERIFY45(glue->get("threshold")==threshold && s.past.empty() && p.automation.empty());
        auto ratio=find(A::Parameter,0,0,1);VERIFY45(ratio.w>8);
        s.e.play();float samples[512]{};
        for(int n=0;n<24;++n)s.e.process(samples,nullptr,256);
        click(ratio);VERIFY45(draw() && s.automationPins.size()==2);
        click(find(A::Parameter,0,0,0));VERIFY45(draw("ListenLanes") && s.automationPins.size()==2);
        VERIFY45(s.automationKey=="threshold" && p.automation.empty() && !s.e.recording() && s.e.playing());
        Rect lane;
        for(auto& target:s.targets)if(target.action==A::AutomationLane && target.laneId=="device:glue49:threshold")lane=target.box;
        VERIFY45(lane.w>50 && lane.h>20);
        key(SDLK_B);VERIFY45(s.automationDraw);
        const auto x=lane.x+lane.w*.27f,y=lane.y+lane.h*.74f;
        mouse(down,x,y);
        for(int i=1;i<=24;++i)mouse(motion,x+i*lane.w*.014f,y-lane.h*.46f*std::sin(i*.13f));
        mouse(up,x+lane.w*.336f,y);
        VERIFY45(draw("Drawn") && p.automation.size()==1 && p.automation.front().points.size()>=2);
        VERIFY45(p.automation.front().id=="device:glue49:threshold");
        s.stop();
        for(int w:{960,1000,1090,1220,1440,2560}){
            VERIFY45(resize(w,w<1200?710:w==2560?1440:900));
            auto r=find(A::AutomationListen),q=find(A::AutoRecord);
            VERIFY45(r.w>=60 && r.x+r.w<=w && s.hit(r.x+r.w/2,r.y+r.h/2).action==A::AutomationListen);
            VERIFY45(s.hit(q.x+q.w/2,q.y+q.h/2).action==A::AutoRecord);
            if(w==960 || w==2560)VERIFY45(draw(w==960?"Narrow":"Wide"));
        }
        click(find(A::AutomationListen));VERIFY45(!s.automationListen);
        std::cout<<"Native Automation Listen and drawing OK  /  "<<display.canvas->backendName()<<"\n";
        return true;
    }
    if(SDL_getenv("GHOVLZ_DEVICE_AUDIT")){
        auto project=Project::makeShowcase();auto& track=project.tracks[0];
        track.name="KICK IN";track.devices.clear();
        for(std::string type:{"eq","compressor","saturator","tape","analog"}){
            DeviceState def;def.id="rack-"+type;def.type=type;def.name=deviceDisplayName(type);
            if(type=="compressor")def.params={{"threshold",-24},{"knee",18},{"ratio",6}};
            if(type=="analog")def.params={{"bands",1}};
            track.devices.push_back(std::move(def));
        }
        s.reset(std::move(project));s.scope.visible=true;s.showLibrary=true;s.mx=s.my=-1;
        s.select(0,0);s.navigate(View::Device);
        struct Size {const char* name;int w,h;};
        for(Size dim: {Size{"Normal",1680,980},Size{"Narrow",1000,710},Size{"Wide",2560,1440},Size{"Scaled",1000,680}}){
            VERIFY45(SDL_SetWindowSize(display.window,dim.w,dim.h));
            SDL_SyncWindow(display.window);display.meters=true;VERIFY45(display.resize(100));
            std::string prefix=dim.name;
#ifdef _WIN32
            // Reproduce a 96 DPI desktop even on a scaled test host.
            if(!display.renderer && prefix!="Scaled") setDirect2DDpi(*display.canvas,96);
#endif
            std::cout<<prefix<<" "<<display.canvas->width()<<" x "<<display.canvas->height()<<"  ";
            s.deviceMix=Studio::DeviceMix::Auto;
            s.select(0,0);s.rack=0;s.first=0;s.wideDevice.clear();s.mx=s.my=-1;
            s.e.seek(64);s.e.play();float samples[512]{};
            for(int i=0;i<27;++i)s.e.process(samples,nullptr,256);
            VERIFY45(s.e.stripMeter(s.track(0)->id).peak>0 && s.e.stripMeter(p.master.id).peak>0);
            VERIFY45(draw(prefix+"Chain"));
            for(int slot:{0,1,3,4}){
                s.run(A::FocusDevice,0,slot);
                VERIFY45(s.wideDevice==s.track(0)->devices[slot].id);
                VERIFY45(draw(prefix+std::array<const char*,5>{"EQ","Glue","Drive","Tape","Analog"}[slot]));
            }
            const bool compact=dim.h<=710;
            VERIFY45(s.rack==4 && s.rackSlots==1);
            VERIFY45((find(A::Fader,0).w>0)==!compact);
            if(prefix=="Wide")VERIFY45(find(A::EditDevice,0,2).w && find(A::EditDevice,0,3).w);
            VERIFY45(find(A::DeviceMixer).w>0);
            click(find(A::DeviceMixer));VERIFY45(draw(prefix+"Toggle"));
            VERIFY45((find(A::Mute,0).w>0)==compact && s.rack==4);
            if(!compact){click(find(A::DeviceMixer));VERIFY45(draw());}
            const auto old=*s.track(1);
            auto* fx=s.e.device("rack-analog");
            auto size=s.past.size();
            click(find(A::Track,1));VERIFY45(draw());
            VERIFY45(s.row==1 && s.wideDevice.empty() && s.past.size()==size);
            VERIFY45(old.volumeDb==s.track(1)->volumeDb && old.pan==s.track(1)->pan && old.arm==s.track(1)->arm);
            click(find(A::Track,0));VERIFY45(draw() && s.row==0);
            const auto fader=find(compact?A::Volume:A::Fader,1);
            const auto pan=find(A::Pan,1);
            VERIFY45(fader.w>=20 && pan.w>=20);
            click(fader);VERIFY45(s.track(1)->volumeDb==old.volumeDb);
            auto drag=[&](Rect box,float dy){
                const auto x=box.x+box.w/2,y=box.y+box.h/2;
                mouse(down,x,y);mouse(motion,x,y+dy);mouse(up,x,y+dy);
            };
            drag(fader,8);VERIFY45(draw() && s.track(1)->volumeDb<old.volumeDb);
            drag(pan,-12);VERIFY45(draw() && s.track(1)->pan>old.pan);
            click(find(A::Mute,1));VERIFY45(draw() && s.track(1)->mute!=old.mute);
            click(find(A::Mute,1));VERIFY45(draw() && s.track(1)->mute==old.mute);
            click(find(A::Solo,1));VERIFY45(draw() && s.track(1)->solo!=old.solo);
            click(find(A::Solo,1));VERIFY45(draw() && s.track(1)->solo==old.solo);
            VERIFY45(s.track(1)->output==old.output && s.track(1)->arm==old.arm && fx==s.e.device("rack-analog"));
            VERIFY45(s.e.playing() && s.row==0);
            s.e.setVolumeDb(old.id,old.volumeDb);s.e.setPan(old.id,old.pan);
            if(compact){
                VERIFY45(find(A::TrackScroll,1).w>0);click(find(A::TrackScroll,1));
                VERIFY45(draw() && s.first==1);
                click(find(A::Track,int(p.tracks.size())));VERIFY45(draw() && s.track(s.row)==&p.master);
            }
            s.e.stop();
        }
        std::cout<<"Device panel audit OK  /  "<<display.canvas->backendName()<<"\n";
        return true;
    }
    if(SDL_getenv("GHOVLZ_DISPLAY_AUDIT")){
        auto project=Project::makeShowcase();auto& fx=project.tracks[0].devices;
        fx.clear();
        auto types=nativeDeviceTypes();
        std::vector<std::string> list={"eq","compressor","saturator","filter","dyn","tape","analog","delay"};
        for(auto& type:types)if(std::find(list.begin(),list.end(),type)==list.end())list.push_back(type);
        for(auto& type:list){
            DeviceState def;def.id="rack-"+type;def.type=type;def.name=deviceDisplayName(type);
            if(type=="compressor")def.params={{"threshold",-24},{"knee",18},{"ratio",6}};
            fx.push_back(std::move(def));
        }
        s.reset(std::move(project));s.scope.visible=true;s.showLibrary=true;s.mx=s.my=-1;
        s.select(0,0);s.span=32;s.left=48;
        for(bool small:{false,true}){
            if(small){
                if(!SDL_SetWindowSize(display.window,1000,680))return false;
                SDL_SyncWindow(display.window);if(!display.resize(100))return false;
            }
            const std::string prefix=small?"Narrow":"Normal";
            s.select(0,0);s.navigate(View::Arrangement);s.panel=0;s.rack=0;s.first=0;
            VERIFY45(draw(prefix+"Arrange"));
            s.panel=1;s.panelHeights[1]=small?196.f:258.f;
            for(int k=0;k<int(list.size());k+=std::max(1,s.rackSlots)){
                s.rack=k;
                VERIFY45(draw(prefix+"Cards"+std::to_string(k)));
                VERIFY45(s.rackSlots>0);
                for(auto& target:s.targets)if(target.action==A::Parameter && target.row==0 &&
                        target.index>=s.rack && target.index<s.rack+s.rackSlots){
                    const auto& r=target.box;
                    VERIFY45(r.w>4 && r.h>4 && r.y+r.h<=s.rackArea.y+s.rackArea.h+1);
                }
            }
            s.rack=0;if(!draw())return false;
            auto* glue=s.e.device("rack-compressor");VERIFY45(glue && glue->find("knee"));
            glue->bypass.store(true);VERIFY45(draw(prefix+"Bypass"));glue->bypass.store(false);
            if(!small){
                for(int i=0;i<8;++i)VERIFY45(draw());
                std::array<double,72> times{};
                for(double& t:times){
                    const auto start=SDL_GetTicksNS();
                    VERIFY45(draw());
                    t=double(SDL_GetTicksNS()-start)/1.e6;
                }
                std::sort(times.begin(),times.end());
                std::cout<<"Rack UI draw + present ms median "<<times[36]<<" p95 "<<times[68]<<"\n";
            }
            // Directly process synthetic audio through the three displayed devices.
            // This fixture is only run by the hidden smoke window without a real audio callback.
            AudioBuffer block(2,128);MidiBuffer notes;
            for(int j=0;j<40;++j){
                for(int f=0;f<128;++f)block.ch(0)[f]=block.ch(1)[f]=.18f*std::sin((128*j+f)*.056f);
                for(auto id:{"rack-eq","rack-compressor","rack-saturator"}){
                    auto* effect=s.e.device(id);VERIFY45(effect);effect->processMetered(block,notes,48000);
                }
            }
            VERIFY45(glue->inputMeter.peak[0].load()>.01f && glue->outputMeter.peak[0].load()>0);
            s.focus=Studio::Focus::Rack;s.focusDeviceId=glue->id;
            VERIFY45(draw(prefix+"Signal"));
            auto gain=find(A::Parameter,0,1,0);VERIFY45(gain.w>2);
            const auto threshold=glue->get("threshold");
            const float px=gain.x+gain.w*.5f,py=gain.y+gain.h*.5f;
            mouse(down,px,py);mouse(motion,px,py-15);mouse(up,px,py-15);
            VERIFY45(glue->get("threshold")!=threshold && draw(prefix+"Adjusted"));
            glue->set("threshold",threshold);
            s.panel=0;s.rack=0;
            s.navigate(View::Device);VERIFY45(draw(prefix+"Devices"));
            s.navigate(View::Session);VERIFY45(draw(prefix+"Session"));
            s.navigate(View::Mixer);VERIFY45(draw(prefix+"Mixer"));
            s.select(4,0);s.navigate(View::Piano);VERIFY45(draw(prefix+"Piano"));
        }
        std::cout<<"Native display audit OK   /   "<<list.size()<<" types   /   "<<display.canvas->backendName()<<"\n";
        return true;
    }
    auto next=Project::makeShowcase();
    next.name="Night Signal";
    next.markers={{"Pickup",0},{"Opening",.5},{"Intro",.5},{"Verse",16},{"Pre-chorus",40},{"Chorus",48},{"Bridge",80},{"Outro",112}};
    next.loopStart=2;next.loopEnd=12;next.fixedLoop=next.loop=true;
    auto& lane=next.tracks[0];
    lane.name="Drum bus";
    Clip a=lane.clips[0],b=a;
    a.id="first";a.name="Room A";a.startQ=.125;a.lengthQ=4;a.offsetQ=1;
    b.id="second";b.name="Room B";b.startQ=4.125;b.lengthQ=4;b.offsetQ=1;
    a.mediaId=b.mediaId="riser";a.fadeInQ=1.2;b.fadeOutQ=1.2;
    lane.clips={a,b};
    if(lane.devices.empty()) {DeviceState d;d.name="Utility";d.id="gain45";d.type="utility";lane.devices.push_back(d);}
    s.reset(std::move(next));s.panel=0;s.scope.visible=true;s.trackHeight=104;s.grid=2;
    s.showLibrary=true;s.mx=s.my=-1;s.span=128;s.left=0;
    VERIFY45(draw("Fit"));
    s.span=14;
    VERIFY45(draw());
    auto at=[&](double q){return s.timeline.x+float((q-s.left)/s.span*s.timeline.w);};
    auto handle=find(A::FadeOut,0,0,-1);
    float x=handle.x+handle.w*.5f,y=handle.y+handle.h*.5f;
    VERIFY45(s.hit(x,y).action==A::FadeOut);
    mouse(down,x,y);mouse(motion,x+at(1.25)-at(0),y);
    VERIFY45(!s.fadeDraft.empty() && s.past.empty() && p.tracks[0].clips[0].lengthQ==4);
    VERIFY45(draw("Preview"));
    mouse(up,x+at(1.25)-at(0),y);
    VERIFY45(s.past.size()==1 && p.tracks[0].clips[0].linkOut.peer=="second");
    s.mx=s.my=-1;VERIFY45(draw("Close"));
    key(SDLK_Z,SDL_KMOD_CTRL);
    VERIFY45(p.tracks[0].clips[0].lengthQ==4 && draw());
    handle=find(A::FadeIn,0,0,-1);click(handle);key(SDLK_DELETE);
    VERIFY45(p.tracks[0].clips.size()==2 && p.tracks[0].clips[0].fadeInQ==0);
    key(SDLK_Z,SDL_KMOD_CTRL);VERIFY45(draw());
    auto loop=find(A::PunchFlag,0);VERIFY45(loop.w>1);
    float lx=loop.x+.5f*loop.w,ly=loop.y+3;
    mouse(down,lx,ly);mouse(motion,lx+at(1)-at(0),ly);mouse(up,lx+at(1)-at(0),ly);
    VERIFY45(p.loopStart==3);key(SDLK_Z,SDL_KMOD_CTRL);VERIFY45(draw());
    auto r=find(A::MoveClip,0,0,-1);
    x=r.x+r.w*.55f;y=r.y+8;
    const float distance=s.timeline.w/14;
    mouse(down,x,y);mouse(motion,x+distance*1.07f,y);mouse(up,x+distance*1.07f,y);
    VERIFY45(s.selected() && std::abs(s.selected()->startQ-1.125)<1e-5);
    key(SDLK_Z,SDL_KMOD_CTRL);
    VERIFY45(draw());
    auto g=find(A::MoveClip,0,0,1);VERIFY45(g.w>0);
    x=g.x+g.w*.5f;
    mouse(down,x,y);mouse(up,x+distance*1.07f,y);
    VERIFY45(s.selected() && std::abs(s.selected()->startQ-1)<1e-5);
    key(SDLK_Z,SDL_KMOD_CTRL);VERIFY45(draw());
    mouse(down,at(2),y);mouse(up,at(2),y);
    key(SDLK_0);VERIFY45(s.selected() && s.selected()->disabled);key(SDLK_0);
    s.e.seek(2);key(SDLK_E,SDL_KMOD_CTRL);
    VERIFY45(p.tracks[0].clips.size()==3 && !s.exportOpen);
    key(SDLK_Z,SDL_KMOD_CTRL);VERIFY45(draw());
    key(SDLK_4,SDL_KMOD_CTRL);VERIFY45(s.step()==0);
    key(SDLK_4,SDL_KMOD_CTRL);VERIFY45(s.step()==.5);
    auto old=s.span;mouse(SDL_EVENT_MOUSE_WHEEL,at(2),y,SDL_KMOD_CTRL);
    VERIFY45(s.span<old && std::abs(at(2)-(s.timeline.x+distance*2))<1.f);
    key(SDLK_SPACE);VERIFY45(s.e.playing());key(SDLK_SPACE);VERIFY45(!s.e.playing());
    key(SDLK_TAB);VERIFY45(s.view==View::Session && draw());
    key(SDLK_RIGHT);key(SDLK_DOWN);VERIFY45(s.slotScene==1 && draw("Session"));
    key(SDLK_RETURN);key(SDLK_RETURN,SDL_KMOD_CTRL);
    key(SDLK_TAB);VERIFY45(s.view==View::Arrangement);
    key(SDLK_M,SDL_KMOD_ALT|SDL_KMOD_SHIFT);VERIFY45(s.view==View::Mixer && draw("Mixer"));
    key(SDLK_TAB);VERIFY45(s.view==View::Arrangement);
    s.select(0,0);key(SDLK_4,SDL_KMOD_CTRL|SDL_KMOD_ALT);VERIFY45(s.panel==1 && draw());
    auto title=find(A::EditDevice,0,0,0);
    VERIFY45(title.w>0);
    click(title);VERIFY45(s.focus==Studio::Focus::Rack);
    const int devices=int(p.tracks[0].devices.size());
    key(SDLK_D,SDL_KMOD_CTRL);
    VERIFY45(int(p.tracks[0].devices.size())==devices+1);
    key(SDLK_0);VERIFY45(p.tracks[0].devices[1].bypass);
    key(SDLK_DELETE);VERIFY45(int(p.tracks[0].devices.size())==devices && p.tracks[0].clips.size()==2);
    VERIFY45(draw("Rack"));
    s.select(4,0);key(SDLK_TAB,SDL_KMOD_SHIFT);VERIFY45(s.pianoFocused() && draw());
    const size_t count=s.selected()->notes.size();
    x=s.keys.x+12;y=s.keys.y+5;
    VERIFY45(s.hit(x,y).action==A::AddNote);
    mouse(down,x,y);mouse(up,x,y);VERIFY45(s.selected()->notes.size()==count);
    mouse(down,x,y,SDL_KMOD_NONE,2);mouse(up,x,y);
    VERIFY45(s.selected()->notes.size()==count+1);
    key(SDLK_B);VERIFY45(s.midiDraw);key(SDLK_B);
    key(SDLK_U,SDL_KMOD_CTRL);key(SDLK_DELETE);VERIFY45(s.selected()->notes.size()==count);
    VERIFY45(draw("Piano"));
    key(SDLK_F9);VERIFY45(!s.e.recording());
    // Live keys go through the native dispatcher, including modal and text guards.
    key(SDLK_A,SDL_KMOD_CTRL);VERIFY45(!s.noteSelection.empty());
    key(SDLK_A,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);VERIFY45(s.noteSelection.empty());
    key(SDLK_E,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);VERIFY45(s.request==A::MidiClipSave);s.request=A::None;
    key(SDLK_F10);VERIFY45(s.view==View::Arrangement && !s.monitor.open);
    s.panel=0;s.select(0,0);s.focus=Studio::Focus::Timeline;s.noteFocus=false;
    const auto muted=p.tracks[1].mute;
    key(SDLK_F2);VERIFY45(!s.renaming && p.tracks[1].mute!=muted);key(SDLK_F2);
    const auto met=p.metronome;
    key(SDLK_O);VERIFY45(p.metronome!=met);key(SDLK_O);
    key(SDLK_M);key(SDLK_A);key(SDLK_W);VERIFY45(s.computerKeys && input.computerHeld.size()==2);
    SDL_Event off{};off.type=SDL_EVENT_KEY_UP;off.key.key=SDLK_A;input.dispatch(off,s,display);
    VERIFY45(input.computerHeld.size()==1);
    off.type=SDL_EVENT_WINDOW_FOCUS_LOST;input.dispatch(off,s,display);VERIFY45(input.computerHeld.empty());
    key(SDLK_M);VERIFY45(!s.computerKeys);
    key(SDLK_F,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);VERIFY45(s.followPlayhead && !s.nativeSearchFocus);
    key(SDLK_F,SDL_KMOD_ALT|SDL_KMOD_SHIFT);VERIFY45(!s.followPlayhead);
    key(SDLK_6,SDL_KMOD_CTRL);VERIFY45(s.launchGrid==Engine::LaunchGrid::Sixteenth);
    key(SDLK_0,SDL_KMOD_CTRL);VERIFY45(s.launchGrid==Engine::LaunchGrid::Now);
    key(SDLK_L,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);
    VERIFY45(s.timeSelection.first==p.loopStart && s.timeSelection.end==p.loopEnd);
    s.stop();key(SDLK_SPACE,SDL_KMOD_CTRL);VERIFY45(s.e.playing());
    key(SDLK_SPACE);VERIFY45(!s.e.playing());
    s.select(0,0);s.focus=Studio::Focus::Timeline;
    key(SDLK_R,SDL_KMOD_CTRL);VERIFY45(s.renaming && s.renameClip);
    key(SDLK_F8);key(SDLK_F10);key(SDLK_H);key(SDLK_O);key(SDLK_E,SDL_KMOD_CTRL);
    VERIFY45(!s.monitor.open && !s.evenHeights && s.renaming && p.metronome==met && p.tracks[0].clips.size()==2);
    SDL_Event typed{};typed.type=SDL_EVENT_TEXT_INPUT;typed.text.text="Guitar";input.dispatch(typed,s,display);
    key(SDLK_RETURN);VERIFY45(!s.renaming && s.selected()->name=="Guitar");key(SDLK_Z,SDL_KMOD_CTRL);
    key(SDLK_ESCAPE);key(SDLK_R,SDL_KMOD_CTRL);VERIFY45(s.renaming && !s.renameClip);
    key(SDLK_TAB);VERIFY45(s.renaming && s.row==1);key(SDLK_ESCAPE);
    s.select(0,0);s.focus=Studio::Focus::Timeline;s.first=0;s.trackHeight=80;s.left=.5;s.span=14;
    VERIFY45(draw());const auto edits=s.past.size();
    auto divider=find(A::TrackHeight,0);
    x=at(2);y=divider.y+3;
    VERIFY45(s.hit(x,y).action==A::TrackHeight);
    mouse(down,x,y);mouse(motion,x,y+48);mouse(up,x,y+48);
    VERIFY45(s.past.size()==edits && draw("Mixed") && std::abs(find(A::Track,0).h-128)<1 && find(A::Track,1).h==80);
    key(SDLK_H);VERIFY45(s.evenHeights && draw() && find(A::Track,0).h==find(A::Track,1).h);
    click(find(A::OptimizeHeight));VERIFY45(!s.evenHeights && draw() && std::abs(find(A::Track,0).h-128)<1);
    click(find(A::OptimizeWidth));VERIFY45(s.fitWidth && s.left==0 && s.span>14);key(SDLK_W);
    VERIFY45(!s.fitWidth && s.left==.5 && s.span==14 && draw());
    divider=find(A::TrackHeight,0);x=at(13);y=divider.y+3;
    mouse(down,x,y,SDL_KMOD_NONE,2);mouse(up,x,y);
    VERIFY45(draw() && find(A::Track,0).h==80 && s.selected() && s.selected()->startQ==.125);
    key(SDLK_F8,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);VERIFY45(!s.scope.visible);
    key(SDLK_F8,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);VERIFY45(s.scope.visible);
    key(SDLK_R,SDL_KMOD_CTRL|SDL_KMOD_SHIFT);VERIFY45(s.exportOpen);
    // Exercise the same loader as Open and recovery, with no live session,
    // user recent list, plug-in authorization or audio-device initialization.
    s.exportOpen=false;
    const auto folder=fs::temp_directory_path()/("GHOVLZ-workflow-"+std::to_string(SDL_GetTicksNS()));
    VERIFY45(fs::create_directory(folder));
    struct Fixture {fs::path dir;~Fixture(){std::error_code ec;fs::remove_all(dir,ec);}} fixture{folder};
    auto song=Project::makeEmpty();song.name="Night Signal";
    song.tracks.push_back(p.tracks[0]);song.tracks[0].slots.clear();
    song.media["riser"]=p.media.at("riser");
    const auto projectPath=(folder/"Night Signal").string();
    VERIFY45(song.saveToFolder(projectPath));
    VERIFY45(loadWithProgress(display.window,s,A::Open,projectPath));
    VERIFY45(s.p.name=="Night Signal" && s.p.tracks.size()==1 && s.p.media.size()==1);
    VERIFY45(!LoadProgress::callback && draw("Loaded"));
    VERIFY45(!loadWithProgress(display.window,s,A::Open,(folder/"Missing").string()));
    VERIFY45(!LoadProgress::callback && s.p.name=="Night Signal");
    std::cout<<"Native workspace dispatch OK   /   "<<display.canvas->backendName()<<"\n";
    return true;
#undef VERIFY45
}
