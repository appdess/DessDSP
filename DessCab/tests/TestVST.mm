// Apple SDK math compatibility with the optional LLVM sanitizer driver.
#include <cmath>
#ifndef INFINITY
#define INFINITY __builtin_inff()
#endif
#ifndef NAN
#define NAN __builtin_nanf("")
#endif
#include <complex>
#import "Interactions.h"
#include "Motion.h"
#include "Upgrade.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/gui/iplugview.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/common/memorystream.h"
#include <iostream>
using namespace Steinberg;
using namespace Steinberg::Vst;
static void check(bool result,const char* msg){if(!result)throw std::runtime_error(msg);}
static void ok(tresult r,const char* msg){check(r==kResultOk,msg);}
static tresult renderPlugin(IAudioProcessor* processor,ProcessData& data) noexcept
#if __has_feature(realtime_sanitizer)
    [[clang::nonblocking]]
#endif
{
    return processor->process(data);
}
struct Loader {
    NSBundle *__strong bundle=nil;
    CFBundleRef cf=nullptr;
    IPluginFactory *factory=nullptr;
    bool (*exitFn)()=nullptr;
    explicit Loader(NSString *path){
        bundle=[NSBundle bundleWithPath:path];
        check([bundle load],"open VST3");
        cf=CFBundleGetBundleWithIdentifier((__bridge CFStringRef)bundle.bundleIdentifier);
        check(cf,"locate VST3");
        auto enter=(bool(*)(CFBundleRef))CFBundleGetFunctionPointerForName(cf,CFSTR("bundleEntry"));
        auto get=(IPluginFactory*(*)())CFBundleGetFunctionPointerForName(cf,CFSTR("GetPluginFactory"));
        exitFn=(bool(*)())CFBundleGetFunctionPointerForName(cf,CFSTR("bundleExit"));
        check(enter&&exitFn&&get&&enter(cf),"VST3 entry");
        factory=get();check(factory&&factory->countClasses()==2,"VST3 classes");
    }
    ~Loader(){if(factory)factory->release();if(exitFn)exitFn();}
};
struct VHost final: IComponentHandler {
    IComponent* unit=nullptr;
    IAudioProcessor* audio=nullptr;
    IEditController* control=nullptr;
    bool active=false;
    bool silence=false;
    int channels=0;
    int gestures[dc::Count]{};
    unsigned changes=0;
    ParameterChanges pending{dc::Count};
    explicit VHost(Loader& loader){
        auto factory=loader.factory;
        PClassInfo info{};
        ok(factory->getClassInfo(0,&info),"VST class info");
        check(std::string(info.name)=="DessCab","wrong plugin");
        ok(factory->createInstance(info.cid,IComponent::iid,(void**)&unit),"component");
        ok(unit->initialize(nullptr),"component init");
        ok(unit->queryInterface(IAudioProcessor::iid,(void**)&audio),"processor");
        TUID id{};ok(unit->getControllerClassId(id),"get controller ID");
        ok(factory->createInstance(id,IEditController::iid,(void**)&control),"controller");
        ok(control->initialize(nullptr),"controller init");
        ok(control->setComponentHandler(this),"events");
        check(control->getParameterCount()==dc::Count,"parameter list");
        check(audio->getLatencySamples()==0,"VST latency");
    }
    void stop(){
        if(active){audio->setProcessing(false);unit->setActive(false);active=false;}
    }
    ~VHost(){
        stop();
        control->setComponentHandler(nullptr);control->terminate();control->release();
        audio->release();unit->terminate();unit->release();
    }
    tresult PLUGIN_API queryInterface(const TUID uid,void** out) override {
        if(FUnknownPrivate::iidEqual(uid,IComponentHandler::iid)||FUnknownPrivate::iidEqual(uid,FUnknown::iid)){
            *out=static_cast<IComponentHandler*>(this);return kResultOk;
        }
        *out=nullptr;return kNoInterface;
    }
    uint32 PLUGIN_API addRef() override {return 1;}
    uint32 PLUGIN_API release() override{return 1;}
    tresult PLUGIN_API restartComponent(int32) override{return kResultOk;}
    tresult PLUGIN_API beginEdit(ParamID id) override{++gestures[id];return kResultOk;}
    tresult PLUGIN_API endEdit(ParamID id) override{--gestures[id];return kResultOk;}
    tresult PLUGIN_API performEdit(ParamID id,ParamValue norm) override{
        check(gestures[id]>0,"missing beginEdit");++changes;
        point(id,norm,0);return kResultOk;
    }
    void point(ParamID id,double norm,int offset){
        int32 i=0;
        auto q=pending.addParameterData(id,i);
        check(q,"event queue");
        ok(q->addPoint(offset,norm,i),"set point");
    }
    void set(unsigned i,float v){
        double n=dc::params[i].normalized(v);
        ok(control->setParamNormalized(i,n),"set control");
        point(i,n,0);
    }
    void values(const dc::Values& p){for(unsigned i=0;i<dc::Count;++i)set(i,p[i]);}
    float get(unsigned i){return dc::params[i].plain(control->getParamNormalized(i));}
    void prepare(int fs,int n,bool inplace=true){
        stop();
        SpeakerArrangement layout=n==1?SpeakerArr::kMono:SpeakerArr::kStereo;
        ok(audio->setBusArrangements(&layout,1,&layout,1),"arrangement");
        ProcessSetup st{kRealtime,kSample32,4096,double(fs)};
        ok(audio->setupProcessing(st),"setup processing");
        ok(unit->activateBus(kAudio,kInput,0,true),"input bus");
        ok(unit->activateBus(kAudio,kOutput,0,true),"output bus");
        ok(unit->setActive(true),"activate");
        ok(audio->setProcessing(true),"start");
        check(audio->getTailSamples()==uint32(std::ceil(dc::tailTime*fs)),"tail");
        channels=n;active=true;
    }
    void reset(){ok(audio->setProcessing(false),"pause");ok(audio->setProcessing(true),"resume");}
    void block(const float*const* in,float*const* out,int n){
        ProcessData d;
        d.inputParameterChanges=&pending;
        d.numSamples=n;d.symbolicSampleSize=kSample32;
        AudioBusBuffers src,dst;
        if(n){
            src.numChannels=dst.numChannels=channels;
            src.channelBuffers32=const_cast<float**>(in);
            dst.channelBuffers32=const_cast<float**>(out);
            d.numInputs=d.numOutputs=1;d.inputs=&src;d.outputs=&dst;
            if(silence)src.silenceFlags=(uint64(1)<<channels)-1;
            if(in[0]==out[0])d.outputs=&src;
        }
        ok(renderPlugin(audio,d),"render");
        pending.clearQueue();
    }
    void flush(){block(nullptr,nullptr,0);}
    void restore(MemoryStream& stream){
        stream.seek(0,IBStream::kIBSeekSet,nullptr);
        ok(unit->setState(&stream),"restore processor");
        stream.seek(0,IBStream::kIBSeekSet,nullptr);
        ok(control->setComponentState(&stream),"restore editor");
    }
};
static void testView(VHost& host,NSString *path) {
    host.values(dc::home);host.flush();
    auto ui=host.control->createView(ViewType::kEditor);
    check(ui,"get VST3 editor");
    ViewRect r;
    ok(ui->getSize(&r),"editor bounds");
    auto parent=[[NSView alloc] initWithFrame:NSMakeRect(0,0,r.getWidth(),r.getHeight())];
    auto w=offscreen(parent);
    ok(ui->attached((__bridge void*)parent,kPlatformTypeNSView),"attach editor");
    NSView *view=parent.subviews.firstObject;
    check(view!=nil,"native view");
    checkView(view,[&](unsigned i){return host.get(i);},path);
    for(auto count:host.gestures)check(count==0,"missing endEdit");
    check(host.changes>15,"missing automation");
    host.flush();
    Signal delta(4096,0);delta[0]=1;
    host.reset();auto a=pass(host,delta);
    click(view,578,40);host.reset();auto b=pass(host,delta);
    click(view,284,40);host.reset();auto c=pass(host,delta);
    check(a!=b&&a==c,"voice editor to DSP");
    for(unsigned v:{2,0,1}){
        host.set(dc::Voice,v);host.flush();displayed(view,v);
    }
    ok(ui->removed(),"detach editor");
    check(parent.subviews.count==0,"view retained");
    ui->release();w.contentView=nil;[w close];
    std::cout<<"VST3 host gestures and editor routing OK"<<std::endl;
}
int main(int argc,char** argv){
    if(argc!=3&&argc!=4)return 2;
    @autoreleasepool {
        try {
            [NSApplication sharedApplication];
            [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
            Loader loader([NSString stringWithUTF8String:argv[1]]);
            if(argc==4)return checkUpgrade(argv[2],argv[3],"VST3",[&]{return VHost(loader);},
                [](VHost& h){
                    h.flush();MemoryStream stream;
                    ok(h.unit->getState(&stream),"old state");
                    return [NSData dataWithBytes:stream.getData() length:stream.getSize()];
                },[](VHost& h,NSMutableData* data){
                    MemoryStream stream(data.mutableBytes,data.length);
                    h.restore(stream);
                });
            VHost host(loader);
            check(dc::params[dc::Voice].plain(0.)==0&&dc::params[dc::Voice].plain(1.)==1,
                  "original VST3 automation endpoints");
            for(unsigned i=0;i<dc::cabinetCount;++i){
                String128 label{};
                auto v=dc::vstOrder[i];
                ok(host.control->getParamStringByValue(dc::Voice,double(i)/(dc::cabinetCount-1),label),"voice label");
                std::string utf8;
                for(auto c:label){if(!c)break;utf8.push_back(char(c));}
                check(utf8==dc::names[v],"VST3 label mismatch");
            }
            fixedTest(host,argv[2],"VST3");
            variableTests(host,argv[2],"VST3");
            transportTest(host,[&](int offset,unsigned id,float value){
                host.point(id,dc::params[id].normalized(value),offset);
            },"VST3");
            dc::Values p{70,12.3,2,-2,0};
            host.values(p);host.flush();
            MemoryStream state;
            ok(host.unit->getState(&state),"save state");
            VHost h2(loader);
            h2.restore(state);h2.prepare(48000,1);
            for(unsigned i=0;i<dc::Count;i++)check(std::abs(h2.get(i)-p[i])<.001,"state param");
            Signal input(5000,0);input[0]=1;
            host.reset();
            auto response=pass(host,input);
            check(pass(h2,input)==response,"state DSP");
            MemoryStream bad;
            check(h2.unit->setState(&bad)!=kResultOk,"bad state accepted");
            h2.reset();host.set(dc::Voice,0);host.flush();
            check(pass(h2,input)==response,"invalid state changed sound or instances linked");
            std::cout<<"VST3 recall, sound, state rejection and instance isolation passed"<<std::endl;
            testView(host,[[NSString stringWithUTF8String:argv[2]] stringByAppendingString:@"/VST3"]);
        }catch(std::exception& e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
    }
    return 0;
}
