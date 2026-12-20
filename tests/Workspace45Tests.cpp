#include "ui/Paint.h"
#include "core/RtGuard.h"
#include "host/PluginHost.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <filesystem>
#include <chrono>
#include <cmath>
#include <algorithm>

using namespace ghovlz;
namespace {
using A=Action;
using Catch::Approx;
struct Arrange45 {
    Engine e;
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    Engine& setup() {
        p->metronome=p->loop=false;p->bpm=120;
        for(int i=0;i<3;++i) {
            Track t;t.id=t.name="track"+std::to_string(i);t.output="master";
            if(i==1)t.type=TrackType::Midi;
            p->tracks.push_back(t);
        }
        e.prepare(48000,128);e.setProject(p);return e;
    }
    Studio s{setup()};
    std::unique_ptr<Canvas> canvas=makeSoftwareCanvas(960,620);
    Arrange45(){s.panel=0;s.span=10;s.grid=2;s.left=0;}
    void paint(){paintFrame(*canvas,Frame{&s});}
    Target find(A a,int r=-999,int j=-999,int k=-999){
        paint();CAPTURE(int(a),r,j,k);
        for(auto& t:s.targets)if(t.action==a && (r==-999 || t.row==r) && (j==-999 || t.index==j) &&
            (k==-999 || t.sub==k))return t;
        FAIL("Missing target");return {};
    }
    void hit(Target t,bool right=false){
        const float x=t.box.x+t.box.w*.5f,y=t.box.y+t.box.h*.5f;
        if(!right)REQUIRE(s.hit(x,y).action==t.action);
        s.press(x,y,false,right);s.release();
    }
    float x(double q){return s.timeline.x+float(q*s.timeline.w/s.span);}
    float y(Target t){return t.box.y+t.box.h*.5f;}
    void edge(int r,int j,int side,double delta,bool shift=false){
        auto t=find(A::Trim,r,j,side);
        const float a=t.box.x+t.box.w*.5f,b=y(t);
        REQUIRE(s.hit(a,b).action==A::Trim);
        s.press(a,b,false,false,false,shift);s.move(a+x(delta)-x(0),b);s.release();
    }
    void audio(int row,std::string id,float sample=0.25f) {
        auto m=std::make_shared<Media>();m->channels=1;m->sampleRate=48000;m->id=id;m->interleaved.assign(240000,sample);
        p->media[id]=m;
        Clip c;c.mediaId=id;c.id=c.name=id;c.lengthQ=4;p->tracks[row].clips.push_back(c);
    }
};
}
namespace {
struct Temp45 {
    std::filesystem::path dir=std::filesystem::temp_directory_path()/("ghovlz-arr45-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ~Temp45(){std::error_code err;std::filesystem::remove_all(dir,err);}
};
void drag45(Arrange45& d,Target h,double delta,bool ctrl=false) {
    auto& s=d.s;
    const float a=h.box.x+h.box.w*.5f,b=h.box.y+(h.action==A::MoveClip?8:h.box.h*.5f);
    REQUIRE(s.hit(a,b).action==h.action);
    s.press(a,b,false,false,ctrl);s.move(a+float(delta*s.timeline.w/s.span),b);s.release();
}
}

TEST_CASE("Body drags retain timing, lead drags align and Alt bypasses snap","[arr45]") {
    for(int grid=0;grid<=5;++grid)for(int direction:{-1,1})for(bool copy:{false,true}) {
        Arrange45 d;auto& s=d.s;s.grid=grid;s.span=24;
        d.audio(0,"band");d.audio(2,"parallel");
        for(int r:{0,2}) {
            auto& c=s.track(r)->clips[0];c.startQ=8.071+r*.1;c.lengthQ=4;
            c.automation={{"track:"+s.track(r)->id+":gain",{{.5,-6,.42f},{2,-4}}}};
        }
        s.select(0,0);s.clipSelection.emplace(2,0);s.refresh();
        const double unit=s.step();
        const double delta=direction*(unit?std::ceil(4/unit)*unit+.24*unit:4.421);
        auto h=d.find(A::MoveClip,0,0,-1);
        drag45(d,h,delta,copy);
        REQUIRE(s.clipSelection.size()==2);
        for(auto [r,j]:s.clipSelection) {
            const auto& c=s.track(r)->clips[j];
            CHECK(c.startQ==Approx(8.071+r*.1+(unit?std::round(delta/unit)*unit:delta)).margin(2e-5));
            CHECK(c.automation[0].points[0].quarter==.5);
            CHECK(c.automation[0].points[0].curve==.42f);
            CHECK(s.track(r)->clips.size()==(copy?2:1));
        }
        s.run(A::Undo);CHECK(s.track(0)->clips[0].startQ==8.071);
        CHECK(s.track(2)->clips.size()==1);
    }
    Arrange45 d;auto& s=d.s;d.audio(0,"late");auto& c=s.track(0)->clips[0];
    c.startQ=1.113;s.refresh();
    auto h=d.find(A::MoveClip,0,0,1);drag45(d,h,1.03);
    REQUIRE(s.selected());CHECK(s.selected()->startQ==Approx(2.));
    h=d.find(A::MoveClip,0,0,1);s.altDown=true;drag45(d,h,-.319);
    CHECK(s.selected()->startQ==Approx(1.681).margin(.00001));
    s.altDown=false;h=d.find(A::MoveClip,0,0,-1);drag45(d,h,-.51);
    CHECK(s.selected()->startQ==Approx(1.181).margin(.00001));
}

TEST_CASE("Fade handle previews do not write until release, crossfade either way and recall","[arr45]") {
    for(bool incoming:{false,true}) {
        Arrange45 d;auto& s=d.s;d.audio(0,"a");d.audio(0,"b");
        auto& clips=s.track(0)->clips;clips[1].startQ=4;clips[1].offsetQ=1;
        clips[1].automation={{"track:track0:pan",{{.25,.2f},{1,.7f}}}};
        s.refresh();
        const auto act=incoming?A::FadeIn:A::FadeOut;const int j=incoming?1:0;
        auto h=d.find(act,0,j,-1);
        d.hit(h);CHECK(s.past.empty());
        const float x=h.box.x+h.box.w*.5f,y=d.y(h);
        const float dist=float((incoming?-1.:1.)*s.timeline.w/10);
        s.press(x,y);s.move(x+dist,y);REQUIRE(s.fadeDraft.size()==2);
        CHECK(clips[0].linkOut.peer.empty());CHECK(clips[1].offsetQ==1);CHECK(s.past.empty());
        d.paint();s.release();
        REQUIRE(clips[0].linkOut.peer=="b");REQUIRE(clips[1].linkIn.peer=="a");
        CHECK(clips[0].fadeOutQ==Approx(1.).margin(.00001));CHECK(clips[0].fadeOutQ==clips[1].fadeInQ);
        CHECK(clips[1].offsetQ==Approx(incoming?0.:1.).margin(.00001));
        CHECK(clips[1].automation[0].points[0].quarter+clips[1].startQ==Approx(4.25));
        REQUIRE(s.past.size()==1);
        Temp45 tmp;REQUIRE(d.p->saveToFolder(tmp.dir.string()));
        Project q;REQUIRE(q.loadFromFolder(tmp.dir.string()));
        auto& list=q.tracks[0].clips;CHECK(list[0].linkOut.peer==list[1].id);
        CHECK(list[0].fadeOutQ==Approx(clips[0].fadeOutQ));
        s.run(A::Undo);CHECK(s.track(0)->clips[0].lengthQ==4);
        CHECK(s.track(0)->clips[1].startQ==4);CHECK(s.track(0)->clips[1].offsetQ==1);
    }
}

TEST_CASE("Source boundaries, curve handle, Delete and cancellation protect the underlying clip","[arr45]") {
    Arrange45 d;auto& s=d.s;d.audio(0,"first");d.audio(0,"second");
    auto& list=s.track(0)->clips;list[1].startQ=4;list[1].offsetQ=.2;
    list[0].offsetQ=5.75;s.refresh();
    drag45(d,d.find(A::FadeOut,0,0,-1),1.);
    CHECK(list[0].fadeOutQ==Approx(.25));
    s.run(A::Undo);drag45(d,d.find(A::FadeIn,0,1,-1),-1.);
    CHECK(s.track(0)->clips[1].offsetQ==Approx(0.));
    CHECK(s.track(0)->clips[0].fadeOutQ==Approx(.2));
    s.run(A::Undo);
    drag45(d,d.find(A::FadeIn,0,0,-1),1.5);
    auto h=d.find(A::FadeIn,0,0,2);
    const float x=h.box.x+5,y=h.box.y+5;
    s.press(x,y);s.move(x,y+20);s.release();
    CHECK(s.track(0)->clips[0].bendIn==Approx(.4));
    s.clearFade();CHECK(s.track(0)->clips[0].fadeInQ==0);CHECK(s.track(0)->clips.size()==2);
    h=d.find(A::FadeIn,0,0,-1);
    s.press(h.box.x+6,d.y(h));s.move(h.box.x+52,d.y(h));s.finishFade(false);
    CHECK(s.fadeDraft.empty());CHECK(s.track(0)->clips[0].fadeInQ==0);
}

TEST_CASE("Trim and duplicate late audio with envelope preserve local values through save and undo","[arr45]") {
    Arrange45 d;d.audio(0,"take");auto& s=d.s;
    auto& c=s.track(0)->clips[0];c.startQ=.094;c.offsetQ=1;
    c.automation={{"track:track0:pan",{{1,.4f,.3f},{3,-.7f}}}};
    s.refresh();drag45(d,d.find(A::MoveClip,0,0,-1),.55);
    d.edge(0,0,1,.25,true);
    s.run(A::Duplicate);REQUIRE(s.selected());
    CHECK(s.selected()->startQ==Approx(4.594).margin(.00001));
    CHECK(s.selected()->automation[0].points[0].quarter==Approx(.75).margin(.00001));
    s.toggleActive();Temp45 tmp;REQUIRE(d.p->saveToFolder(tmp.dir.string()));
    Project q;REQUIRE(q.loadFromFolder(tmp.dir.string()));auto& clips=q.tracks[0].clips;
    REQUIRE(clips.size()==2);CHECK(clips[1].disabled);CHECK_FALSE(clips[0].disabled);
    CHECK(clips[1].offsetQ==Approx(1.25).margin(.00001));CHECK(clips[1].startQ==Approx(4.594));
    CHECK(clips[1].automation[0].points[0].curve==Approx(.3f));
    s.run(A::Undo);s.run(A::Undo);CHECK(s.track(0)->clips.size()==1);
}

TEST_CASE("Range edit affects only the selected interior and direct recording leaves one audible layer","[arr45]") {
    Arrange45 d;auto& s=d.s;d.audio(0,"before");s.refresh();s.select(0,0);
    s.timeSelection={1,3,0,0};s.timeDragged=true;
    s.run(A::Split);REQUIRE(s.track(0)->clips.size()==3);
    REQUIRE(s.selected());CHECK(s.selected()->startQ==1);CHECK(s.selected()->lengthQ==2);
    s.run(A::Undo);s.select(0,0);s.timeSelection={1,3,0,0};s.timeDragged=true;
    s.run(A::Cut);REQUIRE(s.track(0)->clips.size()==2);CHECK(s.track(0)->clips.back().offsetQ==3);
    REQUIRE(s.clipboard.clips.size()==1);CHECK(s.clipboard.clips[0].clip.lengthQ==2);
    s.run(A::Undo);
    auto& t=*s.track(0);t.arm=true;t.takeLanesEnabled=false;t.takes=t.clips;
    t.takes[0].id="raw";t.clips[0].takeId="raw";s.refresh();
    d.e.seek(1);s.run(A::Record);REQUIRE(d.e.recording());
    float in[256]{},out[256]{};
    for(int i=0;i<40;++i)d.e.process(out,in,128);
    s.run(A::Stop);
    REQUIRE(t.clips.size()==3);CHECK(t.takes.size()==1);CHECK(t.takes[0].lengthQ==4);
    CHECK(t.clips[0].startQ+t.clips[0].lengthQ==Approx(t.clips[2].startQ));
    CHECK(t.clips[1].startQ==Approx(t.clips[2].startQ+t.clips[2].lengthQ));
    s.run(A::Undo);REQUIRE(s.track(0)->clips.size()==1);CHECK(s.track(0)->clips.front().lengthQ==4);
}

TEST_CASE("Range crossfade is one edit with equal-power curves, reversible to a clean cut","[arr45]"){
    Arrange45 d;d.audio(0,"first");d.audio(0,"last");
    auto& s=d.s;auto& t=*s.track(0);
    t.clips[1].startQ=4;t.clips[1].offsetQ=1;
    s.refresh();s.timeSelection={3.5,4.5,0,0};s.timeDragged=true;
    s.fadeRange();
    REQUIRE(t.clips[0].linkOut.peer=="last");CHECK(t.clips[0].fadeOutQ==1);CHECK(t.clips[1].startQ==3.5);
    CHECK(s.past.size()==1);
    s.fadeFocus=A::FadeOut;s.fadeClip="first";s.clearFade();
    CHECK(t.clips[0].linkOut.peer.empty());CHECK(t.clips[0].lengthQ==t.clips[1].startQ);
    s.run(A::Undo);CHECK(s.track(0)->clips[0].fadeOutQ==1);s.run(A::Undo);CHECK(s.track(0)->clips[0].lengthQ==4);CHECK(s.track(0)->clips[1].startQ==4);
}

TEST_CASE("Clip disable survives rack publish and trim snapshots without muting the channel","[arr45]") {
    Arrange45 d;auto& s=d.s;d.audio(0,"tone");s.select(0,0);s.refresh();
    float out[256]{};
    auto level=[&]{
        d.e.seek(1);d.e.play();
        for(int i=0;i<5;++i)d.e.process(out,nullptr,128);
        return std::abs(out[200]);
    };
    REQUIRE(level()>.01f);
    s.toggleActive();CHECK_FALSE(s.track(0)->mute);CHECK(level()==0);
    d.edge(0,0,-1,-.5);CHECK(level()==0);
    s.toggleActive();CHECK(level()>.01f);
}
TEST_CASE("New MIDI clip is bounded by selection and never overlaps a neighbour","[arr45]"){
    Arrange45 d;auto& s=d.s;s.select(1);
    s.timeSelection={1,2.5,1,1};s.timeDragged=true;s.run(A::NewClip,3);
    REQUIRE(s.selected());CHECK(s.selected()->lengthQ==1.5);
    d.e.seek(1.5);s.run(A::NewClip,3);CHECK(s.track(1)->clips.size()==1);
}

TEST_CASE("Individual divider hit areas, proportional scaling, scroll and project round trip","[keys46]"){
    Arrange45 d;auto& s=d.s;
    d.canvas=makeSoftwareCanvas(1440,1080);d.audio(0,"wave");s.select(0,0);
    s.trackHeight=60;
    auto resize=[&](int row,float x,float dy){
        auto h=d.find(A::TrackHeight,row);
        float y=d.y(h);REQUIRE(s.hit(x,y).action==A::TrackHeight);
        s.press(x,y);s.move(x,y+dy);d.paint();s.release();
    };
    auto check=[&](float scale){
        for(int i=0;i<3;++i)CHECK(d.find(A::Track,i).box.h==Approx(60*(i+1)*scale).margin(.01));
    };
    d.paint();resize(1,s.headers.x+22,60);resize(2,d.x(8),120);check(1);
    auto weights=d.p->laneWeights;
    s.altDown=true;s.mx=d.x(1);s.my=s.timeline.y+30;
    const float amount=std::log(1.5f)/std::log(1.14f);
    s.wheel(amount,false,false);check(1.5f);
    resize(1,d.x(1),30);CHECK(d.find(A::Track,1).box.h==Approx(210).margin(.01));
    resize(1,d.x(1),-30);check(1.5f);
    s.wheel(-amount,false,false);check(1);
    for(int j=0;j<5;++j){s.wheel(-5,false,false);d.paint();s.wheel(5,false,false);d.paint();}
    check(1);
    CHECK(s.past.empty());REQUIRE(s.selected());CHECK(s.selected()->startQ==0);CHECK(s.selected()->lengthQ==4);
    s.run(A::OptimizeHeight);CHECK(d.find(A::Track,1).box.h==Approx(d.find(A::Track,0).box.h));
    s.run(A::OptimizeHeight);check(1);
    Temp45 tmp;REQUIRE(d.p->saveToFolder(tmp.dir.string()));
    Project q;REQUIRE(q.loadFromFolder(tmp.dir.string()));
    CHECK(q.laneWeights==s.p.laneWeights);s.reset(std::move(q));s.panel=0;check(1);
    for(int i=0;i<20;++i){Track t;t.name=t.id="extra"+std::to_string(i);s.p.tracks.push_back(t);}
    s.refresh();d.paint();s.run(A::TrackScroll,6);d.paint();REQUIRE(s.first==6);
    resize(6,d.x(3),56);CHECK(d.find(A::Track,6).box.h==Approx(116).margin(.01));
    CHECK(d.find(A::Track,7).box.h==Approx(60).margin(.01));
    s.run(A::TrackScroll,-6);check(1);
    s.p.tracks[0].type=TrackType::Group;s.p.tracks[1].output=s.p.tracks[0].id;
    s.p.tracks[0].folded=true;d.paint();
    REQUIRE(std::none_of(s.targets.begin(),s.targets.end(),[](auto& t){return t.action==A::TrackHeight && t.row==1;}));
    s.p.tracks[0].folded=false;check(1);
}

TEST_CASE("Take and automation details can be sized independently","[keys46]"){
    Arrange45 d;auto& s=d.s;d.canvas=makeSoftwareCanvas(1440,980);
    d.audio(0,"wave");s.select(0,0);auto& t=*s.track(0);
    t.takes=t.clips;t.takes[0].id="raw";s.run(A::ToggleTakes,0);
    REQUIRE(s.takesOpen);
    auto detail=[&](){
        d.paint();REQUIRE(s.detailSizes.size()==1);
        auto grip=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& g){return g.action==A::TrackHeight && g.laneId==s.detailSizes[0].id;});
        REQUIRE(grip!=s.targets.end());const auto old=s.detailSizes[0].height;
        const float x=d.x(2),y=d.y(*grip);REQUIRE(s.hit(x,y).action==A::TrackHeight);s.press(x,y);s.move(x,y+25);s.release();d.paint();
        CHECK(s.detailSizes[0].height==Approx(old+25).margin(.01));
    };
    s.trackHeight=80;detail();s.run(A::ToggleTakes,0);s.run(A::ToggleAutomation);detail();
    CHECK(s.p.laneWeights.size()==2);CHECK(t.takes.size()==1);CHECK(t.clips[0].lengthQ==4);
}

