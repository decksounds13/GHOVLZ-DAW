#include "dsp/WaveData.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

using namespace ghovlz;
namespace {
constexpr float pi=std::numbers::pi_v<float>;
float peak(const WaveFrame& frame) {
    float result=0;
    for(float x:frame) result=std::max(result,std::abs(x));
    return result;
}
float distance(const WaveFrame& a,const WaveFrame& b) {
    float result=0;
    for(size_t i=0;i<a.size();++i) result=std::max(result,std::abs(a[i]-b[i]));
    return result;
}
bool bounded(const WaveFrame& frame) {
    return std::all_of(frame.begin(),frame.end(),[](float x){return std::isfinite(x) && std::abs(x)<=1;});
}
WaveFrame partial(int k,float magnitude,float phase=0) {
    WaveSpectrum s{};
    s.amplitude[k]=magnitude;
    s.phase[k]=phase;
    return waveFromSpectrum(s);
}
}

TEST_CASE("Painted harmonic amplitude and phase use a unit sine as their reference","[wavedata32]") {
    const auto sine=basicWave(0);
    const auto pure=waveSpectrum(sine);
    CHECK(std::abs(pure.amplitude[1]-1)<.0001f);
    CHECK(std::abs(pure.phase[1])<.0001f);
    CHECK(distance(partial(1,1),sine)<.0001f);
    WaveSpectrum painted{};
    painted.amplitude[0]=.13f;painted.phase[0]=pi;
    painted.amplitude[1]=.25f;
    painted.amplitude[7]=.18f;painted.phase[7]=.7f;
    painted.amplitude[511]=.19f;painted.phase[511]=-2.3f;
    painted.amplitude[1024]=.08f;
    auto cycle=waveFromSpectrum(painted);
    CHECK(bounded(cycle));
    auto spectrum=waveSpectrum(cycle);
    for(int k:{0,1,7,511,1024}) {
        CAPTURE(k);
        CHECK(std::abs(spectrum.amplitude[k]-painted.amplitude[k])<.0001f);
        CHECK(std::abs(std::remainder(spectrum.phase[k]-painted.phase[k],2*pi))<.0001f);
    }
    CHECK(distance(waveFromSpectrum(spectrum),cycle)<.0002f);
    CHECK(std::abs(cycle.front()-(-.13f+.18f*std::sin(.7f)+.19f*std::sin(-2.3f)+.08f))<.0001f);
    painted.amplitude[3]=std::numeric_limits<float>::infinity();
    painted.amplitude[7]=1.e30f;
    painted.phase[511]=std::numeric_limits<float>::quiet_NaN();
    CHECK(bounded(waveFromSpectrum(painted)));
}

TEST_CASE("Morphs preserve keyframes and follow the short phase arc across pi","[wavedata32]") {
    WaveTable table;
    CHECK(peak(sampleWaveFrame(table,10))==0);
    const float angle=pi*170/180;
    const auto a=partial(3,.4f,angle),b=partial(3,.8f,-angle);
    table.keys={{16,a},{240,b}};
    for(int mode=0;mode<4;++mode) {
        table.morph=mode;
        CHECK(sampleWaveFrame(table,-10)==a);
        CHECK(sampleWaveFrame(table,16)==a);
        CHECK(sampleWaveFrame(table,240)==b);
        CHECK(sampleWaveFrame(table,400)==b);
    }
    table.morph=0;
    CHECK(sampleWaveFrame(table,239)==a);
    table.morph=1;
    const auto mixed=sampleWaveFrame(table,72);
    CHECK(std::abs(mixed[0]-(a[0]*.75f+b[0]*.25f))<.00001f);
    table.morph=2;
    const auto mid=sampleWaveFrame(table,128);
    CHECK(distance(mid,partial(3,.6f,pi))<.0003f);
    CHECK(mid==sampleWaveFrame(table,128));
    table.morph=3;
    CHECK(distance(sampleWaveFrame(table,128),partial(3,.6f,angle))<.0003f);
    // An in-place edit must invalidate the cached interpolation.
    table.keys[16]={};
    CHECK(distance(sampleWaveFrame(table,128),partial(3,.4f,-angle))<.0003f);
    table.keys[240]=partial(6,.4f,.8f);
    CHECK(distance(sampleWaveFrame(table,128),partial(6,.2f,.8f))<.0003f);
}

