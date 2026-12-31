#import <Cocoa/Cocoa.h>
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/gui/iplugview.h"
#include <iostream>
#include <stdexcept>
#include <cmath>
#include <vector>
#include "visual.h"
#include "pedals.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
using namespace Steinberg;
using namespace Steinberg::Vst;
static void check(tresult code, const char *stage) {
  if (code != kResultOk)
    throw std::runtime_error(std::string(stage) + " result " + std::to_string(code));
}
struct Handler : IComponentHandler {
  IEditController *ctrl;
  tresult PLUGIN_API queryInterface(const TUID id, void **ret) override {
    if (FUnknownPrivate::iidEqual(id, IComponentHandler_iid) || FUnknownPrivate::iidEqual(id, FUnknown_iid)) {
      *ret = this;
      addRef();
      return kResultOk;
    }
    *ret = nullptr;
    return kNoInterface;
  }
  uint32 PLUGIN_API addRef() override { return 2; }
  uint32 PLUGIN_API release() override { return 1; }
  tresult PLUGIN_API beginEdit(ParamID id) override { return kResultOk; }
  tresult PLUGIN_API performEdit(ParamID id, ParamValue v) override {
    if (id >= 97 && id <= 100)
      std::cerr << "Host edit " << id << " normalized=" << v << std::endl;
    return ctrl->setParamNormalized(id, v);
  }
  tresult PLUGIN_API endEdit(ParamID id) override { return kResultOk; }
  tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
};
static void pump(double seconds) {
  auto end = CFAbsoluteTimeGetCurrent() + seconds;
  while (CFAbsoluteTimeGetCurrent() < end)
    CFRunLoopRunInMode(kCFRunLoopDefaultMode, .02, true);
}
int main(int argc, char **argv) {
  if (argc < 2 || !getenv("DESSAMP_TEST_REPORT") || !getenv("DESSAMP_TEST_TEMP"))
    return 2;

  @autoreleasepool {
    try {
      if (argc != 2)
        return 1;
      [NSApplication sharedApplication];
      [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
      NSURL *url = [NSURL fileURLWithPath:@(argv[1])];
      CFBundleRef bundle = CFBundleCreate(nullptr, (__bridge CFURLRef)url);
      if (!bundle || !CFBundleLoadExecutable(bundle))
        return 2;
      auto entry = (bool (*)(CFBundleRef))CFBundleGetFunctionPointerForName(bundle, CFSTR("bundleEntry"));
      auto get =
          (IPluginFactory * (*)()) CFBundleGetFunctionPointerForName(bundle, CFSTR("GetPluginFactory"));
      if (!entry || !entry(bundle) || !get)
        return 3;
      auto factory = get();
      IComponent *component = nullptr;
      for (int i = 0; i < factory->countClasses(); i++) {
        PClassInfo info{};
        factory->getClassInfo(i, &info);
        if (factory->createInstance(info.cid, IComponent_iid, (void **)&component) == kResultOk)
          break;
      }
      if (!component)
        throw std::runtime_error("missing component");
      check(component->initialize(factory), "init");
      IEditController *ctrl = nullptr;
      check(component->queryInterface(IEditController_iid, (void **)&ctrl), "edit");
      Handler h;
      h.ctrl = ctrl;
      check(ctrl->setComponentHandler(&h), "component handler");
      IMidiMapping *mapping = nullptr;
      check(component->queryInterface(IMidiMapping_iid, (void **)&mapping), "midi");
      ParamID bendId;
      check(mapping->getMidiControllerAssignment(0, 0, 82, bendId), "map CC82");
      std::cerr << "VST3 CC82 mapping " << bendId << std::endl;
      for (int channel=0; channel<16; ++channel)
      {
        ParamID id;
        check(mapping->getMidiControllerAssignment(0,channel,82,id),"MIDI channel");
        if (id!=bendId+130*channel) throw std::runtime_error("MIDI channel order");
      }
      mapping->release();
      IPlugView *view = ctrl->createView("editor");
      if (!view)
        throw std::runtime_error("no view");
      ViewRect r;
      check(view->getSize(&r), "get size");
      std::cerr << "size " << r.getWidth() << "x" << r.getHeight() << std::endl;
      if (r.getWidth() != 1280 || r.getHeight() != 800)
        return 9;
      NSWindow *w = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 1280, 800)
                                                styleMask:NSWindowStyleMaskBorderless
                                                  backing:NSBackingStoreBuffered
                                                    defer:NO];
      check(view->attached((__bridge void *)w.contentView, kPlatformTypeNSView), "attach");
      placeQAWindow(w);
      pump(.55);
      auto expect = [&](int id, double expected) {
        auto v = ctrl->normalizedParamToPlain(id, ctrl->getParamNormalized(id));
        std::cerr << "parameter " << id << " = " << v << " expect " << expected << std::endl;
        if (std::abs(v - expected) > .01)
          throw std::runtime_error("mismatch");
      };
      auto click = [&](CGFloat x, CGFloat y) {
        for (auto type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp})
          [w sendEvent:[NSEvent mouseEventWithType:type
                                          location:NSMakePoint(x, 800 - y)
                                     modifierFlags:0
                                         timestamp:NSProcessInfo.processInfo.systemUptime
                                      windowNumber:w.windowNumber
                                           context:nil
                                       eventNumber:0
                                        clickCount:1
                                          pressure:1]];
        pump(.07);
      };
      auto expectedFile = [&](const char *name) {
        MemoryStream stream;
        check(component->getState(&stream), "state");
        const std::string content(stream.getData(), stream.getSize());
        if (content.find(name) == std::string::npos)
          throw std::runtime_error(std::string("missing IR: ") + name);
        std::cout << "cabinet " << name << std::endl;
      };
      IAudioProcessor *processor = nullptr;
      check(component->queryInterface(IAudioProcessor_iid, (void **)&processor), "processor");
      SpeakerArrangement input = SpeakerArr::kMono, output = SpeakerArr::kStereo;
      check(processor->setBusArrangements(&input, 1, &output, 1), "mono to stereo");
      check(component->activateBus(kAudio, kInput, 0, true), "input bus");
      check(component->activateBus(kAudio, kOutput, 0, true), "output bus");
      ProcessSetup setup{kRealtime, kSample32, 64, 48000.};
      check(processor->setupProcessing(setup), "setup");
      check(component->setActive(true), "activate");
      auto running = processor->setProcessing(true);
      if (running != kResultOk && running != kNotImplemented)
        throw std::runtime_error("processing");
      std::cerr << "VST3 PDC " << processor->getLatencySamples() << " samples\n";
      if (processor->getLatencySamples() != 40)
        throw std::runtime_error("VST3 PDC");
      std::vector<float> *recorded = nullptr;
      auto audio = [&](bool stereo=false, IParameterChanges* cc=nullptr, bool muted=false, bool measuring=false) {
        float a[64] = {}, b[64] = {}, c[64] = {};
        float *in[] = {a};
        float *out[] = {b, c};
        AudioBusBuffers inputs{}, outputs{};
        inputs.numChannels = 1;
        inputs.channelBuffers32 = in;
        outputs.numChannels = 2;
        outputs.channelBuffers32 = out;
        ProcessData data{};
        data.processMode = kRealtime;
        data.symbolicSampleSize = kSample32;
        data.numInputs = data.numOutputs = 1;
        data.inputs = &inputs;
        data.outputs = &outputs;
        data.numSamples = 64;
        double level = 0, diff = 0;
        data.inputParameterChanges=cc;
        for (int i = 0; i < (cc ? 1 : measuring ? 3750 : 220); ++i) {
          for (int j = 0; j < 64; ++j)
            a[j] = measuring ? float(.25 * sin((i*64+j) * 3.141592653589793 / 16.)) : float(.021 * sin((i * 64 + j) * .12) + .007 * cos((i * 64 + j) * .3301));
          check(processor->process(data), "audio");
          for (int j = 0; j < 64; ++j) {
            if (!std::isfinite(b[j]) || !std::isfinite(c[j]))
              throw std::runtime_error("nonfinite audio");
            if (recorded)
              recorded->push_back(b[j]);
            if (i >= 100) {
              level += b[j] * b[j] + c[j] * c[j];
              diff += fabs(b[j] - c[j]);
            }
          }
        }
        if (cc) { pump(.22);return; }
        std::cout << "stereo RMS " << sqrt(level / (120. * 128)) << " delta " << diff << std::endl;
        if (muted) {
          if (level != 0.) throw std::runtime_error("Tuner leaked VST3 output");
          return;
        }
        if (level < .00001 || (stereo ? (diff < .01) : (diff > .01)))
          throw std::runtime_error("VST3 output");
      };
      auto send=[&](int ch,int cc,std::initializer_list<int> values) {
        ParameterChanges changes(1);
        int32 index=0, offset=0;
        auto* queue=changes.addParameterData(bendId-82+cc+130*(ch-1),index);
        if (!queue) throw std::runtime_error("MIDI queue missing");
        for (int v : values)
        {
          check(queue->addPoint(offset,v/127.,index),"MIDI data");
          offset+=16;
        }
        audio(false,&changes);
      };
      expect(101, 2);
      expectedFile("SHFLD-Mix.wav");
      audio();
      shot(w, @"vst3");
      expect(129,7);
      click(760,31);audio();click(760,498);
      audio(false,nullptr,true);
      shot(w,@"vst3-tuner-mute",.15);
      click(805,299);audio();
      click(760,31);audio(false,nullptr,true);
      click(760,498);audio();click(350,301);audio();
      std::cout << "VST3 tuner stereo mute, close, reopen, unmute passed" << std::endl;
      testFeedback(w, @"vst3-feedback", "VST3");
      testPedals(w,[&](int i) { return ctrl->normalizedParamToPlain(i,ctrl->getParamNormalized(i)); },@"vst3");
      // Feed the controller mapping supplied to the host. A brief switch
      // press can start and finish in the same 64-sample process call.
      click(520,28);click(1050,219);click(270,330);click(745,331);
      send(16,1,{127,0});expect(132,0);
      click(940,424);send(16,1,{127,0});expect(132,1);
      send(14,1,{127,0});expect(132,0);
      send(16,70,{127});expect(132,0);
      shot(w,@"vst3-learn");
      click(1034,126);click(1210,219);
      click(484, 740);
      expect(101, 0);
      expect(53, 1);
      expect(80, 1);
      audio(true); // The factory Clean has stereo chorus and room.
      shot(w, @"vst3-green");
      click(588, 740);
      expect(101, 1);
      expect(53, 0);
      expect(80, 0);
      audio();
      shot(w, @"vst3-blue");
      click(796, 741);
      expect(101, 3);
      expect(126,2.50);
      expect(130, 0);
      expect(131, 0);
      audio();
      shot(w, @"vst3-fire");
      String128 label{};
      check(ctrl->getParamStringByValue(125, .7, label), "Fire VST3 display");
      if (std::u16string(label) != u"6.20") throw std::runtime_error("VST3 gain scale");
      ParamValue v = 0.;
      check(ctrl->getParamValueByString(125, label, v), "Fire VST3 text");
      if (std::abs(v-.7) > .00001) throw std::runtime_error("VST3 numeric entry");
      click(1229,30);
      expect(145,16); expect(15,0); expect(0,0);
      click(665,391); click(665,391);
      expect(145,16); expect(0,0); expect(144,0);
      click(845,461);audio();
      expect(145,14); expect(142,0); expect(143,0); expect(144,0); expect(0,0);
      shot(w,@"vst3-interface");
      click(714,461);expect(145,16); expect(0,0);
      click(892,391);click(845,461);audio();pump(.2);
      expect(145,17); expect(0,0);
      click(423,461);expect(145,16); expect(0,0);
      click(895,282);audio();
      drag(w, 906, 555, -65);
      if (ctrl->getParamNormalized(130) < .02)
        throw std::runtime_error("Tight knob");
      audio();
      click(1074, 74);
      expect(33, 1);
      audio(true);
      click(1074, 74);
      expect(33, 0);
      click(692, 741);
      expect(101, 2);
      click(680, 27);
      pump(.4);
      click(582, 740);
      pump(.35);
      expectedFile("Three 412.wav");
      audio();
      click(298, 326);
      pump(.35);
      expectedFile("BASALT.wav");
      audio();
      shot(w, @"vst3-basalt");
      click(814, 740);
      pump(.25);
      expectedFile("Grove 412.wav");
      drag(w, 116, 530, -50);
      if (ctrl->getParamNormalized(123) <= .35)
        throw std::runtime_error("mic position");
      audio();
      expect(138,0);expect(140,0);
      click(1062,556);click(1202,556);
      expect(138,1);expect(140,1);
      drag(w,1024,606,-20);drag(w,1164,606,20);
      shot(w, @"vst3-grove");
      // Save Fire with the changed Tight knob, the current Grove and mic position.
      click(600, 27);
      pump(.20);
      click(796, 741);
      pump(.20);
      expect(101, 3);
      audio();
      click(1229,30);click(665,391);click(845,461);click(895,282);
      expect(145,15); expect(0,0);
      audio();
      MemoryStream stored;
      check(component->getState(&stored), "write session");
      double prior[146] = {};
      for (int i = 101; i < 146; ++i)
        prior[i] = ctrl->getParamNormalized(i);
      if (prior[130] < .01 || prior[123] <= .35)
        throw std::runtime_error("parameters not modified");
      if (std::string(stored.getData(),stored.getSize()).find("MAP1")==std::string::npos)
        throw std::runtime_error("missing custom controller map");
      std::cout << "session bytes " << stored.getSize() << std::endl;
      processor->setProcessing(false);
      check(component->setActive(false), "deactivate");
      processor->release();
      [w orderOut:nil];
      check(view->removed(), "detach");
      view->release();
      ctrl->setComponentHandler(nullptr);
      ctrl->release();
      component->terminate();
      component->release();
      std::vector<float> priorRender;
      for (int pass = 0; pass < 2; ++pass) {
        component = nullptr;
        for (int i = 0; i < factory->countClasses(); i++) {
          PClassInfo info{};
          factory->getClassInfo(i, &info);
          if (factory->createInstance(info.cid, IComponent_iid, (void **)&component) == kResultOk)
            break;
        }
        if (!component)
          throw std::runtime_error("new instance");
        check(component->initialize(factory), "new init");
        check(component->queryInterface(IEditController_iid, (void **)&ctrl), "new edit");
        h.ctrl = ctrl;
        check(ctrl->setComponentHandler(&h), "new handler");
        check(component->queryInterface(IAudioProcessor_iid, (void **)&processor), "new processor");
        auto loadState = [&] {
          check(stored.seek(0, IBStream::kIBSeekSet, nullptr), "rewind");
          check(component->setState(&stored), "read session");
          check(stored.seek(0, IBStream::kIBSeekSet, nullptr), "controller rewind");
          check(ctrl->setComponentState(&stored), "read controller");
        };
        if (pass == 0)
          loadState();
        check(processor->setBusArrangements(&input, 1, &output, 1), "arrangement");
        check(component->activateBus(kAudio, kInput, 0, true), "new input");
        check(component->activateBus(kAudio, kOutput, 0, true), "new output");
        check(processor->setupProcessing(setup), "new setup");
        if (pass == 1)
          loadState();
        check(component->setActive(true), "reactivate");
        processor->setProcessing(true);
        for (int i = 101; i < 146; ++i) {
          double actual = ctrl->getParamNormalized(i);
          if (!std::isfinite(actual) || std::abs(prior[i] - actual) > .00001)
            throw std::runtime_error("parameter " + std::to_string(i) + " failed recall " +
                                     std::to_string(actual) + " vs " + std::to_string(prior[i]));
        }
        expectedFile("Grove 412.wav");
        std::vector<float> recalled;
        recorded = &recalled;
        audio();
        if (!pass)
          priorRender = recalled;
        else if (priorRender != recalled)
          throw std::runtime_error("before/after setup audio mismatch");
        std::cout << "45 appended parameters, Grove, " << recalled.size() << " samples per render, recall "
                  << (pass ? "after" : "before") << " processing setup OK" << std::endl;
        processor->setProcessing(false);
        check(component->setActive(false), "stop");
        processor->release();
        ctrl->setComponentHandler(nullptr);
        ctrl->release();
        component->terminate();
        component->release();
      }
      std::cout << "PASS VST3 reopen, exact cold audio with both session orders." << std::endl;

    } catch (const std::exception &e) {
      std::cerr << e.what() << "\n";
      return 6;
    }
  }
  return 0;
}
