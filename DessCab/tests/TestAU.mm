#include "Motion.h"
#include "AUHost.h"
#include "Render.h"
#include "Upgrade.h"
int main(int argc,char** argv){
    if(argc!=3&&argc!=4)return 2;
    @autoreleasepool {
        try {
            auto comp=registerComponent([NSString stringWithUTF8String:argv[1]]);
            if(argc==4)return checkUpgrade(argv[2],argv[3],"AU",[&]{return AUHost(comp);},
                [](AUHost& h){
                    auto state=h.getProp<CFPropertyListRef>(kAudioUnitProperty_ClassInfo);
                    return [NSPropertyListSerialization dataWithPropertyList:CFBridgingRelease(state)
                        format:NSPropertyListBinaryFormat_v1_0 options:0 error:nil];
                },[](AUHost& h,NSMutableData* data){
                    id state=[NSPropertyListSerialization propertyListWithData:data options:0 format:nil error:nil];
                    expect(state!=nil,"legacy plist");
                    h.setProp(kAudioUnitProperty_ClassInfo,(__bridge CFPropertyListRef)state);
                });
            AUHost host(comp);
            expect(host.getProp<double>(kAudioUnitProperty_Latency)==0,"host latency");
            expect(host.getProp<double>(kAudioUnitProperty_TailTime)==dc::tailTime,"tail");
            for(unsigned i=0;i<dc::Bypass;++i){
                auto info=host.getProp<AudioUnitParameterInfo>(kAudioUnitProperty_ParameterInfo,i);
                expect(info.defaultValue==dc::home[i]&&host.get(i)==dc::home[i],"defaults");
                std::cout<<info.name<<" = "<<host.get(i)<<std::endl;
            }
            auto labels=host.getProp<CFArrayRef>(kAudioUnitProperty_ParameterValueStrings,dc::Voice);
            expect(labels&&CFArrayGetCount(labels)==dc::cabinetCount,"AU cabinet names");
            for(unsigned v=0;v<dc::cabinetCount;++v){
                NSString* expected=[NSString stringWithUTF8String:dc::names[v]];
                expect([expected isEqualToString:(__bridge NSString*)CFArrayGetValueAtIndex(labels,v)],"wrong AU label");
            }
            CFRelease(labels);
            fixedTest(host,argv[2],"AU");
            variableTests(host,argv[2],"AU");
            transportTest(host,[&](int offset,unsigned id,float value){
                if(id==dc::Trim){
                    requireStatus(AudioUnitSetParameter(host.unit,id,0,0,value,offset),"offset trim");
                    return;
                }
                AudioUnitParameterEvent e{};
                e.eventType=kParameterEvent_Immediate;e.parameter=id;
                e.eventValues.immediate.bufferOffset=offset;
                e.eventValues.immediate.value=value;
                requireStatus(AudioUnitScheduleParameters(host.unit,&e,1),"scheduled control");
            },"AU");
            auto settings=dc::Values{72,13.4f,2,-2.5f,1};
            host.values(settings);
            auto state=host.getProp<CFPropertyListRef>(kAudioUnitProperty_ClassInfo);
            AUHost recalled(comp);
            recalled.setProp(kAudioUnitProperty_ClassInfo,state);
            CFRelease(state);
            recalled.prepare(48000,1);
            for(unsigned i=0;i<dc::Count;++i) expect(recalled.get(i)==settings[i],"recall mismatch");
            Signal impulse(6144);impulse[0]=1;
            expect(pass(recalled,impulse)==impulse,"recalled bypass");
            host.set(dc::Bypass,0);recalled.set(dc::Bypass,0);
            host.reset();recalled.reset();
            const auto response=pass(host,impulse);
            expect(response!=impulse&&pass(recalled,impulse)==response,"restored sound");
            CFPropertyListRef bad=(__bridge CFPropertyListRef)@{@"data":[NSData data]};
            expect(AudioUnitSetProperty(recalled.unit,kAudioUnitProperty_ClassInfo,0,0,
                    &bad,sizeof(bad))!=noErr,"accepted bad preset");
            recalled.reset();host.set(dc::Voice,0);
            expect(pass(recalled,impulse)==response,"state changed after invalid preset or other instance edit");
            std::cout<<"AU recall, sound, state rejection and instance isolation passed"<<std::endl;
        }catch(std::exception& e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
    }
    return 0;
}
