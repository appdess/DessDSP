// Small portable, independent of the plug-in, renderer for checking the
// physical controls, the filename dispatch used in Vanta and WAV headroom.
#include "Microphone.h"
#include "Design.h"
#include <iostream>
#include <fstream>
#include <string>
#include <iomanip>
#include <stdexcept>
int main(int argc,char** argv){
    using namespace dc;
    if(argc!=2)return 2;
    std::ofstream out(argv[1],std::ios::binary);
    static_assert(sizeof(design)/sizeof(design[0])==cabinetCount);
    if(profileForFile("random.wav")!=0||profileForFile("custom Grove 412.wav")!=0)return 9;
    for(unsigned v=0;v<cabinetCount;++v){
        Microphone mic;
        auto id=profileForFile("IRs/"+std::string(names[v])+".wav");
        if(id!=v)return 3;
        mic.prepare(48000,id);
        double peak=0,tail=0;
        for(float d:{1.f,2.f,3.8f,5.1f,7.f,10.f,14.f,17.f,20.f}){
            for(float r:{0.f,10.f,20.f,27.f,35.f,44.f,55.f,70.f,82.f,91.f,100.f}){
                mic.reset();auto pose=home;
                pose[Radius]=r;pose[Distance]=d;
                mic.aim(pose);
                for(int j=0;j<4608;++j){
                    float dry=j<4096?float(design[v][j]/8388608.):0.f;
                    mic.advance();
                    float y=mic.tick(0,dry);
                    if(!std::isfinite(y)||mic.tick(1,0)!=0)return 4;
                    if(r==35&&d==5.1f&&dry!=y)return 5;
                    if(j>=4096)tail=std::max(tail,std::abs(double(y)));
                    peak=std::max(peak,std::abs(double(y)));
                    out.write(reinterpret_cast<const char*>(&y),4);
                }
            }
        }
        std::cout<<names[v]<<" peak "<<peak<<" tail "<<tail<<" exact home and channel isolation OK\n";
        if(peak>.98||tail>1.e-5)return 10;
        // Check the Vanta-style prepare(profile) and the multi-cab plug-in's
        // aim(pose, profile) agree through automation, silence and reset.
        for(int sr:{32000,44100,48000,88200,96000,176400,192000}){
            Microphone native;
            native.prepare(sr);mic.prepare(sr,id);
            auto pose=home;
            for(int j=0;j<sr;++j){
                if(j%64==0){
                    pose[Radius]=j>sr*.75?35.f:float(50.+50.*std::sin(j*26./sr));
                    pose[Distance]=j>sr*.75?5.1f:float(10.5+9.5*std::cos(j*36./sr));
                    if(j==0){pose[Radius]=0;pose[Distance]=20;}
                    if(j==512){pose[Radius]=100;pose[Distance]=1;}
                    mic.aim(pose);native.aim(pose,id);
                }
                float x=j>=sr*.95?0.f:float(.12*std::sin(j*12400./sr)+.12*std::cos(j*4092./sr));
                mic.advance();native.advance();
                float y=mic.tick(0,x);
                if(y!=native.tick(0,x)||!std::isfinite(y)||std::abs(y)>1.5)return 11;
                if(j>sr*.81&&x!=y)return 12;
            }
        }
    }
    out.close();
    if(!out)return 6;
    return 0;
}
