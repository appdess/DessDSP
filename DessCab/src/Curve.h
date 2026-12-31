#pragma once
#include "Engine.h"

namespace dc {
// The plot is a second, independent 48 kHz impulse render, never a read
// from the audio thread. It excludes output trim and bypass.
class Curve {
    static constexpr int bins=8192;
    std::array<float,bins> impulse{},response{};
    std::array<float,bins/2> re{},im{};
    Engine preview;
    FFTSetup fft=nullptr;
public:
    static constexpr int count=400;
    using Trace=std::array<float,count>;
    Curve(){
        preview.prepare(48000);
        impulse[0]=1;
        fft=vDSP_create_fftsetup(13,kFFTRadix2);
        if(!fft)throw std::bad_alloc();
    }
    Curve(const Curve&)=delete;
    ~Curve(){if(fft)vDSP_destroy_fftsetup(fft);}
    static double freq(double t){return 40.*std::pow(300.,t);}
    static double x(double f){return std::log(f/40.)/std::log(300.);}
    Trace plot(Values p){
        p[Trim]=p[Bypass]=0;
        preview.reset();
        const float* src=impulse.data();
        float* dst=response.data();
        preview.process(&src,&dst,1,bins,p);
        for(int i=0;i<bins/2;++i){re[i]=response[2*i];im[i]=response[2*i+1];}
        DSPSplitComplex z{re.data(),im.data()};
        vDSP_fft_zrip(fft,&z,1,13,FFT_FORWARD);
        Trace out{};
        auto mag=[&](int i){return .5*std::hypot(re[i],im[i]);};
        for(int j=0;j<count;++j){
            double f=freq(j/double(count-1))*bins/48000.;
            int k=int(f);
            double a=mag(k);
            out[j]=float(20.*std::log10(std::max(1.e-6,a+(f-k)*(mag(k+1)-a))));
        }
        return out;
    }
};
}
