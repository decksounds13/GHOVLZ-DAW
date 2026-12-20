#include "ui/ScopeAnalysis.h"
#include "ui/Paint.h"
#include "ui/ScopeTiles.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <thread>

using namespace ghovlz;
namespace {
using A=Action;
auto scopeSession() {
    auto p=std::make_shared<Project>(Project::makeEmpty());
    p->metronome=false;
    Track t;t.id="tone";t.type=TrackType::Audio;t.output="master";t.name="Guitar";
    t.monitoring=Monitoring::In;t.volumeDb=-6;
    p->tracks.push_back(t);
    return p;
}
}

TEST_CASE("Pre and post taps follow the chosen strip without changing rendered samples","[scopes22]") {
    Engine e,reference;
    for(auto* instance:{&e,&reference}) {
        instance->prepare(48000,64);
        instance->setProject(scopeSession());
        instance->play();
    }
    const auto source=e.scopeSource("tone");
    REQUIRE(source!=0);
    CHECK(e.scopeSource("missing")==0);
    auto& feed=e.scopeFeed;
    feed.listen(source);
    std::array<float,1024> in{},out{},control{};
    in.fill(.5f);
    int hits=rtGuardHits();
    e.process(out.data(),in.data(),512);
    reference.process(control.data(),in.data(),512);
    CHECK(rtGuardHits()==hits);
    CHECK(out==control);
    int n=0;
    float before=0,after=0;
    feed.drain([&](auto f){++n;before=f.inL;after=f.outL;});
    CHECK(n==512);CHECK(before==.5f);CHECK(after>.15f);CHECK(after<.3f);
    e.publishRack();
    CHECK(e.scopeSource("tone")==source);
    e.process(out.data(),in.data(),512);
    feed.listen(e.scopeSource("master"));
    feed.drain([&](auto){FAIL("old bus leaked across a switch");});
    e.process(out.data(),in.data(),512);
    feed.drain([&](auto f){before=f.inL;after=f.outL;});
    CHECK(before<.3f);CHECK(after==out[1022]);
    feed.listen(0);
    e.process(out.data(),in.data(),512);
    feed.drain([&](auto){FAIL("scope captured while hidden");});
    e.setProject(scopeSession());
    CHECK(e.scopeSource("tone")!=source);
}

TEST_CASE("Scope analysis keeps opposite polarity, calibrated bins, windows and held peaks","[scopes22]") {
    constexpr int rate=48000;
    auto meter=std::make_unique<ScopeAnalysis>(rate);
    auto initial=meter->heat.rgba;
    for(int i=0;i<rate*3;++i) {
        const float signal=.5f*std::sin(6.283185307179586*937.5*i/rate);
        meter->push({.2f,.2f,signal,-signal,0},false);
        if(i==rate/4) CHECK(meter->moment< -99);
        if(i==rate) CHECK(meter->shortTerm< -99);
    }
    CHECK(meter->correlation<-.999f);
    CHECK(std::abs(meter->frequency-937.5f)<1);
    CHECK(std::abs(84*(*std::max_element(meter->spectrum.begin(),meter->spectrum.end())-1)+6.02f)<.1f);
    CHECK(std::abs(meter->moment+6.f)<.5f);
    CHECK(std::abs(meter->integrated-meter->shortTerm)<.01f);
    CHECK(meter->heat.rgba!=initial);
    CHECK(meter->input.held[1]==.2f);
    CHECK(meter->output.held[0]==.5f);
    const auto loud=meter->integrated;
    for(int i=0;i<rate*4;++i) meter->push({},false);
    CHECK(meter->moment< -99);
    CHECK(meter->shortTerm< -99);
    CHECK(meter->correlation==0);
    CHECK(meter->integrated>loud-.5f);
    CHECK(meter->output.held[0]==.5f);
    CHECK(meter->output.peak[0]<.001f);
    CHECK(meter->frequency==0);
}

