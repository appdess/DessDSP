#import <Cocoa/Cocoa.h>
#include <cmath>
#include <initializer_list>

static NSColor* rgb(int n) {
    return [NSColor colorWithSRGBRed:((n>>16)&255)/255. green:((n>>8)&255)/255. blue:(n&255)/255. alpha:1];
}
static void ring(CGFloat radius,CGFloat thickness,int a,int b) {
    auto path=[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(512-radius,512-radius,2*radius,2*radius)];
    NSGradient *grad=[[NSGradient alloc] initWithStartingColor:rgb(a) endingColor:rgb(b)];
    [grad drawInBezierPath:path angle:65];
    path.lineWidth=thickness;[rgb(0x080a0b) setStroke];[path stroke];
}
static void icon(int n,NSString *path){
    auto rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr pixelsWide:n pixelsHigh:n bitsPerSample:8
        samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:n*4 bitsPerPixel:32];
    [NSGraphicsContext saveGraphicsState];
    NSGraphicsContext.currentContext=[NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
    auto tx=[NSAffineTransform transform];[tx scaleBy:n/1024.];[tx concat];
    auto back=[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(100,100,824,824) xRadius:185 yRadius:185];
    [NSGraphicsContext saveGraphicsState];
    NSShadow *shadow=[NSShadow new];shadow.shadowColor=[NSColor colorWithWhite:0 alpha:.4];
    shadow.shadowOffset=NSMakeSize(0,-14*n/1024.);shadow.shadowBlurRadius=24*n/1024.;[shadow set];
    [rgb(0x17191b) setFill];[back fill];
    [NSGraphicsContext restoreGraphicsState];
    [[[NSGradient alloc]initWithStartingColor:rgb(0x151619) endingColor:rgb(0x474b4d)] drawInBezierPath:back angle:78];
    back.lineWidth=4;[rgb(0x333639) setStroke];[back stroke];
    ring(362,5,0x151619,0x67696a);ring(336,10,0x313336,0x0d0e10);
    for(int r=315;r>230;r-=21)ring(r,5,0x16191c,0x43484b);
    ring(219,8,0x373a3d,0x0f1011);ring(193,4,0x171a1d,0x202327);
    for(int i=0;i<5;++i){
        double h=71+91*(2-std::abs(i-2));
        auto mark=[NSBezierPath bezierPathWithRoundedRect:NSMakeRect(361+66*i,512-h*.5,38,h) xRadius:19 yRadius:19];
        [rgb(0xffc575) setFill];[mark fill];
    }
    [NSGraphicsContext restoreGraphicsState];
    NSData *png=[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    if(![png writeToFile:path atomically:YES])exit(2);
}
int main(int argc,char** argv){
    if(argc!=2)return 2;
    @autoreleasepool{
        NSString *dir=[NSString stringWithUTF8String:argv[1]];
        for(int size: {16,32,128,256,512}) for(int scale: {1,2}) {
            NSString *file=[NSString stringWithFormat:@"icon_%dx%d%@.png",size,size,scale==1?@"":@"@2x"];
            icon(size*scale,[dir stringByAppendingPathComponent:file]);
        }
    }
}
