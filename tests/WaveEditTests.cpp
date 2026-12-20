#include "dsp/ArcTables.h"
#include "dsp/LayerRack.h"
#include "dsp/PresetFile.h"
#include "ui/ArcEditor.h"
#include "io/WavFile.h"
#include "ui/WaveEdit.h"
#include "ui/Paint.h"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

using namespace ghovlz;
namespace {
using A=Action;
namespace fs=std::filesystem;
struct TableTest {
    Engine e;
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeShowcase());
    std::unique_ptr<Studio> host;
    std::string id;
    TableTest() {
        e.prepare(48000,256);e.setProject(p);
        host=std::make_unique<Studio>(e);
        id=p->tracks.at(4).devices.at(0).id;
        host->select(4,0);host->arcId=id;
    }
    void act(WT command,int arg=0) {
        wavePress(*host,{{},A::WaveEdit,int(command),arg},false,false);
    }
    void gesture(WT cmd,int arg=-1,float x=.5f,float y=.5f,bool shift=false) {
        auto& s=*host;
        auto c=makeSoftwareCanvas(960,620);
        paintArcWindow(*c,s);
        std::swap(s.targets,s.editorTargets);
        auto hit=std::find_if(s.targets.begin(),s.targets.end(),[&](const Target& t){
            return t.action==A::WaveEdit && t.row==int(cmd) && (arg<0||t.index==arg);});
        CAPTURE(int(cmd),arg);
        REQUIRE(hit!=s.targets.end());
        auto r=hit->box;
        REQUIRE(r.y>=0);
        REQUIRE(r.y+r.h<620);
        REQUIRE(r.x+r.w<=960);
        float px=r.x+r.w*x,py=r.y+r.h*y;
        REQUIRE(s.hit(px,py).row==int(cmd));
        s.press(px,py,false,false,false,shift);
        if(cmd==WT::Draw || cmd==WT::Amplitude || cmd==WT::Phase) {
            s.move(r.x+r.w*.65f,r.y+r.h*.21f);
            s.move(r.x+r.w*.81f,r.y+r.h*.63f);
        }
        s.release();std::swap(s.targets,s.editorTargets);
    }
    auto& state(){return *p->findDevice(id);}
};
struct TestFolder {
    fs::path folder=fs::temp_directory_path()/("arc-editor-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TestFolder(){REQUIRE(fs::create_directory(folder));}
    ~TestFolder(){std::error_code ec;fs::remove_all(folder,ec);}
    std::string name(std::string base){auto x=(folder/base).u8string();return {x.begin(),x.end()};}
};
}

TEST_CASE("ARC editor draws, browses, changes frames, scans all OSCs and commits one history step per gesture","[waveedit32]") {
    TableTest t;
    auto& s=*t.host;
    t.gesture(WT::Open,0);
    REQUIRE(s.arcPage==4);
    t.gesture(WT::Browse);
    t.gesture(WT::Pick,2);
    CHECK(t.e.device(t.id)->get("osc1table")==2);
    t.gesture(WT::Timeline,-1,.25f);
    REQUIRE(s.wt->frame==64);
    auto before=s.past.size();
    t.gesture(WT::Draw,-1,.2f,.36f);
    auto first=t.state().state;
    REQUIRE_FALSE(first.empty());
    CHECK(s.past.size()==before+1);
    CHECK(t.e.device(t.id)->pluginState()==first);
    t.gesture(WT::Amplitude);auto second=t.state().state;REQUIRE(first!=second);
    t.gesture(WT::Phase);auto third=t.state().state;REQUIRE(second!=third);
    t.gesture(WT::Undo);CHECK(t.state().state==second);
    CHECK(t.e.device(t.id)->pluginState()==second);
    t.gesture(WT::Redo);CHECK(t.state().state==third);
    t.gesture(WT::Copy);t.gesture(WT::Select,1);t.gesture(WT::Paste);
    t.gesture(WT::Select,2);t.gesture(WT::Shape,2);
    WaveSet bank;REQUIRE(decodeWaveTables(t.state().state,bank));
    for(auto& slot:bank) CHECK_FALSE(slot.keys.empty());
    CHECK(s.wtOsc==2);
    t.gesture(WT::View);t.gesture(WT::Stack,-1,.51f,.26f);
    CHECK(s.wt->frame==189);
    CHECK(s.wt->ghost);
    CHECK_FALSE(s.wt->layers.rgba.empty());
    auto changes=s.past.size();
    t.gesture(WT::Expand);CHECK_FALSE(s.wt->expanded);
    t.gesture(WT::Shade);CHECK(s.wt->shade==2);
    t.gesture(WT::Ghost);CHECK_FALSE(s.wt->ghost);
    t.gesture(WT::Undo);CHECK_FALSE(s.wt->ghost);CHECK(s.wt->view==1);
    t.gesture(WT::Redo);CHECK(s.wt->shade==2);CHECK(s.wt->view==1);
    t.gesture(WT::View);t.gesture(WT::Ghost);CHECK(s.wt->ghost);
    t.gesture(WT::Tool,1);CHECK(s.wt->layerKey[2]==0);
    CHECK(s.past.size()==changes);
}