TEST_CASE("Scope consumer never reads half a block, old bus samples or overwritten data","[scopes22]") {
    ScopeFeed feed;feed.listen(1);
    AudioBuffer input(2,256),output(2,256);
    std::fill(input.data.begin(),input.data.end(),.25f);
    std::fill(output.data.begin(),output.data.end(),-.5f);
    const auto prior=feed.ticket();
    feed.begin(prior,input);
    feed.listen(2);
    feed.end(output);
    feed.drain([&](auto){FAIL("late publication of stale input");});
    for(int i=0;i<131;++i) {feed.begin(feed.ticket(),input);feed.end(output);}
    CHECK(feed.gaps()==3);
    size_t count=0;bool correct=true;
    auto verify=[&](auto sample){++count;correct&=sample.inL==.25f && sample.outR==-.5f;};
    feed.drain(verify);
    CHECK(count==ScopeFeed::capacity);
    std::atomic<bool> done=false;
    std::thread callback([&]{
        for(int i=0;i<400;++i) {feed.begin(feed.ticket(),input);feed.end(output);}
        done=true;
    });
    while(!done.load()) feed.drain(verify);
    callback.join();feed.drain(verify);
    CHECK(correct);
    CHECK(count==size_t(531-feed.gaps())*256);
}

TEST_CASE("Scope preferences reject invalid orders and preserve channel controls","[scopes22]") {
    ScopeStrip a;
    a.order={7,4,2,6,3,0};a.visible=a.follow=a.pre=true;a.height=172;
    std::stringstream data;a.write(data);
    ScopeStrip b;
    REQUIRE(b.read(data));
    CHECK(b.order==a.order);
    CHECK(b.height==172);CHECK(b.pre);CHECK(b.follow);CHECK(b.visible);
    for(auto invalid:{"1 1 0 122 1 1 0 7 3 4","0 0 0 82 1 2 3 4 5 6","1 0 0 900 0 1 2 3 6 7",
                      "0 1 0 91 0 1 2 3 99 6","1 1 0 133 0 3 2"}) {
        std::istringstream stream(invalid);
        CHECK_FALSE(b.read(stream));
        CHECK(b.order==a.order);
    }
}

TEST_CASE("Overview follows the meters and navigates the same timeline in Mixer and Arrange","[overview][scopes22]") {
    for(int width:{960,1366}) {
        const int height=width==960?620:820;
        auto canvas=makeSoftwareCanvas(width,height);
        auto p=scopeSession();
        p->loop=false;
        auto& c=p->tracks.front().clips.emplace_back();
        c.id="take";c.lengthQ=128;
        p->markers.push_back({"Chorus",64});
        Engine e;e.prepare(48000,128);e.setProject(p);
        Studio s(e);s.panel=0;
        auto paint=[&]{paintFrame(*canvas,Frame{&s});};
        auto find=[&](A action) {
            auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& t){return t.action==action;});
            CAPTURE(width,int(s.view),int(action),s.scope.visible);
            REQUIRE(it!=s.targets.end());
            const auto r=it->box;
            REQUIRE(s.hit(r.x+r.w*.5f,r.y+r.h*.5f).action==action);
            return r;
        };
        for(auto view:{View::Mixer,View::Arrangement}) for(bool meters:{false,true}) {
            s.navigate(view);s.scope.visible=meters;s.left=0;s.span=32;
            paint();
            const auto over=find(A::Overview);
            const float y=over.y+over.h*.5f;
            CHECK(over.y>=s.scope.extent(height));
            if(meters) {
                const auto grip=find(A::ScopeSize);
                CHECK(grip.y+grip.h<=over.y);
            }
            CHECK(over.y+over.h<=find(A::Play).y);
            CHECK(s.library.y==96+s.scope.extent(height)+s.overviewHeight(height));
            s.press(over.x+.75f*over.w,y);s.release();
            CHECK(std::abs(e.playhead()-96)<.001);
            CHECK(std::abs(s.left-80)<.001);
            CHECK(s.view==view);
            s.press(over.x+.75f*over.w,y);
            s.move(over.x+.5f*over.w,y+90);
            s.release();
            CHECK(std::abs(s.span-16)<.001);
            CHECK(std::abs(s.left-56)<.001);
            CHECK(std::abs(e.playhead()-96)<.001);
            s.move(over.x+.5f*over.w,y);s.wheel(1,false,false);
            CHECK(s.span<16);CHECK(std::abs(s.left+s.span*.5-64)<.001);
            s.press(over.x+.5f*over.w,y,true);s.release();
            CHECK(s.left==0);CHECK(s.span==128);
            paint();
            s.press(over.x+.51f*over.w,y,false,false,false,true);s.release();
            CHECK(e.playhead()==64);
            auto toggle=find(A::ToggleOverview);
            s.press(toggle.x+8,toggle.y+8);s.release();paint();
            CHECK_FALSE(s.showOverview);
            CHECK(std::none_of(s.targets.begin(),s.targets.end(),[](auto& t){return t.action==A::Overview;}));
            CHECK(s.library.y==96+s.scope.extent(height));
            toggle=find(A::ToggleOverview);
            s.press(toggle.x+8,toggle.y+8);s.release();
            CHECK(s.showOverview);
            CHECK(s.scope.visible==meters);
            CHECK_FALSE(s.dirty);CHECK(s.past.empty());
        }
    }
}

