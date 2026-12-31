#pragma once
#include "Render.h"
#include <numbers>
#include <chrono>
#include <algorithm>
#include <array>

// Exact event offsets matter when hosts use large offline buffers. Compare
// one buffer carrying multiple automation points with ordinary split renders.
template<class Host,class Queue>
void transportTest(Host& h,Queue enqueue,const char* name){
    using namespace dc;
    h.prepare(48000,1);
    Signal input(4096);
    for(unsigned i=0;i<input.size();++i)
        input[i]=.22f*std::sin(.037*i)+.1f*std::cos(.29*i);
    struct Change {int offset;unsigned id;float value;};
    constexpr Change events[]={{17,Radius,92},{73,Distance,15},{73,Voice,1},
        {409,Trim,-6},{1022,Radius,0},{2025,Voice,0},{3184,Distance,1},{3314,Trim,1}};
    h.values(home);h.reset();
    Signal ref(input.size());
    int current=0;
    auto upto=[&](int limit){
        if(limit==current)return;
        const float* src=input.data()+current;float* dst=ref.data()+current;
        h.block(&src,&dst,limit-current);current=limit;
    };
    for(auto e:events){upto(e.offset);h.set(e.id,e.value);}
    upto(int(input.size()));
    h.values(home);h.reset();
    for(auto e:events)enqueue(e.offset,e.id,e.value);
    auto scheduled=pass(h,input,4096);
    if(ref!=scheduled)throw std::runtime_error("within-buffer automation offset");
    // A host can supply arbitrary samples with the silence flag set. Ring-out
    // must equal feeding zeros, including when input and output share memory.
    h.values(home);h.reset();
    Signal impulse(64);impulse.back()=1.f;
    pass(h,impulse,64);
    auto ring=pass(h,Signal(6144,0));
    if(std::none_of(ring.begin(),ring.end(),[](float v){return std::abs(v)>.001;}))
        throw std::runtime_error("empty impulse tail");
    h.reset();pass(h,impulse,64);
    h.silence=true;
    Signal aliased(ring.size(),.32f);
    for(int i=0;i<int(aliased.size());i+=64){
        float* io=aliased.data()+i;
        h.block(&io,&io,64);
    }
    h.silence=false;
    if(ring!=aliased)throw std::runtime_error("flagged silence damaged tail");
    std::cout<<name<<" sample offsets and flagged in-place silence tail passed"<<std::endl;
}

