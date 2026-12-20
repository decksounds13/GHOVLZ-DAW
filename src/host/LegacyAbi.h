#pragma once
#include <cstdint>
#include <cstddef>

// Windows x64 calling convention and wire layout for the VST 2.4 entry point.
// Only the fields shared across the binary boundary belong here.
namespace ghovlz::legacy {
struct Effect;
using Call=intptr_t (*)(Effect*,int32_t,int32_t,intptr_t,void*,float);
using Render=void (*)(Effect*,float**,float**,int32_t);
using Create=Effect* (*)(Call);
constexpr int32_t magic=0x56737450;
struct Effect {
    int32_t tag=magic;
    Call dispatch=nullptr;
    Render add=nullptr;
    void (*set)(Effect*,int32_t,float)=nullptr;
    float (*get)(Effect*,int32_t)=nullptr;
    int32_t programs=0,parameters=0,inputs=0,outputs=0,flags=0;
    intptr_t reserved[2]{};
    int32_t latency=0,quality[2]{};
    float ratio=1;
    void *instance=nullptr,*host=nullptr;
    int32_t id=0,version=0;
    Render render=nullptr;
    void (*render64)(Effect*,double**,double**,int32_t)=nullptr;
    char future[56]{};
};
struct Event {
    int32_t type=1,size=32,offset=0,flags=0,length=0,position=0;
    uint8_t data[4]{};
    int8_t tuning=0;
    uint8_t velocity=0,pad[2]{};
};
struct Events {
    int32_t count=0;
    intptr_t reserved=0;
    Event* pointers[512]{};
};
struct Bounds {int16_t top,left,bottom,right;};
static_assert(sizeof(Effect)==192 && offsetof(Effect,render)==120 && sizeof(Event)==32);
enum Dispatch { Open=0,Close=1,SetProgram=2,GetProgram=3,GetProgramName=5,ParamName=8,Rate=10,Block=11,Power=12,EditorRect=13,
    EditorOpen=14,EditorClose=15,EditorIdle=19,GetChunk=23,SetChunk=24,SendEvents=25,Category=35,
    GetProgramNameIndexed=29,Name=45,Vendor=47,Product=48,BeginSetProgram=67,EndSetProgram=68,Start=71,Stop=72 };
enum Host { Automate=0,Version=1,GetTime=7,Resize=15,GetRate=16,GetBlock=17,
    ProcessLevel=23,HostVendor=32,HostProduct=33,HostVersion=34,CanDo=37,Begin=43,End=44 };
}
