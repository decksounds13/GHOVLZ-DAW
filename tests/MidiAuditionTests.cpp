#include "ui/MidiAudition.h"
#include "dsp/Arc.h"
#include "engine/Transcribe.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>

using namespace ghovlz;

namespace {
float peakIn(const Media& media,int from,int to) {
    float peak=0;
    for(int i=2*from;i<2*to;++i)
        peak=std::max(peak,std::abs(media.interleaved[i]));
    return peak;
}
}

TEST_CASE("MIDI preview uses the patch and GM drum assignments of the inserted device","[assistant21]") {
    const auto keys=midiPreviewInstrument(false),drums=midiPreviewInstrument(true);
    REQUIRE(keys.type=="arc");
    CHECK(keys.id.empty());
    const auto& patches=arcPresets();
    auto glass=std::find_if(patches.begin(),patches.end(),[](const auto& p){return p.name=="Glass Keys";});
    REQUIRE(glass!=patches.end());
    CHECK(keys.params==glass->params);
    REQUIRE(drums.type=="beatbox");
    CHECK(drums.id.empty());
    CHECK(drums.params.at("kit")==1);
    for(size_t pad=0;pad<gmMap.size();++pad)
        CHECK(drums.params.at("note"+std::to_string(pad))==gmMap[pad]);
}

TEST_CASE("Audition preserves beat timing, stereo headroom and instrument decay","[assistant21]") {
    constexpr int rate=16000, beat=7680; // 125 BPM, one quarter is exactly 30 processing blocks.
    for(bool drums:{false,true}) {
        CAPTURE(drums);
        MidiSpec spec{125,4,4,1,drums};
        MidiPlan plan{"Two hits",4,{{1,.25,drums?36:60,.9f},{3.96875,.03125,drums?38:67,.88f}}};
        auto audio=renderMidiPreview(plan,spec,rate);
        REQUIRE(audio);
        CHECK(audio->sampleRate==rate);
        REQUIRE(audio->channels==2);
        constexpr int end=4*beat,total=end+rate*3/4;
        REQUIRE(audio->interleaved.size()==2*total);
        CHECK(std::all_of(audio->interleaved.begin(),audio->interleaved.end(),
            [](float sample){return std::isfinite(sample) && std::abs(sample)<=.5f;}));
        CHECK(peakIn(*audio,0,beat)==0);
        CHECK(peakIn(*audio,beat,beat+512)>.001f);
        CHECK(peakIn(*audio,end,end+512)>.001f);
        CHECK(peakIn(*audio,total-1,total)==0);
        auto repeat=renderMidiPreview(plan,spec,rate);
        REQUIRE(repeat);
        CHECK(repeat->interleaved==audio->interleaved);
    }
}

TEST_CASE("Audition handles fractional offsets, dynamics and playback bounds","[assistant21]") {
    MidiSpec spec{137,4,4,1,true};
    MidiPlan plan{"Kick",4,{{.5,.25,gmMap[0],1}}};
    constexpr int rate=8000;
    const int onset=int(std::ceil(.5*60*rate/137.));
    auto loud=renderMidiPreview(plan,spec,rate);
    REQUIRE(loud);
    CHECK(peakIn(*loud,0,onset)==0);
    // Strike::tick starts the click-free envelope at (1 - attack) == 0.
    CHECK(peakIn(*loud,onset,onset+1)==0);
    CHECK(peakIn(*loud,onset+1,onset+2)>0);
    plan.notes[0].velocity=.2f;
    auto soft=renderMidiPreview(plan,spec,rate);
    REQUIRE(soft);
    CHECK(peakIn(*soft,onset,onset+256)<peakIn(*loud,onset,onset+256));
    CHECK_FALSE(renderMidiPreview(plan,spec,0));
    CHECK_FALSE(renderMidiPreview(plan,spec,384000));
    plan.notes[0].pitch=128;
    CHECK_FALSE(renderMidiPreview(plan,spec,rate));
    CHECK_FALSE(renderMidiPreview({},spec,rate));

    MidiSpec slow{40,4,4,8,true};
    MidiPlan longPhrase{"Slow kick",32,{{0,.5,36,.8f},{30,.5,36,.8f}}};
    auto excerpt=renderMidiPreview(longPhrase,slow,rate);
    REQUIRE(excerpt);
    CHECK(excerpt->interleaved.size()==2*(32*rate+rate*3/4));
    CHECK(longPhrase.notes.size()==2);
    longPhrase.notes.erase(longPhrase.notes.begin());
    CHECK_FALSE(renderMidiPreview(longPhrase,slow,rate));
}
