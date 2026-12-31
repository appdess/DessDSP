// Validate an existing IR player's integration path independently of
// the Mac plug-in wrapper, FFT, and editor. C++17 standard library only.
#include "Microphone.h"
#include <fstream>
#include <vector>
#include <cstdio>
int main(int argc, char **argv){
    if(argc!=4)return 2;
    std::ifstream input(argv[1],std::ios::binary);
    std::ifstream reference(argv[2],std::ios::binary);
    std::ifstream automated(argv[3],std::ios::binary);
    std::vector<float> x(4096*dc::cabinetCount),y(6144);
    if(!input.read((char*)x.data(),x.size()*sizeof(float)))return 3;
    dc::Microphone mic;
    mic.prepare(48000);
    double maxErr=0,neutralErr=0;
    for(unsigned v=0;v<dc::cabinetCount;++v){
        mic.prepare(48000,dc::profileForFile(dc::names[v]));
        for(float d:{1.f,3.f,5.1f,10.f,20.f}){
            for(float r:{0.f,15.f,35.f,55.f,75.f,100.f}){
                if(!reference.read((char*)y.data(),y.size()*sizeof(float)))return 4;
                mic.reset();
                mic.aim({r,d,float(v),0,0});
                for(unsigned j=0;j<y.size();++j){
                    float dry=j<4096?x[v*4096+j]:0;
                    mic.advance();
                    float wet=mic.tick(0,dry);
                    maxErr=std::max(maxErr,double(std::abs(wet-y[j])));
                    if(r==35&&d==5.1f)neutralErr=std::max(neutralErr,double(std::abs(wet-dry)));
                }
            }
        }
    }
    printf("Portable C++17, neutral error %g, %u-position vs AU maximum absolute error %g\n",neutralErr,30*dc::cabinetCount,maxErr);
    if(maxErr>1.e-6||neutralErr!=0.)return 5;
    // Feed the AU's fixed cab output through just the mic module, then
    // compare it with the moving plug-in running the same automation.
    std::vector<float> pair(2*192000);
    if(!automated.read((char*)pair.data(),pair.size()*sizeof(float)))return 6;
    mic.prepare(48000);auto p=dc::home;
    double movingErr=0;
    for(int i=0;i<192000;i+=32){
        if(i==24000||i==48000||i==72000){p[dc::Radius]=i==48000?100:0;p[dc::Distance]=i==48000?20:1;}
        if(i>=96000&&i<156000){
            p[dc::Radius]=float(50.+50.*std::sin(.0007*i));
            p[dc::Distance]=float(10.5+9.5*std::cos(.00053*i));
        }
        if(i==156000)p=dc::home;
        mic.aim(p);
        for(int j=i;j<i+32;++j){
            mic.advance();float a=mic.tick(0,pair[j]);
            movingErr=std::max(movingErr,double(std::abs(a-pair[j+192000])));
        }
    }
    printf("Moving maximum absolute error %g\n",movingErr);
    return movingErr>1.e-6;
}