TEST_CASE("ARC formula errors keep the existing table and processing respects key ranges","[waveedit32]") {
    TableTest t;auto& s=*t.host;
    t.act(WT::Open);
    t.act(WT::Formula);waveText(s,"sin(tau*x+t*sin(3*tau*x))");t.act(WT::Generate);
    const auto old=t.state().state;REQUIRE_FALSE(old.empty());
    t.act(WT::Formula);waveText(s,"oops(x)");t.act(WT::Generate);CHECK(old==t.state().state);
    REQUIRE_FALSE(s.wt->message.empty());
    auto last=s.wt->data().keys.rbegin()->second;
    t.gesture(WT::Timeline,-1,.31f,.5f,true);
    CHECK(s.wt->scope==1);
    t.gesture(WT::ChooseFX);t.gesture(WT::SetFX,int(WaveOp::Lowpass));
    t.gesture(WT::Sweep);t.gesture(WT::Apply);
    CHECK(s.wt->data().keys.rbegin()->second==last);
    CHECK(old!=t.state().state);
    t.gesture(WT::Wobble);
    CHECK(t.e.device(t.id)->get("type1")==3);
    CHECK(t.e.device(t.id)->get("osc1wave")==4);
    CHECK(t.state().state.empty());
}

TEST_CASE("Envelope analysis opens without converting an analog oscillator to WT","[arc33]") {
    TableTest t;auto& s=*t.host;
    auto original=t.state().params;
    t.gesture(WT::Analyze);
    REQUIRE(s.wt);
    CHECK(s.wt->menu==5);
    t.gesture(WT::FitTool,int(FitAction::Close));
    CHECK(s.arcPage==0);
    CHECK(t.state().params==original);
    CHECK(s.past.empty());
}

TEST_CASE("ARC layers edit, recall, bypass and flatten through the compact editor","[arc33]") {
    TestFolder dir;
    TableTest t;auto& s=*t.host;
    t.act(WT::Open);
    t.gesture(WT::Browse);t.gesture(WT::Pick,14);
    REQUIRE(s.wt->table==14);
    t.gesture(WT::Modifiers);
    t.gesture(WT::Modifier,2);
    REQUIRE(s.wt->data().modifiers.size()==3);
    CHECK(t.e.device(t.id)->get("osc1table")==12.f);
    t.gesture(WT::Modifier,100);CHECK_FALSE(s.wt->data().modifiers[0].enabled);
    t.gesture(WT::Modifier,201,.68f);
    auto tables=t.state().state;
    REQUIRE(s.file(A::SavePatch,dir.name("Stack.arc.json")));
    t.gesture(WT::Modifier,3);CHECK(s.wt->data().editSource);
    t.gesture(WT::Draw,-1,.27f,.11f);CHECK(t.state().state!=tables);
    t.gesture(WT::Modifiers);t.gesture(WT::Modifier,3);
    t.gesture(WT::Modifier,4);CHECK(s.wt->data().modifiers.empty());
    REQUIRE(s.file(A::LoadPatch,dir.name("Stack.arc.json")));
    REQUIRE(waveEdit(s).data().modifiers.size()==3);
    CHECK(t.state().state==tables);
    CHECK_FALSE(s.wt->data().modifiers[0].enabled);
    t.gesture(WT::Draw);CHECK(s.wt->menu==3);
    CHECK(t.state().state==tables);
}

