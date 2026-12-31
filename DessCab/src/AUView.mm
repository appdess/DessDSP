#import "Editor.h"
#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AUCocoaUIView.h>

namespace {
class AUBridge final:public dc::Bridge {
    AudioUnit unit;
    void notify(unsigned id,AudioUnitEventType type){
        if(id==dc::Bypass)return;
        AudioUnitEvent e{};
        e.mEventType=type;
        e.mArgument.mParameter={unit,id,0,0};
        AUEventListenerNotify(nullptr,nullptr,&e);
    }
public:
    explicit AUBridge(AudioUnit au):unit(au){}
    float read(unsigned i) override {
        if(i==dc::Bypass){
            UInt32 v=0,n=sizeof(v);
            AudioUnitGetProperty(unit,kAudioUnitProperty_BypassEffect,0,0,&v,&n);
            return float(v!=0);
        }
        float v=dc::home[i];AudioUnitGetParameter(unit,i,0,0,&v);
        return v;
    }
    void begin(unsigned i) override {notify(i,kAudioUnitEvent_BeginParameterChangeGesture);}
    void set(unsigned i,float v) override {
        if(i==dc::Bypass){
            UInt32 s=v>=.5f;
            AudioUnitSetProperty(unit,kAudioUnitProperty_BypassEffect,0,0,&s,sizeof(s));
        }else{
            AudioUnitParameter p{unit,i,0,0};
            AUParameterSet(nullptr,nullptr,&p,v,0);
        }
    }
    void end(unsigned i) override {notify(i,kAudioUnitEvent_EndParameterChangeGesture);}
};
}
@interface DDCabAUFactory : NSObject<AUCocoaUIBase>
@end
@implementation DDCabAUFactory
-(unsigned)interfaceVersion{return 0;}
-(NSString*)description{return @"DessCab";}
-(NSView*)uiViewForAudioUnit:(AudioUnit)unit withSize:(NSSize)size {
    try{return dc::makeView(std::make_unique<AUBridge>(unit));}
    catch(...){return nil;}
}
@end
OSStatus dcCocoaView(void* data){
    auto info=static_cast<AudioUnitCocoaViewInfo*>(data);
    auto url=[NSBundle bundleForClass:DDCabAUFactory.class].bundleURL;
    if(!url)return kAudioUnitErr_InvalidProperty;
    info->mCocoaAUViewBundleLocation=(__bridge_retained CFURLRef)url;
    info->mCocoaAUViewClass[0]=(__bridge_retained CFStringRef)NSStringFromClass(DDCabAUFactory.class);
    return noErr;
}
