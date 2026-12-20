#include "ui/ProjectMemory.h"
#include <catch2/catch_test_macros.hpp>

using namespace ghovlz;
namespace {
Project memorySession(int tracks) {
    Project p;
    p.master.id="master";
    p.master.type=TrackType::Master;
    for(int i=0;i<tracks;++i) {
        Track t;
        t.id=std::to_string(i);
        p.tracks.push_back(t);
    }
    return p;
}
MediaPtr wave(size_t samples) {
    auto source=std::make_shared<Media>();
    source->interleaved.resize(samples);
    return source;
}
uint64_t pcm(const MediaPtr& source) {
    return source->interleaved.capacity()*sizeof(float);
}
}

TEST_CASE("Project memory shares each PCM allocation across distinct clip and slot owners","[performance21]") {
    auto p=memorySession(3);
    auto a=wave(101), b=wave(32), orphan=wave(64);
    p.media={{"one",a},{"alias",a},{"two",b},{"unused",orphan},{"null",{}}};
    Clip clip;
    clip.mediaId="one";
    p.tracks[0].clips.assign(5,clip);
    p.tracks[0].slots={clip,{},clip};
    p.tracks[1].slots={clip};
    clip.mediaId="alias";
    p.tracks[0].clips.push_back(clip);
    p.tracks[2].clips.push_back(clip);
    clip.mediaId="two";
    p.tracks[2].clips.push_back(clip);
    clip.mediaId="missing";p.tracks[2].clips.push_back(clip);
    clip.mediaId="null";p.tracks[2].slots={clip};
    const auto m=projectMemory(p);
    CHECK(m.total.media==pcm(a)+pcm(b)+pcm(orphan));
    CHECK(m.total.shared==pcm(a));
    CHECK(m.tracks.size()==4);
    CHECK(m.tracks.at("master").media==0);
    uint64_t sum=0,totalTracks=0;
    for(int i=0;i<3;++i) {
        const auto& track=m.tracks.at(std::to_string(i));
        const auto share=pcm(a)/3+(uint64_t(i)<pcm(a)%3);
        CHECK(track.shared==share);
        CHECK(track.media==share+(i==2?pcm(b):0));
        CHECK(track.total>=track.media+sizeof(Track));
        sum+=track.media;
        totalTracks+=track.total;
    }
    CHECK(sum==pcm(a)+pcm(b));
    CHECK(m.total.total>=totalTracks+pcm(orphan)+m.tracks.at("master").total);
    p.tracks.resize(1);
    const auto single=projectMemory(p);
    CHECK(single.tracks.at("0").media==pcm(a));
    CHECK(single.tracks.at("0").shared==0);
    CHECK(single.total.shared==0);
    CHECK(single.total.media==m.total.media);
}

TEST_CASE("Project memory attributes track and device lanes, notes, slot and saved plug-in storage","[performance21]") {
    auto p=memorySession(2);
    auto& t=p.tracks[1];
    t.devices.emplace_back().id="d";
    p.master.devices.emplace_back().id="main";
    auto before=projectMemory(p);
    t.devices.front().state.assign(64000,'x');
    t.devices.front().params["drive"]=42;
    auto device=projectMemory(p);
    auto delta=device.total.devices-before.total.devices;
    CHECK(delta>=64000);
    CHECK(device.tracks.at("1").devices==before.tracks.at("1").devices+delta);
    CHECK(device.total.total==before.total.total+delta);
    CHECK(device.tracks.at("master").devices>=sizeof(DeviceState));
    CHECK(device.tracks.at("0").devices==0);

    Clip c;c.notes.resize(40);c.automation.emplace_back().points.resize(200);
    t.slots={std::nullopt,c};
    auto slot=projectMemory(p);
    const auto minBytes=2*sizeof(std::optional<Clip>)+40*sizeof(Note)+sizeof(Lane)+200*sizeof(AutoPoint);
    CHECK(slot.tracks.at("1").total>=device.tracks.at("1").total+minBytes);
    CHECK(slot.total.devices==device.total.devices);

    p.automation={{"track:0:pan",{}},{"device:d:drive",{}},{"device:main:@output",{}},{"device:unknown:mix",{}}};
    p.midiBindings.push_back({0,1,"device:d:drive"});
    auto lanes=projectMemory(p);
    CHECK(lanes.tracks.at("1").total>=slot.tracks.at("1").total+sizeof(Lane)+sizeof(MidiBinding));
    for(auto& lane:p.automation) lane.points.reserve(500);
    auto larger=projectMemory(p);
    for(size_t i=0;i<3;++i) {
        auto id=i==2?"master":std::to_string(i);
        CHECK(larger.tracks.at(id).total==lanes.tracks.at(id).total+p.automation[i].points.capacity()*sizeof(AutoPoint));
    }
    CHECK(larger.total.total>=lanes.total.total+2000*sizeof(AutoPoint));
}

TEST_CASE("An empty project has an embedded master and no invented PCM or device heaps","[performance21]") {
    auto p=memorySession(0);
    const auto usage=projectMemory(p);
    CHECK(usage.tracks.at("master").total>=sizeof(Track));
    CHECK(usage.total.total>=sizeof(Project));
    CHECK(usage.total.shared==0);
    CHECK(usage.total.media==0);
    CHECK(usage.total.devices==0);
}