TEST_CASE("Compact mixer keeps rack, meters, overview and sends independently reachable","[overview][mixer]") {
    using A=Action;
    auto canvas=makeSoftwareCanvas(960,620);
    auto p=scopeSession();
    Engine e;e.prepare(48000,128);e.setProject(p);
    Studio s(e);s.navigate(View::Mixer);
    s.run(A::NewReturn);s.run(A::NewReturn);s.select(0);
    s.mixRack=true;
    for(bool meters:{false,true}) {
        s.scope.visible=meters;
        paintFrame(*canvas,Frame{&s});
        REQUIRE(s.dock.h>=158);
        for(auto action:{A::Fader,A::TrackOffset,A::BrowseOutput,A::AddSend,A::Pan,A::Mute}) {
            CAPTURE(meters,int(action));
            int count=0;
            for(const auto& hit:s.targets) if(hit.action==action && hit.row==0) {
                const auto& r=hit.box;
                ++count;
                if(action==A::Fader) CHECK(r.h>=60);
                CHECK(r.y+r.h<=s.dock.y-8);
                CHECK(s.hit(r.x+r.w*.5f,r.y+r.h*.5f).action==action);
            }
            CHECK(count==(action==A::AddSend?2:1));
        }
    }
}

TEST_CASE("Scope controls remain accessible across compact and full studio surfaces","[scopes22]") {
    for(int width:{960,1440}) {
        const int height=width==960?702:900;
        auto canvas=makeSoftwareCanvas(width,height);
        Engine e;e.prepare(48000,256);e.setProject(std::make_shared<Project>(Project::makeShowcase()));
        Studio s(e);s.select(4,0);s.panel=1;
        auto paint=[&]{paintFrame(*canvas,Frame{&s});};
        auto find=[&](A a,int i=-9) {
            auto t=std::find_if(s.targets.begin(),s.targets.end(),[&](const Target& t) {
                return t.action==a && (i==-9 || i==t.row);
            });
            CAPTURE(width,int(a),i,int(s.view));
            REQUIRE(t!=s.targets.end());
            auto r=t->box;
            CHECK((r.x>=0 && r.y>=0 && r.x+r.w<=width && r.y+r.h<=height));
            REQUIRE(s.hit(r.x+r.w/2,r.y+r.h/2).action==a);
            return r;
        };
        auto click=[&](A a,int i=-9) {
            paint();auto r=find(a,i);
            CAPTURE(int(a),s.status,s.past.size());
            REQUIRE_FALSE(s.dirty);
            s.press(r.x+r.w/2,r.y+r.h/2);s.release();
            INFO(s.status);
            REQUIRE_FALSE(s.dirty);
        };
        click(A::Scope);
        REQUIRE(s.scope.visible);
        for(auto v:{View::Arrangement,View::Mixer,View::Session,View::Perform,View::Piano,View::Device,View::Assistant}) {
            s.navigate(v);paint();CAPTURE(int(v),s.status);REQUIRE_FALSE(s.dirty);
            for(int i=0;i<6;++i) find(A::ScopePane,i);
            find(A::Scope);find(A::Play);find(A::ScopeSize);find(A::Performance);
            CHECK(s.library.y==96+s.scope.extent(height)+s.overviewHeight(height));
        }
        s.navigate(View::Arrangement);s.select(4,0);s.e.seek(64);s.e.play();paint();
        auto play=[&](int blocks) {
            std::array<float,512> audio{};
            for(int i=0;i<blocks;++i) {
                e.process(audio.data(),nullptr,256);
                if(i%64==63) s.scope.update(e,s.scope.follow?s.p.tracks[4].id:"master");
            }
            paint();
        };
        play(128);
        CHECK(s.scope.source==e.scopeSource("master"));
        CHECK(s.scope.analysis->frames>0);
        click(A::ScopeSource);paint();
        CHECK(s.scope.source==e.scopeSource(s.p.tracks[4].id));
        play(256);
        CHECK(s.scope.analysis->input.held[0]>0);
        CHECK(s.scope.analysis->output.held[0]>0);
        if(auto* dir=std::getenv("GHOVLZ_METERS22");dir && width==960)
            REQUIRE(canvas->savePng(std::string(dir)+"/compact.png"));
        click(A::ScopeHold);
        const auto frames=s.scope.analysis->frames;
        play(12);CHECK(s.scope.analysis->frames==frames);
        click(A::ScopeHold);play(3);CHECK(s.scope.analysis->frames==frames+3*256);
        click(A::ScopeTap);paint();CHECK(s.scope.pre);CHECK(s.scope.analysis->frames==0);
        click(A::ScopeSwap);CHECK(s.scope.order[1]==ScopeStrip::Waveform);
        click(A::ScopePane,2);CHECK(s.scope.focus==2);click(A::ScopePane,2);
        CHECK(s.scope.focus==-1);
        paint();const auto a=find(A::ScopePane,1),b=find(A::ScopePane,2);
        s.press(a.x+10,a.y+10);s.move(b.x+10,b.y+10);s.release();
        CHECK(s.scope.order[2]==ScopeStrip::Waveform);REQUIRE_FALSE(s.dirty);
        paint();auto size=find(A::ScopeSize);
        s.press(50,size.y+1);s.move(50,size.y+33);s.release();
        CHECK(s.scope.height>=114);
        click(A::ScopeReset);click(A::Scope);
        CHECK_FALSE(s.scope.visible);
        CHECK_FALSE(s.scope.analysis);
        CHECK(s.past.empty());CHECK_FALSE(s.dirty);
    }
}

