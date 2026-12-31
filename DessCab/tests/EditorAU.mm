#import "AUHost.h"
#import "Interactions.h"
#include "Render.h"
int main(int argc,char** argv){
    if(argc!=3)return 2;
    @autoreleasepool {
        try {
            [NSApplication sharedApplication];
            [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
            auto comp=registerComponent([NSString stringWithUTF8String:argv[1]]);
            AUHost host(comp);host.prepare(48000,1);
            @autoreleasepool {
                NSView *view=getAUView(host.unit);
                NSWindow *win=offscreen(view);
                checkView(view,[&](unsigned i){return host.get(i);},[NSString stringWithUTF8String:argv[2]]);
                Signal signal(6144);signal[0]=1;
                host.reset();auto a=pass(host,signal);
                click(view,478,232);host.reset();auto b=pass(host,signal);
                click(view,453,480);host.reset();auto c=pass(host,signal);
                expect(a!=b&&a==c,"mouse change did not reach DSP");
                for(unsigned v:{2,0,1}){
                    host.set(dc::Voice,v);
                    expect(host.get(dc::Voice)==v,"host-supplied voice failed");
                    displayed(view,v);
                }
                capture(view,[[NSString stringWithUTF8String:argv[2]] stringByAppendingString:@"-external.png"]);
                win.contentView=nil;[win close];
            }
            pump(.06);
            std::cout<<"AU editor to DSP and return passed"<<std::endl;
        }catch(std::exception& e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
    }
    return 0;
}
