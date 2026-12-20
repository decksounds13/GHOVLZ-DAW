#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "public.sdk/source/vst/vstbus.h"
#include "public.sdk/source/common/pluginview.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstplugview.h"

#include <cstdlib>
#include <cstring>

namespace Steinberg {
namespace Vst {

static constexpr ParamID kGainId = 100;
static constexpr ParamID kProgramId = 101;
static constexpr ParamID kVolumeCC = 102, kPanCC = 103, kExpressionCC = 104;

// The native-frame test runs hidden. Requesting a size during attachment
// exercises a call that real editors make before attached() has returned.
class FrameFixture final : public CPluginView, public IParameterFinder {
    IPtr<IComponentHandler> handler;
    int sizing;
public:
    DEFINE_INTERFACES
        DEF_INTERFACE(IParameterFinder)
    END_DEFINE_INTERFACES(CPluginView)
    REFCOUNT_METHODS(CPluginView)

    tresult PLUGIN_API findParameter(int32 x,int32 y,ParamID& id) SMTG_OVERRIDE {
        if(sizing!=4 || y<10 || y>40 || x<10 || x>=100)return kResultFalse;
        id=x<40?kGainId:x<70?kVolumeCC:kProgramId;
        return kResultTrue;
    }
    tresult PLUGIN_API onKeyDown(char16 key,int16,int16) SMTG_OVERRIDE {
        if(!handler || sizing!=4)return kResultFalse;
        // Trigger true SDK callbacks after attachment, without a physical mouse.
        switch(key>='a' && key<='z'?key-32:key){
            case 'A':handler->beginEdit(kGainId);handler->endEdit(kGainId);break;
            case 'B':handler->beginEdit(kVolumeCC);handler->endEdit(kVolumeCC);break;
            case 'C':handler->performEdit(kGainId,.67);break;
            case 'D':handler->beginEdit(kGainId);handler->performEdit(kGainId,.6);
                     handler->performEdit(kGainId,.8);handler->endEdit(kGainId);break;
            case 'E':handler->beginEdit(kProgramId);handler->endEdit(kProgramId);break;
            case 'F':handler->restartComponent(kParamValuesChanged);break;
            case 'G':handler->beginEdit(106);handler->endEdit(106);break;
            case 'H':handler->beginEdit(107);handler->endEdit(107);break;
            default:return kResultFalse;
        }
        return kResultTrue;
    }
    explicit FrameFixture(IComponentHandler* h,int mode=0):handler(h),sizing(mode) {
        setRect({0,0,240,96});
    }
    tresult PLUGIN_API getSize(ViewRect* size) SMTG_OVERRIDE {
        if (sizing==1) return kResultFalse;
        if (sizing==2 && !isAttached()) { *size={0,0,0,0}; return kResultTrue; }
        if (sizing==3) { *size={0,0,100000,100000}; return kResultTrue; }
        return CPluginView::getSize(size);
    }
    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) SMTG_OVERRIDE {
        return type && !std::strcmp(type,kPlatformTypeHWND)?kResultTrue:kResultFalse;
    }
    void attachedToParent() SMTG_OVERRIDE {
        ViewRect desired{0,0,312,140};
        if (sizing==2) setRect(desired);
        else if (sizing!=3 && plugFrame) plugFrame->resizeView(this,&desired);
        if (handler && sizing!=4) {
            handler->beginEdit(kGainId);
            handler->performEdit(kGainId,.6);
        }
    }
    void removedFromParent() SMTG_OVERRIDE {
        if (handler) handler->endEdit(kGainId);
    }
};

class GainProcessor final : public SingleComponentEffect {
    AudioBus* aux[2]{};
public:
    static FUnknown* createInstance(void*) { return static_cast<IAudioProcessor*>(new GainProcessor); }

