#pragma once
#import "ViewHost.h"
#include "Parameters.h"
#include <iostream>
@protocol DCCabinetMenu
-(NSMenu*)cabinetMenu;
@end
inline void displayed(NSView *view,unsigned v){
    NSString *expected=[NSString stringWithFormat:@"%s,",dc::names[v]];
    NSDate *timeout=[NSDate dateWithTimeIntervalSinceNow:2.0];
    while(![view.accessibilityValue hasPrefix:expected]){
        if(timeout.timeIntervalSinceNow<=0)throw std::runtime_error("host change did not reach editor");
        [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.02]];
    }
}

inline void pointer(NSView* v,NSEventType type,double x,double y,int count=1){
    auto local=[v convertPoint:NSMakePoint(x,y) toView:nil];
    NSEvent *e=[NSEvent mouseEventWithType:type location:local modifierFlags:0
          timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:v.window.windowNumber
          context:nil eventNumber:1 clickCount:count pressure:1.0];
    if(type==NSEventTypeLeftMouseDown)[v mouseDown:e];
    else if(type==NSEventTypeLeftMouseDragged)[v mouseDragged:e];
    else [v mouseUp:e];
}
inline void click(NSView* v,double x,double y,int count=1){
    pointer(v,NSEventTypeLeftMouseDown,x,y,count);pointer(v,NSEventTypeLeftMouseUp,x,y,count);
}
template<class Read> void checkView(NSView *view,Read get,NSString* prefix){
    using namespace dc;
    auto check=[&](unsigned i,float expected){
        if(std::abs(get(i)-expected)>.01){
            std::cerr<<i<<" value "<<get(i)<<" expected "<<expected<<std::endl;
            throw std::runtime_error("editor parameter mismatch");
        }
    };
    pump(.1);
    auto shot=[&](NSString* suffix){capture(view,[prefix stringByAppendingString:suffix]);};
    for(int i=0;i<Count;++i)check(i,home[i]);
    shot(@"-home.png");
    pointer(view,NSEventTypeLeftMouseDown,236,281);
    for(int k=1;k<=10;++k)pointer(view,NSEventTypeLeftMouseDragged,236+14*k,281-10*k);
    pointer(view,NSEventTypeLeftMouseUp,376,181);
    if(get(Radius)<80||get(Distance)<15)throw std::runtime_error("mic drag failed");
    click(view,578,40);check(Voice,1);
    shot(@"-moved.png");
    click(view,775,38);check(Bypass,1);
    shot(@"-bypass.png");
    click(view,775,38);check(Bypass,0);
    click(view,564,425);check(Trim,-18);
    click(view,818,425);check(Trim,12);
    click(view,703,425,2);check(Trim,0);
    click(view,28,409);check(Radius,0);check(Distance,1);
    click(view,512,97);check(Radius,100);check(Distance,20);
    click(view,454,480);check(Radius,home[Radius]);check(Distance,home[Distance]);check(Voice,1);
    click(view,284,40);check(Voice,0);
    click(view,284,40);check(Voice,cabinetCount-1);
    click(view,578,40);check(Voice,0);
    for(unsigned c=0;c<cabinetCount;++c){
        NSMenu *menu=[(id<DCCabinetMenu>)view cabinetMenu];
        if(menu.numberOfItems!=cabinetCount)throw std::runtime_error("incomplete menu");
        NSMenuItem* item=[menu itemAtIndex:c];
        if(![item.title containsString:[NSString stringWithUTF8String:dc::names[c]]])
            throw std::runtime_error("wrong name");
        [menu performActionForItemAtIndex:c];check(Voice,float(c));displayed(view,c);
        if(c==5){click(view,390,213);shot(@"-vault.png");}
    }
    click(view,578,40);check(Voice,0);
    click(view,440,260);click(view,440,260,2);check(Radius,home[Radius]);check(Distance,home[Distance]);
    std::cout<<"Editor drag, extremes, reset, all menu choices, arrow wrap, bypass, trim passed"<<std::endl;
}
