#include "ui/Paint.h"
#include "dsp/Chains.h"
#include "dsp/Devices.h"
#include <catch2/catch_test_macros.hpp>
#include <set>

using namespace ghovlz;

TEST_CASE("Docked EQ exposes graph, band selectors and editable controls under the curve","[fx-ui][dockeq]") {
    for(int width:{960,1366})for(auto view:{View::Arrangement,View::Mixer}) {
        CAPTURE(width,int(view));
        Engine e;e.prepare(48000,128);
        auto p=std::make_shared<Project>(Project::makeEmpty());
        Track track;track.id="gtr";
        track.devices={{"eq1","eq","EQ Eight"},{"v3","vst3","Kontakt 8"},{"v2","vst2","Legacy"}};
        p->tracks.push_back(track);e.setProject(p);Studio s(e);s.select(0,0);
        s.navigate(view);s.panel=1;s.mixRack=true;s.scope.visible=true;
        s.panelHeights[1]=s.mixHeight=width==960?158:233;
        auto canvas=makeSoftwareCanvas(width,width==960?620:820);
        auto target=[&](Action a,int sub,bool graph) {
            paintFrame(*canvas,Frame{&s});
            auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& h){
                return h.action==a && h.index==0 && h.sub==sub && (h.plot.w>0)==graph;
            });
            REQUIRE(it!=s.targets.end());
            auto b=it->box;
            REQUIRE(b.w>0);REQUIRE(b.h>0);
            auto hit=s.hit(b.x+b.w/2,b.y+b.h/2);
            CHECK(hit.action==a);CHECK(hit.sub==sub);
            return b;
        };
        auto point=target(Action::Parameter,12,true);
        for(int i=10;i<15;++i)CHECK(target(Action::Parameter,i,false).y>point.y+point.h);
        s.press(point.x+9,point.y+9);s.move(point.x+23,point.y+5);s.release();
        REQUIRE(e.device("eq1")->get("freq3")>400);
        CHECK(e.device("eq1")->get("gain3")>3);
        auto tab=target(Action::Page,1,false);
        s.press(tab.x+tab.w/2,tab.y+tab.h/2);s.release();
        auto enable=target(Action::Parameter,15,false);
        s.press(enable.x+enable.w/2,enable.y+enable.h/2);s.release();
        CHECK(e.device("eq1")->get("on4")==1);
        CHECK(target(Action::Parameter,17,true).y<enable.y);
    }
}

TEST_CASE("Reel to Console provides reachable controls for both processors","[colour]") {
    for(int width:{960,1440}) {
        CAPTURE(width);
        Engine engine;
        engine.prepare(48000,128);
        engine.setProject(std::make_shared<Project>(Project::makeEmpty()));
        Studio s(engine);
        s.run(Action::AudioTrack);
        auto& bank=factoryChains();
        auto it=std::find_if(bank.begin(),bank.end(),[](const auto& c){return c.name=="Reel to Console";});
        REQUIRE(it!=bank.end());
        s.applyChain(0,*it);
        s.navigate(View::Device);
        s.select(0);
        auto& chain=s.track(0)->devices;
        REQUIRE(chain.size()==2);
        CHECK(chain[0].type=="tape");
        CHECK(chain[1].type=="analog");
        auto canvas=makeSoftwareCanvas(width,width==960?620:900);
        for(int index=0;index<2;++index) {
            s.rack=index;
            paintFrame(*canvas,Frame{&s});
            std::set<int> found;
            for(const auto& hit:s.targets) if(hit.action==Action::Parameter && hit.index==index) {
                CAPTURE(index,hit.sub);
                const auto& b=hit.box;
                auto target=s.hit(b.x+b.w*.5f,b.y+b.h*.5f);
                CHECK(target.action==Action::Parameter);
                CHECK(target.index==index);
                CHECK(target.sub==hit.sub);
                CHECK(b.h>=20);
                found.insert(hit.sub);
            }
            CHECK(found.size()==engine.device(chain[index].id)->params.size());
        }
    }
}