TEST_CASE("ROG layouts keep neighboring fractions and save every analysis control","[scopes22]") {
    using M=ScopeStrip;
    M sc;
    for(int i=0;i<4;++i) {
        sc.choose(i);
        sc.splits[0]=.4f;
        ScopeTiles tiles(1000,800,sc);
        CHECK(tiles.divider(401,125)==0);
        CHECK(tiles.pane(100,100)==M::Phase);
        CHECK(tiles.pane(970,760)==M::History);
        REQUIRE(sc.widths.size()==sc.order.size());
        auto before=sc.widths;
        for(float frac:{-50.f,.15f,100.f}) {
            sc.resizePair(1,frac);
            CHECK(sc.widths[0]==before[0]);
            CHECK(sc.widths[1]>.04f);
            CHECK(sc.widths[2]>.04f);
            CHECK(std::abs(sc.widths[1]+sc.widths[2]-before[1]-before[2])<1e-6);
            CHECK(sc.widths[3]==before[3]);
        }
        for(int k=0;k<M::OptionCount;++k) sc.values[k]=M::choices[k].values[2]?2:1;
        std::stringstream data;sc.write(data);
        M back;REQUIRE(back.read(data));
        CHECK(std::abs(back.splits[0]-.4f)<.0001f);CHECK(back.values==sc.values);CHECK(back.order==sc.order);
        CHECK(back.height==sc.height);CHECK(back.preset==i);
        for(size_t j=0;j<sc.widths.size();++j) CHECK(std::abs(sc.widths[j]-back.widths[j])<.00001f);
    }
    sc.choose(3);
    for(int i=0;i<M::Tiled;++i) if(sc.enabled(i)) sc.enable(i);
    CHECK(sc.order.size()==1);
    for(int i=0;i<M::Tiled;++i) if(!sc.enabled(i)) sc.enable(i);
    CHECK(sc.order.size()==M::Tiled);
    std::stringstream data;sc.write(data);
    std::string corrupted=data.str();corrupted=corrupted.substr(0,corrupted.find_last_of(' '))+" 1.2";
    std::istringstream stream(corrupted);
    CHECK_FALSE(sc.read(stream));
}

