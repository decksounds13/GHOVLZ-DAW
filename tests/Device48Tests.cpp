#include "ui/Paint.h"
#include "dsp/Devices.h"
#include <catch2/catch_test_macros.hpp>
#include <set>

using namespace ghovlz;
namespace {
using A=Action;
auto session48(){
    auto p=std::make_shared<Project>(Project::makeEmpty());
    for(int k=0;k<18;++k){
        Track t;t.name=t.id="channel-"+std::to_string(k);
        if(k==2)t.type=TrackType::Group;
        if(k==3)t.type=TrackType::Return;
        if(k==0 || k==1)t.output="channel-2";
        if(k==0)for(std::string type:{"eq","compressor","saturator","tape","analog"}){
            DeviceState d{type+"-unit",type,deviceDisplayName(type)};
            if(type=="analog")d.params["bands"]=1;
            t.devices.push_back(std::move(d));
        }
        p->tracks.push_back(std::move(t));
    }
    return p;
}
Rect control(Studio& s,A a,int row=-2,int slot=-2){
    for(const auto& t:s.targets)if(t.action==a && (row==-2 || t.row==row) && (slot==-2 || slot==t.index))
        return t.box;
    return {};
}
}

TEST_CASE("Desktop device strips share the routed channel and protect label clicks","[devices48]"){
    Engine e;e.prepare(48000,256);e.setProject(session48());Studio s(e);
    auto canvas=makeSoftwareCanvas(1680,980);
    auto draw=[&](){paintFrame(*canvas,Frame{&s});};
    auto act=[&](A a,int row,float dy=0){
        const auto r=control(s,a,row);
        REQUIRE(r.w>1);
        const float x=r.x+r.w/2,y=r.y+r.h/2;
        REQUIRE(s.hit(x,y).action==a);
        s.press(x,y);
        if(dy)s.move(x,y+dy);
        s.release();draw();
    };
    s.select(0);s.scope.visible=s.showLibrary=true;s.navigate(View::Device);
    s.run(A::FocusDevice,0,4);draw();
    REQUIRE(control(s,A::Fader,0).w>0);
    CHECK(control(s,A::Solo,3).w==0);
    CHECK(control(s,A::Solo,18).w==0);
    CHECK(control(s,A::Arm).w==0);
    const auto before=s.past.size();
    act(A::Track,1);
    CHECK(s.row==1);CHECK(s.wideDevice.empty());CHECK(s.past.size()==before);
    CHECK(s.track(1)->output=="channel-2");
    act(A::Fader,0);
    CHECK(s.track(0)->volumeDb==0);CHECK(s.past.size()==before);
    act(A::Fader,0,12);
    CHECK(s.row==1);CHECK(s.track(0)->volumeDb<0);CHECK(s.track(1)->volumeDb==0);
    const float value=s.track(0)->volumeDb;
    act(A::Pan,0,-9);CHECK(s.track(0)->pan>0);
    act(A::Mute,0);CHECK(s.track(0)->mute);
    act(A::Solo,1);CHECK(s.track(1)->solo);
    s.navigate(View::Mixer);draw();
    CHECK(s.track(0)->volumeDb==value);CHECK(s.track(0)->output=="channel-2");
    CHECK(s.track(1)->solo);CHECK(s.track(0)->mute);CHECK(s.track(0)->pan>0);
    act(A::Mute,0);act(A::Solo,1);
    s.navigate(View::Device);draw();
    CHECK_FALSE(s.track(0)->mute);CHECK_FALSE(s.track(1)->solo);
    act(A::DeviceMixer,1);CHECK(control(s,A::Mute,0).w==0);
    act(A::DeviceMixer,0);CHECK(control(s,A::Mute,0).w>0);
    s.select(17);draw();
    CHECK(control(s,A::Track,17).w>0);CHECK(control(s,A::Track,18).w>0);
    act(A::Track,18);CHECK(s.track(s.row)==&s.p.master);
}

TEST_CASE("Expanded last Analog retains every control and adjacent insertion point","[devices48]"){
    Engine e;e.prepare(48000,128);e.setProject(session48());Studio s(e);
    s.select(0);s.scope.visible=s.showLibrary=true;s.navigate(View::Device);
    s.run(A::FocusDevice,0,4);
    for(auto [w,h]:{std::pair{960,702},{1000,710},{1280,720},{1440,900},{1680,980},{2560,1440}}){
        auto canvas=makeSoftwareCanvas(w,h);
        for(auto pref:{Studio::DeviceMix::Auto,Studio::DeviceMix::Show,Studio::DeviceMix::Hide}){
            CAPTURE(w,h,int(pref));
            s.deviceMix=pref;paintFrame(*canvas,Frame{&s});
            REQUIRE(s.rack==4);REQUIRE(s.rackSlots==1);
            CHECK(s.rackEdge(5)>w-12);
            CHECK((control(s,A::Mute,0).w>0)==(pref==Studio::DeviceMix::Show || (pref==Studio::DeviceMix::Auto && h>=900)));
            if(w>=1680)CHECK(s.rackLead>=1);
            if(w>=2560)CHECK(s.rackLead==2);
            std::set<int> ids;
            for(const auto& t:s.targets)if(t.action==A::Parameter && t.index==4){
                const auto b=t.box;
                CAPTURE(t.sub,b.x,b.y,b.w,b.h);
                CHECK(b.x>=s.rackEdge(4));CHECK(b.x+b.w<=s.rackEdge(5));
                CHECK(b.y>=s.rackArea.y);CHECK(b.y+b.h<=s.rackArea.y+s.rackArea.h+1);
                CHECK(b.w>=40);CHECK(b.h>=19);
                const auto under=s.hit(b.x+b.w/2,b.y+b.h/2);
                CHECK(under.action==t.action);CHECK(under.index==4);CHECK(under.sub==t.sub);
                ids.insert(t.sub);
            }
            CHECK(ids.size()==e.device("analog-unit")->params.size());
            s.movingDevice=true;s.my=s.rackArea.y+62;
            for(int i=4-s.rackLead;i<5;++i){
                const auto l=s.rackEdge(i),r=s.rackEdge(i+1);
                s.mx=l+12;CHECK(s.rackBoundary()==i);
                s.mx=r-12;CHECK(s.rackBoundary()==i+1);
                const auto gap=s.hit(l,s.my);
                CHECK(gap.action==A::BrowseInsert);CHECK(gap.index==i);
            }
            s.movingDevice=false;s.mx=s.my=-1;
        }
    }
}
