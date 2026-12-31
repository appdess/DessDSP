#pragma once
#include "AUHost.h"
#include "Design.h"

namespace dc {
inline NSData* exportWav(AudioComponent comp,Values p){
    // Use a fresh AU. Keep pan, monitor level and bypass out of the IR.
    p[Trim]=p[Bypass]=0;
    AUHost unit(comp);
    unit.prepare(48000,1);
    unit.values(p);unit.reset();
    constexpr uint32_t length=4096,bytes=3*length;
    float input[length]{1},output[length]{};
    const float* in=input;
    float* out=output;
    unit.block(&in,&out,length);
    NSMutableData* data=[[NSMutableData alloc] initWithCapacity:44+bytes];
    auto put=[&](uint32_t x,unsigned n=4){[data appendBytes:&x length:n];};
    [data appendBytes:"RIFF" length:4];put(bytes+36);
    [data appendBytes:"WAVEfmt " length:8];put(16);put(1,2);put(1,2);
    put(48000);put(144000);put(3,2);put(24,2);
    [data appendBytes:"data" length:4];put(bytes);
    for(unsigned i=0;i<length;++i){
        double v=output[i]/bankPad;
        expect(std::isfinite(v)&&std::abs(v)<1,"Export would clip");
        int32_t n=std::lround(v*8388608.);
        // At home avoid a second 24-bit rounding after the plug-in's
        // float path. Use the same synthesized taps as the AU build.
        if(p[Radius]==home[Radius]&&p[Distance]==home[Distance])
            n=design[unsigned(params[Voice].checked(p[Voice]))][i];
        expect(n>=-8388608&&n<8388608,"24-bit export out of range");
        put(uint32_t(n),3);
    }
    return data;
}
}
