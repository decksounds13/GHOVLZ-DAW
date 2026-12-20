#include "ui/Paint.h"
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
using namespace ghovlz;
namespace {
struct ChartFile {
    std::filesystem::path path=std::filesystem::temp_directory_path()/("ghovlz-tab-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".ghtab.json");
    ~ChartFile(){std::error_code ec;std::filesystem::remove(path,ec);}
};
}
TEST_CASE("Guitar tab uses the current quarter including rests, backwards seeks and repeated loops","[guitar]"){
    ChartFile f;
    std::string json=R"({"format":"GHOVLZ-TAB-1","title":"Cover","tuning":[38,45,50,55,59,64],"sections":[[4,"Verse"],[8,"End"]],"parts":[{"name":"Left","events":[[4,1,[-1,1,3,3,-1,-1],"Bb5","PM"],[8,0.5,[0,0,0,-1,-1,-1],"D5"]]},{"name":"Right","events":[[4,1,[-1,-1,7,-1,10,-1],"A"]]}]})";
    std::ofstream(f.path)<<json;
    GuitarTab b;std::string error;
    REQUIRE(b.load(f.path.string(),error));
    CHECK(b.section(3.99)==-1);
    CHECK(b.section(8)==1);
    CHECK(b.parts[0].active(4)==0);
    CHECK(b.parts[0].active(5)==-1);
    CHECK(b.parts[0].active(8.2)==1);
    CHECK(b.parts[0].active(4.99)==0);
    CHECK(b.parts[0].hits[0].fingers()==Grip{0,1,3,3,0,0});
    CHECK(b.parts[1].hits[0].fingers()[4]==4);
    for(auto [a,c]:{std::pair{"1,3,3","1,25,3"},std::pair{"8,0.5","4.1,0.5"},std::pair{"38,45","45,38"}}) {
        std::string bad=json;bad.replace(bad.find(a),std::string(a).size(),c);
        std::ofstream(f.path)<<bad;
        CHECK_FALSE(b.load(f.path.string(),error));
        CHECK(b.parts.size()==2);
        CHECK(b.tuning[0]==38);
    }
}
TEST_CASE("Pitched Assistant chords keep their timing, open strings and a playable grip","[guitar]"){
    GuitarTab b;std::string msg;
    std::vector<Note> notes={{0,1,40},{.01,.95,47},{.02,.98,52},{1,1,64},{2,1,105}};
    REQUIRE(b.phrase(notes,11,4,true,msg));
    CHECK(b.parts.size()==1);
    auto& p=b.parts[0];
    REQUIRE(p.hits.size()==2);
    CHECK(p.hits[0].q==11);
    CHECK(p.hits[0].frets==Grip{0,2,2,-1,-1,-1});
    CHECK(p.hits[1].frets[5]==0);
    CHECK(p.active(12)==1);
    CHECK(p.active(13)==-1);
    CHECK(msg.find("4 of 5")!=std::string::npos);
    CHECK_FALSE(b.phrase({},0,2,false,msg));
    CHECK(b.phrase(notes,17,4,true,msg));
    CHECK(b.parts.size()==1);
    CHECK(b.parts[0].hits[0].q==17);
}
TEST_CASE("Guitar dock resizes independently and follows part, seek, zoom and section controls","[guitar]"){
    for(int width:{960,1366}){
        Engine e;e.prepare(48000,128);auto p=std::make_shared<Project>(Project::makeShowcase());e.setProject(p);
        Studio s(e);s.navigate(View::Arrangement);s.panel=1;s.panelHeights[1]=210;
        auto canvas=makeSoftwareCanvas(width,width==960?620:820);
        s.run(Action::Panel,4);REQUIRE(s.panel==4);
        paintFrame(*canvas,Frame{&s});
        std::string msg;
        REQUIRE(s.guitar.phrase({{0,1,45},{2,1,47}},4,4,true,msg));
        REQUIRE(s.guitar.phrase({{0,1,50},{2,1,52}},4,4,false,msg));
        s.guitar.parts[0].generated=false;s.guitar.parts[1].generated=false;
        p->tracks[0].name="Left";p->tracks[1].name="Right";
        s.guitar.parts[0].name="Left";s.guitar.parts[1].name="Right";
        s.select(0);CHECK(s.guitar.part==0);
        s.select(1);CHECK(s.guitar.part==1);
        s.guitar.sections={{4,"A"},{6,"B"}};
        s.run(Action::GuitarPart,0);e.seek(4);
        paintFrame(*canvas,Frame{&s});
        REQUIRE(s.dock.h>=204);
        REQUIRE(s.guitarCursor>s.dock.x);
        s.run(Action::GuitarSound,1);
        paintFrame(*canvas,Frame{&s});
        for(int index:{0,1,2,4,5,6})
            CHECK(std::any_of(s.targets.begin(),s.targets.end(),[&](auto& t){return t.action==Action::GuitarSound && t.row==index;}));
        s.run(Action::GuitarSound,1);
        paintFrame(*canvas,Frame{&s});
        auto a=s.guitarPixels;
        s.run(Action::GuitarZoom,1);
        paintFrame(*canvas,Frame{&s});
        CHECK(s.guitarPixels>a);
        s.press(float(s.guitarCursor+2*s.guitarPixels),s.dock.y+91);
        CHECK(std::abs(e.playhead()-6)<.001);
        s.run(Action::GuitarPart,1);
        CHECK(s.guitar.part==1);CHECK(s.row==1);
        s.run(Action::GuitarSection,0);
        CHECK(std::abs(e.playhead()-4)<.001);
        CHECK(s.panelHeights[1]==210);
        REQUIRE(s.guitarRealistic);CHECK(s.guitarWood==0);
        s.run(Action::GuitarNeck,5,0);CHECK_FALSE(s.guitarRealistic);
        s.run(Action::GuitarNeck,0);
        paintFrame(*canvas,Frame{&s});
        auto it=std::find_if(s.targets.begin(),s.targets.end(),[](auto& h){return h.action==Action::GuitarNeck&&h.row==5&&h.index==1;});
        REQUIRE(it!=s.targets.end());
        s.press(it->box.x+4,it->box.y+5);
        CHECK(s.guitarRealistic);
        CHECK(s.guitar.part==1);
        CHECK(s.guitarSpan==3);
        CHECK(std::abs(e.playhead()-4)<.001);
        s.run(Action::GuitarNeck,2,2);
        s.run(Action::GuitarNeck,5,0);
        CHECK_FALSE(s.guitarRealistic);
        CHECK(s.guitarWood==2);
        s.run(Action::Panel,4);CHECK(s.panel==0);
    }
}
TEST_CASE("Studio neck presets map guitar and bass, and restore the exact chart grips","[guitar]"){
    GuitarTab g;std::string info;
    g.tuning={38,45,50,55,59,64};
    REQUIRE(g.phrase({{0,1,38},{0,1,45},{0,1,50},{2,1,55}},4,4,true,info));
    const auto initial=g.parts[0].hits;
    for(int i=0;i<int(neckSetups().size());i++){
        CAPTURE(i);
        REQUIRE(g.changeNeck(i,info));
        CHECK(g.strings()==neckSetups()[i].tuning);
        for(auto& h:g.parts[0].hits){
            REQUIRE(h.frets.size()==g.strings().size());
            REQUIRE(h.fingers().size()==h.frets.size());
            for(size_t n=0;n<h.frets.size();n++)if(h.frets[n]>=0){
                int pitch=h.frets[n]+g.strings()[n];
                CHECK((pitch==38||pitch==45||pitch==50||pitch==55));
            }
        }
        CHECK(g.changeNeck(-1,info));
        REQUIRE(g.parts[0].hits.size()==initial.size());
        CHECK(g.parts[0].hits[0].frets==initial[0].frets);
    }
    GuitarTab b;
    REQUIRE(b.changeNeck(8,info));
    REQUIRE(b.phrase({{0,1,23},{1,1,26}},0,2,false,info));
    REQUIRE(b.parts[0].hits[0].frets[0]==0);
    CHECK_FALSE(b.changeNeck(0,info));
    CHECK(b.strings().size()==5);
}


#include "dsp/Devices.h"
#include "dsp/Presets.h"
TEST_CASE("Sampler plays actual multi-sampled guitars, polyphony, note offsets and panic","[guitar]"){
    const auto& bank=factoryPresets("sampler");
    REQUIRE(bank.size()>=6);
    auto play=[&](int preset,bool bass,bool high){
        auto d=createDevice("sampler");
        for(auto& [key,value]:bank[preset].params) d->set(key,value);
        d->prepare(48000,4096);
        AudioBuffer a(2,4096);
        MidiBuffer m;
        if(high)m.add(301,0x90,64,94);
        if(bass)m.add(91,0x90,40,110);
        d->process(a,m);
        REQUIRE(m.events.empty());
        REQUIRE(a.peak()>.005f);
        CHECK(std::all_of(a.ch(0),a.ch(0)+(bass?91:301),[](float f){return f==0;}));
        CHECK(std::equal(a.ch(0),a.ch(0)+4096,a.ch(1)));
        auto result=a.data;
        a.clear();d->allNotesOff();d->process(a,m);CHECK(a.peak()==0);
        return result;
    };
    auto guitar=play(1,true,true);
    auto nylon=play(2,true,true);
    CHECK(guitar!=nylon);
    for(int p=1;p<=5;p++){
        auto chord=play(p,true,true),low=play(p,true,false),high=play(p,false,true);
        float diff=0;
        for(size_t i=0;i<chord.size();++i) diff=std::max(diff,std::abs(chord[i]-low[i]-high[i]));
        CHECK(diff<1e-5f);
    }
}
TEST_CASE("Guitar monitor chases held grips, follows loops and stays out of the rack and take","[guitar]"){
    auto p=std::make_shared<Project>(Project::makeEmpty());
    p->metronome=false;p->loop=true;p->loopStart=4;p->loopEnd=5;p->bpm=120;
    Track armed;armed.id="di";armed.output="master";armed.type=TrackType::Midi;armed.arm=true;
    p->tracks.push_back(armed);
    Engine e;e.prepare(48000,128);e.setProject(p);
    Studio s(e);s.navigate(View::Arrangement);s.panel=4;
    std::string info;
    REQUIRE(s.guitar.phrase({{0,.8,40},{0,.8,47},{0,.8,52}},4,1,true,info));
    auto strokes=s.guitar.strokes();
    REQUIRE(strokes.size()==1);CHECK(strokes[0].count==3);
    s.guitar.parts[0].hits[0].touch="PM";
    CHECK(s.guitar.strokes()[0].end<=4.2);
    s.guitar.parts[0].hits[0].touch.clear();
    s.run(Action::GuitarSound,0);
    REQUIRE(e.tabMonitor.active());CHECK(e.playing());CHECK(e.playhead()==4);
    const int hits=rtGuardHits();
    auto peak=[&](int blocks){
        float high=0;std::array<float,256> output{};
        for(int k=0;k<blocks;++k) {
            e.process(output.data(),nullptr,128);
            for(float x:output) high=std::max(high,std::abs(x));
        }
        return high;
    };
    CHECK(peak(40)>.005f);
    s.run(Action::GuitarSound,2,1);
    CHECK(s.guitarSoundName()=="Pluck Wire");
    CHECK(peak(32)>.001f);
    s.run(Action::GuitarSound,4,1);
    CHECK(s.guitarSoundName()!="Pluck Wire");
    s.run(Action::GuitarSound,2,0);
    e.seek(4.4);CHECK(peak(24)>.005f);
    e.seek(4.999);CHECK(peak(24)>.005f);
    CHECK(e.playhead()<4.3);
    CHECK(rtGuardHits()==hits);
    s.run(Action::GuitarSound,6);
    CHECK_FALSE(p->tracks[0].solo);CHECK(p->tracks[0].devices.empty());
    s.run(Action::Panel,4);CHECK_FALSE(e.tabMonitor.active());
    peak(4);CHECK(peak(5)==0);
    s.run(Action::Panel,4);s.run(Action::GuitarSound,0);
    REQUIRE(e.tabMonitor.active());
    e.setRecording(true);REQUIRE(e.recording());
    CHECK_FALSE(e.tabMonitor.active());CHECK(peak(10)==0);
    s.run(Action::GuitarSound,0);CHECK_FALSE(e.tabMonitor.active());
    e.stop();CHECK_FALSE(e.tabMonitor.active());
}

TEST_CASE("Direct guitar rotates four picks, switches dynamics and follows the source timebase","[guitar]"){
    auto sampler=createDevice("sampler");
    auto& presets=factoryPresets("sampler");
    auto match=std::find_if(presets.begin(),presets.end(),[](const auto& p){return p.name=="Clean DI Guitar";});
    REQUIRE(match!=presets.end());
    for(auto& [id,value]:match->params) sampler->set(id,value);
    REQUIRE(sampler->get("map")==3);
    sampler->prepare(48000,4096);
    auto hit=[&](int note,int velocity) {
        AudioBuffer a(2,4096);
        MidiBuffer midi;
        sampler->allNotesOff();midi.add(0,0x90,note,velocity);sampler->process(a,midi);
        REQUIRE(a.peak()>.001f);
        REQUIRE(a.peak()<1.f);
        return a.data;
    };
    auto one=hit(40,99),two=hit(40,99),three=hit(40,99),four=hit(40,99);
    CHECK(one!=two);CHECK(two!=three);CHECK(three!=four);CHECK(four!=one);
    CHECK(one==hit(40,99));
    sampler->prepare(48000,4096);
    auto quiet=hit(40,92);
    float diff=0;
    for(int i=0;i<4096;i++) diff=std::max(diff,std::abs(quiet[i]*99.f/92.f-one[i]));
    CHECK(diff>.01f);
    for(int note:{28,36,38,40,43,48,52,55,59,61,64,67,71,72,74,77,80,82,85,88}) hit(note,118);
    sampler->prepare(96000,4096);
    auto twice=hit(40,99);
    diff=0;
    for(int i=120;i<2048;i++)diff=std::max(diff,std::abs(one[i]-twice[2*i]));
    CHECK(diff<1e-6f);
}
TEST_CASE("Tab amp is optional, monitor-only and installed after the DI sampler","[guitar]"){
    struct Amp : Device {
        int calls=0;
        bool silentMidi=true;
        void prepare(double,int) override {}
        void process(AudioBuffer& a,MidiBuffer& m) override {
            ++calls;
            silentMidi&=m.events.empty();
            for(int side=0;side<2;side++) for(int i=0;i<a.frames;i++) a.ch(side)[i]*=-2;
        }
    };
    auto feed=[]{
        auto guitar=createDevice("sampler");
        guitar->set("map",3);
        return guitar;
    };
    auto fx=std::make_shared<Amp>();
    fx->prepare(48000,256);
    TabMonitor dry,amped;
    TabStroke stroke;stroke.q=0;stroke.end=1;stroke.pitch[0]=40;stroke.count=1;
    REQUIRE(dry.start(feed(),{stroke},48000,256));
    REQUIRE(amped.start(feed(),{stroke},48000,256,fx));
    float delta=0,level=0;
    for(int i=0;i<20;i++){
        float a[512]{},b[512]{};
        dry.mix(a,256,i*256./24000,24000);amped.mix(b,256,i*256./24000,24000);
        for(int k=0;k<512;k++){
            level=std::max(level,std::abs(a[k]));
            delta=std::max(delta,std::abs(a[k]*2+b[k]));
        }
    }
    CHECK(level>.01f);CHECK(delta<1e-5f);
    CHECK(fx->calls==20);CHECK(fx->silentMidi);
    amped.stop();float last[512]{};amped.mix(last,256,.5,24000);
    CHECK(fx->calls==20);
}
TEST_CASE("Unavailable track NAM never masquerades as an amped DI","[guitar]"){
    auto p=std::make_shared<Project>(Project::makeEmpty());
    Track g;g.name="Guitar R";g.type=TrackType::Audio;g.id="right";g.output="master";
    p->tracks.push_back(g);
    Engine e;e.prepare(48000,128);e.setProject(p);
    Studio s(e);s.navigate(View::Arrangement);s.panel=4;s.select(int(p->tracks.size())-1);
    std::string info;
    REQUIRE(s.guitar.phrase({{0,.8,40}},4,1,true,info));
    s.run(Action::GuitarSound,4,3);
    CHECK(s.guitarSoundName()=="DI + Track NAM");
    s.run(Action::GuitarSound,0);
    CHECK_FALSE(e.tabMonitor.active());CHECK_FALSE(e.playing());
    CHECK(s.status.find("NAM")!=std::string::npos);
    s.run(Action::GuitarSound,4,-1);
    CHECK(s.guitarSoundName()=="Clean DI Guitar");
    s.run(Action::GuitarSound,0);
    REQUIRE(e.tabMonitor.active());
    s.run(Action::GuitarSound,4,1);
    CHECK_FALSE(e.tabMonitor.active());
    CHECK(p->tracks.back().devices.empty());
    e.stop();
}
