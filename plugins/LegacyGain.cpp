#ifdef _WIN32
#include "host/LegacyAbi.h"
#include <algorithm>
#include <cstring>
#include <new>

namespace {
using namespace ghovlz::legacy;

struct LegacyGain {
    Effect effect;
    int current=0;
    static constexpr const char* names[]={"Unity","Half","Boost"};
    struct Preset {
        float gain=.5f;
        float hidden=1.f; // deliberately not exposed as a host parameter
    } preset;

    LegacyGain() {
        effect.instance=this;
        effect.id=0x47484c47;
        effect.version=1000;
        effect.flags=(1<<4)|(1<<5); // processReplacing and program chunks
#if defined(GHOVLZ_INSTRUMENT_FIXTURE)
        effect.flags|=256; // Deliberately advertises effect category as well.
#endif
        effect.programs=3;
        effect.parameters=1;
        effect.inputs=effect.outputs=2;
        effect.dispatch=dispatch;
        effect.set=set;
        effect.get=get;
        effect.render=render<false>;
        effect.add=render<true>;
    }

    static LegacyGain* self(Effect* e) { return static_cast<LegacyGain*>(e->instance); }
    static intptr_t dispatch(Effect* e,int32_t op,int32_t index,intptr_t n,void* data,float) {
        switch (op) {
            case Open: case Rate: case Block: case Power: case Start: case Stop: return 1;
            case Close: delete self(e); return 1;
            case Category: return 1; // effect
            case GetProgram: return self(e)->current;
            case GetProgramName: return text(data,names[self(e)->current]);
            case GetProgramNameIndexed: return index>=0 && index<3 && text(data,names[index]);
            case SetProgram:
                if(n<0 || n>=3) return 0;
                self(e)->current=int(n);
                self(e)->preset={n==0?.5f:n==1?.25f:.75f,1.f};
                return 1;
            case GetChunk:
                if (!data || index!=1) return 0;
                *static_cast<void**>(data)=&self(e)->preset;
                return sizeof(Preset);
            case SetChunk:
                if (!data || index!=1 || n!=sizeof(Preset)) return 0;
                std::memcpy(&self(e)->preset,data,sizeof(Preset));
                return 1;
            case ParamName: return index==0 && text(data,"Gain");
            case Vendor: return text(data,"Decksounds");
            case Name: case Product: return text(data,"GHOVLZ Legacy Gain");
            case 58: return 2400; // VST version
            default: return 0;
        }
    }
    static bool text(void* destination,const char* source) {
        if (!destination) return false;
        std::memcpy(destination,source,std::strlen(source)+1);
        return true;
    }
    static float get(Effect* e,int32_t index) { return index==0?self(e)->preset.gain:0.f; }
    static void set(Effect* e,int32_t index,float value) {
        if (index==0) self(e)->preset.gain=std::clamp(value,0.f,1.f);
    }
    template<bool add>
    static void render(Effect* e,float** in,float** out,int32_t count) {
        const float scale=2.f*self(e)->preset.gain*self(e)->preset.hidden;
        for (int c=0;c<2;++c)
            for (int32_t i=0;i<count;++i) {
                const float sample=in[c][i]*scale;
                if constexpr (add) out[c][i]+=sample;
                else out[c][i]=sample;
            }
    }
};
}

extern "C" __declspec(dllexport) ghovlz::legacy::Effect* VSTPluginMain(ghovlz::legacy::Call host) {
    if (!host) return nullptr;
    auto* gain=new(std::nothrow) LegacyGain;
    return gain?&gain->effect:nullptr;
}
#endif
