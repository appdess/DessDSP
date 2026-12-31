#pragma once
#include "AUHost.h"
#include <atomic>
#include <numbers>
#include <cmath>

// Private listening host. Open an output queue only after an explicit Play.
// Loading, editing, export and offline checks never initialize a device.
struct Transport {
    AUHost unit;
    static constexpr int blockSize=256;
    static constexpr int samples=259200;
    static constexpr int start[3]={0,48000,125760};
    static constexpr int end[3]={samples,124800,256320};
    std::vector<float> riff;
    std::array<float,480> fade{};
    std::atomic<int> selected{0};
    std::atomic<int> shownFrame{0};
    std::atomic<OSStatus> error{0};
    std::atomic<bool> running{false},clipping{false};
    int loop=0,cursor=0;
    AudioQueueRef queue=nullptr;
    explicit Transport(AudioComponent c,NSData* file):unit(c),riff(samples) {
        expect(file.length==samples*sizeof(float),"Missing or truncated private loop");
        std::memcpy(riff.data(),file.bytes,file.length);
        for(float x:riff)expect(std::isfinite(x)&&std::abs(x)<1.1,"Invalid loop");
        for(unsigned j=0;j<fade.size();++j)fade[j]=float(.5-.5*std::cos(std::numbers::pi*j/(fade.size()-1)));
        unit.prepare(48000,1);
    }
    ~Transport(){stop();}
    void rewind(){
        unit.reset();
        loop=selected.load();
        cursor=0;shownFrame=0;error=0;clipping=false;
    }
    void render(float* stereo,int frames) noexcept {
        float in[blockSize],out[blockSize];
        if(frames>blockSize||frames<1){error=paramErr;return;}
        for(int i=0;i<frames;++i){
            const int len=end[loop]-start[loop];
            const int j=std::min(cursor,len-1-cursor);
            in[i]=riff[start[loop]+cursor]*(j<480?fade[j]:1.f);
            if(++cursor==len){cursor=0;loop=selected.load(std::memory_order_relaxed);}
        }
        const float* src=in;float* dst=out;
        auto code=unit.render(&src,&dst,frames);
        if(code){error=code;std::fill_n(stereo,2*frames,0.f);return;}
        for(int i=0;i<frames;++i){
            const float v=out[i];
            if(std::abs(v)>1.f)clipping.store(true,std::memory_order_relaxed);
            stereo[i*2+1]=stereo[i*2]=v;
        }
        shownFrame.store(cursor,std::memory_order_relaxed);
    }
    static void fill(void* context,AudioQueueRef q,AudioQueueBufferRef buffer) noexcept {
        auto& self=*static_cast<Transport*>(context);
        if(!self.running.load(std::memory_order_acquire))return;
        self.render(static_cast<float*>(buffer->mAudioData),blockSize);
        buffer->mAudioDataByteSize=blockSize*2*sizeof(float);
        if(auto status=AudioQueueEnqueueBuffer(q,buffer,0,nullptr))self.error=status;
    }
    OSStatus play(){
        if(queue)stop();
        rewind();
        const AudioStreamBasicDescription fmt{48000,kAudioFormatLinearPCM,
            kAudioFormatFlagsNativeFloatPacked,8,1,8,2,32,0};
        OSStatus e=AudioQueueNewOutput(&fmt,fill,this,nullptr,nullptr,0,&queue);
        if(e){stop();return e;}
        running.store(true,std::memory_order_release);
        for(int i=0;i<3&&!e;++i){
            AudioQueueBufferRef b=nullptr;
            e=AudioQueueAllocateBuffer(queue,2*blockSize*sizeof(float),&b);
            if(!e){fill(this,queue,b);e=error.load();}
        }
        if(!e)e=AudioQueueStart(queue,nullptr);
        if(e)stop();
        return e;
    }
    void stop(){
        running.store(false,std::memory_order_release);
        if(queue){
            AudioQueueStop(queue,true);
            AudioQueueDispose(queue,true);
            queue=nullptr;
        }
    }
};