    tresult PLUGIN_API initialize(FUnknown* context) SMTG_OVERRIDE {
        const tresult r = SingleComponentEffect::initialize(context);
        if (r != kResultOk)
            return r;
        addAudioInput(STR16("Stereo In"), SpeakerArr::kStereo);
        addAudioOutput(STR16("Stereo Out"), SpeakerArr::kStereo);
        if(std::getenv("GHOVLZ_TEST_SPLIT")) {
            addEventInput(STR16("MIDI In"),16);
            aux[0]=addAudioOutput(STR16("Close"),SpeakerArr::kStereo,kAux,0);
            aux[1]=addAudioOutput(STR16("Room"),SpeakerArr::kMono,kAux,0);
        }
        parameters.addParameter(STR16("Gain"), nullptr, 0, 0.5, ParameterInfo::kCanAutomate, kGainId);
        // The exposed CC values describe the last event, not the kit's
        // saved mix. Writing even the default zero issues an actual CC.
        const char* test=std::getenv("GHOVLZ_TEST_EDIT");
        if(test && !std::strcmp(test,"listen")){
            parameters.addParameter(STR16("Volume CC"),nullptr,127,0,ParameterInfo::kCanAutomate,kVolumeCC);
            parameters.addParameter(STR16("Not automated"),nullptr,0,0,0,106);
            parameters.addParameter(STR16("Meter"),nullptr,0,0,ParameterInfo::kIsReadOnly,107);
        }
        if(test && !std::strcmp(test,"cc")) {
            parameters.addParameter(STR16("Volume CC"),nullptr,127,0,ParameterInfo::kCanAutomate,kVolumeCC);
            parameters.addParameter(STR16("Pan CC"),nullptr,127,0,ParameterInfo::kCanAutomate,kPanCC);
            parameters.addParameter(STR16("Expression CC"),nullptr,127,0,ParameterInfo::kCanAutomate,kExpressionCC);
        }
        auto* programs=new StringListParameter(STR16("Program"),kProgramId,nullptr,ParameterInfo::kIsProgramChange|ParameterInfo::kIsList);
        programs->appendString(STR16("Unity"));
        programs->appendString(STR16("Half"));
        programs->appendString(STR16("Boost"));
        parameters.addParameter(programs);
        return kResultOk;
    }
    tresult PLUGIN_API setProcessing(TBool) SMTG_OVERRIDE { return kResultOk; }
    IPlugView* PLUGIN_API createView(FIDString name) SMTG_OVERRIDE {
        // Exercise the real controller-to-host ABI without requiring a
        // desktop or graphic editor in the headless integration test.
        const char* enabled=std::getenv("GHOVLZ_TEST_EDIT");
        if (enabled && std::strcmp(enabled,"listen")==0) return new FrameFixture(getComponentHandler(),4);
        if (enabled && std::strcmp(enabled,"frame")==0) return new FrameFixture(getComponentHandler());
        if (enabled && std::strcmp(enabled,"deferred")==0) return new FrameFixture(getComponentHandler(),1);
        if (enabled && std::strcmp(enabled,"postattach")==0) return new FrameFixture(getComponentHandler(),2);
        if (enabled && std::strcmp(enabled,"oversize")==0) return new FrameFixture(getComponentHandler(),3);
        if (enabled && std::strcmp(enabled,"1")==0 && name && std::strcmp(name,ViewType::kEditor)==0) {
            beginEdit(kGainId);
            performEdit(kGainId,.7);
            endEdit(kGainId);
        }
        return nullptr;
    }
    tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue value) SMTG_OVERRIDE {
        const tresult r = SingleComponentEffect::setParamNormalized(id, value);
        if (id == kGainId)
            gain_ = static_cast<float>(value) * 2.f;
        if(id==kVolumeCC) volume_=float(value);
        if(id==kPanCC) pan_=float(value);
        if(id==kExpressionCC) expression_=float(value);
        if (id == kProgramId)
            setParamNormalized(kGainId,value<.25?.5:value<.75?.25:.75);
        return r;
    }
    tresult PLUGIN_API process(ProcessData& data) SMTG_OVERRIDE {
        if (data.inputParameterChanges) {
            const int32 queues = data.inputParameterChanges->getParameterCount();
            for (int32 i = 0; i < queues; ++i) {
                auto* queue = data.inputParameterChanges->getParameterData(i);
                if (!queue || queue->getPointCount() < 1)
                    continue;
                int32 offset = 0;
                ParamValue value = 0;
                queue->getPoint(queue->getPointCount() - 1, offset, value);
                setParamNormalized(queue->getParameterId(), value);
            }
        }
        if(data.numOutputs==3 && data.numSamples>0 && data.outputs) {
            for(int bus=0;bus<3;++bus) {
                if(bus && (!aux[bus-1] || !aux[bus-1]->isActive())) continue;
                auto& output=data.outputs[bus];
                for(int c=0;c<output.numChannels;++c)
                    for(int i=0;i<data.numSamples;++i)
                        output.channelBuffers32[c][i]=(1<<bus)*.05f*(c?2.f:1.f);
            }
            return kResultOk;
        }
        if (data.numSamples <= 0 || !data.inputs || !data.outputs)
            return kResultOk;
        const int32 chs = data.inputs[0].numChannels;
        for (int32 c = 0; c < chs && c < data.outputs[0].numChannels; ++c) {
            float* in = data.inputs[0].channelBuffers32 ? data.inputs[0].channelBuffers32[c] : nullptr;
            float* out = data.outputs[0].channelBuffers32 ? data.outputs[0].channelBuffers32[c] : nullptr;
            if (!in || !out)
                continue;
            for (int32 i = 0; i < data.numSamples; ++i)
                out[i] = in[i] * gain_ * volume_ * expression_ *
                    (c==0?(pan_>.5f?2.f-2.f*pan_:1.f):(pan_<.5f?2.f*pan_:1.f));
        }
        return kResultOk;
    }
    tresult PLUGIN_API getState(IBStream* stream) SMTG_OVERRIDE {
        if (!stream)
            return kInvalidArgument;
        int32 written = 0;
        stream->write(&gain_, static_cast<int32>(sizeof(gain_)), &written);
        return kResultOk;
    }
    tresult PLUGIN_API setState(IBStream* stream) SMTG_OVERRIDE {
        if (!stream)
            return kInvalidArgument;
        int32 read = 0;
        float g = 1.f;
        stream->read(&g, static_cast<int32>(sizeof(g)), &read);
        gain_ = g;
        if (auto* p = parameters.getParameter(kGainId))
            p->setNormalized(g * 0.5);
        return kResultOk;
    }

private:
    float gain_ = 1.f;
    float volume_=1.f, pan_=.5f, expression_=1.f;
};

} // namespace Vst
} // namespace Steinberg

BEGIN_FACTORY_DEF("Decksounds", "https://decksounds.com", "mailto:dev@decksounds.com")
DEF_CLASS2(INLINE_UID(0xA1B2C3D4, 0x11112222, 0x33334444, 0x55556666),
           PClassInfo::kManyInstances,
           kVstAudioEffectClass,
           "GHOVLZ Test Gain",
           0,
#if defined(GHOVLZ_INSTRUMENT_FIXTURE)
           "Instrument|Synth",
#else
           "Fx",
#endif
           "1.0.0",
           kVstVersionString,
           Steinberg::Vst::GainProcessor::createInstance)
END_FACTORY
