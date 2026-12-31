#include "Curve.h"
#include <iostream>
#include <fstream>
#include <vector>
#include <stdexcept>
using namespace dc;
int main(int argc,char** argv){
    Engine e;
    for(double fs : {32000.,44100.,48000.,88200.,96000.,176400.,192000.}){
        e.prepare(fs);
        for(unsigned v=0;v<cabinetCount;++v){
            auto p=home;p[Voice]=v;
            e.reset();
            std::vector<float> y(int(fs*.13));
            y[0]=1;
            for(int n=0;n<y.size();){
                int len=std::min(int(y.size())-n,(n*5+13)%231+1);
                float* ptr=y.data()+n;
                e.process(&ptr,&ptr,1,len,p);
                n+=len;
            }
            double err=0,power=0,sum=0,peak=0;
            for(int i=0;i<(int)y.size();++i){
                if(!std::isfinite(y[i]))return 1;
                sum+=y[i];peak=std::max(peak,std::abs(double(y[i])));
                if(fs==48000){
                    double h=i<4096?design[v][i]*bankPad/8388608.:0.;
                    err+=(y[i]-h)*(y[i]-h);power+=h*h;
                }
            }
            // Only 48 kHz is a direct PCM comparison. analysis.py checks
            // spectral agreement across rates at the same physical frequencies.
            std::cout<<"rate "<<fs<<" voice "<<v<<" dc "<<sum<<" peak "<<peak;
            if(fs==48000)std::cout<<" null dB "<<10*std::log10(err/power);
            std::cout<<std::endl;
            if(std::abs(sum)>.001||peak<.001||peak>.35)return 1;
            if(fs==48000 && !(err/power<1.e-12))return 1;
        }
    }
    if(argc==2){
        Curve chart;
        std::ofstream out(argv[1],std::ios::binary);
        for(float v=0;v<cabinetCount;++v)for(float d:{1.f,3.f,5.1f,10.f,20.f})
            for(float r:{0.f,15.f,35.f,55.f,75.f,100.f}){
                auto trace=chart.plot({r,d,v,0,0});
                if(trace!=chart.plot({r,d,v,9,1}))return 2;
                out.write(reinterpret_cast<const char*>(trace.data()),sizeof(trace));
            }
        if(!out)return 3;
    }
}
