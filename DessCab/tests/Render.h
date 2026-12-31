#pragma once
#include "Parameters.h"
#include <fstream>
#include <string>
#include <vector>
#include <stdexcept>
#include <iostream>
using Signal=std::vector<float>;
inline Signal loadSignal(std::string path){
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    if(!f||f.tellg()<=0)throw std::runtime_error("input "+path);
    Signal x(size_t(f.tellg())/4);
    f.seekg(0);f.read((char*)x.data(),x.size()*4);
    if(!f)throw std::runtime_error("short file");
    return x;
}
inline void saveSignal(std::string path,const Signal& x){
    for(auto v:x)if(!std::isfinite(v))throw std::runtime_error("nonfinite samples");
    std::ofstream f(path,std::ios::binary);
    f.write((const char*)x.data(),x.size()*4);
    if(!f)throw std::runtime_error("write "+path);
}
template<class Host>
Signal pass(Host& h,const Signal& x,int block=64){
    Signal y(x.size());
    for(int i=0;i<int(x.size());){
        int n=std::min(block>0?block:(i*17+7)%593+1,int(x.size())-i);
        const float* in=x.data()+i;
        float* out=y.data()+i;
        h.block(&in,&out,n);
        i+=n;
    }
    return y;
}
template<class Host>
void fixedTest(Host& h,std::string dir,std::string name){
    auto x=loadSignal(dir+"/head.f32");
    h.prepare(48000,1);
    for(unsigned v=0;v<dc::cabinetCount;++v){
        auto p=dc::home;
        p[dc::Voice]=v;
        h.values(p);
        h.reset();
        auto y=pass(h,x,64);
        saveSignal(dir+"/"+name+"-"+std::to_string(v)+".f32",y);
        h.reset();
        auto other=pass(h,x,0);
        if(y!=other)throw std::runtime_error("block size changes sound");
        std::cout<<name<<" voice "<<v<<" block-invariant render "<<x.size()<<std::endl;
    }
    auto p=dc::home;p[dc::Bypass]=1;
    h.values(p);h.reset();
    if(pass(h,x)!=x) throw std::runtime_error("bypass not exact");
    h.values(dc::home);
    std::cout<<name<<" bypass passed"<<std::endl;

    // Same head, signal history and crop as the listening decision. Render
    // each pose through the actual bundle before any comparison gain.
    if(x.size()<419520)throw std::runtime_error("short listening fixture");
    Signal intro(x.begin(),x.begin()+419520),takes;
    for(auto pose:{dc::home,dc::Values{0,5.1f,0,0,0},
                    dc::Values{100,5.1f,0,0,0},dc::Values{35,20,0,0,0}}){
        h.values(pose);h.reset();
        auto track=pass(h,intro,128);
        takes.insert(takes.end(),track.begin()+160320,track.end());
    }
    saveSignal(dir+"/"+name+"-poses.f32",takes);
    h.values(dc::home);
}