TEST_CASE("Native effects expose their controls with usable targets in compact and desktop racks","[fx-ui]") {
    for(int width:{960,1440}) {
        auto canvas=makeSoftwareCanvas(width,width==960?620:900);
        Engine e;
        auto project=std::make_shared<Project>(Project::makeEmpty());
        Track t;t.id="effects";
        for(auto& type:nativeDeviceTypes()) if(isChainEffect(type) || type=="velocity" || type=="chord" || type=="arpeggiator") {
            DeviceState state;
            state.id="slot-"+type;state.type=type;state.name=deviceDisplayName(type);
            t.devices.push_back(state);
        }
        project->tracks.push_back(t);
        e.prepare(48000,128);e.setProject(project);
        Studio s(e);s.select(0);s.navigate(View::Device);
        for(int idx=0;idx<int(t.devices.size());++idx) {
            const auto& state=t.devices[idx];
            const auto* d=e.device(state.id);
            REQUIRE(d);
            CAPTURE(width,state.type);
            std::set<int> reached;
            int pages=state.type=="eq"?9:state.type=="dyn"?6:1;
            for(int page=0;page<pages;++page) {
                s.rack=idx;
                s.pages[state.id]=page;
                paintFrame(*canvas,Frame{&s});
                for(auto& h:s.targets) if(h.index==idx && h.action==Action::Parameter && h.plot.w==0) {
                    const auto b=h.box;
                    CAPTURE(page,h.sub,b.x,b.y,b.w,b.h);
                    CHECK(b.x>=0);
                    CHECK(b.y>=0);
                    CHECK(b.x+b.w<=canvas->width());
                    CHECK(b.y+b.h<=canvas->height()-26);
                    auto under=s.hit(b.x+b.w/2,b.y+b.h/2);
                    CHECK(under.action==h.action);
                    CHECK(under.sub==h.sub);
                    reached.insert(h.sub);
                }
            }
            // Saturator routes have a dedicated, already tested stage selector.
            if(state.type!="saturator") CHECK(reached.size()==d->params.size());
        }
    }
}

TEST_CASE("EQ graph drags change both axes in one undo and the footer opens audio setup","[fx-ui]") {
    auto project=std::make_shared<Project>(Project::makeEmpty());
    Track t;t.id="track";
    t.devices.push_back({"eq-id","eq","EQ Eight"});
    t.devices.push_back({"a-id","analog","Analog"});
    project->tracks.push_back(t);
    Engine e;e.prepare(48000,128);e.setProject(project);
    Studio s(e);s.select(0);s.navigate(View::Device);
    auto canvas=makeSoftwareCanvas(1440,900);
    const auto find=[&](Action action,int idx,int sub) {
        paintFrame(*canvas,Frame{&s});
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[&](const auto& h) {
            return h.action==action && h.index==idx && (sub<0 || h.sub==sub) &&
                (action!=Action::Parameter || h.plot.w>0);
        });
        REQUIRE(it!=s.targets.end());
        return it->box;
    };
    const auto point=find(Action::Parameter,0,12);
    s.press(point.x+9,point.y+9);
    s.move(point.x+39,point.y-5);
    s.release();
    CHECK(s.past.size()==1);
    CHECK(e.device("eq-id")->get("freq3")>400);
    CHECK(e.device("eq-id")->get("gain3")>3);
    s.run(Action::Undo);
    CHECK(e.device("eq-id")->get("freq3")==400);
    auto click=[&](Rect r){s.press(r.x+r.w/2,r.y+r.h/2);s.release();};
    click(find(Action::FocusDevice,1,-1));
    paintFrame(*canvas,Frame{&s});
    CHECK(s.rackSlots==1);CHECK(s.rack==1);
    click(find(Action::FocusDevice,1,-1));
    paintFrame(*canvas,Frame{&s});
    CHECK(s.rackSlots>=2);
    click(find(Action::AudioSetup,-1,-1));
    CHECK(s.settingsOpen);CHECK(s.audioPanel.open);
}

TEST_CASE("Optional native effect gallery","[.fx-gallery]") {
    auto* folder=std::getenv("GHOVLZ_FX_CAPTURES");
    if(!folder) SKIP("Set GHOVLZ_FX_CAPTURES to a local output directory");
    for(int width:{960,1440}) {
        auto canvas=makeSoftwareCanvas(width,width==960?620:900);
        auto p=std::make_shared<Project>(Project::makeShowcase());
        Engine e;e.prepare(48000,256);e.setProject(p);
        Studio s(e);
        s.select(0);s.navigate(View::Device);
        s.chainAppend=false;
        const std::vector<std::vector<std::string>> groups{
            {"tape","analog"},{"compressor","gate","limiter"},{"eq","dyn","filter"},
            {"delay","reverb","utility"},{"chorus","flanger","phaser"},
            {"clipper","transient","deesser"},{"crusher","imager","autopan"},
            {"velocity","chord","arpeggiator"},{"analyzer","saturator"}};
        int batch=0;
        for(const auto& group:groups) {
            EffectChain chain;chain.name="Effects";
            for(const auto& type:group) {
                DeviceState d;d.name=deviceDisplayName(type);d.type=type;chain.devices.push_back(d);
            }
            auto& devices=s.track(0)->devices;
            devices=chain.devices;
            for(auto& d:devices) d.id=s.p.newId("device");
            s.refresh(true);
            s.rack=0;
            e.play();
            float samples[512]{};
            for(int i=0;i<60;++i) e.process(samples,nullptr,256);
            for(int first=0;first<int(group.size());first+=std::max(1,s.rackSlots)) {
                s.rack=first;
                paintFrame(*canvas,Frame{&s});
                REQUIRE(canvas->savePng(std::string(folder)+"/fx-"+std::to_string(width)+"-"+std::to_string(batch)+"-"+std::to_string(first)+".png"));
            }
            ++batch;
        }
    }
}
