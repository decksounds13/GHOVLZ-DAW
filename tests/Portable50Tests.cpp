#include "ui/Paint.h"
#include "model/Portable.h"
#include "dsp/Devices.h"
#include "host/LegacyPlugin.h"
#include "io/WavFile.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <thread>
#include <cstdlib>

using namespace ghovlz;
namespace {
namespace fs=std::filesystem;
using S=std::string;
S pathText50(const fs::path& p){auto u=p.u8string();return S(u.begin(),u.end());}
struct Sand50 {
    fs::path base=fs::temp_directory_path()/("ghovlz-portable-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path src=base/"Source",out=base/"Copies";
    Sand50(){REQUIRE(fs::create_directory(base));fs::create_directories(src/"other");fs::create_directory(out);}
    ~Sand50(){std::error_code ec;fs::remove_all(base,ec);}
};
S read50(const fs::path& path){
    std::ifstream file(path,std::ios::binary);
    return S(std::istreambuf_iterator<char>(file),{});
}
S chunk50(S model,S ir,S version="0.8.2"){
    S raw("HEAD\0\xff",6);raw+="###NeuralAmpModeler###";
    for(auto& field:{version,model,ir}){
        for(int i=0;i<4;++i)raw.push_back(char(field.size()>>(i*8)));
        raw+=field;
    }
    raw.append("\0\xffopaque\0",9);
    return "V3:"+encodePluginState(raw.data(),raw.size())+":Zm9vAA==";
}
Project song50(){
    auto p=Project::makeEmpty();p.name="Move / me";
    Track t;t.id="guitar";t.name="Guitar";
    Clip c;c.id="import";c.mediaId="riff";c.lengthQ=.5;
    t.clips.push_back(c);c.id="take";c.mediaId="take";t.takes.push_back(c);
    c.id="slot";c.mediaId="alias";t.slots.push_back(c);
    p.tracks.push_back(t);
    for(auto key:{"riff","take","alias"}){
        auto m=std::make_shared<Media>();m->id=key;m->sampleRate=48000;m->channels=1;
        m->interleaved.assign(64,m->id=="take"?.25f:.5f);p.media[key]=m;
    }
    return p;
}
}
TEST_CASE("Portable project relocates audio, chart and paired NAM assets without changing plugin bytes","[grid50][portable50]"){
    Sand50 f;auto p=song50();
    const auto chart=f.src/"guitar.ghtab.json";
    std::ofstream(chart)<<R"({"format":"GHOVLZ-TAB-1","tuning":[40,45,50,55,59,64],"title":"Fixture","sections":[],"parts":[{"name":"Guitar","events":[[0,1,[0,-1,-1,-1,-1,-1],"E"]]}]})";
    const auto model=f.src/fs::u8path("crunch-é.nam");
    std::ofstream(model)<<R"({"version":"0.5.4","architecture":"WaveNet","weights":[1,2,3]})";
    const auto ir=f.src/"cab.wav",other=f.src/"other"/"cab.wav";
    float a[]={.25f,.125f,.5f};
    REQUIRE(writeWav24(pathText50(ir),a,1,3,48000));a[0]=-.2f;
    REQUIRE(writeWav24(pathText50(other),a,1,3,48000));
    auto plugin=f.src/"Neural Amp Modeler.vst3";
    std::ofstream(plugin)<<"Placeholder - never copy";
    DeviceState d{"left","vst3","Guitar L"};d.pluginPath=pathText50(plugin);
    d.state=chunk50(pathText50(model),pathText50(ir));p.tracks[0].devices.push_back(d);
    d.id="right";d.state=chunk50(pathText50(model),pathText50(other));p.master.devices.push_back(d);
    d.id="kontakt";d.pluginPath=pathText50(f.src/"Kontakt.vst3");d.state="Opaque instrument state";p.master.devices.push_back(d);
    std::ofstream(f.src/"Drums.nki")<<"library";
    REQUIRE(p.saveToFolder(pathText50(f.src)));
    auto initial=read50(f.src/"project.json");
    auto result=savePortable(p,pathText50(f.out),pathText50(f.src),"");
    INFO(result.message);REQUIRE(result.ok);
    auto dir=fs::u8path(result.folder);
    REQUIRE(fs::exists(dir/"project.json"));
    CHECK(read50(f.src/"project.json")==initial);
    CHECK(read50(dir/chart.filename())==read50(chart));
    const auto log=read50(dir/"Portable Copy.txt");
    CHECK(log.find("Kontakt.vst3")!=S::npos);CHECK(log.find("not found")!=S::npos);
    CHECK(log.find("libraries")!=S::npos);
    for(auto& e:fs::recursive_directory_iterator(dir)){
        CHECK(e.path().extension()!=".vst3");CHECK(e.path().extension()!=".nki");
    }
    CHECK(std::distance(fs::directory_iterator(dir/"Devices"),fs::directory_iterator{})==3);
    CHECK(std::distance(fs::directory_iterator(dir/"audio"),fs::directory_iterator{})==2);
    auto moved=f.base/fs::u8path("Moved-テスト");
    fs::rename(dir,moved);fs::rename(f.src,f.base/"Unavailable");
    for(int i=0;i<2;++i){
        Project q;std::vector<S> missing;
        REQUIRE(q.loadFromFolder(pathText50(moved),false,"",&missing));CHECK(missing.empty());
        REQUIRE(q.tracks[0].takes.size()==1);
        CHECK(q.media.at(q.tracks[0].takes[0].mediaId)->interleaved.front()==Catch::Approx(.25));
        CHECK(q.media.at(q.tracks[0].slots[0]->mediaId)->interleaved.front()==Catch::Approx(.5));
        CHECK(q.tracks[0].clips[0].mediaId==q.tracks[0].slots[0]->mediaId);
        NamFiles l,r;
        REQUIRE(l.read(q.findDevice("left")->state));REQUIRE(r.read(q.findDevice("right")->state));
        CHECK(l.model==r.model);CHECK(l.ir!=r.ir);
        CHECK(fs::u8path(l.model).parent_path()==moved/"Devices");
        CHECK(read50(fs::u8path(l.ir))==read50(f.base/"Unavailable"/"cab.wav"));
        CHECK(read50(fs::u8path(r.ir))==read50(f.base/"Unavailable"/"other"/"cab.wav"));
        CHECK(q.findDevice("left")->state==chunk50(l.model,l.ir));
        CHECK(q.findDevice("right")->state==chunk50(r.model,r.ir));
        CHECK(q.findDevice("kontakt")->state=="Opaque instrument state");
        GuitarTab tab;S error;REQUIRE(tab.load(pathText50(moved/chart.filename()),error));
        CHECK(tab.title=="Fixture");
        if(i==0){
            REQUIRE(q.saveToFolder(pathText50(moved)));
            fs::rename(moved,f.base/"Again");moved=f.base/"Again";
        }else{
            fs::rename(fs::u8path(l.ir),moved/"hidden.wav");
            Project bad;
            CHECK_FALSE(bad.loadFromFolder(pathText50(moved),false,"",&missing));
            REQUIRE(!missing.empty());CHECK(missing.back().starts_with("Devices/"));
        }
    }
}
TEST_CASE("Portable copy fails closed for missing audio, forged references and unsafe destinations","[grid50][portable50]"){
    Sand50 f;auto p=song50();
    auto save=[&](){return savePortable(p,pathText50(f.out),pathText50(f.src),"");};
    CHECK_FALSE(savePortable(p,pathText50(f.src/"other"),pathText50(f.src),"").ok);
    p.tracks[0].clips[0].mediaId="absent";auto error=save();
    CHECK_FALSE(error.ok);CHECK(error.message.find("absent")!=S::npos);
    p.tracks[0].clips[0].mediaId="riff";
    DeviceState d{"nam","vst3","NAM"};d.pluginPath="NeuralAmpModeler.vst3";
    auto fake=f.src/"pretend.nam";std::ofstream(fake)<<"MZ not a model";
    d.state=chunk50(pathText50(fake),pathText50(f.src/"missing.wav"));
    p.master.devices.push_back(d);
    error=save();CHECK_FALSE(error.ok);CHECK(error.message.find("pretend.nam")!=S::npos);
    CHECK(error.message.find("missing.wav")!=S::npos);CHECK(fs::is_empty(f.out));
    p.master.devices[0].state=chunk50("@GHOVLZ/Devices/../pretend.nam","");
    REQUIRE(p.saveToFolder(pathText50(f.src)));
    Project bad;CHECK_FALSE(bad.loadFromFolder(pathText50(f.src)));
    p.master.devices[0].state=chunk50("external.nam","external.wav","9.0");
    auto ok=save();REQUIRE(ok.ok);CHECK(ok.message.find("unrecognized")!=S::npos);
    NamFiles n;CHECK_FALSE(n.read("V3:bad:more"));
}
TEST_CASE("File menu makes a separate copy with active chart and live Sampler, retaining dirty session","[grid50][portable50]"){
    Sand50 f;Engine engine;
    auto p=std::make_shared<Project>(song50());
    auto& instrument=p->tracks.emplace_back();instrument.id="midi";instrument.type=TrackType::Midi;
    instrument.devices.push_back({"sam","sampler","Sampler"});
    engine.prepare(48000,128);engine.setProject(p);Studio s(engine);
    auto canvas=makeSoftwareCanvas(1130,750);s.folder=pathText50(f.src);s.markEdited();
    auto chart=f.base/"imported.ghtab.json";
    std::ofstream(chart)<<R"({"format":"GHOVLZ-TAB-1","tuning":[40,45,50,55,59,64],"title":"Imported","sections":[],"parts":[{"name":"Guitar","events":[[0,1,[0,-1,-1,-1,-1,-1],"E"]]}]})";
    REQUIRE(s.openTab(pathText50(chart)));
    auto* sampler=engine.device("sam");REQUIRE(sampler);
    float a[]={.25f,.125f,.5f};sampler->loadSample(a,3,1);
    s.run(Action::FileMenu);paintFrame(*canvas,Frame{&s});
    auto it=std::find_if(s.targets.begin(),s.targets.end(),[](const Target& t){return t.action==Action::PortableCopy;});
    REQUIRE(it!=s.targets.end());auto box=it->box;
    s.press(box.x+30,box.y+12);s.release();
    REQUIRE(s.request==Action::PortableCopy);s.request=Action::None;
    bool done=s.file(Action::PortableCopy,pathText50(f.out));INFO(s.status);REQUIRE(done);
    CHECK(s.dirty);CHECK(s.folder==pathText50(f.src));CHECK_FALSE(fs::exists(f.src/"project.json"));
    CHECK(s.p.media.size()==3);CHECK(s.p.findDevice("sam")->state.empty());
    auto dir=fs::directory_iterator(f.out)->path();
    CHECK(read50(dir/"guitar.ghtab.json")==read50(chart));
    REQUIRE(s.file(Action::PortableCopy,pathText50(f.out)));
    CHECK(std::distance(fs::directory_iterator(f.out),fs::directory_iterator{})==2);
    fs::rename(dir,f.base/"Relocated");dir=f.base/"Relocated";
    auto reopened=std::make_shared<Project>();REQUIRE(reopened->loadFromFolder(pathText50(dir)));
    CHECK(fs::u8path(reopened->samplerDirectory)==dir/"Samples");
    REQUIRE(fs::exists(dir/"Samples"/"Bridge-DI.wav"));
    Engine other;other.prepare(48000,128);other.setProject(reopened);
    REQUIRE(other.device("sam"));auto* data=customSamplerAudio(*other.device("sam"));
    REQUIRE(data);REQUIRE(data->size()==3);CHECK(data->front()==Catch::Approx(.25f));
}

TEST_CASE("Optional real NAM component restores and renders the same processed DI after relocation","[.nam50]"){
    auto* vst=std::getenv("GHOVLZ_NAM_TEST");
    auto* model=std::getenv("GHOVLZ_TEST_MODEL");
    auto* ir=std::getenv("GHOVLZ_TEST_IR");
    if(!vst || !model || !ir)SKIP("Requires isolated NAM 0.8.2 and test assets");
    Sand50 f;
    auto amp=f.src/"Amp.nam",cab=f.src/"Cab.wav";
    fs::copy_file(fs::u8path(model),amp);fs::copy_file(fs::u8path(ir),cab);
    PluginHost host;S err;
    auto instantiate=[&](){
        auto dev=host.instantiate(vst,err);INFO(err);REQUIRE(dev);dev->prepare(48000,128);return dev;
    };
    auto original=instantiate();
    NamFiles n;REQUIRE(n.read(host.stateOf(*original)));REQUIRE(n.version=="0.8.2");
    auto state=n.replace(pathText50(amp),pathText50(cab));
    auto render=[&](Device& d,const S& chunk){
        host.setState(d,chunk);
        std::this_thread::sleep_for(std::chrono::milliseconds(180));
        MidiBuffer midi;AudioBuffer b(2,128);
        std::vector<float> audio;double energy=0,diff=0;
        for(int i=0;i<240;++i){
            for(int j=0;j<128;++j)b.ch(0)[j]=b.ch(1)[j]=float(.04*std::sin(.027*(128*i+j)));
            d.processMetered(b,midi,48000);
            if(i>=64)for(int j=0;j<128;++j){
                float v=b.ch(0)[j];audio.push_back(v);
                energy+=v*v;diff+=std::abs(v-.04*std::sin(.027*(128*i+j)));
            }
        }
        REQUIRE(std::isfinite(energy));REQUIRE(energy>1e-6);REQUIRE(diff>1);
        return audio;
    };
    const auto ref=render(*original,state);
    auto p=song50();DeviceState ds{"nam","vst3","NAM"};ds.pluginPath=vst;ds.state=host.stateOf(*original);
    REQUIRE(n.read(ds.state));CHECK(n.model==pathText50(amp));CHECK(n.ir==pathText50(cab));
    p.tracks[0].devices.push_back(ds);original.reset();
    auto result=savePortable(p,pathText50(f.out),pathText50(f.src),"");
    INFO(result.message);REQUIRE(result.ok);
    fs::rename(f.src,f.base/"Originals-offline");
    auto dest=f.base/"Moved Song";fs::rename(fs::u8path(result.folder),dest);
    Project r;REQUIRE(r.loadFromFolder(pathText50(dest)));
    auto restored=instantiate();auto* updated=r.findDevice("nam");REQUIRE(updated);
    NamFiles after;REQUIRE(after.read(updated->state));
    CHECK(fs::u8path(after.model).parent_path()==dest/"Devices");
    CHECK(fs::u8path(after.ir).parent_path()==dest/"Devices");
    CHECK(after.replace(n.model,n.ir)==ds.state);
    const auto test=render(*restored,updated->state);
    NamFiles observed;REQUIRE(observed.read(host.stateOf(*restored)));
    CHECK(observed.model==after.model);CHECK(observed.ir==after.ir);
    double maxError=0;
    for(size_t i=0;i<ref.size();++i)maxError=std::max(maxError,double(std::abs(ref[i]-test[i])));
    CAPTURE(maxError);CHECK(maxError<1.e-4);
}
