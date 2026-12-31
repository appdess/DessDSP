#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "Transport.h"
#include "Export.h"
#include "Editor.h"
#include <memory>
#include <cstdio>

@interface DCStrip:NSView
@end
@implementation DCStrip
-(void)drawRect:(NSRect)r {
    [[NSColor colorWithSRGBRed:.115 green:.126 blue:.14 alpha:1.] setFill];NSRectFill(self.bounds);
    [NSColor.separatorColor setFill];NSRectFill(NSMakeRect(0,self.bounds.size.height-1,self.bounds.size.width,1));
}
@end

@interface DCListener:NSObject<NSApplicationDelegate,NSWindowDelegate> {
    AudioComponent component;
    std::unique_ptr<Transport> player;
    NSWindow *window;
    NSView *editor,*root;
    NSButton *play,*save;
    NSSegmentedControl *mode;
    NSTextField *status;
    NSTimer *updates;
    BOOL testing;
}
-(void)load;
-(void)verify:(NSString*)path;
@end

@implementation DCListener
-(void)load {
    auto b=NSBundle.mainBundle;
    NSString *plug=[b.bundlePath.stringByDeletingLastPathComponent stringByAppendingPathComponent:@"DessCab.component"];
    expect([NSFileManager.defaultManager fileExistsAtPath:plug],"Keep DessCab.component beside DessCab Listen.app.");
    component=registerComponent(plug);
    auto audio=[NSData dataWithContentsOfFile:[b pathForResource:@"Loop" ofType:@"f32"]];
    player=std::make_unique<Transport>(component,audio);
    editor=getAUView(player->unit.unit);
    root=[[NSView alloc] initWithFrame:NSMakeRect(0,0,dc::viewWidth,dc::viewHeight+66)];
    [editor setFrameOrigin:NSMakePoint(0,66)];[root addSubview:editor];
    auto strip=[[DCStrip alloc] initWithFrame:NSMakeRect(0,0,dc::viewWidth,66)];
    [root addSubview:strip];
    play=[NSButton buttonWithTitle:@"Play riff" target:self action:@selector(toggle:)];
    play.bezelStyle=NSBezelStyleRounded;
    play.frame=NSMakeRect(18,15,114,36);play.keyEquivalent=@" ";
    play.bezelColor=[NSColor colorWithSRGBRed:1 green:.77 blue:.46 alpha:1];
    [strip addSubview:play];
    mode=[NSSegmentedControl segmentedControlWithLabels:@[@"Full riff",@"Palm mutes",@"Chords"]
        trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(selectLoop:)];
    mode.selectedSegment=0;mode.frame=NSMakeRect(144,17,300,32);
    [strip addSubview:mode];
    status=[NSTextField labelWithString:@"48 kHz   /   Head only"];
    status.frame=NSMakeRect(463,22,241,21);
    status.font=[NSFont monospacedSystemFontOfSize:11.5 weight:NSFontWeightRegular];
    status.textColor=NSColor.secondaryLabelColor;
    [strip addSubview:status];
    save=[NSButton buttonWithTitle:@"Save IR…" target:self action:@selector(saveIR:)];
    save.frame=NSMakeRect(723,15,123,36);
    save.toolTip=@"Export the current mic and cabinet at the same level as the two Favourite-IRs WAVs. Output and bypass are ignored.";
    [strip addSubview:save];
    window=[[NSWindow alloc] initWithContentRect:root.bounds
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable
        backing:NSBackingStoreBuffered defer:NO];
    window.releasedWhenClosed=NO;
    window.contentView=root;
    window.title=@"DessCab Listen";
    window.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    window.delegate=self;
    if(!testing){
        [window center];[window makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
        __weak DCListener *weakSelf=self;
        updates=[NSTimer scheduledTimerWithTimeInterval:.1 repeats:YES block:^(NSTimer *t){[weakSelf displayStatus];}];
    }
}
-(void)displayStatus {
    if(!player)return;
    OSStatus err=player->error.exchange(0);
    if(err){
        player->stop();play.title=@"Play riff";
        status.stringValue=[NSString stringWithFormat:@"Playback error %d",int(err)];return;
    }
    if(!player->running)return;
    bool overload=player->clipping.exchange(false);
    status.textColor=overload?NSColor.systemOrangeColor:NSColor.secondaryLabelColor;
    status.stringValue=overload?@"Peak over 0 dB. Lower output.":[NSString stringWithFormat:@"Loop   %4.1f s   /   48 kHz",player->shownFrame.load()/48000.];
}
-(void)toggle:(id)sender {
    if(testing||!player)return;
    if(player->running){
        player->stop();play.title=@"Play riff";status.stringValue=@"Stopped   /   48 kHz";
    }else{
        const OSStatus s=player->play();
        if(s){status.stringValue=[NSString stringWithFormat:@"Output unavailable (%d)",int(s)];return;}
        play.title=@"Stop";
    }
}
-(void)selectLoop:(id)sender {
    if(!player)return;
    bool again=player->running;
    if(again)player->stop();
    player->selected.store(int(mode.selectedSegment));
    if(again)[self toggle:nil];
}
-(dc::Values)settings {
    dc::Values p{};
    for(int i=0;i<dc::Count;++i)p[i]=player->unit.get(i);
    return p;
}
-(void)saveIR:(id)sender {
    if(!player)return;
    auto p=[self settings];
    NSSavePanel* panel=NSSavePanel.savePanel;
    panel.allowedContentTypes=@[UTTypeWAV];
    panel.nameFieldStringValue=[NSString stringWithFormat:@"%@ - %.0f pct - %.1f cm.wav",
        [NSString stringWithUTF8String:dc::names[unsigned(p[dc::Voice])]],p[dc::Radius],p[dc::Distance]];
    panel.message=@"Save this mic position as a 48 kHz, 24-bit mono IR. Output trim and bypass are excluded.";
    [panel beginSheetModalForWindow:window completionHandler:^(NSModalResponse result){
        if(result!=NSModalResponseOK)return;
        try{
            NSData *data=dc::exportWav(self->component,p);
            NSError *error=nil;
            if(![data writeToURL:panel.URL options:NSDataWritingAtomic error:&error]){
                [NSApp presentError:error];return;
            }
            self->status.stringValue=@"IR saved   /   48 kHz";
        }catch(std::exception& e){self->status.stringValue=[NSString stringWithUTF8String:e.what()];}
    }];
}
-(void)applicationDidFinishLaunching:(NSNotification*)note {
    try{[self load];}
    catch(std::exception& e){
        NSAlert* alert=[[NSAlert alloc]init];alert.messageText=@"DessCab could not open.";
        alert.informativeText=[NSString stringWithUTF8String:e.what()];
        [alert runModal];[NSApp terminate:nil];
    }
}
-(BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app{return YES;}
-(void)windowWillClose:(NSNotification*)n {
    [updates invalidate];updates=nil;
    if(player)player->stop();
    [editor removeFromSuperview];editor=nil;
}
-(void)applicationWillTerminate:(NSNotification*)n {
    if(player)player->stop();
}
-(void)verify:(NSString*)path {
    testing=YES;[self load];pump(.12);
    capture(root,[path stringByAppendingPathComponent:@"Listen.png"]);
    for(unsigned v=0;v<dc::cabinetCount;++v){
        player->unit.set(dc::Voice,v);
        auto p=[self settings];
        auto ir=dc::exportWav(component,p);
        NSString *file=[NSString stringWithFormat:@"%s.wav",dc::names[v]];
        expect([ir writeToFile:[path stringByAppendingPathComponent:file] atomically:YES],"output");
        for(int l=0;l<=2;++l){
            mode.selectedSegment=l;[self selectLoop:mode];player->rewind();
            std::vector<float> rendered;
            int n=Transport::end[l]-Transport::start[l];
            for(int j=0;j<2*n;){
                int frames=std::min(Transport::blockSize,2*n-j);
                float stereo[Transport::blockSize*2]{};
                player->render(stereo,frames);
                for(int k=0;k<frames;++k){
                    expect(stereo[2*k]==stereo[2*k+1]&&std::isfinite(stereo[2*k])&&std::abs(stereo[2*k])<.9,"output");
                    rendered.push_back(stereo[2*k]);
                }
                j+=frames;
            }
            expect(!player->queue&&!player->running&&!player->error&&player->cursor==0,"loop");
            auto suffix=[NSString stringWithFormat:@"listen-%d-%d.f32",v,l];
            [[NSData dataWithBytes:rendered.data() length:rendered.size()*4] writeToFile:[path stringByAppendingPathComponent:suffix] atomically:YES];
        }
    }
    auto moved=dc::Values{75,10,1,7,1};
    auto ir=dc::exportWav(component,moved);
    expect([ir writeToFile:[path stringByAppendingPathComponent:@"moved.wav"] atomically:YES],"IR export");
    [window close];
    printf("Offline listen host verified. %u loop cases, %u exports and custom position, no output queue.\n",3*dc::cabinetCount,dc::cabinetCount);
}
@end
int main(int argc,char **argv){
    @autoreleasepool {
        [NSApplication sharedApplication];
        DCListener* __attribute__((objc_precise_lifetime)) owner=[[DCListener alloc] init];
        if(argc==3&&!strcmp(argv[1],"--verify")){
            [NSApp setActivationPolicy:NSApplicationActivationPolicyProhibited];
            try{[owner verify:[NSString stringWithUTF8String:argv[2]]];}
            catch(std::exception& e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
            return 0;
        }
        NSMenu *bar=[[NSMenu alloc] init];
        NSMenuItem* item=[bar addItemWithTitle:@"" action:nil keyEquivalent:@""];
        NSMenu *menu=[[NSMenu alloc] initWithTitle:@"DessCab Listen"];
        [menu addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
        [menu addItemWithTitle:@"Quit DessCab Listen" action:@selector(terminate:) keyEquivalent:@"q"];
        item.submenu=menu;[NSApp setMainMenu:bar];NSApp.delegate=owner;
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];[NSApp run];
    }
    return 0;
}
