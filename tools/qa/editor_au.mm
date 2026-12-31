#define DESSAMP_VANTA 1
#define main DessAmpIntegrationTestMain
#include "test_au_player.mm"
#undef main
#import <AudioUnit/AUCocoaUIView.h>
#include "visual.h"
#include "pedals.h"
#include "match.h"
#include "factory.h"
#include <filesystem>

// Deliver AppKit scroll events to this window only, without moving the system pointer.
@interface DessCabWheelEvent : NSEvent
@property NSPoint point;
@property CGFloat delta;
@end
@implementation DessCabWheelEvent
- (NSPoint)locationInWindow { return self.point; }
- (CGFloat)deltaY { return self.delta; }
- (NSEventModifierFlags)modifierFlags { return 0; }
- (NSEventSubtype)subtype { return (NSEventSubtype)0; }
- (NSEventType)type { return NSEventTypeScrollWheel; }
@end
static void scrollFiles(NSWindow *win, CGFloat delta) {
  const auto size = win.contentView.bounds.size;
  auto *e = [DessCabWheelEvent new];
  e.point = NSMakePoint(180 * size.width / 1280, size.height - 530 * size.height / 800);
  e.delta = delta;
  [[win.contentView hitTest:e.point] scrollWheel:e];
  settle(.065);
}
void check(bool v, const char *msg) {
  if (!v)
    throw std::runtime_error(msg);
}
std::string cabinet(AudioUnit unit, const std::string &replace = {}) {
  auto state = CopyState(unit);
  auto data =
      static_cast<CFDataRef>(CFDictionaryGetValue(static_cast<CFDictionaryRef>(state), CFSTR("data")));
  check(data && CFGetTypeID(data) == CFDataGetTypeID(), "missing class data");
  const auto *bytes = CFDataGetBytePtr(data);
  const auto n = CFDataGetLength(data);
  size_t position = 0;
  ReadString(bytes, n, position);
  ReadString(bytes, n, position);
  check(ReadString(bytes, n, position) == "builtin:vanta-100", "missing circuit identity");
  const auto start = position;
  const auto path = ReadString(bytes, n, position);
  if (!replace.empty()) {
    std::vector<uint8_t> v(bytes, bytes + start);
    AppendString(v, replace);
    v.insert(v.end(), bytes + position, bytes + n);
    auto next = MakeStateDictionaryFromBytes(v);
    ApplyState(unit, next);
    CFRelease(next);
  }
  CFRelease(state);
  return path;
}

