#pragma once
#import <Foundation/Foundation.h>
#include "Render.h"

// Each version runs in its own process. Save the actual old plug-in's state
// and response. The new plug-in must accept them without replaying parameters.
template<class Create, class Save, class Restore>
int checkUpgrade(const char* root,const char* mode,const std::string& kind,
                 Create make, Save save, Restore restore){
    bool record=std::string(mode)=="--write-old";
    if(!record&&std::string(mode)!="--read-old")return 2;
    Signal input(12000);
    input[0]=1;
    for(unsigned n=2500;n<5500;n++)
        input[n]=float(.021*sin(.056*n)+.013*sin(.327*n)+.008*cos(.531*n));
    int number=0;
    double peakError=0;
    for(float voice:{0.f,1.f})
        for(auto p:{dc::Values{35,5.1f,voice,0,0},dc::Values{10,1,voice,-4.5f,0},
                    dc::Values{92,17,voice,1.5f,0},dc::Values{60,9,voice,-2.25f,1}}){
            auto path=std::string(root)+"/"+kind+std::to_string(++number);
            NSString* preset=[NSString stringWithUTF8String:(path+".preset").c_str()];
            auto host=make();
            if(record){
                host.prepare(48000,1); host.values(p);
                NSData* data=save(host);
                if(!data.length||![data writeToFile:preset options:NSDataWritingWithoutOverwriting error:nil])
                    throw std::runtime_error("write old preset");
            }else{
                NSMutableData* data=[NSMutableData dataWithContentsOfFile:preset];
                if(!data.length)throw std::runtime_error("missing old preset");
                restore(host,data);
                host.prepare(48000,1);
            }
            for(unsigned i=0;i<dc::Count;i++)
                if(!(std::abs(host.get(i)-p[i])<.0001f))throw std::runtime_error("legacy control value");
            host.reset();
            auto output=pass(host,input,0);
            if((output==input)!=(p[dc::Bypass]>.5f))throw std::runtime_error("legacy bypass");
            if(record)saveSignal(path+".f32",output);
            else{
                auto ref=loadSignal(path+".f32");
                if(ref.size()!=output.size())throw std::runtime_error("old response size");
                for(size_t n=0;n<ref.size();n++){
                    if(!std::isfinite(output[n]))throw std::runtime_error("invalid legacy audio");
                    peakError=std::max(peakError,std::abs(double(output[n])-ref[n]));
                }
            }
        }
    std::cout<<kind<<(record?" wrote ":" restored ")<<number<<" legacy states";
    if(!record)std::cout<<", peak absolute difference "<<peakError;
    std::cout<<std::endl;
    if(peakError>1e-6)throw std::runtime_error("legacy sound changed");
    return 0;
}
