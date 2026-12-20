#include "ui/Paint.h"
#include "engine/VocalPitch.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <filesystem>
#include <thread>
using namespace ghovlz;
namespace {
using A=Action;
using Catch::Approx;
struct VocalDesk {
    std::shared_ptr<Project> p=std::make_shared<Project>(Project::makeEmpty());
    std::shared_ptr<Media> m=std::make_shared<Media>();
    Engine e;
    VocalDesk(){
        m->sampleRate=48000;m->channels=2;m->id="voice";
        m->interleaved.resize(96000);
        for(int j=0;j<48000;++j) {
            double f=j<24000?215.:256.;
            m->interleaved[j*2]=float(.22*std::sin(6.283185307*f*j/48000)+.09*std::sin(12.566370614*f*j/48000));
            m->interleaved[j*2+1]=0;
        }
        p->bpm=120;p->metronome=p->loop=false;p->media[m->id]=m;
        Track t;t.type=TrackType::Audio;t.output="master";t.id=t.name="Vocal";t.pan=-1;
        Clip c;c.id=c.name="Verse";c.mediaId=m->id;c.lengthQ=2;c.recordedSource=InputSource::Left;
        t.clips.push_back(c);p->tracks.push_back(t);
        e.prepare(48000,128);e.setProject(p);
    }
};
float freq(const float* data,int first=3600,int last=20400){
    int start=0,end=0,n=0;
    for(int i=first;i<last;i++)if(data[i*2]<=0 && data[i*2+2]>0){
        if(!n)start=i;
        end=i;++n;
    }
    return end>start?48000.f*(n-1)/(end-start):0;
}
struct TempVoice {
    std::filesystem::path dir=std::filesystem::temp_directory_path()/("ghovlz-voice-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ~TempVoice(){std::error_code ec;std::filesystem::remove_all(dir,ec);}
};
Target target(Studio& s,A a,int sub=-999){
    for(auto& h:s.targets)if(h.action==a && (sub==-999||h.sub==sub))return h;
    return {};
}
}
TEST_CASE("Voice analyzer separates held notes and hears only the selected input","[voice]"){
    VocalDesk d;auto& m=*d.m;
    auto v=detectVocal(m,InputSource::Left,0,48000);
    REQUIRE(v.notes.size()==2);
    CHECK(v.notes[0].center==Approx(56.602).margin(.09));
    CHECK(v.notes[1].center==Approx(59.62).margin(.09));
    CHECK(detectVocal(m,InputSource::Right,0,48000).notes.empty());
    auto& n=v.notes[0];
    REQUIRE(renderVocal(m,n));CHECK_FALSE(n.pcm);
    n.cents=100;
    REQUIRE(renderVocal(m,n));REQUIRE(n.pcm);
    CHECK(freq(n.pcm->data())==Approx(215*std::exp2(1./12)).margin(1));
    CHECK(n.pcm->size()==2*size_t(n.end-n.first));
    CHECK(std::all_of(n.pcm->begin(),n.pcm->end(),[](float x){return std::isfinite(x)&&std::abs(x)<.34;}));
    n.cents=-300;
    REQUIRE(renderVocal(m,n));
    CHECK(freq(n.pcm->data())==Approx(215*std::exp2(-3./12)).margin(1));
    n.end=90000;CHECK_FALSE(renderVocal(m,n));
}
TEST_CASE("Pitch dock gestures edit audible playback and undo without replacing audio","[voice]"){
    VocalDesk d;Studio s(d.e);s.select(0,0);
    auto c=makeSoftwareCanvas(1280,830);
    s.run(A::VocalOpen);
    REQUIRE(s.voice.active);
    REQUIRE(s.voice.job.valid());
    s.voice.job.wait();paintFrame(*c,Frame{&s});
    auto row=target(s,A::VocalNoteDrag);
    REQUIRE(row.action==A::VocalNoteDrag);
    auto b=row.box;float x=b.x+b.w*.5f,y=b.y+b.h*.5f;
    s.press(x,y);s.move(x,y-s.voice.step);s.release();
    REQUIRE(s.selected()->vocal);
    CHECK(s.selected()->vocal->notes[0].cents==100);
    CHECK(s.past.size()==1);
    CHECK(s.p.media.size()==1);CHECK_FALSE(s.selected()->vocalBypass);
    auto read=[&](){
        d.e.stop();d.e.seek(0);d.e.play();
        std::vector<float> stereo(48000);d.e.process(stereo.data(),nullptr,24000);d.e.stop();
        return freq(stereo.data());
    };
    CHECK(read()==Approx(227.8).margin(1));
    s.run(A::VocalBypass);CHECK(read()==Approx(215).margin(1));
    s.run(A::Undo);CHECK(read()==Approx(227.8).margin(1));
    s.run(A::VocalCenter);CHECK(s.selected()->vocal->notes[0].cents==Approx(140).margin(5));
    s.run(A::VocalSmooth);CHECK(s.selected()->vocal->notes[0].steady==.25f);
    s.run(A::VocalSplit,500);CHECK(s.selected()->vocal->notes.size()==3);
    s.run(A::Undo);CHECK(s.selected()->vocal->notes.size()==2);
    TempVoice temp;
    REQUIRE(d.p->saveToFolder(temp.dir.string()));
    Project restored;REQUIRE(restored.loadFromFolder(temp.dir.string()));
    auto voice=restored.tracks[0].clips[0].vocal;
    REQUIRE(voice);REQUIRE(voice->notes[0].pcm);
    CHECK(freq(voice->notes[0].pcm->data())==Approx(233.08).margin(1.5));
    CHECK(freq(d.m->interleaved.data())==Approx(215).margin(1));
    s.run(A::VocalReset);CHECK(read()==Approx(215).margin(1));
}
TEST_CASE("Both edges snap absolute positions, preserve source and support free trimming","[voice][edges43]") {
    VocalDesk d;Studio s(d.e);s.select(0,0);auto* clip=s.selected();
    clip->startQ=1.16;clip->offsetQ=.16;clip->lengthQ=1.5;
    clip->automation.push_back({"gain",{{.8,.7f,0}}});
    s.panel=0;s.grid=3;s.left=0;s.span=5;
    auto c=makeSoftwareCanvas(1366,830);
    auto edit=[&](int side,double delta){
        paintFrame(*c,Frame{&s});
        auto h=target(s,A::Trim,side);
        REQUIRE(h.action==A::Trim);float x=h.box.x+h.box.w*.5f,y=h.box.y+7;
        REQUIRE(s.hit(x,y).action==A::Trim);
        s.press(x,y);s.move(x+float(delta*s.timeline.w/s.span),y);s.release();
    };
    edit(1,.27);
    CHECK(clip->startQ==Approx(1.5));CHECK(clip->offsetQ==Approx(.5));CHECK(clip->lengthQ==Approx(1.16));
    CHECK(clip->automation[0].points[0].quarter==Approx(.46));
    edit(-1,.17);CHECK(clip->startQ+clip->lengthQ==Approx(2.75));
    edit(1,-2.);CHECK(clip->startQ==Approx(1));CHECK(clip->offsetQ==Approx(0));
    s.grid=5;edit(1,.163);CHECK(clip->startQ==Approx(1.163).margin(.0001));
    s.grid=3;s.altDown=true;edit(-1,.121);
    CHECK(clip->startQ+clip->lengthQ==Approx(2.871).margin(.0001));
    s.run(A::Undo);CHECK(s.selected()->startQ+s.selected()->lengthQ==Approx(2.75));
}
TEST_CASE("MIDI crop and untrim restore crossing notes, hidden attacks and linked offsets","[voice][edges43]") {
    VocalDesk d;auto& t=d.p->tracks[0];t.editLink="pair";
    auto midi=t;midi.id="midi";midi.type=TrackType::Midi;midi.clips[0].id="m";
    auto& m=midi.clips[0];m.mediaId.clear();m.notes={{.1,.1,61,.7f},{.2,.8,63,.7f},{1,.2,65,.7f}};
    d.p->tracks.push_back(midi);d.e.setProject(d.p);
    Studio s(d.e);s.grid=3;s.select(1,0);
    auto crop=[&](int dx){
        s.timeline={0,0,800,300};s.span=8;
        s.targets={{{390,100,20,20},A::Trim,1,0,1}};
        s.press(400,110);s.move(400+dx,110);s.release();
    };
    crop(50);
    auto& note=s.selected()->notes;
    CHECK(s.track(0)->clips[0].offsetQ==Approx(.5));
    CHECK(note[0].lengthQ==0);CHECK(note[1].lengthQ==Approx(.5));CHECK(note[2].startQ==.5);
    crop(-50);
    CHECK(note[0].lengthQ==Approx(.1));CHECK(note[0].startQ==Approx(.1));CHECK(note[1].lengthQ==Approx(.8));
    CHECK(s.track(0)->clips[0].offsetQ==0);
}
TEST_CASE("Device menus stage endpoint and ASIO selections including input Off and scrolling","[voice][audio-panel]") {
    VocalDesk d;Studio s(d.e);auto& a=s.audioPanel;
    auto c=makeSoftwareCanvas(960,620);
    auto click=[&](A act,int k){
        paintFrame(*c,Frame{&s});
        Target h;
        for(auto& item:s.targets)if(item.action==act&&item.row==k)h=item;
        REQUIRE(h.action==act);
        float x=h.box.x+h.box.w*.5f,y=h.box.y+h.box.h*.5f;
        REQUIRE(s.hit(x,y).action==act);s.press(x,y);s.release();
    };
    a.devices.asioAvailable=true;
    for(int i=1;i<=12;i++)a.devices.outputs.push_back({std::to_string(i),"Headphones "+std::to_string(i)});
    a.devices.drivers={{"{12345678-1234-1234-1234-123456789ABC}","Interface"}};
    s.run(A::AudioSetup,1);click(A::AudioList,1);s.run(A::AudioCursor,12);click(A::AudioChoose,12);
    CHECK(a.draft.outputId=="12");CHECK(a.menu==0);
    click(A::AudioList,2);click(A::AudioChoose,1);CHECK(a.draft.inputId=="off");
    click(A::AudioBackend,1);click(A::AudioList,3);click(A::AudioChoose,0);
    CHECK(a.draft.device==a.devices.drivers[0].id);
    a.active=a.draft;a.asio={128,6,6,151,140};
    click(A::AudioList,4);click(A::AudioChoose,2);CHECK(a.draft.asioInput==1);
    click(A::AudioList,5);click(A::AudioChoose,2);CHECK(a.draft.asioOutput==2);
    CHECK(a.active.asioOutput==0);CHECK_FALSE(a.apply);CHECK_FALSE(s.dirty);
}

TEST_CASE("Vocal blends follow the transition handle and round-trip through project files","[voice]"){
    VocalDesk d;Studio s(d.e);s.select(0,0);s.run(A::VocalOpen);
    REQUIRE(s.voice.job.valid());s.voice.job.wait();
    auto c=makeSoftwareCanvas(1280,860);
    paintFrame(*c,Frame{&s});
    auto h=target(s,A::VocalBlendDrag);REQUIRE(h.action==A::VocalBlendDrag);
    float x=h.box.x+7,y=h.box.y+7;
    s.press(x,y);s.move(x+60,y);s.release();
    auto* layer=s.voiceNotes();REQUIRE(layer);
    REQUIRE(layer->notes.size()==2);
    auto& a=layer->notes[0];auto& b=layer->notes[1];
    CHECK(b.blendMs==200);
    REQUIRE(a.pcm);REQUIRE(b.pcm);
    auto blend=vocalBlend(a,b,48000,200);
    CHECK(blend.at(blend.first)==Approx(blend.a));
    CHECK(blend.at(blend.end)==Approx(blend.b));
    CHECK(blend.at(.5*(blend.first+blend.end))==Approx(.5*(blend.a+blend.b)));
    CHECK(freq(a.pcm->data(),a.end-a.first-2900,a.end-a.first-120)>217);
    CHECK(freq(b.pcm->data(),100,2600)<252);
    CHECK(std::abs(a.pcm->back())<.0001f);
    TempVoice temp;REQUIRE(d.p->saveToFolder(temp.dir.string()));
    Project copy;REQUIRE(copy.loadFromFolder(temp.dir.string()));
    auto restored=copy.tracks[0].clips[0].vocal;
    REQUIRE(restored);CHECK(restored->notes[1].blendMs==200);REQUIRE(restored->notes[1].pcm);
    paintFrame(*c,Frame{&s});h=target(s,A::VocalBlendDrag);s.press(h.box.x+7,h.box.y+7,true);s.release();
    REQUIRE(s.voiceNotes());CHECK(s.voiceNotes()->notes[1].blendMs==0);
    CHECK_FALSE(s.voiceNotes()->notes[0].pcm);CHECK_FALSE(s.voiceNotes()->notes[1].pcm);
}
TEST_CASE("Blank grid cells can be selected, looped and punched without a clip","[voice][ranges43]"){
    VocalDesk d;Studio s(d.e);s.panel=0;s.grid=2;s.span=10;s.left=0;
    auto c=makeSoftwareCanvas(1280,850);
    auto paint=[&](){paintFrame(*c,Frame{&s});};
    paint();auto lane=target(s,A::Lane);REQUIRE(lane.action==A::Lane);
    const float y=lane.box.y+lane.box.h*.5f;
    auto px=[&](double q){return s.timeline.x+float(q*s.timeline.w/s.span);};
    s.press(px(4)-3,y);s.release();
    CHECK(s.timeSelection.first==4);CHECK(s.timeSelection.end==4.5);
    CHECK(s.e.playhead()==Approx(4));
    s.run(A::LoopClip);CHECK(s.p.loopStart==4);CHECK(s.p.loopEnd==4.5);CHECK(s.p.fixedLoop);
    paint();s.press(px(6.83),y);s.move(px(4.13),y);s.release();
    CHECK(s.timeSelection.first==4);CHECK(s.timeSelection.end==7);
    paint();s.press(px(6),y,false,true);s.release();paint();
    REQUIRE(s.timeSelection.menu);
    auto menu=target(s,A::PunchRange);REQUIRE(menu.action==A::PunchRange);
    s.press(menu.box.x+18,menu.box.y+12);s.release();
    REQUIRE(s.p.punchIn);REQUIRE(s.p.punchOut);CHECK(s.p.loopStart==4);CHECK(s.p.loopEnd==7);
    paint();auto flag=target(s,A::PunchFlag);REQUIRE(flag.action==A::PunchFlag);
    float x=flag.box.x+8;float top=flag.box.y+7;
    s.press(x,top);s.move(x+px(.56)-px(0),top);s.release();
    CHECK(s.p.loopStart==Approx(4.5));CHECK(s.p.loopEnd==Approx(7));
    s.run(A::Undo);CHECK(s.p.loopStart==Approx(4));
    s.grid=5;paint();s.press(px(3.23),y);s.move(px(5.61),y);s.release();
    CHECK(s.timeSelection.first==Approx(3.23).margin(.001));
    CHECK(s.timeSelection.end==Approx(5.61).margin(.001));
}


TEST_CASE("Individual punch flags gate the recorded take even with Loop off","[voice][ranges43]"){
    VocalDesk d;
    d.p->tracks[0].arm=true;
    Studio s(d.e);s.panel=0;s.grid=2;s.span=10;s.left=0;
    auto c=makeSoftwareCanvas(1280,850);
    auto paint=[&](){paintFrame(*c,Frame{&s});};
    paint();auto lane=target(s,A::Lane);REQUIRE(lane.action==A::Lane);
    const float y=lane.box.y+lane.box.h*.5f;
    auto px=[&](double q){return s.timeline.x+float(q*s.timeline.w/s.span);};
    auto setOne=[&](double q,int which){
        paint();s.press(px(q),y);s.release();paint();
        s.press(px(q),y,false,true);s.release();paint();
        auto at=std::find_if(s.targets.begin(),s.targets.end(),[&](auto& t){return t.action==A::PunchRange && t.row==which;});
        REQUIRE(at!=s.targets.end());const auto b=at->box;
        s.press(b.x+12,b.y+9);s.release();
    };
    setOne(4.2,1);CHECK(s.p.punchIn);CHECK_FALSE(s.p.punchOut);
    setOne(5.6,2);CHECK(s.p.punchOut);
    CHECK(s.p.loopStart==4);CHECK(s.p.loopEnd==6);CHECK_FALSE(s.p.loop);
    paint();
    auto out=std::find_if(s.targets.begin(),s.targets.end(),[](auto& t){return t.action==A::PunchFlag && t.row==1;});
    REQUIRE(out!=s.targets.end());const auto b=out->box;
    s.press(b.x+12,b.y+7);s.move(b.x+12+px(0)-px(.54),b.y+7);s.release();
    REQUIRE(s.p.loopEnd==Approx(5.5));REQUIRE(s.p.loopStart==4);
    REQUIRE_FALSE(d.e.recording());
    d.e.seek(3.5);d.e.setRecording(true,0);REQUIRE(d.e.recording());d.e.play();
    REQUIRE(d.e.waitingForPunch());
    float input[256]{},output[256]{};
    for(int i=0;i<400 && !d.e.recordingStopPending();++i)d.e.process(output,input,128);
    REQUIRE(d.e.recordingStopPending());d.e.stop();
    REQUIRE(d.e.lastTakeCount()==1);
    auto& clips=s.p.tracks[0].clips;
    REQUIRE(clips.size()==2);
    const auto& take=clips.back();
    CHECK(take.startQ==Approx(4));CHECK(take.lengthQ==Approx(1.5));
    CHECK(s.p.media.at(take.mediaId)->interleaved.size()==72000);
}