TEST_CASE("Native meter options identify stereo imbalance, harmonics and intersample overshoot","[scopes22]") {
    using M=ScopeStrip;
    auto d=std::make_unique<ScopeAnalysis>(48000);
    auto settings=d->options;
    for(int size:{0,1,2}) {
        settings[M::Fft]=size;settings[M::Duration]=size;settings[M::Range]=size;
        d->configure(settings);
        REQUIRE(d->fftSize==(2048<<size));
        for(int i=0;i<48000;i++) {
            const float v=.5f*std::sin(6.283185307179586*i/64)+.05f*std::sin(6.283185307179586*i/32);
            d->push({0,0,0,v,0},false);
        }
        const int strongest=int(std::max_element(d->spectrum.begin(),d->spectrum.end())-d->spectrum.begin());
        CHECK(d->balance[strongest]>.98f);
        CHECK(std::abs(d->fundamental-750.f)<.3f);
        CHECK(std::abs(d->thd-10.f)<.2f);
        CHECK(d->history.back().lufs> -99);
        CHECK(d->history.back().peak> -8);
        auto& last=d->surface.heights[(d->surface.cursor+Spectrum3D::rows-1)%Spectrum3D::rows];
        CHECK(*std::max_element(last.begin(),last.end())>.5f);
    }
    settings[M::Peak]=1;settings[M::Hold]=0;
    d->configure(settings);
    for(float f:{0.f,.9f,.9f,0.f}) d->push({0,0,f,f,0},false);
    CHECK(d->output.held[0]>1.f);
    for(int i=0;i<52000;++i) d->push({},false);
    CHECK(d->output.held[0]<.001f);
    CHECK(d->thd<0);
}