TEST_CASE("Single lane record is the new default and take mode remains opt in","[keys46]"){
    Arrange45 d;auto& s=d.s;
    CHECK_FALSE(s.track(0)->takeLanesEnabled);CHECK_FALSE(s.track(1)->takeLanesEnabled);
    s.select(0);s.track(0)->arm=true;s.refresh();
    s.run(A::Record);REQUIRE(d.e.recording());
    float in[256]{},out[256]{};for(int i=0;i<60;++i)d.e.process(out,in,128);s.stop();
    REQUIRE(s.track(0)->clips.size()==1);CHECK(s.track(0)->takes.empty());CHECK_FALSE(s.takesOpen);
    s.track(1)->takeLanesEnabled=true;
    Temp45 tmp;REQUIRE(d.p->saveToFolder(tmp.dir.string()));Project q;REQUIRE(q.loadFromFolder(tmp.dir.string()));
    REQUIRE(q.tracks[0].clips.size()==1);CHECK_FALSE(q.tracks[0].takeLanesEnabled);CHECK(q.tracks[1].takeLanesEnabled);
    s.run(A::Undo);CHECK(s.track(0)->clips.empty());
}

TEST_CASE("MIDI chop, join, zoom and select inverse preserve undo","[keys46]"){
    Arrange45 d;auto& s=d.s;Clip c;c.id="piano";c.notes={{.125,1,60,.8f},{2,.5,72,.4f}};
    s.track(1)->clips={c};s.select(1,0);s.navigate(View::Piano);d.paint();
    s.noteSelection={0};s.pianoGrid=0;s.frameNotes(false);CHECK(s.pianoSpan<2);s.frameNotes(true);CHECK(s.pianoSpan==4);
    s.keyNotes(A::Split);CHECK(s.selected()->notes.size()==6);CHECK(s.noteSelection.size()==5);
    s.keyNotes(A::JoinNotes);CHECK(s.selected()->notes.size()==2);CHECK(s.selected()->notes[0].lengthQ==1);
    s.keyNotes(A::SelectAll);CHECK(s.noteSelection==std::set<int>{1});
    s.run(A::Undo);REQUIRE(s.selected());CHECK(s.selected()->notes.size()==6);
}

