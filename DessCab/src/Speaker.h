#pragma once
#import <Cocoa/Cocoa.h>
#include <algorithm>
#include <cmath>
#include <cstdint>

// A procedurally shaded, foreshortened paper cone. Rasterize the static
// materials once on the main thread. The moving parts remain vector-drawn.
namespace dc {
inline NSImage *speaker() {
    constexpr int width=1000,height=740;
    NSBitmapImageRep *rep=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nullptr
        pixelsWide:width pixelsHigh:height bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES
        isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:4*width bitsPerPixel:32];
    auto *px=rep.bitmapData;
    uint32_t seed=778;
    auto noise=[&](){seed=1664525u*seed+1013904223u;return (int(seed>>24)-128)/128.f;};
    auto bell=[](float x){return std::exp(-x*x);};
    for(int y=0;y<height;++y)for(int x=0;x<width;++x){
        float u=x*.5f,v=y*.5f,dx=(u-108)/302,dy=(v-256)/124;
        float r=std::sqrt(dx*dx+dy*dy);
        float light=(-.41f*dx-.77f*dy)/std::max(.01f,r);
        float grit=noise(),shade=0,tint=1;
        if(r>1.174f){
            float s=(v-10)/370;
            shade=16+9*s+3*grit+2*std::sin((u+v)*.6f);
            shade-=12*bell((r-1.17f)*18);
        }else if(r>1.055f){
            // Cast frame with a rolled metal edge and satin bolt recesses.
            float f=(r-1.055f)/.119f;
            shade=28+13*light+grit*6+5*std::sin(u*.9f)*std::sin(v*1.1f);
            shade+=(30+light*25)*bell((f-.91f)*36)-15*bell((f-.98f)*47);
            shade+=17*bell((f-.14f)*55)-14*bell((f-.08f)*39);
            for(auto bolt : {NSMakePoint(351,161),NSMakePoint(438,276),NSMakePoint(83,118)}){
                float a=(u-bolt.x)/10., b=(v-bolt.y)/5.7, h=std::sqrt(a*a+b*b);
                if(h<1.6f){
                    shade-=16*bell((h-1.15f)*4);
                    if(h<1)shade=36-26*b+grit*4+41*bell((h-.81f)*8);
                    if(h<.59f && (std::abs(a-.6*b)<.15f||std::abs(b+.6*a)<.15f))shade=8;
                }
            }
        }else if(r>.925f){
            float phase=(r-.925f)*144;
            shade=20+6*grit+(7+6*light)*std::sin(phase)+5*std::cos(phase);
            shade+=(15+16*light)*bell((r-1.038f)*215);
        }else if(r>.264f) {
            float fib=std::sin(u*2.9f+v*.44f)*std::sin(v*1.68f-u*.37f);
            shade=18+26*r+(9+9*r)*light+grit*8+3*fib;
            for(float q: {.401f,.48f,.553f,.625f,.697f,.763f,.824f,.877f}){
                if(std::abs(r-q)<.03f){
                    shade+=(11+9*light)*bell((r-q+.006f)*145);
                    shade-=(14+7*light)*bell((r-q-.004f)*115);
                }
            }
            shade-=12*bell((r-.926f)*34)+10*bell((r-.26f)*18);
            shade+=11*bell((r-.273f)*235);
            tint=.4f;
        }else{
            float grain=std::cos((u-v)*2.1)*std::cos((u+v)*1.6);
            shade=11+31*std::max(0.f,1.f-((dx+.07f)*(dx+.07f)+(dy+.105f)*(dy+.105f))/.083f)
                 +grit*5+grain*6+7*bell((r-.251f)*216);
            tint=.55f;
        }
        shade*=std::clamp(1.02f-.14f*dx*dx-.12f*dy*dy,.45f,1.f);
        auto byte=[](float c){return uint8_t(std::clamp(c,3.f,248.f));};
        *px++=byte(shade);*px++=byte(shade+1.6f*tint);*px++=byte(shade+2.6f*tint);*px++=255;
    }
    NSImage *img=[[NSImage alloc] initWithSize:NSMakeSize(width/2,height/2)];
    [img addRepresentation:rep];
    return img;
}
}
