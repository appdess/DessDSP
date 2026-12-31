#pragma once

// Exercise the real Cocoa button and audio callback on the same Audio Unit.
// A private mono Float32/48 kHz performance may replace the default test input.
#include <fstream>

struct MatchAudio {
  std::vector<float> take;
  float constant = 0.f;
  std::size_t cursor = 0;
  static OSStatus supply(void* ref,AudioUnitRenderActionFlags*,const AudioTimeStamp*,UInt32,
                         UInt32 n,AudioBufferList* audio) {
    auto& x=*static_cast<MatchAudio*>(ref);
    if (!audio || audio->mNumberBuffers!=1 || !audio->mBuffers[0].mData) return kAudio_ParamError;
    auto* out=static_cast<float*>(audio->mBuffers[0].mData);
    for (UInt32 i=0;i<n;++i)
      out[i]=x.cursor<x.take.size() ? x.take[x.cursor++] : x.constant;
    audio->mBuffers[0].mDataByteSize=n*sizeof(float);
    return noErr;
  }
  void install(AudioUnit unit) {
    AURenderCallbackStruct cb{supply,this};
    RequireStatus(AudioUnitSetProperty(unit,kAudioUnitProperty_SetRenderCallback,kAudioUnitScope_Input,0,
                                      &cb,sizeof(cb)),"match input callback");
  }
};

template <typename Read>
void testInputMatch(AudioUnit unit, MatchAudio& in, NSWindow* w, Read read) {
  std::uint64_t clock=0;
  auto feed=[&](unsigned count) {
    const unsigned half=count / 2;
    double tailEnergy=0.;
    while (count) {
      const auto n=std::min<UInt32>(count,kBlockSize);
      std::array<float,kBlockSize> data{};
      AudioBufferList out{};
      out.mNumberBuffers=1;
      out.mBuffers[0]={1,UInt32(n*sizeof(float)),data.data()};
      AudioTimeStamp stamp{};
      stamp.mFlags=kAudioTimeStampSampleTimeValid;
      stamp.mSampleTime=double(clock);
      AudioUnitRenderActionFlags flags=0;
      RequireStatus(AudioUnitRender(unit,&flags,&stamp,0,n,&out),"match render");
      if (count<=half)
        for (UInt32 j=0; j<n; ++j) tailEnergy+=double(data[j])*data[j];
      count-=n;
      clock+=n;
    }
    settle(.16);
    return std::sqrt(tailEnergy);
  };
  auto click = [&](double x,double y) { pointClick(w,x,y,.14); };
  auto open = [&]() { click(1229,30); };
  auto apply = [&]() { click(845,461); };
  auto close = [&]() { click(895,282); };
  auto reset = [&]() { click(423,461); };
  auto undo = [&]() { click(714,461); };
  auto expect = [&](int id,double n) {
    if (std::abs(read(id) - n) > .001)
      throw std::runtime_error("Input setup " + std::to_string(id) + " got " + std::to_string(read(id))
                               + " expected " + std::to_string(n));
  };
  auto state = [&](double rating, double input = 0.) {
    expect(0,input); expect(15,0); expect(16,16);
    expect(142,0); expect(143,0); expect(144,0); expect(145,rating);
  };
  feed(kBlockSize);
  state(16);
  shot(w,@"interface-header",.3);
  open();
  shot(w,@"interface-open");
  auto typeLevel = [&](int x, NSString* value) {
    click(x,391);
    [w makeFirstResponder:w.contentView];
    auto key = [&](NSString* text, unsigned short code) {
      for (auto type : {NSEventTypeKeyDown,NSEventTypeKeyUp}) {
        auto* e=[NSEvent keyEventWithType:type location:NSMakePoint(x,409) modifierFlags:0
                                timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:w.windowNumber
                                  context:nil characters:text charactersIgnoringModifiers:text isARepeat:NO keyCode:code];
        [w sendEvent:e];
      }
    };
    constexpr unsigned short codes[] = {29,18,19,20,21,23,22,26,28,25,24,27,43,47};
    for (NSUInteger j=0; j<value.length; ++j) {
      auto* text=[value substringWithRange:NSMakeRange(j,1)];
      const auto pos=[@"0123456789+-,." rangeOfString:text].location;
      if (pos >= std::size(codes)) throw std::runtime_error("Unknown test key");
      key(text,codes[pos]);
    }
    key(@"\r",36);
    settle(.12);
  };
  typeLevel(775,@"+14,5");
  state(16);
  apply();state(14.5);
  shot(w,@"interface-apply");
  typeLevel(775,@"-");
  apply();state(14.5);
  typeLevel(775,@"37.0");
  apply();state(14.5);
  shot(w,@"interface-outside");
  undo();state(16);
  click(665,391);
  state(16);
  close();
  open();
  click(665,391); click(665,391);
  shot(w,@"interface-lower");
  apply();state(14);
  close();
  click(796,741);expect(101,3);state(14);
  feed(kBlockSize*8);
  click(600,28);
  shot(w,@"interface-fire");
  click(689,741);expect(101,2);state(14);
  feed(kBlockSize*8);
  click(600,28);
  shot(w,@"interface-vanta");
  open();undo();state(16);
  click(892,391);click(892,391);
  apply();state(18);
  shot(w,@"interface-gain");
  reset();state(16);
  undo();state(18);
  reset();state(16);
  close();
  std::cerr << "Shared interface draft, comma entry, Cancel, invalid range, amp switch, Reset and Undo passed.\n";

  // Measure the change in bypass, including a manual host trim. Neither
  // switching heads nor resetting the interface may change that knob.
  auto set = [&](int id, float value) {
    RequireStatus(AudioUnitSetParameter(unit,id,kAudioUnitScope_Global,0,value,0),"dry input path");
  };
  for (auto id : {AudioUnitParameterID(9), kAmpEnabled, kIRToggleParameter}) set(id,0);
  in.take.resize(unsigned(kSampleRate));
  for (unsigned i=0; i<in.take.size(); ++i)
    in.take[i] = float(.125 * std::sin(i*3.141592653589793/64.));
  auto measureDrive = [&]() { in.cursor=0; return feed(unsigned(kSampleRate)); };
  set(0,2);
  const double unity=measureDrive();
  set(101,3);
  auto ratio = [&]() { return 20.*std::log10(measureDrive()/unity); };
  if (std::abs(ratio()) > .001) throw std::runtime_error("Fire drive on bypass");
  open();
  typeLevel(775,@"12");
  apply();state(12,2);
  const double lower=ratio();
  typeLevel(775,@"18");
  apply();state(18,2);
  const double upper=ratio();
  reset();state(16,2);
  const double restored=ratio();
  if (!(unity>0 && std::abs(lower+4.) < .001 && std::abs(upper-2.) < .001 && std::abs(restored) < .001))
    throw std::runtime_error("Headroom sound mismatch");
  std::cerr << "Measured headroom changes " << lower << " dB, " << upper << " dB. Reset " << restored << " dB.\n";
  close();
  std::cerr << "Interface gain passed. One manual Input across all amps, no Fire boost on dry bypass.\n";
}