TEST_CASE("Selection playback stops on the selected sample despite a shorter transport loop","[keys46]"){
    Arrange45 d;d.audio(0,"stereo");d.p->loop=true;d.p->loopEnd=.01;d.s.refresh();
    float out[256]{};d.e.playSelection(.005,.015);
    d.e.process(out,nullptr,128);CHECK(d.e.playing());d.e.process(out,nullptr,128);
    CHECK_FALSE(d.e.playing());CHECK(d.e.playhead()==Approx(.015).margin(1./24000));
    d.e.play();d.e.process(out,nullptr,128);CHECK(d.e.playing());d.e.stop();
}

TEST_CASE("Adaptive lines use absolute musical ticks across zoom, meters and partial scroll","[grid50]") {
    Arrange45 d;auto& s=d.s;s.grid=ArrangeGrid::automatic;
    s.timeline={100,100,1173,500};
    for(auto [count,base]:{std::pair{4,4},{3,4},{7,8},{6,8}}){
        s.p.numerator=count;s.p.denominator=base;
        for(bool triplet:{false,true}){
            s.gridTriplet=triplet;
            double last=1.e9;
            for(double span:{1024.,256.,128.,64.,32.,16.,8.,4.,2.,1.,.5,.25}){
                s.span=span;
                auto grid=s.arrangeGrid();
                CAPTURE(count,base,triplet,span,grid.base);
                CHECK(s.step()<=last);last=s.step();
                CHECK(s.step()==grid.unit());
                CHECK(grid.unit()*grid.pixels>=11.99);
                if(!triplet)CHECK((ArrangeGrid::multiple(grid.base,grid.bar) || ArrangeGrid::multiple(grid.bar,grid.base)));
                for(double left:{0.,4.093,315.371,8192.17}){
                    s.left=left;int n=0;
                    grid.ticks(left,left+span,[&](double q,ArrangeGrid::Rank rank){
                        CHECK(q>=left-1e-8);CHECK(q<left+span);
                        CHECK(s.snap(q+grid.unit()*.49)==Approx(q).margin(1.e-7));
                        if(q>0)CHECK(s.snap(q-grid.unit()*.49)==Approx(q).margin(1.e-7));
                        if(n++==1){
                            const float x=s.timeline.x+float((q-left)*grid.pixels);
                            auto r=s.gridRange(x,x,0);
                            CHECK(r.first==Approx(q).margin(1e-6));
                            CHECK(r.end-r.first==Approx(s.step()).margin(1e-6));
                        }
                        CHECK((rank==ArrangeGrid::Bar)==ArrangeGrid::multiple(q,grid.bar));
                    });
                    CHECK(n>=2);CHECK(n<110);
                }
            }
            CHECK(s.arrangeGrid().base==ArrangeGrid::finest);
        }
    }
    s.p.numerator=4;s.p.denominator=4;s.gridTriplet=false;s.span=16;
    const auto before=s.step();const auto piano=s.pianoStep();
    s.gridCommand(1);CHECK(s.step()==before*.5);
    s.gridCommand(2);CHECK(s.step()==before);
    s.gridCommand(5);s.span=.5;CHECK(s.step()==before);
    s.gridCommand(1);CHECK(s.step()==before*.5);
    s.gridCommand(3);CHECK(s.step()==Approx(before/3));
    s.gridCommand(4);CHECK(s.step()==0);CHECK(s.snap(7.128)==7.128);
    s.gridCommand(5);CHECK(s.step()==0);
    s.gridCommand(4);CHECK(s.step()==Approx(1./96.));
    s.altDown=true;CHECK(s.snap(7.128)==7.128);
    s.altDown=false;CHECK(s.pianoStep()==piano);
    s.gridCommand(5);s.span=1000000;
    auto fixed=s.arrangeGrid();int drawn=0;
    fixed.ticks(101.,101.+s.span,[&](double q,auto){++drawn;CHECK(s.snap(q)==Approx(q));});
    CHECK(drawn<=235);CHECK(drawn>0);
}
TEST_CASE("Clip automation at a late origin, selection and trim share the Arrange lines","[grid50]") {
    Arrange45 d;auto& s=d.s;s.grid=ArrangeGrid::automatic;s.span=4.5;s.left=.071;
    d.audio(0,"late");
    s.track(0)->clips[0].startQ=.213;s.track(0)->clips[0].lengthQ=3.5;
    s.select(0,0);s.refresh();s.automationOpen=true;s.clipAutomation=true;
    auto lane=d.find(A::AutomationLane,0);
    const double u=s.step(),at=std::round(1.55/u)*u;
    auto x=[&](double q){return s.timeline.x+float((q-s.left)*s.timeline.w/s.span);};
    s.press(x(at+.29*u),d.y(lane));s.release();
    REQUIRE(s.selected());REQUIRE(s.selected()->automation.size()==1);
    CHECK(s.selected()->automation[0].points[0].quarter+s.selected()->startQ==Approx(at));
    s.run(A::Undo);s.automationOpen=false;d.paint();
    double end=.213+3.5;
    d.edge(0,0,-1,-.612);
    CHECK(s.track(0)->clips[0].lengthQ+.213==Approx(s.snap(end-.612)));
    s.run(A::Undo);
    CHECK(s.track(0)->clips[0].lengthQ==3.5);
    s.select(0,0);s.e.seek(at+.29*u);s.run(A::Split);
    REQUIRE(s.track(0)->clips.size()==2);
    CHECK(s.track(0)->clips[1].startQ==Approx(at));
    CHECK(s.track(0)->clips[1].offsetQ==Approx(at-.213));
}

TEST_CASE("One-cell deep trims, odd-meter locks and triplet loop drags","[grid50]") {
    Arrange45 d;auto& s=d.s;s.grid=ArrangeGrid::automatic;s.span=.25;
    d.audio(0,"short");s.track(0)->clips[0].lengthQ=.125;
    s.select(0,0);s.refresh();d.paint();
    REQUIRE(s.step()==1./64.);
    d.edge(0,0,-1,-.111);
    CHECK(s.selected()->lengthQ==Approx(1./64.));
    s.run(A::Undo);
    s.gridCommand(3);
    auto ruler=d.find(A::Seek);
    auto x=d.x(s.step()*3),y=ruler.box.y+6;
    s.press(x,y);s.move(d.x(s.step()*4),y);s.release();
    CHECK(s.p.loop);CHECK(s.p.loopStart==Approx(3./96.));CHECK(s.p.loopEnd==Approx(4./96.));
    s.grid=0;s.p.numerator=3;s.p.denominator=4;s.gridTriplet=false;
    s.gridCommand(1);CHECK(s.arrangeGrid().label()=="3/8");
}