TEST_CASE("Meter settings, splitter and window actions do not edit the project","[scopes22]") {
    using M=ScopeStrip;
    auto c=makeSoftwareCanvas(960,702);
    Engine e;e.prepare(48000,128);e.setProject(scopeSession());Studio s(e);
    auto frame=Frame{&s};
    s.run(A::Scope);
    auto target=[&](A action,int row=-9) {
        paintFrame(*c,frame);
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& t) {
            return t.action==action && (row==-9 || t.row==row);
        });
        CAPTURE(int(action),row);
        REQUIRE(it!=s.targets.end());
        auto r=it->box;
        REQUIRE(s.hit(r.x+r.w*.5f,r.y+r.h*.5f).action==action);
        return r;
    };
    auto click=[&](A a,int i=-9) {
        auto b=target(a,i);
        s.press(b.x+b.w*.5f,b.y+b.h*.5f);s.release();
    };
    auto split=target(A::ScopeDivider,1);
    float w=s.scope.widths[1];
    s.press(split.x+3,22);s.move(split.x+33,22);s.release();
    CHECK(s.scope.widths[1]>w);
    click(A::Settings);click(A::ScopeSettings,1);
    REQUIRE(s.scope.settings);
    click(A::ScopeLayout,3);
    CHECK(s.scope.order.size()==9);
    click(A::ScopeModule,M::Input);click(A::ScopeModule,M::Harmonics);
    CHECK(s.scope.order.size()==11);
    click(A::Scope3D);
    click(A::ScopeOption,M::Style);
    CHECK(s.scope.values[M::Style]==1);
    click(A::ScopeCamera,2);
    CHECK(s.scope.camera.zoom>1);
    click(A::ScopeCamera,0);
    CHECK(s.scope.camera.zoom==1);
    click(A::Scope3D);
    click(A::ScopeOption,M::Peak);
    CHECK(s.scope.values[M::Peak]==1);
    click(A::ScopeFloat,M::Spectrum);click(A::ScopeFull,M::Spectrum);
    auto& host=s.scope.hosts[M::Spectrum];
    REQUIRE(host.full);host.restore();CHECK(host.open);CHECK_FALSE(host.full);
    click(A::ScopeFloat,M::Spectrum);
    CHECK_FALSE(host.open);
    click(A::ScopeFull,M::Spectrum);host.restore();CHECK_FALSE(host.open);
    click(A::ScopeSettings,0);click(A::Settings);
    CHECK_FALSE(s.settingsOpen);
    for(int i=0;i<M::Tiled;++i) target(A::ScopePane,i);
    const auto previous=s.targets.size();
    auto window=makeSoftwareCanvas(380,190);
    for(int i=0;i<=M::Tiled;++i) paintScopeWindow(*window,frame,i,98,115,false);
    CHECK(s.targets.size()==previous);
    auto pane=target(A::ScopePane,0);
    s.press(pane.x+5,pane.y+30,true);s.release();
    CHECK(s.scope.hosts[M::Phase].full);
    s.run(A::Scope);
    CHECK_FALSE(s.scope.hosts[M::Phase].open);
    CHECK_FALSE(s.dirty);CHECK(s.past.empty());
}

TEST_CASE("Narrow startup and legacy heights preserve personal layouts","[scopes22]") {
    using M=ScopeStrip;
    M sc;
    CHECK(sc.height==90);CHECK(sc.preset==0);CHECK_FALSE(sc.enabled(M::Waterfall));
    sc.choose(3);CHECK(sc.enabled(M::Waterfall));CHECK(sc.height==198);
    sc.choose(0);CHECK(sc.height==90);
    for(int height:{122,178}) {
        std::stringstream old;
        old<<"1 0 0 "<<height<<" 0 6 0 .115 1 .216 2 .252 3 .14 6 .162 7 .115";
        for(int i=0;i<M::Style;++i) old<<" "<<sc.values[i];
        for(float v:M::defaultSplits) old<<" "<<v;
        M loaded;
        REQUIRE(loaded.read(old,6));
        CHECK(loaded.height==(height==122?90:178));
    }
    sc.camera.drag(.25f,.07f,false);
    sc.camera.drag(-.3f,.14f,true);
    sc.camera.dolly(3);
    sc.values[M::Style]=2;
    std::stringstream saved;sc.write(saved);
    M back;
    REQUIRE(back.read(saved));
    CHECK(back.camera.valid());
    CHECK(std::abs(sc.camera.zoom-back.camera.zoom)<.00001f);
    CHECK(std::abs(sc.camera.x-back.camera.x)<.00001f);
    CHECK(back.values[M::Style]==2);
}