template<class Host>
void variableTests(Host& h,std::string dir,std::string name){
    using namespace dc;
    const auto path=dir+"/"+name+"-";
    auto must=[](bool pass,const char* why){if(!pass)throw std::runtime_error(why);};
    for(int fs : {32000,44100,48000,88200,96000,176400,192000}){
        h.prepare(fs,1);
        Signal input(int(.13*fs),0.f);
        input[0]=1.f;
        for(unsigned v=0;v<cabinetCount;++v){
            auto ctrl=home;ctrl[Voice]=v;
            h.values(ctrl);h.reset();
            auto ir=pass(h,input,37);
            saveSignal(path+"ir"+std::to_string(v)+"-"+std::to_string(fs)+".f32",ir);
            for(auto& x:ir)must(std::isfinite(x)&&std::abs(x)<.35f,"impulse peak/range");
            // Settled bypass must be sample-exact after wet audio.
            Signal probe(2048,.113f);
            h.set(Bypass,1.f);
            auto bp=pass(h,probe,31);
            must(std::equal(bp.end()-512,bp.end(),probe.end()-512),"wet to bypass");
            h.set(Bypass,0.f);
        }
        for(bool inplace:{false,true}){
            h.prepare(fs,2,inplace);
            auto p=home;p[Radius]=75;p[Distance]=12;
            h.values(p);h.reset();
            Signal a(2048),b(2048),da(2048),db(2048);
            a[0]=.6f;b[113]=-.3f;
            const float* in[2]={a.data(),b.data()};
            float* out[2]={inplace?a.data():da.data(),inplace?b.data():db.data()};
            h.block(in,out,2048);
            for(int i=0;i<2048;++i){
                float cmp=i<113?0:out[0][i-113]*-.5f;
                must(std::isfinite(out[1][i])&&std::abs(out[1][i]-cmp)<2.e-6f,"stereo isolation");
            }
        }
        std::cout<<name<<" "<<fs<<" mono stereo, in/out of place, bypass OK"<<std::endl;
    }
    h.prepare(48000,1);
    Signal delta(6144,0);delta[0]=1;
    Signal all;
    for(unsigned v=0;v<cabinetCount;++v){
        for(float d:{1.f,3.f,5.1f,10.f,20.f}){
            for(float r:{0.f,15.f,35.f,55.f,75.f,100.f}){
                Values ctrl{r,d,float(v),0,0};
                h.values(ctrl);h.reset();
                auto ir=pass(h,delta,0);all.insert(all.end(),ir.begin(),ir.end());
                for(int j=0;j<6144;++j)delta[j]*=-.25f;
                h.reset();auto quiet=pass(h,delta,127);
                for(int j=0;j<6144;++j)must(std::abs(quiet[j]+.25f*ir[j])<2.e-7f,"linearity");
                delta[0]=1;
            }
        }
    }
    saveSignal(path+"grid.f32",all);
    // At home, changing cabinet mid-partition must be equivalent to mixing
    // complete uninterrupted FIR renders. Interrupt several fades on purpose.
    Signal test(21000);
    for(unsigned i=0;i<test.size();++i)
        test[i]=.21f*std::sin(.035*i)+.1f*std::cos(.12*i)+.13f*std::sin(.0002*i*i);
    std::array<Signal,cabinetCount> tracks;
    for(unsigned v=0;v<cabinetCount;++v){
        auto ctrl=home;ctrl[Voice]=v;h.values(ctrl);h.reset();
        tracks[v]=pass(h,test,173);
    }
    h.values(home);h.reset();
    int from=0,steps=0;
    std::array<double,cabinetCount> gain{1},start{};
    double error=0;
    for(int p=0;p<int(test.size());){
        const int length=std::min(int(test.size())-p,steps%4==0?1459:157);
        const int dest=(steps*2)%cabinetCount;
        if(steps>0)h.set(Voice,float(dest));
        Signal segment(length);
        const float* src=test.data()+p;float* dst=segment.data();
        h.block(&src,&dst,length);
        start=gain;from=p;
        for(int j=0;j<length;++j){
            double t=std::min(1.,(p+j+1-from)/double(int(.022*48000.)));
            double ref=0;
            for(unsigned k=0;k<cabinetCount;++k){
                gain[k]=(1-t)*start[k]+(k==dest?t:0);
                ref+=gain[k]*tracks[k][p+j];
            }
            must(std::isfinite(segment[j]),"non-finite change");
            error=std::max(error,std::abs(ref-segment[j]));
        }
        ++steps;p+=length;
    }
    must(error<3.e-6,"cabinet history interrupted");
    std::cout<<name<<" interrupted cabinet changes vs independent renders, max error "<<error<<std::endl;
    // Abrupt automation of physical controls, then dense dragging. End exactly at home.
    Signal tone(192000),out(tone.size());
    for(int i=0;i<tone.size();++i)tone[i]=.4f*std::sin(2*std::numbers::pi*337.*i/48000.);
    h.values(home);h.reset();
    for(int i=0;i<tone.size();i+=32){
        if(i==24000||i==48000||i==72000) {
            h.set(Radius,i==48000?100:0);h.set(Distance,i==48000?20:1);
        }
        if(i>=96000&&i<156000){
            h.set(Radius,float(50.+50.*std::sin(.0007*i)));
            h.set(Distance,float(10.5+9.5*std::cos(.00053*i)));
        }
        if(i==156000)h.values(home);
        const float* in=tone.data()+i;float* dest=out.data()+i;
        h.block(&in,&dest,32);
    }
    saveSignal(path+"sweep.f32",out);
    h.reset();
    auto stay=pass(h,tone,32);
    saveSignal(path+"still.f32",stay);
    must(std::equal(out.end()-4096,out.end(),stay.end()-4096),"exact return to home");
    // Discrete voice, level, bypass changes, with silence at end to flush both IRs.
    h.reset();
    for(int i=0;i<tone.size();i+=64){
        if(i==24000)h.set(Voice,1.f);
        if(i==48000)h.set(Trim,-9.f);
        if(i==72000)h.set(Bypass,1.f);
        if(i==96000)h.set(Bypass,0.f);
        if(i==120000)h.values(home);
        if(i>=144000)std::fill_n(tone.data()+i,64,0.f);
        const float* in=tone.data()+i;float* dest=out.data()+i;
        h.block(&in,&dest,64);
    }
    saveSignal(path+"toggles.f32",out);
    std::cout<<name<<" "<<30*cabinetCount<<" positions linear, automation exercised, exact home return OK"<<std::endl;
}
