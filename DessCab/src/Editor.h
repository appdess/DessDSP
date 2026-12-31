#pragma once
#import <Cocoa/Cocoa.h>
#include "Parameters.h"
#include <memory>

namespace dc {
constexpr int viewWidth=862,viewHeight=516;
struct Bridge {
    virtual ~Bridge()=default;
    virtual float read(unsigned param)=0;
    virtual void begin(unsigned param)=0;
    virtual void set(unsigned param,float value)=0;
    virtual void end(unsigned param)=0;
};
NSView* makeView(std::unique_ptr<Bridge> bridge);
}
