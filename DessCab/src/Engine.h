#pragma once
#include "Convolution.h"
#include "Microphone.h"

namespace dc {
class Engine {
    struct Ramp {
        float current=0.f,target=0.f,delta=0.f;
        int left=0;
        void set(float value,int frames) noexcept {
            if(!frames){current=target=value;left=0;return;}
            if(value==target) return;
            target=value;
            left=frames;
            delta=(target-current)/float(frames);
        }
        float next() noexcept {
            if(left>0) current=(--left>0)?current+delta:target;
            return current;
        }
    };
    Convolution cab;
    Microphone mic;
    struct Selection {
        std::array<float,cabinetCount> weight{},start{};
        unsigned chosen=0;
        int left=0;
        void set(unsigned v,int frames) noexcept {
            if(!frames){weight.fill(0);weight[v]=1.f;left=0;chosen=v;return;}
            if(chosen==v)return;
            // A second click halfway through a transition starts from the
            // current blend. Old tails do not disappear between clicks.
            chosen=v;start=weight;left=frames;
        }
        void advance(int frames) noexcept {
            if(!left)return;
            const float previous=float(--left)/float(frames);
            for(unsigned v=0;v<cabinetCount;++v)weight[v]=previous*start[v];
            weight[chosen]+=1.f-previous;
        }
    } mix;
    Ramp level,bypass;
    int voiceSamples=0,gainSamples=0,bypassSamples=0;
    bool fresh=true;
    float prevTrim=0.f;
public:
    void prepare(double fs) {
        cab.prepare(fs);
        mic.prepare(fs);
        voiceSamples=int(.022*fs); gainSamples=int(.012*fs); bypassSamples=int(.005*fs);
        reset();
    }
    void reset() noexcept { cab.reset(); mic.reset(); fresh=true; }
    void process(const float* const* src,float* const* dst,int channels,int frames,
                 const Values& controls,bool silent=false) noexcept {
        if(frames<=0)return;
        const auto choice=unsigned(params[Voice].checked(controls[Voice]));
        mic.aim(controls,choice);
        mix.set(choice,fresh?0:voiceSamples);
        bypass.set(params[Bypass].checked(controls[Bypass]),fresh?0:bypassSamples);
        if(fresh || prevTrim!=controls[Trim]){
            prevTrim=params[Trim].checked(controls[Trim]);
            level.set(std::pow(10.f,.05f*prevTrim),fresh?0:gainSamples);
        }
        fresh=false;
        for(int i=0;i<frames;++i){
            mic.advance();
            mix.advance(voiceSamples);
            float g=level.next(),dry=bypass.next();
            for(int c=0;c<channels;++c){
                float x=(silent||!src[c])?0.f:src[c][i];
                if(!std::isfinite(x)) x=0.f;
                const float y=mic.tick(c,cab.tick(c,x,mix.weight));
                dst[c][i]=dry==1.f?x:g*y*(1.f-dry)+dry*x;
            }
        }
    }
};
}
