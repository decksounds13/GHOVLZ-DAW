#include "dsp/Devices.h"
#include <catch2/catch_test_macros.hpp>
#include <array>
#include <cmath>

using namespace ghovlz;
namespace {
AudioBuffer analogSignal(int frames) {
    AudioBuffer a(2,frames);
    for(int i=0;i<frames;++i)
        a.ch(0)[i]=a.ch(1)[i]=.35f*std::sin(.011f*i)+.23f*std::sin(.09f*i)+.2f*std::sin(.79f*i);
    return a;
}
}

TEST_CASE("Analog dry signal stays aligned with the oversampled path", "[analog]") {
    auto d=createDevice("analog");
    REQUIRE(d);
    REQUIRE(d->latency()==8);
    MidiBuffer midi;
    const auto original=analogSignal(257);
    for(bool zeroDrive:{false,true}) {
        d->prepare(48000,257);
        d->set("mix",zeroDrive ? 1.f : 0.f);
        if(zeroDrive)
            for(auto* id:{"lowDrive","midDrive","upperDrive","highDrive"}) d->set(id,0);
        auto a=original;
        d->process(a,midi);
        for(int c=0;c<2;++c) {
            CHECK(std::all_of(a.ch(c),a.ch(c)+8,[](float x){return x==0;}));
            CHECK(std::equal(a.ch(c)+8,a.ch(c)+257,original.ch(c)));
        }
    }
    d->bypass=true;
    auto a=original;
    d->process(a,midi);
    CHECK(a.data==original.data);
}

TEST_CASE("Analog renders repeatably across changing callback sizes without RT hits", "[analog]") {
    auto d=createDevice("analog");
    MidiBuffer midi;
    d->set("speed",4); d->set("drift",1); d->set("tolerance",1);
    const auto input=analogSignal(24000);
    auto whole=input;
    d->prepare(48000,whole.frames);
    const int before=rtGuardHits().load();
    { RtScope scope; d->process(whole,midi); }
    REQUIRE(rtGuardHits().load()==before);
    REQUIRE_FALSE(std::equal(whole.ch(0),whole.ch(0)+whole.frames,whole.ch(1)));
    d->prepare(48000,127);
    for(int start=0;start<input.frames;start+=127) {
        AudioBuffer slice(2,std::min(127,input.frames-start));
        for(int c=0;c<2;++c) std::copy_n(input.ch(c)+start,slice.frames,slice.ch(c));
        d->process(slice,midi);
        for(int c=0;c<2;++c)
            REQUIRE(std::equal(slice.ch(c),slice.ch(c)+slice.frames,whole.ch(c)+start));
    }
}

TEST_CASE("Analog motion changes curve shape and can leave the lows anchored", "[analog]") {
    auto d=createDevice("analog");
    MidiBuffer midi;
    d->prepare(48000,12000);
    d->set("speed",4); d->set("drift",1); d->set("tolerance",1); d->set("react",0);
    d->set("lowMotion",0); d->set("lowSpread",0); d->set("midMotion",1);
    const auto curve=[&](int b,int c,float x){return analogCurve(*d,b,c,x);};
    const float low=curve(0,0,.6f), left=curve(1,0,.6f), right=curve(1,1,.6f);
    CHECK(low==curve(0,1,.6f));
    // Equal gains would preserve the ratio of positive and negative outputs.
    CHECK(std::abs(left*curve(1,1,-.6f)-right*curve(1,0,-.6f))>.001f);
    auto audio=analogSignal(12000);
    d->process(audio,midi);
    CHECK(low==curve(0,0,.6f));
    CHECK(low==curve(0,1,.6f));
    CHECK(std::abs(curve(1,0,.6f)-left)>.0001f);
    CHECK(std::abs(curve(1,1,.6f)-right)>.0001f);
    const float unloaded=curve(0,0,.6f);
    d->set("react",1);
    CHECK(std::abs(unloaded-curve(0,0,.6f))>.001f);
    CHECK(curve(0,0,.6f)==curve(0,1,.6f));
    d->set("tolerance",0);
    d->prepare(48000,12000);
    audio=analogSignal(12000);
    d->process(audio,midi);
    CHECK(std::equal(audio.ch(0),audio.ch(0)+audio.frames,audio.ch(1)));
}

TEST_CASE("Analog flavors are distinct and silent at rest with no DC buildup", "[analog]") {
    auto d=createDevice("analog");
    MidiBuffer midi;
    std::array<float,4> values{};
    for(int k=0;k<4;++k) {
        d->prepare(48000,48000);
        for(auto* id:{"lowFlavor","midFlavor","upperFlavor","highFlavor"}) d->set(id,float(k));
        for(auto* id:{"lowDrive","midDrive","upperDrive","highDrive"}) d->set(id,30);
        d->set("drift",0); d->set("react",0);
        values[k]=analogCurve(*d,0,0,.04f);
        for(int j=0;j<k;++j) CHECK(std::abs(values[k]-values[j])>.0001f);
        AudioBuffer a(1,48000);
        d->process(a,midi);
        REQUIRE(a.peak()==0);
        for(int i=0;i<a.frames;++i) a.ch(0)[i]=.7f*std::sin(6.283185307179586*200*i/48000);
        d->process(a,midi);
        double sum=0;
        for(int i=24000;i<a.frames;++i) sum+=a.ch(0)[i];
        CHECK(std::abs(sum/24000)<.0001);
        CHECK(a.peak()>.01f);
    }
}