TEST_CASE("3D mesh bounds fit each surface and orbit leaves the project untouched","[scopes22]") {
    auto scene=std::make_unique<Spectrum3D>();
    auto& v=scene->parameters;
    for(float depth:{.67f,1.f,1.5f}) for(float height:{.30f,.55f,.95f}) for(float pitch:{4.f,35.f,89.f}) {
        v.depth=depth;v.height=height;
        auto cam=Spectrum3D::Camera{};
        cam.pitch=pitch;
        scene->setup(180,108,cam);
        for(float x:{-depth,depth}) for(float y:{-.5f*height,.5f*height}) for(float z:{-1.f,1.f}) {
            float d=3.36f+(v.sy*x-v.cy*z)*v.cp-y*v.sp;
            CHECK(std::abs(v.offsetX+v.sx*(v.cy*x+v.sy*z)/d)<=.941f);
            CHECK(std::abs(v.offsetY+v.syScale*(v.sp*(v.sy*x-v.cy*z)+v.cp*y)/d)<=.941f);
        }
    }
    Engine e;e.prepare(48000,128);e.setProject(scopeSession());Studio s(e);
    auto canvas=makeSoftwareCanvas(1440,900);
    s.scope.visible=true;s.scope.choose(3);
    paintFrame(*canvas,Frame{&s});
    auto target=std::find_if(s.targets.begin(),s.targets.end(),[](auto& t){return t.action==A::ScopeOrbit;});
    REQUIRE(target!=s.targets.end());const auto graph=target->box;
    const float x=graph.x+30,y=graph.y+30;
    s.press(x,y);s.move(x+20,y+15);s.release();
    CHECK(s.scope.camera.yaw> -40);CHECK(s.scope.camera.pitch>35);
    s.wheel(1,false,false);CHECK(s.scope.camera.zoom>1);
    s.press(x,y,false,true);s.release();CHECK(s.scope.camera.zoom==1);
    CHECK(s.scope.camera.yaw==-40);CHECK(s.past.empty());CHECK_FALSE(s.dirty);
}

TEST_CASE("3D inspection follows the projected time and frequency axes while orbiting","[probe23]") {
    auto scene=std::make_unique<Spectrum3D>();
    auto& p=scene->parameters;
    p.depth=1;p.height=.55f;p.span=128;p.closed=1;p.smooth=.45f;
    for(auto& row:scene->heights) row.fill(.5f);
    scene->cursor=3;
    scene->setup(620,345,{});
    CHECK_FALSE(bool(scene->pick(.5f,.5f)));
    scene->filled=192;
    for(float yaw:{-134.f,-40.f,28.f,139.f}) for(float reverse:{0.f,1.f}) {
        p.reverse=reverse;
        scene->setup(620,345,{yaw,48,.8f,.03f,-.04f});
        for(int age:{1,42,87,125}) for(int band:{1,50,108}) {
            const float x=1-2*age/127.f,z=(1-2*band/111.f)*(reverse?-1:1);
            const float d=3.36f+(p.sy*x-p.cy*z)*p.cp;
            float u=.5f*(1+p.offsetX+p.sx*(p.cy*x+p.sy*z)/d);
            float v=.5f*(1-p.offsetY-p.syScale*p.sp*(p.sy*x-p.cy*z)/d);
            const auto read=scene->pick(u,v);
            CAPTURE(yaw,age,band,reverse);
            REQUIRE(bool(read));
            CHECK(read.age==age);CHECK(read.row==(2-age+192)%192);CHECK(read.band==band);
        }
    }
    CHECK_FALSE(bool(scene->pick(-.2f,.5f)));
}

TEST_CASE("3D inspection holds raw dBFS and dominant bins separately from the display floor","[probe23]") {
    auto d=std::make_unique<ScopeAnalysis>(48000);
    for(int i=0;i<24000;++i) {
        float v=.5f*std::sin(6.283185307179586*937.5*i/48000);
        d->push({0,0,v,v,0},false);
    }
    const auto& slice=d->surface.readings[d->surface.cursor-1];
    auto peak=std::max_element(slice.begin(),slice.end(),[](auto a,auto b){return a.centiDb<b.centiDb;});
    CHECK(std::abs(peak->centiDb+602)<3);
    CHECK(peak->bin==80);
    CHECK(d->surface.filled==20);
    CHECK(std::abs(d->surface.hopSeconds-.025f)<.00001f);
}
