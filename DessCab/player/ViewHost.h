#pragma once
#import <Cocoa/Cocoa.h>
#import <AudioToolbox/AudioToolbox.h>
#import <AudioUnit/AUCocoaUIView.h>
#include <vector>
#include <stdexcept>
#include <cstdio>

inline void requireStatus(OSStatus s,const char *op) {
    if(s) {fprintf(stderr,"%s: %d\n",op,(int)s); throw std::runtime_error(op);}
}
inline void pump(double seconds){
    NSDate *end=[NSDate dateWithTimeIntervalSinceNow:seconds];
    while(end.timeIntervalSinceNow>0) {
        @autoreleasepool {
            NSEvent *event=[NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:.01]
                                                inMode:NSDefaultRunLoopMode dequeue:YES];
            if(event) [NSApp sendEvent:event];
        }
    }
}
inline NSView *getAUView(AudioUnit au) {
    UInt32 sz=0;
    requireStatus(AudioUnitGetPropertyInfo(au,kAudioUnitProperty_CocoaUI,0,0,&sz,nullptr),"Cocoa UI property");
    if(sz<sizeof(AudioUnitCocoaViewInfo))throw std::runtime_error("Invalid view property");
    std::vector<char> buf(sz);
    auto info=reinterpret_cast<AudioUnitCocoaViewInfo*>(buf.data());
    requireStatus(AudioUnitGetProperty(au,kAudioUnitProperty_CocoaUI,0,0,info,&sz),"Cocoa UI");
    NSBundle *bundle=[NSBundle bundleWithURL:(__bridge NSURL*)info->mCocoaAUViewBundleLocation];
    NSString *className=(__bridge NSString*)info->mCocoaAUViewClass[0];
    id<AUCocoaUIBase> factory=[[[bundle classNamed:className] alloc] init];
    NSView *view=[factory uiViewForAudioUnit:au withSize:NSZeroSize];
    CFRelease(info->mCocoaAUViewBundleLocation);
    for(size_t i=0;i<sz/sizeof(void*)-1;++i) CFRelease(info->mCocoaAUViewClass[i]);
    if(!view) throw std::runtime_error("No editor view");
    return view;
}
inline NSWindow *offscreen(NSView *view){
    NSWindow *w=[[NSWindow alloc] initWithContentRect:view.bounds styleMask:NSWindowStyleMaskBorderless
                                     backing:NSBackingStoreBuffered defer:NO];
    w.releasedWhenClosed=NO;
    w.contentView=view;
    [w layoutIfNeeded];
    [w displayIfNeeded];
    return w;
}
inline void capture(NSView *v, NSString *file){
    [v layoutSubtreeIfNeeded];
    [v displayIfNeeded];
    NSBitmapImageRep *rep=[v bitmapImageRepForCachingDisplayInRect:v.bounds];
    [v cacheDisplayInRect:v.bounds toBitmapImageRep:rep];
    if(![[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:file atomically:YES])
        throw std::runtime_error("Cannot write view capture");
    fprintf(stderr,"view %.0f x %.0f\n",v.bounds.size.width,v.bounds.size.height);
}
