#import "Editor.h"
#include "Curve.h"
#include "Speaker.h"
#include <utility>
#include <cmath>

using namespace dc;
namespace {
constexpr unsigned gold=0xffc575,ink=0x141619,bright=0xf5f2eb,muted=0xb3b6b9,
                   faint=0x888e94,line=0x383d42;
NSColor *color(unsigned c,double alpha=1.) {
    return [NSColor colorWithSRGBRed:((c>>16)&255)/255. green:((c>>8)&255)/255.
                              blue:(c&255)/255. alpha:alpha];
}
NSRect rect(double x,double y,double w,double h){return NSMakeRect(x,y,w,h);}
NSPoint pt(double x,double y){return NSMakePoint(x,y);}
NSBezierPath* box(NSRect r,double corner){return [NSBezierPath bezierPathWithRoundedRect:r xRadius:corner yRadius:corner];}
void fill(NSRect r,unsigned rgb,double corner=0,double opacity=1){
    [color(rgb,opacity) setFill];[box(r,corner) fill];
}
void borderBox(NSRect r,unsigned rgb,double corner,double thickness=1,double opacity=1) {
    auto path=box(r,corner);path.lineWidth=thickness;[color(rgb,opacity) setStroke];[path stroke];
}
void stroke(double x,double y,double u,double v,unsigned rgb,double opacity=1.,double thickness=1.) {
    auto p=[NSBezierPath bezierPath];[p moveToPoint:pt(x,y)];[p lineToPoint:pt(u,v)];
    [color(rgb,opacity) setStroke];p.lineWidth=thickness;p.lineCapStyle=NSLineCapStyleRound;[p stroke];
}
void oval(double x,double y,double w,double h,unsigned rgb,double opacity=1.,double border=0.) {
    auto p=[NSBezierPath bezierPathWithOvalInRect:rect(x-w*.5,y-h*.5,w,h)];
    if(border>0){p.lineWidth=border;[color(rgb,opacity) setStroke];[p stroke];}
    else{[color(rgb,opacity) setFill];[p fill];}
}
void text(NSString* s,double x,double cy,double size,unsigned rgb,CGFloat weight=NSFontWeightRegular,
          double align=0,bool mono=false,double tracking=0.){
    NSFont *font=mono?[NSFont monospacedSystemFontOfSize:size weight:weight]:[NSFont systemFontOfSize:size weight:weight];
    auto attrs=@{NSFontAttributeName:font,NSForegroundColorAttributeName:color(rgb),NSKernAttributeName:@(tracking)};
    auto sz=[s sizeWithAttributes:attrs];
    [s drawAtPoint:pt(x-align*sz.width,cy-sz.height*.5) withAttributes:attrs];
}
void label(NSString* s,double x,double y,unsigned c=muted,double align=0) {
    text(s,x,y,10.5,c,NSFontWeightSemibold,align,false,1.05);
}
void gradient(NSRect r,double corner,NSArray<NSColor*>*colors,CGFloat angle=0){
    NSGradient* gradient=[[NSGradient alloc] initWithColors:colors];
    [gradient drawInBezierPath:box(r,corner) angle:angle];
}
const NSRect scene=rect(22,82,500,370),choice=rect(263,12,336,52),power=rect(733,19,107,38);
NSString* shortName(unsigned i){return [NSString stringWithUTF8String:dc::names[i]];}
NSString* character(unsigned i){
    static NSString *const captions[]={@"Oversized  ·  Clear attack", @"Braced  ·  Tight rhythm",
        @"British  ·  Warm mids"};
    static_assert(std::size(captions)==cabinetCount);
    return captions[i];
}
const NSRect resetButton=rect(391,465,131,34),outputLine=rect(554,412,274,27);
const NSRect radiusValue=rect(553,301,135,73),distanceValue=rect(699,301,132,73);
constexpr double centerX=130,baseY=338,nearY=319,farY=145,travelX=302;
NSPoint capsule(const Values& v){
    return pt(centerX+travelX*v[Radius]/100.,nearY-(nearY-farY)*params[Distance].normalized(v[Distance]));
}
void drawMic(NSPoint tip,bool held) {
    [NSGraphicsContext saveGraphicsState];
    NSAffineTransform* tx=[NSAffineTransform transform];
    [tx translateXBy:tip.x yBy:tip.y];[tx rotateByDegrees:-15];[tx concat];
    // Cable, socket and satin barrel.
    stroke(0,-328,0,-170,0x080a0c,1,13);
    stroke(-3,-328,-3,-170,0x383b40,.84,2.1);
    gradient(rect(-11,-220,22,56),5,@[color(0x151719),color(0x4c4e50),color(0x252629),color(0x090b0e)]);
    for(int j=0;j<7;++j)fill(rect(-11,-214+j*4,22,1.5),0x0b0c0e);
    gradient(rect(-16,-188,32,31),4,@[color(0x23252a),color(0x979b9d),color(0x515459),color(0x141619)]);
    gradient(rect(-20,-170,40,112),7,@[color(0x0b0d0e),color(0x484c50),color(0x303338),color(0x202327),color(0x121417),color(0x07080a)]);
    borderBox(rect(-20,-170,40,112),0x80868d,7,1,.5);
    stroke(-15,-161,-15,-76,0xbaafa1,.15,1);
    stroke(-18,-156,18,-156,0x888b8d,.3);
    for(int j=0;j<4;++j)stroke(-9+j*5,-129-j*2,-9+j*5,-114+j*2,gold,.78,2.8);
    gradient(rect(-22,-81,44,21),3,@[color(0x151719),color(0x777b7e),color(0x3c4042),color(0x0b0c0d)]);
    fill(rect(-22,-74,44,5),0x111315);
    gradient(rect(-23,-70,46,19),2,@[color(0x15191b),color(0xa6a7a5),color(0x5b5f63),color(0x111416)]);
    for(int i=-20;i<=20;i+=4)fill(rect(i-1,-66,2.5,11),0x090a0d,1);
    gradient(rect(-24,-54,48,8),2,@[color(0x93612c),color(0xffdf9a),color(gold),color(0x8e5921)]);
    gradient(rect(-25,-47,50,45),8,@[color(0x090a0c),color(0x535960),color(0x3a3f44),color(0x111417),color(0x06090c)]);
    for(int row=0;row<12;++row){
        for(int i=-7;i<=7;++i){
            double x=i*3+(row%2)*1.5, y=-42+row*3.1;
            oval(x,y,1.8,2.1,0x050708,.83);
            if(x<12)oval(x,y+1.15,1.25,.8,0x878b90,.45);
        }
    }
    oval(0,-4,45,10,0x0b0c0e);
    oval(0,-4,46,10,held?gold:0x9ea0a1,.91,1.1);
    [NSGraphicsContext restoreGraphicsState];
}
void drawStage(NSImage* speaker,const Values& v,bool held){
    [NSGraphicsContext saveGraphicsState];
    [box(scene,13) addClip];
    [speaker drawInRect:scene fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
    NSPoint pos=capsule(v);
    double ratio=params[Distance].normalized(v[Distance]);
    // The projected foot stays on the baffle as the mic is lifted.
    for(int i=14;i>0;--i)oval(pos.x+4+ratio*16,baseY+4,35+i*4,11+i*.96,0x000000,.059);
    stroke(centerX,baseY,centerX+travelX,baseY,0xffffff,.34,1);
    for(int tick=0;tick<=10;tick++){
        double x=centerX+tick*travelX*.1;
        double h=tick%5==0?6:3;
        stroke(x,baseY-h,x,baseY+h,0xffffff,.68);
    }
    for(double py=baseY-8;py>pos.y+2;py-=6)stroke(pos.x,py,pos.x,py-2,gold,.86,1.55);
    stroke(centerX,baseY,pos.x,baseY,gold,.9,1.6);
    oval(pos.x,baseY,22,13,0x231e14,.98);
    oval(pos.x,baseY,22,13,gold,1.,1.4);
    oval(pos.x,baseY,9,5,gold);
    fill(rect(centerX-26,baseY+12,52,21),0x08090a,6,.86);
    fill(rect(centerX+travelX-26,baseY+12,52,21),0x08090a,6,.86);
    label(@"CAP",centerX,baseY+22.5,bright,.5);
    label(@"EDGE",centerX+travelX,baseY+22.5,bright,.5);
    for(int i=0;i<=10;i++){
        double y=farY+(nearY-farY)*i/10.;
        stroke(494-(i%5==0?12:6),y,494,y,0xe5e6e5,.48);
    }
    stroke(479,pos.y,495,pos.y,gold,1,2.5);
    label(@"FAR",494,farY-16,muted,1);
    label(@"NEAR",494,nearY+16,muted,1);
    drawMic(pos,held);
    [NSGraphicsContext restoreGraphicsState];
    borderBox(scene,line,13);
}
void drawTrace(const Curve::Trace& y,NSRect chart,bool base) {
    auto path=[NSBezierPath bezierPath];
    for(int j=0;j<Curve::count;++j){
        double x=chart.origin.x+chart.size.width*j/(Curve::count-1.);
        double f=std::clamp((6.-y[j])/48.,0.,1.);
        NSPoint p=pt(x,chart.origin.y+f*chart.size.height);
        if(!j)[path moveToPoint:p];else [path lineToPoint:p];
    }
    if(!base){
        NSBezierPath* area=[path copy];
        [area lineToPoint:pt(NSMaxX(chart),NSMaxY(chart))];
        [area lineToPoint:pt(NSMinX(chart),NSMaxY(chart))];
        [area closePath];
        NSGradient *grad=[[NSGradient alloc] initWithStartingColor:color(gold,.18) endingColor:color(gold,.01)];
        [grad drawInBezierPath:area angle:90];
    }else{
        const CGFloat dash[]={3,4};[path setLineDash:dash count:2 phase:0];
    }
    path.lineWidth=base?1.1:1.75;
    path.lineJoinStyle=NSLineJoinStyleRound;
    [color(base?0xc0c7ca:gold,base?.7:1) setStroke];[path stroke];
}
void plot(const Curve::Trace& current,const Curve::Trace& initial,bool moved) {
    const NSRect graph=rect(563,127,231,123);
    label(@"CAB RESPONSE",563,105,muted);
    text(@"dB",816,105,11,faint,NSFontWeightMedium,1,true);
    for(int db=0;db>=-36;db-=12){
        double y=graph.origin.y+graph.size.height*(6-db)/48.;
        stroke(NSMinX(graph),y,NSMaxX(graph),y,line,.82);
        text([NSString stringWithFormat:@"%d",db],820,y,10.6,faint,NSFontWeightRegular,1,true);
    }
    for(auto f:{60,200,1000,4000,10000}){
        double x=NSMinX(graph)+Curve::x(f)*graph.size.width;
        stroke(x,NSMinY(graph),x,NSMaxY(graph),line,.72);
        auto s=f>=1000?[NSString stringWithFormat:@"%dk",f/1000]:[NSString stringWithFormat:@"%d",f];
        text(s,x,263,10.5,faint,NSFontWeightMedium,.5,true);
    }
    if(moved)drawTrace(initial,graph,true);
    drawTrace(current,graph,false);
}
}

#ifdef DC_AU
#define DCView DDCabAUView
#else
#define DCView DDCabVSTView
#endif
enum class Drag { None,Mic,Level,Position,Depth };
@interface DCView : NSView {
    std::unique_ptr<Bridge> model;
    std::unique_ptr<Curve> curve;
    Values values;
    Curve::Trace initial[cabinetCount],response;
    NSImage *cone;
    NSTimer *timer;
    Drag drag;
    NSPoint origin,bias;
    float startValue;
}
-(instancetype)initWithBridge:(std::unique_ptr<Bridge>)source;
@end

@implementation DCView
-(instancetype)initWithBridge:(std::unique_ptr<Bridge>)source {
    if((self=[super initWithFrame:rect(0,0,viewWidth,viewHeight)])){
        model=std::move(source);
        curve=std::make_unique<Curve>();
        cone=speaker();
        for(unsigned v=0;v<cabinetCount;++v){auto p=home;p[Voice]=v;initial[v]=curve->plot(p);}
        values=home;response=initial[0];
        [self sync];
        self.accessibilityLabel=@"DessCab cabinet. Arrow keys move the microphone. Home resets the mic. Keys 1 through 3 select cabinets.";
        self.toolTip=@"Click the cabinet name or use 1–3 to switch. Drag the mic across and up. Double-click to reset. Arrow keys make fine adjustments.";
    }
    return self;
}
-(BOOL)isOpaque{return YES;}
-(BOOL)isFlipped{return YES;}
-(BOOL)acceptsFirstResponder{return YES;}
-(BOOL)acceptsFirstMouse:(NSEvent*)e{return YES;}
-(id)accessibilityValue {
    return [NSString stringWithFormat:@"%@, %.1f percent, %.1f cm, %.1f dB, %@",
            shortName(unsigned(values[Voice])),values[Radius],values[Distance],values[Trim],
            values[Bypass]>.5f?@"bypassed":@"active"];
}
-(void)viewWillMoveToWindow:(NSWindow*)window {
    [timer invalidate];timer=nil;
    [super viewWillMoveToWindow:window];
    if(window){
        __weak DCView *weakSelf=self;
        timer=[NSTimer timerWithTimeInterval:1./30. repeats:YES block:^(NSTimer *t){[weakSelf sync];}];
        [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
    }else [self finishDrag];
}
-(void)dealloc{[timer invalidate];}
-(void)sync {
    Values p{};
    for(unsigned i=0;i<Count;++i)p[i]=params[i].checked(model->read(i));
    if(p==values)return;
    if(p[Voice]!=values[Voice]||p[Radius]!=values[Radius]||p[Distance]!=values[Distance])
        response=curve->plot(p);
    values=p;
    [self setNeedsDisplay:YES];
}
-(void)resetCursorRects {
    for(auto r:{choice,power,resetButton})[self addCursorRect:r cursor:NSCursor.pointingHandCursor];
    [self addCursorRect:scene cursor:NSCursor.openHandCursor];
    for(auto r:{outputLine,distanceValue,radiusValue})[self addCursorRect:r cursor:NSCursor.resizeLeftRightCursor];
}
-(void)drawRect:(NSRect)dirty {
    fill(self.bounds,ink);
    for(int i=0;i<5;++i){
        double x=27+i*5,h=5+9*(2-std::abs(i-2));
        stroke(x,38-h*.5,x,38+h*.5,gold,1.,3.);
    }
    text(@"DessCab",61,37,25,bright,NSFontWeightBold,0,false,-.9);
    fill(choice,0x0b0d0f,10);
    borderBox(choice,line,10);
    const unsigned selected=unsigned(values[Voice]);
    bool off=values[Bypass]>.5f;
    for(int dir:{-1,1}){
        const double x=431+dir*145;
        stroke(x-2*dir,32,x+4*dir,38,gold,1.,2.);
        stroke(x-2*dir,44,x+4*dir,38,gold,1.,2.);
        stroke(x-dir*21,23,x-dir*21,53,line,1.);
    }
    text(shortName(selected),431,28.5,16,gold,NSFontWeightBold,.5);
    text(character(selected),431,48,11.6,muted,NSFontWeightMedium,.5);
    stroke(531,28,535,32,muted,1.,1.4);
    stroke(535,32,539,28,muted,1.,1.4);
    borderBox(power,off?gold:line,9,1);
    oval(752,38,9,9,off?gold:0x91d9aa);
    text(off?@"Bypassed":@"Active",795,38,14,off?gold:bright,NSFontWeightMedium,.5);
    drawStage(cone,values,drag==Drag::Mic);
    if(off){
        fill(scene,0x090b0e,13,.63);
        fill(rect(188,241,168,45),ink,10,.95);
        text(@"Bypassed",272,263,18,gold,NSFontWeightMedium,.5);
    }
    fill(rect(540,82,300,370),0x1b1e21,13);
    borderBox(rect(540,82,300,370),line,13);
    plot(response,initial[selected],values[Radius]!=home[Radius]||values[Distance]!=home[Distance]);
    stroke(562,284,818,284,line);
    label(@"POSITION",563,309);
    label(@"DISTANCE",701,309);
    auto pos=[NSString stringWithFormat:@"%.0f",values[Radius]];
    auto dist=[NSString stringWithFormat:@"%.1f",values[Distance]];
    text(pos,561,342,28,bright,NSFontWeightMedium,0,true,-1);
    text(@"%",565+pos.length*16,345,15,muted,NSFontWeightMedium);
    text(dist,699,342,28,bright,NSFontWeightMedium,0,true,-1);
    text(@"cm",704+dist.length*16,345,15,muted,NSFontWeightMedium);
    stroke(562,374,818,374,line);
    label(@"OUTPUT",563,398);
    text([NSString stringWithFormat:@"%@%.1f dB",values[Trim]>.001?@"+":@"",values[Trim]],818,398,15,
         bright,NSFontWeightMedium,1,true);
    const double knob=564+254*params[Trim].normalized(values[Trim]);
    fill(rect(564,423,254,4),0x44484c,2);
    fill(rect(564,423,knob-564,4),gold,2);
    stroke(716.4,418,716.4,432,faint,.76);
    oval(knob,425,15,15,0x101214);
    oval(knob,425,13,13,gold);
    text(@"Drag across the cone or pull up for distance.",24,482,13,muted,NSFontWeightRegular);
    borderBox(resetButton,line,8);
    text(@"Reset mic",456,482,13,bright,NSFontWeightMedium,.5);
    label(@"CLOSED BACK    /    4 × 12",838,482,faint,1);
}
-(void)snap:(unsigned)i value:(float)x {
    model->begin(i);model->set(i,params[i].checked(x));model->end(i);[self sync];
}
-(void)homeMic {
    model->begin(Radius);model->begin(Distance);
    model->set(Radius,home[Radius]);model->set(Distance,home[Distance]);
    model->end(Distance);model->end(Radius);[self sync];
}
-(void)finishDrag {
    switch(drag){
        case Drag::None:return;
        case Drag::Mic:model->end(Distance);model->end(Radius);break;
        case Drag::Position:model->end(Radius);break;
        case Drag::Depth:model->end(Distance);break;
        case Drag::Level:model->end(Trim);break;
    }
    drag=Drag::None;[self setNeedsDisplay:YES];
}
-(void)movePoint:(NSPoint)p {
    auto roundTo=[](double x,double by){return float(std::round(x*by)/by);};
    auto set=[&](unsigned i,float x){model->set(i,params[i].checked(x));};
    switch(drag){
        case Drag::Mic:
            set(Radius,roundTo((p.x-bias.x-centerX)*100./travelX,10));
            set(Distance,roundTo(1.+(nearY-p.y+bias.y)*19./(nearY-farY),10));
            break;
        case Drag::Level:
            set(Trim,roundTo(-18.+30.*(p.x-564)/254.,10));break;
        case Drag::Position:set(Radius,roundTo(startValue+(p.x-origin.x)*.5,10));break;
        case Drag::Depth:set(Distance,roundTo(startValue+(p.x-origin.x)*.1,10));break;
        case Drag::None:break;
    }
    [self sync];
}
-(void)chooseCabinet:(NSMenuItem*)item {
    if(item.tag>=0&&item.tag<cabinetCount)[self snap:Voice value:float(item.tag)];
}
-(NSMenu*)cabinetMenu {
    NSMenu *menu=[[NSMenu alloc] initWithTitle:@"Cabinets"];
    for(unsigned i=0;i<cabinetCount;++i){
        NSString* title=[NSString stringWithFormat:@"%u    %@     %@",i+1,shortName(i),character(i)];
        NSMenuItem* item=[menu addItemWithTitle:title action:@selector(chooseCabinet:) keyEquivalent:@""];
        item.target=self;
        item.tag=i;
        item.state=i==unsigned(values[Voice])?NSControlStateValueOn:NSControlStateValueOff;
    }
    return menu;
}
-(void)mouseDown:(NSEvent*)event {
    [self finishDrag];
    [self.window makeFirstResponder:self];
    NSPoint p=[self convertPoint:event.locationInWindow fromView:nil];
    origin=p;bias=pt(0,0);
    if(NSPointInRect(p,choice)){
        const auto v=unsigned(values[Voice]);
        if(p.x<307)[self snap:Voice value:float((v+cabinetCount-1)%cabinetCount)];
        else if(p.x>=555)[self snap:Voice value:float((v+1)%cabinetCount)];
        else [[self cabinetMenu] popUpMenuPositioningItem:nil atLocation:pt(307,65) inView:self];
        return;
    }
    if(NSPointInRect(p,power)){[self snap:Bypass value:1.f-values[Bypass]];return;}
    if(NSPointInRect(p,resetButton)){[self homeMic];return;}
    if(NSPointInRect(p,scene)){
        if(event.clickCount==2){[self homeMic];return;}
        auto t=capsule(values);
        if(p.y<=t.y+9 && p.y>t.y-205 && std::abs((p.x-t.x)-(p.y-t.y)*.268)<31){
            bias=pt(p.x-t.x,p.y-t.y);
        }
        drag=Drag::Mic;model->begin(Radius);model->begin(Distance);
        [NSCursor.closedHandCursor set];
    }else if(NSPointInRect(p,outputLine)||(event.clickCount==2&&NSPointInRect(p,rect(550,387,279,62)))){
        if(event.clickCount==2){[self snap:Trim value:0];return;}
        drag=Drag::Level;model->begin(Trim);
    }else if(NSPointInRect(p,radiusValue)||NSPointInRect(p,distanceValue)){
        bool first=NSPointInRect(p,radiusValue);
        unsigned i=first?Radius:Distance;
        if(event.clickCount==2){[self snap:i value:home[i]];return;}
        drag=first?Drag::Position:Drag::Depth;startValue=values[i];model->begin(i);
    }
    [self movePoint:p];
    [self setNeedsDisplay:YES];
}
-(void)mouseDragged:(NSEvent*)event {
    [self movePoint:[self convertPoint:event.locationInWindow fromView:nil]];
}
-(void)mouseUp:(NSEvent*)event {
    if(drag==Drag::Mic)[NSCursor.openHandCursor set];
    [self finishDrag];
}
-(void)keyDown:(NSEvent*)event {
    if(event.modifierFlags&(NSEventModifierFlagOption|NSEventModifierFlagCommand|NSEventModifierFlagControl)){
        [super keyDown:event];return;
    }
    auto key=event.charactersIgnoringModifiers;
    if(!key.length)return;
    unichar ch=[key characterAtIndex:0];
    if(ch>='1'&&ch<'1'+cabinetCount){[self snap:Voice value:float(ch-'1')];return;}
    float f=(event.modifierFlags&NSEventModifierFlagShift)?5.f:1.f;
    switch([key characterAtIndex:0]){
        case NSLeftArrowFunctionKey:[self snap:Radius value:values[Radius]-f];break;
        case NSRightArrowFunctionKey:[self snap:Radius value:values[Radius]+f];break;
        case NSUpArrowFunctionKey:[self snap:Distance value:values[Distance]+.1f*f];break;
        case NSDownArrowFunctionKey:[self snap:Distance value:values[Distance]-.1f*f];break;
        case NSHomeFunctionKey:[self homeMic];break;
        default:[super keyDown:event];
    }
}
@end

NSView* dc::makeView(std::unique_ptr<Bridge> bridge){
    return [[DCView alloc] initWithBridge:std::move(bridge)];
}
