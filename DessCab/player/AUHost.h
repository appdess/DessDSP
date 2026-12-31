#pragma once
#import "ViewHost.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include "Parameters.h"

inline void expect(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
inline AudioComponent registerComponent(NSString *bundlePath) {
    NSBundle *bundle=[NSBundle bundleWithPath:bundlePath];
    expect(bundle!=nil && [bundle load],"load AU bundle");
    NSDictionary *entry=[bundle objectForInfoDictionaryKey:@"AudioComponents"][0];
    expect([entry[@"factoryFunction"] isEqualToString:@"DessCabFactory"] &&
           [entry[@"subtype"] isEqualToString:@"Dc4x"] &&
           [entry[@"manufacturer"] isEqualToString:@"DsDy"],"bundle identity");
    auto factory=(AudioComponentFactoryFunction)CFBundleGetFunctionPointerForName(
        CFBundleGetBundleWithIdentifier((__bridge CFStringRef)bundle.bundleIdentifier),
        (__bridge CFStringRef)entry[@"factoryFunction"]);
    expect(factory,"load factory");
    AudioComponentDescription d={'aufx','Dc4x','DsDy',kAudioComponentFlag_SandboxSafe,0};
    auto c=AudioComponentRegister(&d,(__bridge CFStringRef)entry[@"name"],
                                   [entry[@"version"] unsignedIntValue],factory);
    expect(c,"process-local registration");
    return c;
}
struct AUBuffers { UInt32 count; AudioBuffer buffers[2]; };
struct AUHost {
    AudioUnit unit=nullptr;
    unsigned channels=0;
    double clock=0;
    const float* input[2]{};
    bool silence=false;
    explicit AUHost(AudioComponent c){requireStatus(AudioComponentInstanceNew(c,&unit),"new AU");}
    AUHost(const AUHost&)=delete;
    ~AUHost(){
        if(channels)AudioUnitUninitialize(unit);
        if(unit)AudioComponentInstanceDispose(unit);
    }
    template<typename T>
    void setProp(unsigned id,const T& value,unsigned scope=0){
        requireStatus(AudioUnitSetProperty(unit,id,scope,0,&value,sizeof(value)),"set property");
    }
    template<typename T>
    T getProp(unsigned id, unsigned el=0){
        T value{}; UInt32 size=sizeof(value);
        requireStatus(AudioUnitGetProperty(unit,id,0,el,&value,&size),"get property");
        return value;
    }
    static OSStatus read(void* user,AudioUnitRenderActionFlags* flags,const AudioTimeStamp*,
                         UInt32,UInt32 frames,AudioBufferList* dst){
        auto h=static_cast<AUHost*>(user);
        if(h->silence)*flags|=kAudioUnitRenderAction_OutputIsSilence;
        for(unsigned k=0;k<h->channels;++k){
            auto& out=dst->mBuffers[k];
            if(!out.mData)out.mData=const_cast<float*>(h->input[k]);
            else if(out.mData!=h->input[k]) std::memcpy(out.mData,h->input[k],frames*sizeof(float));
            out.mDataByteSize=frames*sizeof(float);
        }
        return noErr;
    }
    void prepare(double rate,unsigned n,bool inplace=true){
        if(channels){requireStatus(AudioUnitUninitialize(unit),"uninit");channels=0;}
        AudioStreamBasicDescription fmt{rate,kAudioFormatLinearPCM,
            UInt32(kAudioFormatFlagsNativeFloatPacked)|UInt32(kAudioFormatFlagIsNonInterleaved),4,1,4,n,32,0};
        setProp(kAudioUnitProperty_StreamFormat,fmt,kAudioUnitScope_Input);
        setProp(kAudioUnitProperty_StreamFormat,fmt,kAudioUnitScope_Output);
        setProp(kAudioUnitProperty_MaximumFramesPerSlice,UInt32(4096));
        setProp(kAudioUnitProperty_InPlaceProcessing,UInt32(inplace));
        setProp(kAudioUnitProperty_SetRenderCallback,AURenderCallbackStruct{read,this},kAudioUnitScope_Input);
        requireStatus(AudioUnitInitialize(unit),"initialize");
        channels=n;
    }
    void set(unsigned i,float v){
        if(i==dc::Bypass)setProp(kAudioUnitProperty_BypassEffect,UInt32(v>=.5f));
        else requireStatus(AudioUnitSetParameter(unit,i,0,0,v,0),"set parameter");
    }
    float get(unsigned i){
        if(i==dc::Bypass)return float(getProp<UInt32>(kAudioUnitProperty_BypassEffect));
        float v=0;
        requireStatus(AudioUnitGetParameter(unit,i,0,0,&v),"get parameter");
        return v;
    }
    void values(const dc::Values& p){for(int i=0;i<dc::Count;++i)set(i,p[i]);}
    void reset(){requireStatus(AudioUnitReset(unit,kAudioUnitScope_Global,0),"reset");}
    OSStatus render(const float* const* src,float* const* out,UInt32 count) noexcept {
        AUBuffers b{};b.count=channels;
        for(unsigned ch=0;ch<channels;++ch){
            input[ch]=src[ch];
            b.buffers[ch]={1,UInt32(count*sizeof(float)),out[ch]};
        }
        AudioTimeStamp stamp{};
        stamp.mFlags=kAudioTimeStampSampleTimeValid;
        stamp.mSampleTime=clock;
        clock+=count;
        AudioUnitRenderActionFlags flags=0;
        auto result=AudioUnitRender(unit,&flags,&stamp,0,count,reinterpret_cast<AudioBufferList*>(&b));
        if(!result) for(unsigned ch=0;ch<channels;++ch){
            if(out[ch]!=b.buffers[ch].mData)std::memmove(out[ch],b.buffers[ch].mData,count*sizeof(float));
        }
        return result;
    }
    void block(const float*const* in,float*const* out,int frames){
        requireStatus(render(in,out,frames),"AU render");
    }
};
