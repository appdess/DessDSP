#import "Editor.h"
#include "Engine.h"
#include "public.sdk/source/vst/vstaudioeffect.h"
#include "public.sdk/source/vst/vsteditcontroller.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include <atomic>
#include <bit>
#include <cstring>

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace {
const FUID audioId(0xADB03D07,0x3DA44D76,0xA04C089E,0x0F0AD147);
const FUID uiId(0x77DB14BA,0xA031458D,0x8F28BBB6,0x56D8DD7F);
constexpr uint32 stateTag=0x01424344; // DCB, revision 1, little endian
static_assert(std::endian::native==std::endian::little);
using Chunk=std::array<uint32,1+dc::Count>;

bool decode(IBStream* stream,dc::Values& values){
    Chunk blob{};
    int32 got=0;
    if(!stream||stream->read(blob.data(),sizeof(blob),&got)!=kResultOk||
        got!=sizeof(blob)||blob[0]!=stateTag)return false;
    for(unsigned i=0;i<dc::Count;++i){
        float v=std::bit_cast<float>(blob[i+1]);
        if(dc::params[i].checked(v)!=v)return false;
        values[i]=v;
    }
    return true;
}
class Processor final:public AudioEffect {
    dc::Engine engine;
    std::array<std::atomic<float>,dc::Count> values{};
    bool prepared=false;
    struct Cursor {
        IParamValueQueue *queue=nullptr;
        int32 index=0,offset=0;
        ParamValue value=0;
        void next() noexcept{
            if(!queue||index>=queue->getPointCount()||queue->getPoint(index++,offset,value)!=kResultOk)
                queue=nullptr;
        }
    };
public:
    Processor(){
        setControllerClass(uiId);
        for(unsigned i=0;i<dc::Count;++i)values[i]=dc::home[i];
    }
    static FUnknown* make(void*){return static_cast<IAudioProcessor*>(new Processor);}
    tresult PLUGIN_API initialize(FUnknown *host) override {
        auto r=AudioEffect::initialize(host);if(r!=kResultOk)return r;
        addAudioInput(STR16("Input"),SpeakerArr::kStereo);
        addAudioOutput(STR16("Output"),SpeakerArr::kStereo);
        return kResultOk;
    }
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement *in,int32 ni,SpeakerArrangement *out,int32 no) override{
        if(!in||!out||ni!=1||no!=1||*in!=*out||
           (*in!=SpeakerArr::kMono&&*in!=SpeakerArr::kStereo))return kResultFalse;
        return AudioEffect::setBusArrangements(in,ni,out,no);
    }
    tresult PLUGIN_API setupProcessing(ProcessSetup& s) override {
        if(!dc::supports(s.sampleRate)||s.symbolicSampleSize!=kSample32)return kResultFalse;
        tresult r=AudioEffect::setupProcessing(s);
        if(r!=kResultOk)return r;
        prepared=false;
        try{engine.prepare(s.sampleRate);prepared=true;}catch(...){return kInternalError;}
        return kResultOk;
    }
    tresult PLUGIN_API setActive(TBool on) override {
        if(on)engine.reset();
        return AudioEffect::setActive(on);
    }
    tresult PLUGIN_API setProcessing(TBool on) override {
        if(on)engine.reset();
        return kResultOk;
    }
    uint32 PLUGIN_API getTailSamples() override{
        return uint32(std::ceil(dc::tailTime*(prepared?processSetup.sampleRate:48000.)));
    }
    tresult PLUGIN_API setState(IBStream *stream) override {
        dc::Values p;
        if(!decode(stream,p))return kResultFalse;
        for(unsigned i=0;i<dc::Count;++i)values[i].store(p[i],std::memory_order_relaxed);
        return kResultOk;
    }
    tresult PLUGIN_API getState(IBStream *stream) override {
        if(!stream)return kInvalidArgument;
        Chunk blob{stateTag};
        for(unsigned i=0;i<dc::Count;++i)
            blob[i+1]=std::bit_cast<uint32>(values[i].load(std::memory_order_relaxed));
        int32 sent=0;
        return stream->write(blob.data(),sizeof(blob),&sent)==kResultOk&&sent==sizeof(blob)
                ?kResultOk:kResultFalse;
    }
    tresult PLUGIN_API process(ProcessData& d) override {
        if(d.numSamples<0||d.symbolicSampleSize!=kSample32)return kInvalidArgument;
        dc::Values p;
        Cursor items[dc::Count]{};
        for(unsigned i=0;i<dc::Count;++i)p[i]=values[i].load(std::memory_order_relaxed);
        if(auto changes=d.inputParameterChanges){
            for(int32 j=0;j<changes->getParameterCount();++j){
                auto q=changes->getParameterData(j);
                if(!q||q->getParameterId()>=dc::Count)continue;
                auto& item=items[q->getParameterId()];
                item.queue=q;item.next();
            }
        }
        const bool audio=d.numSamples>0&&d.numInputs>0&&d.numOutputs>0&&d.inputs&&d.outputs;
        int32 channels=0;
        // A host may share the bus descriptor for in-place processing.
        // Preserve the per-channel silence mask until the tail is rendered.
        const uint64 inputSilence=audio?d.inputs[0].silenceFlags:0;
        if(audio){
            channels=d.inputs[0].numChannels;
            if(!prepared||channels<1||channels>2||channels!=d.outputs[0].numChannels||
               !d.inputs[0].channelBuffers32||!d.outputs[0].channelBuffers32)return kResultFalse;
            d.outputs[0].silenceFlags=0;
        }
        int32 pos=0;
        do{
            int32 end=d.numSamples;
            for(unsigned id=0;id<dc::Count;++id){
                auto& item=items[id];
                while(item.queue&&(!audio||item.offset<=pos)){
                    if(std::isfinite(item.value)){
                        p[id]=dc::params[id].plain(item.value);
                        values[id].store(p[id],std::memory_order_relaxed);
                    }
                    item.next();
                }
                if(item.queue)end=std::min(end,item.offset);
            }
            if(!audio)break;
            const float* in[2]{};float* out[2]{};
            for(int32 c=0;c<channels;++c){
                auto input=d.inputs[0].channelBuffers32[c],output=d.outputs[0].channelBuffers32[c];
                if(!output)return kResultFalse;
                if((inputSilence&(1ULL<<c))==0&&input)in[c]=input+pos;
                out[c]=output+pos;
            }
            engine.process(in,out,channels,end-pos,p);
            pos=end;
        }while(pos<d.numSamples);
        return kResultOk;
    }
};

