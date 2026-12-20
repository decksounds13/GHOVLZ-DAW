#include "ui/EffectGraph.h"
#include "ui/DisplayGlass.h"
#include "dsp/Devices.h"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <cstdint>

using namespace ghovlz;
namespace {
uint64_t preview(const Device& d,int h=96,int w=236) {
    auto canvas=makeSoftwareCanvas(w+8,h+8);
    canvas->begin();
    canvas->clear({0,0,0});
    drawDockDisplay(*canvas,{4,4,float(w),float(h)},d,{254,174,56},48000,120);
    canvas->end();
    const auto* pixels=softwarePixels(*canvas);
    REQUIRE(pixels);
    uint64_t hash=17;
    for(int y=0;y<h+8;++y)for(int x=0;x<w+8;++x){
        auto* p=pixels+4*(y*(w+8)+x);
        if((x<2 || y<2 || x>=w+6 || y>=h+6) && (p[0]||p[1]||p[2]))FAIL("display spilled outside its inset");
        for(int k=0;k<3;++k)hash=hash*131+p[k];
    }
    return hash;
}
}
TEST_CASE("Compact display bounded at short and normal heights for every rack graph","[display47]"){
    for(const auto& type:nativeDeviceTypes()){
        if(type=="eq" || type=="tuner" || type=="beatbox")continue; // Separate interactive displays.
        CAPTURE(type);
        auto d=createDevice(type);REQUIRE(d);d->prepare(48000,128);
        for(int h:{20,48,96}){
            CAPTURE(h);const auto result=preview(*d,h,179);
            d->bypass=true;CHECK(result!=preview(*d,h,179));d->bypass=false;
        }
    }
}
TEST_CASE("Glue follows threshold knee ratio mix makeup and the input tap","[display47]"){
    auto d=createDevice("compressor");d->prepare(48000,128);
    d->set("threshold",-24);d->set("ratio",4);d->set("knee",0);
    auto last=preview(*d);
    auto change=[&](const char* key,float value){
        CAPTURE(key);d->set(key,value);
        auto image=preview(*d);CHECK(image!=last);last=image;
    };
    change("knee",20);change("ratio",8);change("threshold",-15);change("makeup",4);change("mix",.4f);
    d->inputMeter.peak[1]=.5f;CHECK(last!=preview(*d));d->bypass=true;
    const auto bypass=preview(*d);d->inputMeter.peak[1]=.1f;CHECK(bypass==preview(*d));
}
TEST_CASE("Third-party displays show measured stereo peaks without invented transfer plots","[display47]"){
    auto d=createDevice("utility");d->type="vst3";
    auto silent=preview(*d);
    d->set("gain",10);CHECK(silent==preview(*d));
    d->inputMeter.peak[1]=.5f;auto in=preview(*d);CHECK(in!=silent);
    d->outputMeter.peak[0]=.9f;CHECK(preview(*d)!=in);
}
TEST_CASE("Glass stays inside the outer rim of an instrument display","[display47]"){
    auto c=makeSoftwareCanvas(240,84);
    c->begin();c->clear({0,0,0});displayGlass(*c,{2,2,236,80});c->end();
    const auto* src=softwarePixels(*c);
    int upper=0,lower=0,interior=0;
    for(int y=0;y<84;++y)for(int x=0;x<240;++x){
        auto* pixel=src+4*(y*240+x);
        if(x>=9 && x<231 && y>=9 && y<75)interior+=pixel[0];
        if(x<50 && y<26)upper+=pixel[0];
        if(x>=190 && y>=58)lower+=pixel[0];
    }
    CHECK(upper>lower);CHECK(lower>0);CHECK(interior==0);
}
