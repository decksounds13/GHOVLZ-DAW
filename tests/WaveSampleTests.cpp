#include "ui/WaveSample.h"
#include "ui/WaveEdit.h"
#include "ui/Studio.h"
#include "ui/ArcEditor.h"
#include "io/WavFile.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>

using namespace ghovlz;

namespace {
struct SliceFile {
    std::filesystem::path path=std::filesystem::temp_directory_path()/
        ("arc-slice-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".wav");
    std::string text() const {auto u=path.u8string();return {u.begin(),u.end()};}
    ~SliceFile() {std::error_code ec;std::filesystem::remove(path,ec);}
    void write(const std::vector<float>& v) const {
        REQUIRE(writeWav24(text(),v.data(),1,int(v.size()),48000));
    }
};
std::vector<float> sliceTone(int n,int period=240) {
    std::vector<float> v(n);
    for(int i=0;i<n;++i) v[i]=.71f*float(std::sin(i*2*std::numbers::pi/period));
    return v;
}
}

TEST_CASE("ARC Slice boundaries, pitch extraction and source preview use only the selected region","[wavesample33]") {
    SliceFile file;
    auto v=sliceTone(24000);
    v.resize(48000);
    file.write(v);
    WaveSample a;
    REQUIRE(a.load(file.path));
    CHECK(a.rate==48000);
    a.trim(5*240,85*240);
    a.count=16;a.mode=SliceMode::Pitch;
    REQUIRE(a.rebuild());
    REQUIRE(a.candidate.keys.size()==16);
    CHECK(a.candidate.keys.contains(0));
    CHECK(a.candidate.keys.contains(255));
    CHECK(waveSpectrum(a.candidate.keys.begin()->second).amplitude[1]>.68f);
    auto source=a.preview(false,44100),table=a.preview(true,48000);
    REQUIRE(source);
    CHECK(source->sampleRate==44100);
    CHECK(source->interleaved.size()==35280);
    REQUIRE(table);
    CHECK(table->sampleRate==48000);
    CHECK(table->interleaved.size()==192000);
    CHECK(table->interleaved[0]==0);
    CHECK(table->interleaved.back()==0);
    CHECK(*std::max_element(table->interleaved.begin(),table->interleaved.end())>.15f);
    for(auto sample:table->interleaved) if(!std::isfinite(sample) || std::abs(sample)>.43f) FAIL("Invalid preview");
    a.trim(24000,48000);
    CHECK_FALSE(a.preview(true,48000));
    CHECK_FALSE(a.rebuild());
    CHECK(a.candidate.keys.empty());
    CHECK_FALSE(a.error.empty());
    REQUIRE(a.preview(false,44100));
    CHECK_FALSE(a.preview(true,44100));
    a.mode=SliceMode::Sliding;
    REQUIRE(a.rebuild());
    CHECK(a.candidate.keys.size()==16);
}

TEST_CASE("ARC Slice supports non-power-of-two windows, overlapping windows and sample precision","[wavesample33]") {
    WaveSample a;
    a.source=sliceTone(100000,193);
    a.rate=48000;a.trim(23,23+193*4+90);
    a.mode=SliceMode::Fixed;a.window=193;a.count=256;
    REQUIRE(a.rebuild());
    CHECK(a.candidate.keys.size()==4);
    REQUIRE(a.starts.size()==4);
    CHECK(a.starts.back()==23+193*3);
    const auto& first=a.candidate.keys.at(0);
    const auto& last=a.candidate.keys.at(255);
    CHECK(std::equal(first.begin(),first.end(),last.begin(),[](float x,float y){return std::abs(x-y)<1e-5f;}));
    // The Custom slot is fixed even when new factory tables follow it.
    const auto firstPreview=a.preview(true,24000);
    REQUIRE(firstPreview);
    a.mode=SliceMode::Sliding;a.count=10;
    REQUIRE(a.rebuild());
    CHECK(a.candidate.keys.size()==10);
    auto swept=a.preview(true,24000);
    REQUIRE(swept);
    CHECK(firstPreview->interleaved!=swept->interleaved);
    CHECK(a.starts.front()==23);
    CHECK(a.starts.back()==a.last-a.window);
    CHECK(a.starts[1]-a.starts[0]<193);
    a.mode=SliceMode::Single;
    a.seam=a.align=a.normalize=true;
    REQUIRE(a.rebuild());
    REQUIRE(a.candidate.keys.size()==1);
    const auto& f=a.candidate.keys.at(0);
    CHECK(std::abs(f.front()-f.back())<1e-5f);
    a.trim(999999,4);
    CHECK(a.last-a.first==2);
    CHECK(a.last==100000);
    a.fit(true);
    a.histogram(128);
    CHECK(a.bins.size()==128);
    CHECK(a.bins.front().lo==a.source[a.first]);
    CHECK(a.bins.back().hi==a.source.back());
    a.fit(false);
    a.histogram(1024);
    CHECK(a.bins[0].rms>.35f);
    // 97 samples cover just under half the 193-sample sine cycle.
    CHECK(a.bins[0].lo==0.f);
    CHECK(a.bins[0].hi>.7f);
    CHECK(a.bins[1].lo<-.7f);
    a.zoom(1);
    CHECK(a.viewEnd-a.viewStart==50000);
    CHECK(a.viewEnd==int(a.source.size()));
}

TEST_CASE("ARC Slice stages standard table WAVs exactly and retains a valid source on load failure","[wavesample33]") {
    SliceFile file;
    file.write(sliceTone(8*2048,2048));
    WaveSample a;
    REQUIRE(a.load(file.path));
    REQUIRE(a.mode==SliceMode::Fixed);
    REQUIRE(a.candidate.keys.size()==8);
    CHECK(std::equal(a.source.begin(),a.source.begin()+2048,a.candidate.keys.at(0).begin()));
    auto saved=a.candidate.keys;
    CHECK_FALSE(a.load(file.path.parent_path()));
    CHECK(a.candidate.keys==saved);
    CHECK_FALSE(a.error.empty());
}

TEST_CASE("ARC Slice UI can audition, close without applying, and commit one undo step at compact size","[wavesample33]") {
    SliceFile file;file.write(sliceTone(4096,2048));
    Engine e;
    auto project=std::make_shared<Project>(Project::makeShowcase());
    e.prepare(48000,256);e.setProject(project);
    Studio s(e);
    const auto id=project->tracks.at(4).devices.at(0).id;
    s.select(4,0);s.arcId=id;
    auto canvas=makeSoftwareCanvas(960,620);
    auto click=[&](WT cmd,int which=-1,float x=.5f) {
        paintArcWindow(*canvas,s);
        std::swap(s.targets,s.editorTargets);
        auto hit=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& h) {
            return h.action==Action::WaveEdit && h.row==int(cmd) && (which<0 || which==h.index);
        });
        CAPTURE(int(cmd),which);
        REQUIRE(hit!=s.targets.end());
        auto area=hit->box;
        REQUIRE(area.w>0);
        REQUIRE(area.h>0);
        REQUIRE(area.y+area.h<=620);
        REQUIRE(area.x+area.w<=960);
        float px=area.x+x*area.w,py=area.y+.5f*area.h;
        auto target=s.hit(px,py);
        REQUIRE(target.row==int(cmd));
        if(which>=0) REQUIRE(target.index==which);
        s.press(px,py);s.release();
        std::swap(s.targets,s.editorTargets);
    };
    click(WT::Open,0);
    const auto first=s.past.size();
    const auto saved=project->findDevice(id)->state;
    click(WT::Slice);
    REQUIRE(s.wt->menu==4);
    REQUIRE(s.file(Action::WaveImport,file.text()));
    REQUIRE(s.wt->sample.source.size()==4096);
    click(WT::SliceTool,int(SliceOp::Selection),.25f);
    CHECK(std::abs(s.wt->sample.first-1024)<=1);
    click(WT::SliceTool,int(SliceOp::Sliding));
    click(WT::SliceTool,int(SliceOp::Window),.56f);
    click(WT::SliceTool,int(SliceOp::Count),.1f);
    REQUIRE(s.wt->sample.candidate.keys.size()>1);
    click(WT::SliceTool,int(SliceOp::Listen));
    CHECK(e.previewProgress()>=0);
    click(WT::SliceTool,int(SliceOp::Close));
    CHECK(e.previewProgress()<0);
    CHECK(s.past.size()==first);
    CHECK(project->findDevice(id)->state==saved);
    click(WT::Slice);
    click(WT::SliceTool,int(SliceOp::Commit));
    CHECK(s.wt->menu==0);
    CHECK(project->findDevice(id)->state!=saved);
    CHECK(s.past.size()==first+1);
    click(WT::Undo);
    CHECK(project->findDevice(id)->state==saved);
}