TEST_CASE("ARC Slice transfers a note to the Vowel ADSR fitter and applies one undoable envelope","[arc33]") {
    TestFolder dir;
    TableTest t;auto& s=*t.host;
    t.act(WT::Open);
    t.gesture(WT::Slice);
    auto file=dir.name("Vowel.wav");
    std::vector<float> v(48000);
    for(int i=2400;i<28800;++i) {
        float level=std::min({1.f,(i-2400)/4800.f,(28800-i)/4800.f});
        v[i]=.7f*level*std::sin(float(i)*6.2831853f*700/48000);
    }
    REQUIRE(writeWav24(file,v.data(),1,int(v.size()),48000));
    REQUIRE(s.file(A::WaveImport,file));
    s.wt->sample.trim(1200,36000);
    t.gesture(WT::SliceTool,int(SliceOp::Fit));
    REQUIRE(s.wt->menu==5);REQUIRE(s.wt->fit.valid);
    CHECK(s.wt->fit.first==25);CHECK(s.wt->fit.last==750);
    for(int i=0;i<4;++i)t.gesture(WT::FitTool,int(FitAction::Band));
    CHECK(s.wt->fit.band==4);
    auto past=s.past.size();auto before=t.state().params.at("ampA");
    t.gesture(WT::FitTool,int(FitAction::Amp));
    CHECK(s.past.size()==past+1);CHECK(std::abs(t.state().params.at("ampA")-100)<15);
    t.gesture(WT::Undo);CHECK(t.state().params.at("ampA")==before);
}

TEST_CASE("Custom oscillator samples survive project, patch, rack and native preset round trips","[waveedit32]") {
    TestFolder dir;
    TableTest t;auto& s=*t.host;
    t.act(WT::Open);t.act(WT::Shape,3);
    const auto tables=t.state().state;
    REQUIRE_FALSE(tables.empty());
    REQUIRE(s.file(A::SavePatch,dir.name("Custom.arc.json")));
    REQUIRE(s.file(A::WaveExport,dir.name("Table.wav")));
    REQUIRE(s.file(A::WaveCycle,dir.name("Single.wav")));
    t.act(WT::Shape,1);
    CHECK(t.state().state!=tables);
    REQUIRE(s.file(A::LoadPatch,dir.name("Custom.arc.json")));
    REQUIRE(t.state().state==tables);
    auto patch=dir.folder/"Custom.ghpreset.json";
    std::string error,loaded;std::map<std::string,float> values;
    REQUIRE(savePresetFile(patch,*t.e.device(t.id),error));
    REQUIRE(loadPresetFile(patch,*t.e.device(t.id),values,error,false,&loaded));
    CHECK(loaded==tables);
    REQUIRE(t.p->saveToFolder(dir.name("Project")));
    Project q;
    REQUIRE(q.loadFromFolder(dir.name("Project")));
    REQUIRE(q.findDevice(t.id));
    CHECK(q.findDevice(t.id)->state==tables);
    s.closeEditor();s.select(4);s.run(A::LayerGroup,4,0);
    auto& rack=s.p.tracks[4].devices[0];
    REQUIRE(rack.type=="instrumentrack");
    auto file=dir.folder/"Check.ghrack";REQUIRE(saveRackFile(file,rack,error));
    DeviceState restored;REQUIRE(loadRackFile(file,restored,error));
    RackLayout layout;
    REQUIRE(decodeRack(restored.state,true,layout,error));
    CHECK(layout.layers[0].stages[0].tables==tables);
}

TEST_CASE("Pre-wavetable ARC patches retain their original sound and default the new controls","[waveedit32]") {
    TestFolder dir;TableTest t;auto d=createArc();
    nlohmann::json original;
    for(int i=0;i<110;++i) original[d->params[i].id]=d->params[i].target.load();
    auto file=dir.folder/"Old.arc.json";
    std::ofstream(file)<<nlohmann::json{{"version",1},{"name","Old"},{"params",original}};
    t.act(WT::Open);t.act(WT::Shape,1);
    REQUIRE(t.host->file(A::LoadPatch,dir.name("Old.arc.json")));
    REQUIRE(t.state().state.empty());
    CHECK(t.e.device(t.id)->pluginState().empty());
    for(auto& p:d->params) CHECK(t.e.device(t.id)->get(p.id)==p.target.load());
}
