#pragma once
#include <Accelerate/Accelerate.h>
#include <arm_neon.h>
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>
#include <numbers>
#include <stdexcept>
#include "Parameters.h"
#include "Design.h"

namespace dc {
// Zero lookahead. Each 128-sample frequency-domain block computes the
// *following* 128 samples of the tail. All cabinets share the input history.
// Each cabinet computes a tail only on first use in a given partition. Even a
// mid-buffer cabinet switch has all its previous samples in the history.
class Convolution {
    static_assert(cabinetCount==std::size(design)&&cabinetCount<=32);
    static constexpr int P=128, N=2*P, LogN=8;
    struct alignas(64) Spectrum {
        float re[P]{},im[P]{};
        DSPSplitComplex split() noexcept { return {re,im}; }
        void addProduct(const Spectrum& a,const Spectrum& b) noexcept {
            // vDSP stores Nyquist in the imaginary slot of DC.
            const float dc=re[0]+a.re[0]*b.re[0], ny=im[0]+a.im[0]*b.im[0];
            for(int j=0;j<P;j+=4){
                auto ar=vld1q_f32(a.re+j), ai=vld1q_f32(a.im+j);
                auto br=vld1q_f32(b.re+j), bi=vld1q_f32(b.im+j);
                auto r=vfmsq_f32(vfmaq_f32(vld1q_f32(re+j),ar,br),ai,bi);
                auto i=vfmaq_f32(vfmaq_f32(vld1q_f32(im+j),ar,bi),ai,br);
                vst1q_f32(re+j,r);
                vst1q_f32(im+j,i);
            }
            re[0]=dc; im[0]=ny;
        }
    };
    struct Path {
        float head[P]{}; // Reverse order for the contiguous input window.
        std::vector<Spectrum> ir;
    } path[cabinetCount];
    struct Channel {
        std::vector<Spectrum> history;
        float input[2*N]{},tail[cabinetCount][P]{};
        unsigned valid=~0u;
        int write=0,index=0;
        void clear() noexcept {
            std::fill(history.begin(),history.end(),Spectrum{});
            std::fill_n(input,2*N,0.f);
            for(auto& row:tail) std::fill_n(row,P,0.f);
            write=index=0;
            valid=~0u; // First block has no prior history.
        }
    } chan[2];
    int partitions=0;
    FFTSetup fft=nullptr;
    Spectrum scratch{};

    // Band-limited kernel resampling is an initialization-only operation.
    // The sample interval ratio preserves the continuous filter gain.
    static std::vector<float> makeIR(int voice,double fs) {
        double ratio=48000./fs,band=std::min(1.,fs/48000.);
        int length=int(std::ceil(4096/ratio));
        std::vector<float> y(length);
        constexpr double pi=std::numbers::pi;
        for(int i=0;i<length;++i){
            double s=0;
            if(fs==48000.) s=design[voice][i];
            else {
                double x=i*ratio;
                for(int j=std::max(0,int(x)-40);j<std::min(4096,int(x)+41);++j){
                    double d=x-j, p=pi*d*band;
                    double w=.42+.5*std::cos(pi*d/41.)+.08*std::cos(2*pi*d/41.);
                    s+=design[voice][j]*band*w*(std::abs(p)<1.e-10?1.:std::sin(p)/p);
                }
            }
            y[i]=float(s*(bankPad/8388608.)*ratio);
        }
        return y;
    }
    void forward(const float* x,Spectrum& out) noexcept {
        for(int j=0;j<P;++j){out.re[j]=x[2*j];out.im[j]=x[2*j+1];}
        auto z=out.split(),t=scratch.split();
        vDSP_fft_zript(fft,&z,1,&t,LogN,FFT_FORWARD);
    }
    void advance(Channel& c) noexcept {
        forward(c.input+c.write,c.history[c.index]);
        if(++c.index==partitions) c.index=0;
        c.valid=0;
    }
    void makeTail(Channel& c,unsigned v) noexcept {
        Spectrum sum{};
        int k=c.index?c.index-1:partitions-1;
        for(int j=0;j<partitions;++j){
            sum.addProduct(c.history[k],path[v].ir[j]);
            if(--k<0) k=partitions-1;
        }
        auto z=sum.split(),t=scratch.split();
        vDSP_fft_zript(fft,&z,1,&t,LogN,FFT_INVERSE);
        for(int j=0;j<P/2;++j){
            c.tail[v][2*j]=sum.re[j+P/2];
            c.tail[v][2*j+1]=sum.im[j+P/2];
        }
        c.valid|=1u<<v;
    }
    static float dot(const float* x,const float* ir) noexcept {
        float32x4_t a{},b{},c{},d{};
        for(int i=0;i<P;i+=16){
            a=vfmaq_f32(a,vld1q_f32(x+i),vld1q_f32(ir+i));
            b=vfmaq_f32(b,vld1q_f32(x+i+4),vld1q_f32(ir+i+4));
            c=vfmaq_f32(c,vld1q_f32(x+i+8),vld1q_f32(ir+i+8));
            d=vfmaq_f32(d,vld1q_f32(x+i+12),vld1q_f32(ir+i+12));
        }
        return vaddvq_f32(vaddq_f32(vaddq_f32(a,b),vaddq_f32(c,d)));
    }
public:
    Convolution()=default;
    Convolution(const Convolution&)=delete;
    Convolution& operator=(const Convolution&)=delete;
    ~Convolution(){if(fft) vDSP_destroy_fftsetup(fft);}
    void prepare(double fs) {
        if(!supports(fs)) throw std::invalid_argument("sample rate");
        if(!fft) fft=vDSP_create_fftsetup(LogN,kFFTRadix2);
        if(!fft) throw std::bad_alloc();
        for(unsigned v=0;v<cabinetCount;++v){
            auto kernel=makeIR(v,fs);
            partitions=(int(kernel.size())-1)/P;
            kernel.resize((partitions+1)*P,0);
            std::reverse_copy(kernel.begin(),kernel.begin()+P,path[v].head);
            path[v].ir.resize(partitions);
            for(int j=0;j<partitions;++j){
                float block[N]{};
                for(int i=0;i<P;++i) block[i]=kernel[(j+1)*P+i]/(4*N);
                forward(block,path[v].ir[j]);
            }
        }
        for(auto& c:chan)c.history.resize(partitions);
        reset();
    }
    void reset() noexcept {for(auto& c:chan)c.clear();}
    float tick(int channel,float x,const std::array<float,cabinetCount>& weights) noexcept {
        auto& c=chan[channel];
        const int frame=c.write&(P-1);
        c.input[c.write]=c.input[c.write+N]=x;
        const float* past=c.input+c.write+N-P+1;
        float y=0.f;
        for(unsigned v=0;v<cabinetCount;++v){
            if(weights[v]==0.f)continue;
            if(!(c.valid&(1u<<v)))makeTail(c,v);
            y+=weights[v]*(dot(past,path[v].head)+c.tail[v][frame]);
        }
        c.write=(c.write+1)&(N-1);
        if(frame==P-1) advance(c);
        return y;
    }
};
}