TEST_CASE("Analog Classic 3 reproduces the previous release and ignores four-band settings", "[analog]") {
    auto d=createDevice("analog");
    REQUIRE(d->params.size()==34);
    REQUIRE(d->params[17].id=="bands");
    REQUIRE(d->get("bands")==1);
    d->set("bands",0);
    d->set("speed",4); d->set("drift",.85f); d->set("tolerance",.8f);
    MidiBuffer midi;
    auto render=[&]{
        d->prepare(48000,24000);
        AudioBuffer a(2,24000);
        for(int i=0;i<a.frames;++i) a.ch(0)[i]=a.ch(1)[i]=float(i%127-63)*.01f;
        d->process(a,midi);
        return a;
    };
    // Samples captured from the pre-four-band processor at 48 kHz.
    const auto legacy=render();
    constexpr int taps[]={8,52,174,587,1204,5000,18951,23999};
    constexpr float reference[2][8]={
        {-.636071444f,-.227430031f,-.336787105f,.095400408f,-.177677006f,-.396378279f,-.411476403f,.576935649f},
        {-.653908193f,-.226745486f,-.332400948f,.102568224f,-.154892936f,-.372269571f,-.448209226f,.572545946f}};
    for(int c=0;c<2;++c)
        for(int i=0;i<8;++i) CHECK(std::abs(legacy.ch(c)[taps[i]]-reference[c][i])<.00001f);
    for(size_t i=18;i<d->params.size();++i) d->set(d->params[i].id,d->params[i].maxV);
    CHECK(render().data==legacy.data);
    d->set("bands",1);
    CHECK(render().data!=legacy.data);
}

TEST_CASE("Analog separates per-band static stereo differences, lean and movement", "[analog]") {
    auto d=createDevice("analog");
    MidiBuffer midi;
    d->set("react",0); d->set("speed",4); d->set("tolerance",1); d->set("drift",1);
    auto advance=[&]{
        auto a=analogSignal(10000);
        d->process(a,midi);
        return a;
    };
    constexpr const char* prefixes[]={"low","mid","upper","high"};
    for(int b=0;b<4;++b) {
        CAPTURE(b);
        const std::string prefix=prefixes[b];
        const auto curve=[&](int c){return analogCurve(*d,b,c,.7f);};
        d->prepare(48000,10000);
        d->set(prefix+"Motion",0); d->set(prefix+"Spread",1);
        const float left=curve(0), right=curve(1);
        CHECK(std::abs(left-right)>.001f);
        advance();
        CHECK(curve(0)==left);
        CHECK(curve(1)==right);
        d->set(prefix+"Spread",0);
        CHECK(curve(0)==curve(1));
        d->set(prefix+"Lean",1);
        const float leaningRight=curve(1);
        CHECK(leaningRight<curve(0));
        d->set(prefix+"Lean",-1);
        CHECK(curve(0)==leaningRight);
        d->set(prefix+"Lean",0);
        d->set(prefix+"Motion",1);
        const float start=curve(0);
        advance();
        CHECK(curve(0)==curve(1));
        CHECK(std::abs(curve(0)-start)>.00001f);
    }
    // Reset filter history before comparing identical stereo inputs. The
    // preceding asymmetric signal left a different DC tail in each channel.
    d->prepare(48000,10000);
    const auto matched=advance();
    CHECK(std::equal(matched.ch(0),matched.ch(0)+matched.frames,matched.ch(1)));
    for(const auto* prefix:prefixes) {
        d->set(std::string(prefix)+"Spread",1);
        d->set(std::string(prefix)+"Lean",1);
    }
    d->set("tolerance",0);
    const auto centered=advance();
    CHECK(std::equal(centered.ch(0),centered.ch(0)+centered.frames,centered.ch(1)));
}

TEST_CASE("Analog rate moves only the selected band and global drift freezes all profiles", "[analog]") {
    auto d=createDevice("analog");
    d->set("react",0); d->set("speed",4); d->set("tolerance",1); d->set("drift",1);
    d->set("upperSpread",1); d->set("upperMotion",1);
    MidiBuffer midi;
    auto render=[&](float rate) {
        d->prepare(48000,24000);
        d->set("upperRate",rate);
        auto a=analogSignal(24000);
        d->process(a,midi);
        std::array<float,8> values{};
        for(int i=0;i<8;++i) values[i]=analogCurve(*d,i/2,i%2,.6f);
        return values;
    };
    const auto slow=render(.25f), fast=render(4);
    for(int i=0;i<8;++i) {
        if(i/2==2) CHECK(std::abs(slow[i]-fast[i])>.00001f);
        else CHECK(slow[i]==fast[i]);
    }
    CHECK(std::abs((slow[4]-slow[5])-(fast[4]-fast[5]))>.001f);
    d->set("drift",0);
    CHECK(render(.25f)==render(4));
}

TEST_CASE("Analog clamps the middle crossover and stays finite at extreme settings", "[analog]") {
    auto d=createDevice("analog");
    MidiBuffer midi;
    d->set("lowX",800); d->set("highX",1000);
    d->set("drift",1); d->set("speed",4); d->set("tolerance",1); d->set("react",1);
    for(const std::string prefix:{"low","mid","upper","high"}) {
        d->set(prefix+"Motion",1); d->set(prefix+"Rate",4);
        d->set(prefix+"Spread",1); d->set(prefix+"Lean",-1); d->set(prefix+"Drive",30);
    }
    auto render=[&](float hz) {
        d->prepare(8000,4096);
        d->set("midX",hz);
        auto a=analogSignal(4096);
        d->process(a,midi);
        REQUIRE(std::all_of(a.data.begin(),a.data.end(),[](float x){return std::isfinite(x);}));
        return a;
    };
    const auto bottom=render(100), top=render(9000);
    CHECK(bottom.data==render(800*1.1f).data);
    CHECK(top.data==render(1000/1.1f).data);
    CHECK(bottom.data!=top.data);
}
