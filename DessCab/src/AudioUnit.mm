#include <AudioUnitSDK/AUEffectBase.h>
#include <AudioUnitSDK/AUPlugInDispatch.h>
#include <atomic>
#include <bit>
#include <cstring>
#include "Engine.h"

#ifdef DC_EDITOR
OSStatus dcCocoaView(void*);
#endif

class DessCab final : public ausdk::AUEffectBase {
    using Base=ausdk::AUEffectBase;
    dc::Engine engine;
    std::atomic<bool> bypassed{false};
    // Host event offsets are relative to the next render quantum. A fixed
    // table avoids a vector growth if the host submits a dense automation pass.
    struct Point { UInt32 offset, id; float value; };
    static constexpr UInt32 maxEvents=2048;
    Point events[maxEvents]{};
    UInt32 used=0;
    OSStatus queue(Point e) noexcept {
        if(used==maxEvents) return kAudioUnitErr_TooManyFramesToProcess;
        UInt32 i=used++;
        while(i&&events[i-1].offset>e.offset){events[i]=events[i-1];--i;}
        events[i]=e;
        return noErr;
    }
    static bool validState(CFPropertyListRef x) {
        if(!x||CFGetTypeID(x)!=CFDictionaryGetTypeID())return false;
        auto d=static_cast<CFDictionaryRef>(x);
        auto data=static_cast<CFDataRef>(CFDictionaryGetValue(d,CFSTR(kAUPresetDataKey)));
        if(!data||CFGetTypeID(data)!=CFDataGetTypeID())return false;
        constexpr unsigned fields=dc::Bypass;
        UInt32 a[3+2*fields];
        if(CFDataGetLength(data)!=sizeof(a))return false;
        std::memcpy(a,CFDataGetBytePtr(data),sizeof(a));
        for(auto& n:a)n=CFSwapInt32BigToHost(n);
        if(a[0]!=kAudioUnitScope_Global||a[1]!=0||a[2]!=fields)return false;
        for(unsigned j=0;j<fields;++j){
            float v=std::bit_cast<float>(a[4+j*2]);
            if(a[3+j*2]!=j||dc::params[j].checked(v)!=v)return false;
        }
        return true;
    }
public:
    explicit DessCab(AudioComponentInstance c):Base(c,true) {
        CreateElements();
        Globals()->UseIndexedParameters(dc::Bypass);
        for(unsigned i=0;i<dc::Bypass;++i)SetParameterRT(i,dc::home[i]);
    }
    bool SupportsTail() AUSDK_RTSAFE override {return true;}
    double GetTailTime() AUSDK_RTSAFE override {return dc::tailTime;}
    double GetLatency() AUSDK_RTSAFE override {return 0;}
    bool CanScheduleParameters() const AUSDK_RTSAFE override {return false;}
    UInt32 SupportedNumChannels(const AUChannelInfo** o) override {
        static constexpr AUChannelInfo modes[]={{1,1},{2,2}};
        if(o)*o=modes;
        return 2;
    }
    bool ValidFormat(AudioUnitScope scope,AudioUnitElement el,const AudioStreamBasicDescription& f) override {
        return dc::supports(f.mSampleRate)&&f.mChannelsPerFrame>=1&&f.mChannelsPerFrame<=2
             &&Base::ValidFormat(scope,el,f);
    }
    OSStatus Initialize() override {
        if(!dc::supports(GetSampleRate())||GetInput0().GetStreamFormat().mSampleRate!=GetSampleRate())
            return kAudioUnitErr_FormatNotSupported;
        OSStatus result=Base::Initialize();
        if(result)return result;
        engine.prepare(GetSampleRate());
        used=0;
        return noErr;
    }
    OSStatus Reset(AudioUnitScope scope,AudioUnitElement el) override {
        engine.reset();
        used=0;
        return Base::Reset(scope,el);
    }
    OSStatus GetParameterInfo(AudioUnitScope scope, AudioUnitParameterID id,
                              AudioUnitParameterInfo& out) override {
        if(scope!=kAudioUnitScope_Global)return kAudioUnitErr_InvalidScope;
        if(id>=dc::Bypass)return kAudioUnitErr_InvalidParameter;
        static CFStringRef names[]={CFSTR("Cap to edge"),CFSTR("Distance"),CFSTR("Cabinet"),CFSTR("Output")};
        static constexpr AudioUnitParameterUnit units[]={kAudioUnitParameterUnit_Percent,
            kAudioUnitParameterUnit_CustomUnit,kAudioUnitParameterUnit_Indexed,kAudioUnitParameterUnit_Decibels};
        out={};
        out.flags=kAudioUnitParameterFlag_IsReadable|kAudioUnitParameterFlag_IsWritable;
        FillInParameterName(out,names[id],false);
        out.unit=units[id];
        if(id==dc::Distance) out.unitName=CFSTR("cm");
        if(id==dc::Voice) out.flags|=kAudioUnitParameterFlag_ValuesHaveStrings;
        const auto& par=dc::params[id];
        out.minValue=par.min; out.maxValue=par.max; out.defaultValue=par.initial;
        return noErr;
    }
    OSStatus GetParameterValueStrings(AudioUnitScope s,AudioUnitParameterID id,CFArrayRef* strings) override {
        if(s!=0||id!=dc::Voice)return kAudioUnitErr_InvalidProperty;
        const void* values[]={CFSTR("Three 412"),CFSTR("BASALT"),CFSTR("Grove 412")};
        static_assert(std::size(values)==dc::cabinetCount);
        if(strings)*strings=CFArrayCreate(nullptr,values,dc::cabinetCount,&kCFTypeArrayCallBacks);
        return noErr;
    }
    OSStatus SetParameter(AudioUnitParameterID id,AudioUnitScope scope,AudioUnitElement el,
                          float value,UInt32 offset) AUSDK_RTSAFE override {
        if(id>=dc::Bypass||!std::isfinite(value))return kAudioUnitErr_InvalidParameter;
        if(scope!=0||el!=0)return kAudioUnitErr_InvalidScope;
        const float safe=dc::params[id].checked(value);
        if(offset)return queue({offset,id,safe});
        SetParameterRT(id,safe);
        return noErr;
    }
    OSStatus ScheduleParameter(const AudioUnitParameterEvent* input,UInt32 count) AUSDK_RTSAFE override {
        if(count>maxEvents-used)return kAudioUnitErr_TooManyFramesToProcess;
        for(UInt32 i=0;i<count;++i){
            const auto& e=input[i];
            if(e.parameter>=dc::Bypass||e.scope||e.element||e.eventType!=kParameterEvent_Immediate
               ||!std::isfinite(e.eventValues.immediate.value))return kAudioUnitErr_InvalidParameter;
        }
        for(UInt32 i=0;i<count;++i){
            const auto& e=input[i];
            queue({e.eventValues.immediate.bufferOffset,e.parameter,
                dc::params[e.parameter].checked(e.eventValues.immediate.value)});
        }
        return noErr;
    }
    bool ShouldBypassEffect() AUSDK_RTSAFE override {return false;} // Engine handles the crossfade.
    OSStatus GetPropertyInfo(AudioUnitPropertyID id,AudioUnitScope s,AudioUnitElement el,
                             UInt32& sz,bool& write) override {
#ifdef DC_EDITOR
        if(id==kAudioUnitProperty_CocoaUI && s==0){sz=sizeof(AudioUnitCocoaViewInfo);write=false;return noErr;}
#endif
        return Base::GetPropertyInfo(id,s,el,sz,write);
    }
    OSStatus GetProperty(AudioUnitPropertyID id,AudioUnitScope s,AudioUnitElement el,void* data) override {
#ifdef DC_EDITOR
        if(id==kAudioUnitProperty_CocoaUI&&s==0)return dcCocoaView(data);
#endif
        if(id==kAudioUnitProperty_BypassEffect&&s==0){
            UInt32 v=bypassed.load(std::memory_order_relaxed);std::memcpy(data,&v,sizeof(v));return noErr;
        }
        return Base::GetProperty(id,s,el,data);
    }
    OSStatus SetProperty(AudioUnitPropertyID id,AudioUnitScope s,AudioUnitElement el,
                         const void* data,UInt32 sz) override {
        if(id==kAudioUnitProperty_BypassEffect&&s==0){
            if(!data||sz!=sizeof(UInt32))return kAudioUnitErr_InvalidPropertyValue;
            UInt32 v;std::memcpy(&v,data,sizeof(v));
            bypassed.store(v!=0,std::memory_order_relaxed);
            return noErr;
        }
        return Base::SetProperty(id,s,el,data,sz);
    }
    OSStatus SaveState(CFPropertyListRef* out) override {
        CFPropertyListRef original=nullptr;
        auto result=Base::SaveState(&original);
        if(result)return result;
        auto d=CFDictionaryCreateMutableCopy(nullptr,0,static_cast<CFDictionaryRef>(original));
        CFRelease(original);
        CFDictionarySetValue(d,CFSTR("DessCabBypass"),bypassed.load()?kCFBooleanTrue:kCFBooleanFalse);
        *out=d;return noErr;
    }
    OSStatus RestoreState(CFPropertyListRef state) override {
        if(!validState(state))return kAudioUnitErr_InvalidPropertyValue;
        OSStatus result=Base::RestoreState(state);
        if(!result)bypassed.store(CFDictionaryGetValue(static_cast<CFDictionaryRef>(state),
                                                       CFSTR("DessCabBypass"))==kCFBooleanTrue);
        return result;
    }
    OSStatus ProcessBufferLists(AudioUnitRenderActionFlags& flags,const AudioBufferList& in,
                                AudioBufferList& out,UInt32 frames) AUSDK_RTSAFE override {
        const UInt32 channels=in.mNumberBuffers;
        if(channels<1||channels>2||out.mNumberBuffers!=channels)return kAudioUnitErr_FormatNotSupported;
        const bool silent=bool(flags&kAudioUnitRenderAction_OutputIsSilence);
        flags&=~kAudioUnitRenderAction_OutputIsSilence;
        dc::Values p=dc::home;
        for(unsigned i=0;i<dc::Bypass;++i)p[i]=GetParameterRT(i);
        p[dc::Bypass]=bypassed.load(std::memory_order_relaxed)?1.f:0.f;
        UInt32 pos=0,ev=0;
        while(pos<frames){
            while(ev<used&&events[ev].offset<=pos){
                auto point=events[ev++];
                SetParameterRT(point.id,point.value);
                p[point.id]=point.value;
            }
            const auto end=ev==used?frames:std::min(frames,events[ev].offset);
            const float* src[2]{};float* dst[2]{};
            for(unsigned ch=0;ch<channels;++ch){
                if(!silent)src[ch]=static_cast<const float*>(in.mBuffers[ch].mData)+pos;
                dst[ch]=static_cast<float*>(out.mBuffers[ch].mData)+pos;
            }
            engine.process(src,dst,int(channels),int(end-pos),p,silent);
            pos=end;
        }
        used=0;
        return noErr;
    }
};
AUSDK_COMPONENT_ENTRY(ausdk::AUBaseFactory,DessCab)