TEST_CASE("Cycle transforms correct phase, offset, boundaries and periodic detail","[wavedata32]") {
    auto sine=basicWave(0),frame=sine;
    processWaveFrame(frame,WaveOp::Shift,.25f);
    CHECK(std::abs(frame.front()+1)<.0001f);
    processWaveFrame(frame,WaveOp::Align);
    CHECK(distance(frame,sine)<.0001f);
    for(auto& v:frame) v=.38f*v+.42f;
    processWaveFrame(frame,WaveOp::RemoveDC);
    CHECK(std::abs(peak(frame)-.38f)<.0001f);
    processWaveFrame(frame,WaveOp::Normalize);
    CHECK(distance(frame,sine)<.0001f);
    processWaveFrame(frame,WaveOp::Invert);
    CHECK(std::abs(frame[512]+1)<.0001f);
    processWaveFrame(frame,WaveOp::Reverse);
    CHECK(std::abs(frame[511]-1)<.0001f);
    frame=basicWave(2);
    processWaveFrame(frame,WaveOp::Seam);
    CHECK(frame.front()==frame.back());
    CHECK(frame[512]==-.5f);
    processWaveFrame(frame,WaveOp::Mirror);
    CHECK(std::equal(frame.begin(),frame.end(),frame.rbegin()));
    for(size_t i=0;i<frame.size();++i) frame[i]=i%2?1.f:-1.f;
    processWaveFrame(frame,WaveOp::Smooth);
    CHECK(peak(frame)<.01f);
    frame=sine;
    processWaveFrame(frame,WaveOp::Sync,3.f/7);
    CHECK(distance(frame,partial(4,1))<.0002f);
    frame=sine;
    processWaveFrame(frame,WaveOp::Fold,1.f/7);
    CHECK(std::abs(frame[512])<.0001f);
    frame=sine;
    processWaveFrame(frame,WaveOp::Drive);
    CHECK(frame[128]>sine[128]);
    processWaveFrame(frame,WaveOp::Crush,1);
    CHECK(frame[128]==1);
    CHECK(frame[1536]==-1);
}

TEST_CASE("Harmonic filters keep selected partials and reject out of band bins","[wavedata32]") {
    WaveSpectrum s{};
    s.amplitude[1]=.1f;s.amplitude[2]=.2f;s.amplitude[11]=.3f;s.amplitude[12]=.25f;
    for(auto op:{WaveOp::Lowpass,WaveOp::Highpass,WaveOp::Even,WaveOp::Odd}) {
        auto frame=waveFromSpectrum(s);
        processWaveFrame(frame,op,.3f);
        const auto filtered=waveSpectrum(frame);
        for(int k:{1,2,11,12}) {
            const bool keep=op==WaveOp::Lowpass?k<=8:op==WaveOp::Highpass?k>=8:op==WaveOp::Even?k%2==0:k%2==1;
            CAPTURE(int(op),k);
            CHECK(std::abs(filtered.amplitude[k]-(keep?s.amplitude[k]:0))<.0001f);
        }
    }
}

TEST_CASE("Formulas generate a moving cycle with conventional arithmetic precedence","[wavedata32]") {
    WaveFrame out{};
    std::string error;
    REQUIRE(waveFormula("sin(2 * pi * x)",0,out,error));
    CHECK(error.empty());
    CHECK(distance(out,basicWave(0))<.00001f);
    REQUIRE(waveFormula("mix(saw(x), tri(x), t)",1,out,error));
    CHECK(distance(out,basicWave(1))<.00001f);
    REQUIRE(waveFormula("pulse(x, .5)",0,out,error));
    CHECK(out==basicWave(3));
    REQUIRE(waveFormula("2^3^2 / 512 + -2^2 / 4 + 2^-3",0,out,error));
    CHECK(out.front()==.125f);
    REQUIRE(waveFormula("clamp(tanh(pow(abs(sin(tau*x)), 2)*1e1)-t, -.5, .5)",.25f,out,error));
    CHECK(out.front()==-.25f);
    CHECK(out[512]==.5f);
    REQUIRE(waveFormula("sin(tau*x + t*sin(tau*3*x))",.6f,out,error));
    CHECK(bounded(out));
    CHECK(distance(out,basicWave(0))>.3f);
}

TEST_CASE("Invalid formulas fail without modifying the open frame","[wavedata32]") {
    auto frame=basicWave(4);
    const auto saved=frame;
    std::string error;
    auto invalid=[&](const std::string& text) {
        CAPTURE(text);
        REQUIRE_FALSE(waveFormula(text,0,frame,error));
        CHECK_FALSE(error.empty());
        CHECK(frame==saved);
    };
    for(const auto* text:{"","x x","x+","sin()","(.2","1/0","1/(x-.5)","1e9999","pow(1)","sqrt(-1)",
                         "clamp(x,1,-1)","cos(x,1)","x;z","invalid(x)","2%0","exp(1000)"}) invalid(text);
    invalid(std::string(120,'-')+"x");
    invalid(std::string(25,'(')+"x"+std::string(25,')'));
    invalid(std::string(513,'x'));
    invalid(std::string("x\0+x",4));
    std::string longSum="x";
    for(int n=0;n<80;++n) longSum+="+x";
    invalid(longSum);
    CHECK_FALSE(waveFormula("t",std::numeric_limits<float>::quiet_NaN(),frame,error));
    CHECK(frame==saved);
}