int main(int argc, char **argv) {
  if (argc < 2 || !getenv("DESSAMP_TEST_REPORT") || !getenv("DESSAMP_TEST_TEMP"))
    return 2;

  @autoreleasepool {
    try {
      [NSApplication sharedApplication];
      [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
      void *handle = nullptr;
      const bool midi = argc == 3 && std::string(argv[2]) == "midi";
      auto unit = CreateUnit(RegisterComponentBinary(argv[1], handle,
          midi ? kAudioUnitType_MusicEffect : kAudioUnitType_Effect));
      InputState input;
      ConfigureUnit(unit, input);
      const bool match = argc == 3 && std::string(argv[2]) == "match";
      MatchAudio matchAudio;
      const bool sounds = argc == 3 && std::string(argv[2]) == "factory";
      if (match || sounds) matchAudio.install(unit);
      RequireStatus(AudioUnitInitialize(unit), "AU init");
      settle(.5);
      UInt32 size = 0;
      RequireStatus(AudioUnitGetPropertyInfo(unit, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0,
                                             &size, nullptr),
                    "Cocoa UI size");
      std::vector<unsigned char> data(size);
      RequireStatus(AudioUnitGetProperty(unit, kAudioUnitProperty_CocoaUI, kAudioUnitScope_Global, 0,
                                         data.data(), &size),
                    "Cocoa UI");
      auto *info = reinterpret_cast<AudioUnitCocoaViewInfo *>(data.data());
      NSBundle *bundle = [NSBundle bundleWithURL:(__bridge NSURL *)info->mCocoaAUViewBundleLocation];
      [bundle load];
      Class viewClass = [bundle classNamed:(__bridge NSString *)info->mCocoaAUViewClass[0]];
      std::cerr << "UI class=" << [NSStringFromClass(viewClass) UTF8String]
                << " bundle=" << bundle.bundlePath.UTF8String << std::endl;
      id<AUCocoaUIBase> factory = [[viewClass alloc] init];
      NSView *view = [factory uiViewForAudioUnit:unit withSize:NSMakeSize(1280, 800)];
      if (!view)
        throw std::runtime_error("No exact AU editor");
      NSWindow *win = [[NSWindow alloc] initWithContentRect:view.frame
                                                  styleMask:NSWindowStyleMaskBorderless
                                                    backing:NSBackingStoreBuffered
                                                      defer:NO];
      [win setReleasedWhenClosed:NO];
      win.title = @"Vanta Audio Unit visual QA";
      [win setContentView:view];
      placeQAWindow(win);
      settle(.5);
      auto read = [&](int i) {
        Float32 v = 0;
        RequireStatus(AudioUnitGetParameter(unit, i, kAudioUnitScope_Global, 0, &v), "read");
        return v;
      };
      std::cerr << "channel=" << read(101) << " gain=" << read(116) << " master=" << read(120)
                << " cab=" << read(13) << std::endl;

      if (sounds) {
        testFactory(unit,matchAudio,win,read);
      } else if (match) {
        testInputMatch(unit,matchAudio,win,read);
      } else if (argc == 3 && std::string(argv[2]) == "pedals") {
        testPedals(win,read,@"au");
      } else if (midi) {
        auto click = [&](int x, int y) { pointClick(win, x, y, .095); };
        auto expect = [&](int index, double expected) {
          const double actual = read(index);
          if (!std::isfinite(actual) || std::abs(actual - expected) > .001)
            throw std::runtime_error("Controller parameter " + std::to_string(index));
        };
        auto cc = [&](int key, int value, int channel = 1) {
          RequireStatus(MusicDeviceMIDIEvent(unit, 0xb0 | (channel - 1), key, value, 0), "MIDI CC");
          settle(.12);
        };
        click(520,28); click(1108,595); click(1108,595); click(1050,219);
        shot(win,@"controller");
        // Learning an occupied CC prompts before moving it and never plays the old destination.
        click(745,331); cc(4,127);
        shot(win,@"conflict");
        expect(132,0); expect(48,0);
        click(945,331); click(745,331); cc(1,127); cc(1,0); click(934,426);
        shot(win,@"learned");
        cc(70,127); expect(132,0);
        cc(1,127); expect(132,1); cc(1,127); expect(132,1); cc(1,0); expect(132,1);
        cc(1,127); expect(132,0); cc(1,0);
        // Omni to channel one. Bind the low cut frequency and its enable switch independently.
        click(442,670); cc(1,127,2); expect(132,0);
        cc(1,127); expect(132,1); cc(1,0);
        click(265,394); click(526,331);
        shot(win,@"midi-cab");
        click(745,331); cc(69,127); cc(69,66);
        check(std::abs(read(139) - 149.635) < .02, "Cut frequency from CC");
        click(519,298); click(745,331); cc(67,127); cc(67,127); expect(138,1); cc(67,0); expect(138,0);
        auto state = CopyState(unit);
        click(980,670); click(980,670);
        cc(70,0); expect(132,0);
        ApplyState(unit,state); CFRelease(state); settle(.3);
        expect(132,1); cc(1,127); expect(132,0);
        std::cerr << "AU controller conflict, learn, toggle, channel and recall passed" << std::endl;
      } else if (argc == 3 && std::string(argv[2]) == "presets") {
        auto expectValue = [&](int id, double n) {
          auto v = read(id);
          std::cerr << id << " -> " << v << " expect " << n << std::endl;
          if (std::abs(v - n) > .001)
            throw std::runtime_error("parameter compare");
        };
        auto key = [&](NSString *text, unsigned short keyCode) {
          for (auto type : {NSEventTypeKeyDown, NSEventTypeKeyUp}) {
            auto *press = [NSEvent keyEventWithType:type
                                           location:NSMakePoint(660, 671)
                                      modifierFlags:0
                                          timestamp:NSProcessInfo.processInfo.systemUptime
                                       windowNumber:win.windowNumber
                                            context:nil
                                         characters:text
                        charactersIgnoringModifiers:text
                                          isARepeat:NO
                                            keyCode:keyCode];
            [win sendEvent:press];
          }
          settle(.06);
        };
        pointClick(win, 796, 744, .25);
        expectValue(101, 3);
        drag(win, 906, 555, -55);
        float tight = read(130);
        check(tight > .1, "no Tight change");
        pointClick(win, 680, 27, .4);
        pointClick(win, 814, 741, .4);
        drag(win, 116, 530, -38);
        pointClick(win,1062,556);pointClick(win,1202,556);
        drag(win,1024,606,-24);drag(win,1164,606,24);
        auto low=read(139), high=read(141);
        auto pos = read(123);
        check(pos > 35, "unchanged position");
        pointClick(win, 600, 27, .4);
        pointClick(win, 865, 79, .3);
        [win makeFirstResponder:view];
        key(@"v", 9);
        key(@"a", 0);
        key(@"n", 45);
        key(@"t", 17);
        key(@"a", 0);
        shot(win, @"naming");
        key(@"\r", 36);
        settle(.55);
        shot(win, @"saved");
        std::cerr << "filename " << cabinet(unit) << std::endl;
        // A footswitch alone must count as an edit. Save and reopen that one change.
        expectValue(68, 0);
        pointClick(win, 520, 28, .12);
        pointClick(win, 874, 595, .15);
        expectValue(68, 1);
        pointClick(win, 1210, 219, .15);
        shot(win, @"edited-switch");
        pointClick(win, 791, 79, .35);
        shot(win, @"saved-switch");
        pointClick(win, 485, 77, .61);
        shot(win, @"default-restored");
        // Model Default deliberately preserves the effects while replacing the head and cab.
        expectValue(68, 1);
        expectValue(101, 2);
        expectValue(123, 23);expectValue(124,1);expectValue(138,0);expectValue(140,0);
        expectValue(130, 0);
        check(cabinet(unit).find("SHFLD-Mix.wav") != std::string::npos, "bad default cabinet");
        // Save a second named sound with the opposite switch setting. Changing
        // named presets (unlike Model Default) must restore each board exactly.
        pointClick(win, 520, 28, .12);
        pointClick(win, 874, 595, .15);
        expectValue(68, 0);
        pointClick(win, 1210, 219, .15);
        pointClick(win, 865, 79, .3);
        [win makeFirstResponder:view];
        key(@"z", 6); key(@"e", 14); key(@"r", 15); key(@"o", 31);
        key(@"\r", 36);
        settle(.55);
        pointClick(win, 485, 77, .61);
        expectValue(68, 1);
        pointClick(win, 519, 77, .61);
        expectValue(68, 0);
        pointClick(win, 485, 77, .61);
        shot(win, @"recalled");
        expectValue(68, 1);
        expectValue(101, 3);
        expectValue(123, pos);expectValue(138,1);expectValue(140,1);
        expectValue(139,low);expectValue(141,high);
        expectValue(130, tight);
        check(cabinet(unit).find("Grove 412.wav") != std::string::npos, "recall cabinet");
        std::cerr << "Preset roundtrip with Fire controls and microphone OK" << std::endl;

      } else {

        shot(win, @"au");
        testFeedback(win, @"au-feedback", "AU");
        {

          auto expect = [&](int id, double n) {
            auto val = read(id);
            std::cerr << id << " -> " << val << " target " << n << std::endl;
            if (std::abs(val - n) > .001)
              throw std::runtime_error("param test");
          };
          {
            pointClick(win, 484, 740);
            expect(101, 0);
            shot(win, @"au-green");
            pointClick(win, 588, 740);
            expect(101, 1);
            shot(win, @"au-blue");
            pointClick(win, 796, 740);
            expect(101, 3);
            expect(126, 2.50);
            expect(129, 7.);
            expect(130, 0);
            expect(131, 0);
            shot(win, @"au-fire");
            pointClick(win, 1165, 558);
            expect(19, 0);
            shot(win, @"au-fire-off");
            pointClick(win, 1165, 558);
            expect(19, 1);
            for (int i = 0; i < 7; i++) {
              float base = read(125 + i);
              drag(win, 211 + 139 * i, 558);
              if (std::abs(read(125 + i) - base) < 0.001)
                throw std::runtime_error("Fire knob");
              pointClick(win, 211 + 139 * i, 558, .1, 2);
              expect(125 + i, base);
            }
            drag(win, 906, 558, -128);
            drag(win, 1045, 558, -86);
            shot(win, @"fire-shaped");
            pointClick(win, 692, 740);
            expect(101, 2);
            pointClick(win, 796, 740);
            expect(101, 3);
            check(read(130) > 0 && read(131) > 0, "lost fire knobs");
            pointClick(win, 692, 740);
            expect(101, 2);
            pointClick(win, 1165, 558);
            expect(19, 0);
            shot(win, @"au-bypass");
            pointClick(win, 1165, 558);
            expect(19, 1);
            drag(win, 211, 558);
            std::cerr << "gain=" << read(116) << std::endl;
            pointClick(win, 211, 558, .11, 2);
            expect(116, 5.639369419642852);
            pointClick(win, 271, 74);
            expect(9, 0);
            pointClick(win, 1074, 74);
            expect(33, 1);
            shot(win, @"au-doubler");
            pointClick(win, 1007, 74, .44);
            shot(win, @"double-take");
            for (int i = 0; i < 4; i++) {
              float base = read(34 + i);
              drag(win, 445 + 130 * i, 415, i == 2 ? 35 : -35);
              if (std::abs(read(34 + i) - base) < 0.001)
                throw std::runtime_error("Double Take knob");
              pointClick(win, 445 + 130 * i, 415, .1, 2);
              expect(34 + i, base);
            }
            pointClick(win, 867, 299, .3);
            pointClick(win, 1074, 74);
            expect(33, 0);
            pointClick(win, 271, 74);
            expect(9, 1);
          }
          pointClick(win, 680, 27, .6);
          shot(win, @"au-cabinet");
          pointClick(win, 582, 741, .56);
          shot(win, @"three");
          expect(123, 23);
          expect(124, 1);
          event(win, NSEventTypeLeftMouseDown, 575, 332);
          for (int i = 1; i <= 5; i++)
            event(win, NSEventTypeLeftMouseDragged, 575 + i * 10, 332 - i * 12);
          event(win, NSEventTypeLeftMouseUp, 625, 272);
          settle(.4);
          std::cerr << "Mic " << read(123) << " / " << read(124) << std::endl;
          shot(win, @"three-moved");
          if (read(123) < 70 || read(124) < 11)
            throw std::runtime_error("mic drag failed");
          pointClick(win, 698, 740, .54);
          shot(win, @"basalt-moved");
          pointClick(win, 186, 636);
          expect(123, 23);
          expect(124, 1);
          shot(win, @"basalt");
          expect(138,0);expect(139,80);expect(140,0);expect(141,9000);
          pointClick(win,1062,556);expect(138,1);
          pointClick(win,1202,556);expect(140,1);
          drag(win,1024,606,-20);drag(win,1164,606,20);
          check(read(139)>80 && read(141)<9000,"cut controls");
          shot(win,@"au-cuts");
          pointClick(win,1024,606,.12,2);pointClick(win,1164,606,.12,2);
          expect(139,80);expect(141,9000);
          drag(win, 116, 531);
          drag(win, 256, 531);
          if (read(123) < 36 || read(124) < 3.11)
            throw std::runtime_error("mic knobs failed");
          pointClick(win, 560, 345, .15, 2);
          expect(123, 23);
          expect(124, 1);
          pointClick(win, 220, 271, .5);
          expect(13, 0);
          shot(win, @"cab-bypassed");
          pointClick(win, 220, 271, .5);
          expect(13, 1);
          pointClick(win, 73, 326, .45);
          shot(win, @"previous-cab");
          pointClick(win, 299, 326, .45);
          shot(win, @"next-cab");
          auto file = [&](std::string target) {
            auto name = std::filesystem::path(cabinet(unit)).filename().string();
            std::cerr << "IR " << name << " target " << target << std::endl;
            if (name != target)
              throw std::runtime_error("IR navigation");
          };
          file("BASALT.wav");
          pointClick(win, 299, 326, 0);
          pointClick(win, 299, 326, 0, 2);
          pointClick(win, 299, 326, .42);
          file("Three 412.wav");
          int idx = 0;
          for (auto name : {"SHFLD-Mix", "Three 412", "BASALT", "Grove 412"}) {
            pointClick(win, 466 + idx * 116, 741, .27);
            file(std::string(name) + ".wav");
            if (idx >= 3)
              shot(win, [NSString stringWithUTF8String:name]);
            ++idx;
          }
          cabinet(unit, std::string(getenv("DESSAMP_TEST_TEMP")) + "/cab-test/Take 1.wav");
          settle(.7);
          file("Take 1.wav");
          expect(138,1);expect(140,1);
          drag(win,1024,606,-20);drag(win,1164,606,20);
          check(read(139)>80 && read(141)<9000,"custom cut controls");
          shot(win, @"custom");
          pointClick(win, 299, 326, .23);
          file("Take 2.WAV");
          pointClick(win, 299, 326, .23);
          file("Take 10.wav");
          shot(win, @"custom-next");
          pointClick(win, 299, 326, .23);
          file("Take 1.wav");
          pointClick(win, 186, 528, .33);
          file("Take 2.WAV");
          pointClick(win, 186, 485, .32);
          file("Take 1.wav");
          pointClick(win, 73, 326, .23);
          file("Take 10.wav");
          pointClick(win, 73, 326, 0);
          pointClick(win, 73, 326, .4, 2);
          file("Take 1.wav");
          cabinet(unit, std::string(getenv("DESSAMP_TEST_TEMP")) + "/long-bank/Cab 1.wav");
          settle(.5);
          file("Cab 1.wav");
          scrollFiles(win, -6);
          file("Cab 1.wav");
          shot(win, @"au-folder-scroll");
          pointClick(win, 130, 485, .3);
          file("Cab 7.wav");
          drag(win, 317, 576, 115);
          file("Cab 7.wav");
          pointClick(win, 130, 657, .3);
          file("Cab 16.wav");
          scrollFiles(win, 3.5);
          scrollFiles(win, .5);
          file("Cab 16.wav");
          pointClick(win, 130, 485, .3);
          file("Cab 8.wav");
          pointClick(win, 317, 470);
          pointClick(win, 130, 485, .3);
          file("Cab 1.wav");
          pointClick(win, 73, 326, .3);
          file("Cab 16.wav");
          pointClick(win, 582, 741, .27);
          file("Three 412.wav");
          pointClick(win, 299, 326, .33);
          file("BASALT.wav");
          pointClick(win, 600, 27, .35);
          pointClick(win, 520, 27, .55);
          shot(win, @"au-fx");
        }
      }
      [win orderOut:nil];
      [win setContentView:nil];
      settle(.12);
      AudioUnitUninitialize(unit);
      AudioComponentInstanceDispose(unit);
      return 0;
    } catch (const std::exception &e) {
      std::cerr << e.what() << std::endl;
      return 1;
    }
  }
}
