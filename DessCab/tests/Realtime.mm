// Apple's new math.h expects its own Clang float.h to supply these two
// macros. The Homebrew LLVM 21 sanitizer driver ships an older float.h.
#include <cmath>
#ifndef INFINITY
#define INFINITY __builtin_inff()
#endif
#ifndef NAN
#define NAN __builtin_nanf("")
#endif
#include <complex>
#import "AUHost.h"
#include "Engine.h"
#include <chrono>
#include <time.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <numeric>
#include <array>
#include <vector>
#if __has_feature(realtime_sanitizer)
#define DC_RT [[clang::nonblocking]]
#else
#define DC_RT
#endif
struct Case {
    float a[1024]{},b[1024]{},l[1024]{},r[1024]{};
    const float* src[2]{a,b};
    float* dst[2]{l,r};
    Case(){
        for(int i=0;i<1024;++i){
            a[i]=std::sin(.027*i)*.16+std::sin(.31*i)*.05;
            b[i]=std::cos(.019*i)*.1;
        }
    }
};
static OSStatus audio(AUHost& h,Case& c,int n,int block) noexcept DC_RT {
    if(block%37==0){
        auto code=AudioUnitSetParameter(h.unit,dc::Voice,0,0,float((block/37)%dc::cabinetCount),0);
        if(code)return code;
    }
    auto s=AudioUnitSetParameter(h.unit,dc::Distance,0,0,1.f+(block%190)*.1f,0);
    if(s)return s;
    s=AudioUnitSetParameter(h.unit,dc::Radius,0,0,float((block*3)%101),0);
    if(s)return s;
    return h.render(c.src,c.dst,n);
}
static void engine(dc::Engine& e,Case& c,int n,int block) noexcept DC_RT {
    auto p=dc::home;p[dc::Radius]=float((block*3)%101);p[dc::Distance]=1.f+(block%190)*.1f;
    p[dc::Voice]=float((block/37)%dc::cabinetCount);p[dc::Trim]=float((block%17)-8);
    e.process(c.src,c.dst,2,n,p);
}
__attribute__((noinline)) static void control() DC_RT {
    void* volatile x=std::malloc(8);std::free(x);
}
int main(int argc,char **argv){
    if(argc!=3)return 1;
    @autoreleasepool {
        if(strcmp(argv[1],"control")==0){control();return 5;}
        if(strcmp(argv[1],"core")==0){
            dc::Engine e;Case c;
            for(int fs:{44100,48000,96000,192000}){
                e.prepare(fs);
                for(int j=0;j<1100;++j)engine(e,c,64,j);
                if(!std::isfinite(c.r[63]))return 2;
            }
            printf("DSP core ran 4400 moving stereo blocks\n");return 0;
        }
        auto comp=registerComponent([NSString stringWithUTF8String:argv[2]]);
        if(strcmp(argv[1],"validate")==0){
            __block std::atomic<int> *done=new std::atomic<int>(0);
            OSStatus status=AudioComponentValidateWithResults(comp,(__bridge CFDictionaryRef)@{@"LoadOutOfProcess":@NO,@"ForceValidation":@YES},
                ^(AudioComponentValidationResult result,CFDictionaryRef details){
                    NSString *msg=[(__bridge NSDictionary*)details description];
                    printf("Validation result %d\n%s\n",int(result),msg.UTF8String);
                    done->store(1+int(result));
                });
            for(int j=0;!status&&j<600&&!done->load();++j)pump(.05);
            const int r=done->load()-1;
            printf("Apple AudioComponentValidateWithResults status %d result %d\n",int(status),r);
            return status==0&&r==kAudioComponentValidationResult_Passed?0:3;
        }
        AUHost h(comp);
        Case buffer;
        for(int fs:{44100,48000,96000,192000}){
            h.prepare(fs,2);
            for(int frames:{32,64,128}){
                using clock=std::chrono::steady_clock;
                std::vector<double> usec,cpu;
                for(int j=0;j<1050;++j){
                    const auto cpuStart=clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
                    auto begin=clock::now();
                    OSStatus s=audio(h,buffer,frames,j);
                    auto end=clock::now();
                    const auto cpuEnd=clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
                    if(s||!std::isfinite(buffer.l[frames-1]))return 2;
                    if(j>=50){
                        usec.push_back(std::chrono::duration<double,std::micro>(end-begin).count());
                        cpu.push_back((cpuEnd-cpuStart)/1000.);
                    }
                }
                std::sort(usec.begin(),usec.end());
                std::sort(cpu.begin(),cpu.end());
                double deadline=frames*1e6/fs;
                printf("AU %d Hz / %3d frames stereo: median %6.2f us, p99 %6.2f us, max %7.2f us, budget %7.2f us, over %zu/1000\n",fs,frames,usec[500],usec[989],usec.back(),deadline,
                     size_t(usec.end()-std::upper_bound(usec.begin(),usec.end(),deadline)));
                printf("  thread CPU median %.2f us, p99 %.2f us, max %.2f us, over %zu/1000\n",
                    cpu[500],cpu[989],cpu.back(),size_t(cpu.end()-std::upper_bound(cpu.begin(),cpu.end(),deadline)));
                fflush(stdout);
            }
        }
        return 0;
    }
}