class BridgeVST final:public dc::Bridge {
    IPtr<EditController> owner;
public:
    explicit BridgeVST(EditController* p):owner(p){}
    float read(unsigned p) override{return dc::params[p].plain(owner->getParamNormalized(p));}
    void begin(unsigned p) override{owner->beginEdit(p);}
    void set(unsigned p,float value) override{
        const double n=dc::params[p].normalized(value);
        owner->setParamNormalized(p,n);
        owner->performEdit(p,n);
    }
    void end(unsigned p) override{owner->endEdit(p);}
};

class View final:public EditorView {
    NSView *__strong ns=nil;
public:
    explicit View(EditController* c):EditorView(c){
        setRect(ViewRect(0,0,dc::viewWidth,dc::viewHeight));
    }
    ~View() override{[ns removeFromSuperview];}
    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override{
        return type&&std::strcmp(type,kPlatformTypeNSView)==0?kResultTrue:kResultFalse;
    }
    tresult PLUGIN_API attached(void* parent,FIDString type) override{
        if(!parent||isAttached()||isPlatformTypeSupported(type)!=kResultTrue)return kResultFalse;
        try{ns=dc::makeView(std::make_unique<BridgeVST>(getController()));}
        catch(...){return kInternalError;}
        [(__bridge NSView*)parent addSubview:ns];
        return EditorView::attached(parent,type);
    }
    tresult PLUGIN_API removed() override{
        [ns removeFromSuperview];ns=nil;
        return EditorView::removed();
    }
};
class Controller final:public EditController {
public:
    static FUnknown* make(void*){return static_cast<IEditController*>(new Controller);}
    tresult PLUGIN_API initialize(FUnknown* host) override{
        const auto result=EditController::initialize(host);
        if(result!=kResultOk)return result;
        auto add=[&](unsigned id,const TChar *title,const TChar *unit){
            const auto& d=dc::params[id];
            auto p=new RangeParameter(title,id,unit,d.min,d.max,d.initial);
            p->setPrecision(1);parameters.addParameter(p);
        };
        add(dc::Radius,STR16("Cap to edge"),STR16("%"));
        add(dc::Distance,STR16("Distance"),STR16("cm"));
        auto voices=new StringListParameter(STR16("Cabinet"),dc::Voice);
        // Preserve the two 0.1 automation endpoints across the expanded list.
        for(auto id:dc::vstOrder){
            TChar label[32]{};
            for(unsigned k=0;k<31&&dc::names[id][k];++k)label[k]=TChar(dc::names[id][k]);
            voices->appendString(label);
        }
        parameters.addParameter(voices);
        add(dc::Trim,STR16("Output"),STR16("dB"));
        parameters.addParameter(STR16("Bypass"),nullptr,1,0.,ParameterInfo::kCanAutomate|
                                ParameterInfo::kIsBypass,dc::Bypass);
        return kResultOk;
    }
    tresult PLUGIN_API setComponentState(IBStream* stream) override{
        dc::Values p{};
        if(!decode(stream,p))return kResultFalse;
        for(unsigned i=0;i<dc::Count;++i)setParamNormalized(i,dc::params[i].normalized(p[i]));
        return kResultOk;
    }
    IPlugView* PLUGIN_API createView(FIDString type) override{
        return type&&std::strcmp(type,ViewType::kEditor)==0?new View(this):nullptr;
    }
};
}
BEGIN_FACTORY("DessDynamics","","",PFactoryInfo::kUnicode)
    DEF_CLASS2(INLINE_UID_FROM_FUID(audioId),PClassInfo::kManyInstances,kVstAudioEffectClass,
        "DessCab",Vst::kDistributable,"Fx|Filter","0.3.0",kVstVersionString,Processor::make)
    DEF_CLASS2(INLINE_UID_FROM_FUID(uiId),PClassInfo::kManyInstances,kVstComponentControllerClass,
        "DessCab Controller",0,"","0.3.0",kVstVersionString,Controller::make)
END_FACTORY
