#include "ui/Studio.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>

using namespace ghovlz;
namespace {
using A=Action;
struct ClipFolder {
    std::filesystem::path path=std::filesystem::temp_directory_path()/
        ("ghovlz-trim-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ~ClipFolder() {std::error_code ec; std::filesystem::remove_all(path,ec);}
};
std::shared_ptr<Project> timeline(Clip clip) {
    auto p=std::make_shared<Project>(Project::makeEmpty());
    p->loop=p->metronome=false;
    p->bpm=120;
    Track t;
    t.id="source";t.output="master";t.pan=-1;
    t.type=clip.mediaId.empty()?TrackType::Midi:TrackType::Audio;
    clip.id="original";
    t.clips.push_back(clip);
    p->tracks.push_back(t);
    return p;
}
void gesture(Studio& s,A action,float dx,float dy,bool overlap=false) {
    s.timeline={0,0,800,300};
    s.span=8;
    s.targets={{{390,100,20,20},action,0,0}};
    s.press(400,110,false,false,overlap);
    s.move(400+dx,110+dy);
    s.release();
}
std::vector<float> play(std::shared_ptr<Project> p,int frames,bool session=false,int block=127) {
    Engine e;
    e.prepare(48000,block);
    e.setProject(p);
    e.seek(p->tracks[0].clips.front().startQ);
    e.play();
    if(session) e.launchSlot("source",0);
    std::vector<float> out(frames*2);
    e.process(out.data(),nullptr,frames);
    return out;
}
float peakBetween(const std::vector<float>& signal,int start,int end) {
    float peak=0;
    for(int i=2*start;i<2*end;++i) peak=std::max(peak,std::abs(signal[i]));
    return peak;
}
}

TEST_CASE("Right-edge MIDI trimming preserves hidden notes through save, extension and split") {
    Clip c;
    c.lengthQ=8;
    c.notes={{6,1,5,.5f},{1,4,69,.9f},{3,1,127,.2f}};
    auto p=timeline(c);
    Engine e;e.prepare(48000,128);e.setProject(p);
    Studio s(e);
    s.select(0,0);
    gesture(s,A::Trim,-500,0);
    REQUIRE(s.selected()->lengthQ==3);
    REQUIRE(s.selected()->notes.size()==3);
    REQUIRE(s.selected()->visibleLength(s.selected()->notes[1])==2);
    REQUIRE(s.selected()->visibleLength(s.selected()->notes[2])==0);
    REQUIRE(s.centerPitch==69);
    s.navigate(View::Piano);
    s.run(A::SelectAll);
    REQUIRE(s.noteSelection.size()==1);
    REQUIRE(s.note==1);
    s.run(A::Delete);
    REQUIRE(s.selected()->notes.size()==2);
    s.run(A::Undo);
    ClipFolder folder;
    REQUIRE(p->saveToFolder(folder.path.string()));
    auto loaded=std::make_shared<Project>();
    REQUIRE(loaded->loadFromFolder(folder.path.string()));
    e.setProject(loaded);
    Studio next(e);
    next.select(0,0);
    gesture(next,A::Trim,500,0);
    REQUIRE(next.selected()->lengthQ==8);
    REQUIRE(next.selected()->notes.size()==3);
    REQUIRE(next.selected()->notes[1].lengthQ==4);
    REQUIRE(next.selected()->visibleLength(next.selected()->notes[0])==1);
    next.run(A::Undo);
    REQUIRE(next.selected()->lengthQ==3);
    e.seek(2);
    next.run(A::Split);
    REQUIRE(loaded->tracks[0].clips.size()==2);
    const auto& left=loaded->tracks[0].clips[0];
    REQUIRE(left.visibleLength(left.notes[1])==1);
    REQUIRE(next.selected()->lengthQ==1);
    REQUIRE(next.selected()->notes[1].startQ==0);
    REQUIRE(next.selected()->notes[1].lengthQ==3);
    // Extending the original through its split is now an explicit overlap.
    gesture(next,A::Trim,500,0,true);
    REQUIRE(next.selected()->visibleLength(next.selected()->notes[0])==1);
}

TEST_CASE("A cropped MIDI note releases at the boundary and hidden notes stay silent in either mode") {
    Clip c;
    c.lengthQ=.125; // 3000 samples
    c.notes={{.0625,1,60,.85f},{.125,.05,80,.9f}};
    auto p=timeline(c);
    auto& t=p->tracks[0];
    DeviceState arc;
    arc.id="synth";arc.type="arc";
    arc.params={{"ampA",1},{"ampR",5},{"fx0on",0},{"fx1on",0},{"fx2on",0},{"fx3on",0}};
    t.devices.push_back(arc);
    t.slots.push_back(t.clips.front());
    for(int block:{125,127}) for(bool session:{false,true}) {
        const auto audio=play(p,6000,session,block);
        REQUIRE(peakBetween(audio,0,1400)<.00001f);
        REQUIRE(peakBetween(audio,1700,2900)>.0001f);
        REQUIRE(peakBetween(audio,3800,4400)<.00001f);
        REQUIRE((peakBetween(audio,4700,5900)>.0001f)==session);
    }
}

TEST_CASE("Tempo edits preserve the source samples, fades and local automation in trimmed audio") {
    constexpr double spq=24000;
    Clip c;
    c.startQ=3;c.mediaId="sample";c.offsetQ=93/spq;c.lengthQ=613/spq;
    c.fadeInQ=70/spq;c.fadeOutQ=137/spq;c.powerOut=true;
    c.automation={{"unused",{{60/spq,.1f},{510/spq,.7f}}}};
    auto p=timeline(c);
    auto m=std::make_shared<Media>();
    m->id=c.mediaId;m->sampleRate=48000;m->channels=1;
    for(int i=0;i<1024;++i) m->interleaved.push_back((i+1)/2048.f);
    p->media[m->id]=m;
    p->tracks[0].slots.push_back(c);
    Clip midi;
    midi.lengthQ=4;midi.notes={{1,2,60,.8f}};
    p->tracks[0].slots.push_back(midi);
    auto ref=play(p,800);
    auto slotRef=play(p,800,true);
    REQUIRE(peakBetween(ref,0,613)>.05f);
    REQUIRE(peakBetween(ref,613,800)==0);
    Engine e;e.prepare(48000,127);e.setProject(p);
    Studio s(e);
    gesture(s,A::Tempo,0,-94);
    REQUIRE(p->bpm==167);
    for(double tempo:{167.,80.,203.,120.}) {
        p->setTempo(tempo);
        const double ratio=tempo/120;
        auto& track=p->tracks.front();
        const auto& edited=track.clips.front();
        CHECK(edited.startQ==3);
        CHECK(edited.lengthQ==Catch::Approx(c.lengthQ*ratio));
        CHECK(edited.offsetQ==Catch::Approx(c.offsetQ*ratio));
        CHECK(edited.fadeOutQ==Catch::Approx(c.fadeOutQ*ratio));
        CHECK(edited.powerOut);
        CHECK(edited.automation[0].points[1].quarter==Catch::Approx(510/spq*ratio));
        CHECK(track.slots[1]->lengthQ==4);
        for(bool session:{false,true}) {
            auto out=play(p,800,session);
            const auto& expected=session?slotRef:ref;
            float worst=0;
            for(size_t i=0;i<out.size();++i) worst=std::max(worst,std::abs(out[i]-expected[i]));
            CHECK(worst<.00001f);
        }
    }
}

TEST_CASE("Ctrl-trimming intentionally links a new overlap and one undo restores both sides","[crossfade]") {
    Clip c;
    c.mediaId="tone";
    auto p=timeline(c);
    c.id="second";c.startQ=4;
    p->tracks[0].clips.push_back(c);
    Engine e;e.prepare(48000,128);e.setProject(p);
    Studio s(e);
    gesture(s,A::Trim,100,0,true);
    REQUIRE(s.past.size()==1);
    CHECK(s.track(0)->clips[0].linkOut.peer=="second");
    CHECK(s.track(0)->clips[1].linkIn.peer=="original");
    CHECK(s.track(0)->clips[1].powerIn);
    CHECK(s.track(0)->clips[0].powerOut);
    gesture(s,A::Trim,100,0);
    CHECK(s.track(0)->clips[0].fadeOutQ==2);
    CHECK(s.track(0)->clips[1].fadeInQ==2);
    gesture(s,A::Trim,-300,0);
    CHECK(s.track(0)->clips[0].fadeOutQ==0);
    CHECK(s.track(0)->clips[1].fadeInQ==0);
    s.run(A::Undo);
    CHECK(s.track(0)->clips[0].fadeOutQ==2);
    CHECK(s.track(0)->clips[1].fadeInQ==2);
    s.run(A::Crossfade,0,0);
    REQUIRE(s.clipSelection.size()==2);
    s.run(A::Crossfade);
    CHECK(s.track(0)->clips[0].fadeOutQ==0);
    CHECK(s.track(0)->clips[1].fadeInQ==0);
    // An explicit unlink is respected until a fresh overlap is introduced.
    gesture(s,A::Trim,-100,0);
    CHECK(s.track(0)->clips[0].linkOut.peer.empty());
    CHECK(s.track(0)->clips[1].linkIn.peer.empty());
}

TEST_CASE("Manual fades survive link, reload, tempo change, deletion and unlink","[crossfade]") {
    Clip c;
    c.mediaId="tone";c.fadeOutQ=.125;
    auto p=timeline(c);
    auto& t=p->tracks.front();
    c.id="b";c.startQ=4;c.fadeOutQ=0;c.fadeInQ=.25;c.powerIn=true;
    t.clips.push_back(c);
    const auto before=t;
    t.clips[1].startQ=3;
    t.syncCrossfades(&before);
    CHECK(t.clips[0].fadeOutQ==.125);
    CHECK(t.clips[1].fadeInQ==.25);
    CHECK(t.clips[0].linkOut.peer.empty());
    REQUIRE(t.linkCrossfade(t.clips[1],t.clips[0]));
    ClipFolder folder;
    REQUIRE(p->saveToFolder(folder.path.string()));
    Project loaded;
    REQUIRE(loaded.loadFromFolder(folder.path.string()));
    auto& track=loaded.tracks.at(0);
    CHECK(track.clips.at(1).linkIn.peer=="original");
    loaded.setTempo(180);
    CHECK(track.clips[0].fadeOutQ==3);
    CHECK(track.clips[1].fadeInQ==3);
    track.unlinkFade(track.clips[1],true);
    CHECK(track.clips[0].fadeOutQ==.1875);
    CHECK(track.clips[1].fadeInQ==.375);
    CHECK(track.clips[1].powerIn);
    CHECK_FALSE(track.clips[0].powerOut);
    t.clips.erase(t.clips.begin());
    t.syncCrossfades();
    CHECK(t.clips[0].linkIn.peer.empty());
    CHECK(t.clips[0].fadeInQ==.25);
}

TEST_CASE("New overlaps ignore triple intersections and follow clean sequences of edits","[crossfade]") {
    Track t;
    for(int i=0;i<3;++i) {
        Clip c;c.mediaId="tone";c.startQ=i*4;c.id=std::to_string(i);
        t.clips.push_back(c);
    }
    const auto before=t;
    t.clips[0].startQ=2;
    t.clips[2].startQ=5;
    t.syncCrossfades(&before);
    for(const auto& c:t.clips) CHECK(c.fadeInQ+c.fadeOutQ==0);
    t.clips[2].startQ=7;
    t.syncCrossfades(&before);
    CHECK(t.clips[1].fadeInQ==2);
    CHECK(t.clips[1].fadeOutQ==1);
    t.clips[1].startQ=4.5;
    t.syncCrossfades();
    CHECK(t.clips[0].fadeOutQ==1.5);
    CHECK(t.clips[1].fadeInQ==1.5);
    CHECK(t.clips[1].fadeOutQ==1.5);
    CHECK(t.clips[2].fadeInQ==1.5);
}

TEST_CASE("Ctrl-drag copies both linked edges independently and detaches single-sided copies","[crossfade]") {
    Clip c;
    c.mediaId="tone";c.fadeOutQ=.5;
    auto p=timeline(c);
    auto& t=p->tracks.front();
    c.id="later";c.startQ=3;c.fadeOutQ=0;c.fadeInQ=.125;
    t.clips.push_back(c);
    REQUIRE(t.linkCrossfade(t.clips[0],t.clips[1]));
    Engine e;e.prepare(48000,128);e.setProject(p);
    Studio s(e);
    auto copy=[&](int x) {
        s.timeline={0,0,800,300};
        s.span=32;
        s.targets={{{0,0,800,300},A::Lane,0,-1},{{20,20,40,40},A::MoveClip,0,0}};
        s.press(40,40,false,false,true);
        s.move(float(40+x),40);
        s.release();
    };
    s.select(0,0);
    s.clipSelection.emplace(0,1);
    copy(200);
    REQUIRE(t.clips.size()==4);
    CHECK(t.clips[2].linkOut.peer==t.clips[3].id);
    CHECK(t.clips[3].linkIn.peer==t.clips[2].id);
    CHECK(t.clips[2].linkOut.restoreQ==.5);
    CHECK(t.clips[0].linkOut.peer=="later");
    s.select(0,0);
    copy(400);
    REQUIRE(t.clips.size()==5);
    CHECK(t.clips[4].linkOut.peer.empty());
    CHECK(t.clips[4].fadeOutQ==.5);
    CHECK(t.clips[0].linkOut.peer=="later");
    s.run(A::Undo);
    CHECK(s.track(0)->clips.size()==4);
}

