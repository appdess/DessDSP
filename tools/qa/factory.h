#pragma once
#include <fstream>

// Run with an empty user bank. Enter the factory programs via the same
// arrow buttons used on stage, including the wrap back to Model Default.
template <typename Read>
void testFactory(AudioUnit unit, MatchAudio& in, NSWindow* w, Read read)
{
  const auto click = [&](int x, int y) { pointClick(w, x, y, .35); };
  const auto check = [&](int id, double target) {
    if (!(std::abs(read(id) - target) < .0001))
      throw std::runtime_error("Factory ID " + std::to_string(id) + " got " + std::to_string(read(id))
        + ", expected " + std::to_string(target));
  };
  auto state = [&](NSString* name) {
    std::ofstream out(std::string(getenv("DESSAMP_TEST_REPORT")) + "/" + name.UTF8String + ".txt");
    out.precision(12);
    for (int id = 0; id < 146; ++id) out << id << " " << read(id) << "\n";
    if (!out.good()) throw std::runtime_error("Factory values");
    // Save the state actually produced by this gesture for optional local
    // audio regression against a previous version.
    auto snapshot = CopyState(unit);
    auto bytes = static_cast<CFDataRef>(CFDictionaryGetValue(
        static_cast<CFDictionaryRef>(snapshot), CFSTR("data")));
    if (!bytes || CFGetTypeID(bytes) != CFDataGetTypeID()) throw std::runtime_error("No factory state");
    std::ofstream record(std::string(getenv("DESSAMP_TEST_REPORT")) + "/" + name.UTF8String + ".bin",
                         std::ios::binary);
    record.write(reinterpret_cast<const char*>(CFDataGetBytePtr(bytes)), CFDataGetLength(bytes));
    CFRelease(snapshot);
    if (!record.good()) throw std::runtime_error("Write factory state");
  };
  check(101,2);check(116,5.63936942);check(121,7.266741);check(129,7);
  check(53,0);check(80,0);check(132,0);
  state(@"startup");
  for (int i = 0; i < 6; ++i)
  {
    click(519,77);
    check(0,0);check(123,23);check(124,1);check(126,2.5);check(129,7);
    check(53,i==0);check(80,i==0);check(97,i<=2);check(132,i==2);
    check(133,i<=2 ? 0 : 1);check(134,i<=2 ? 6 : 5);check(135,i<=2 ? 10 : 6.5);
    switch (i)
    {
      case 0:check(101,0);check(102,.95371492);check(104,3.711635);check(107,6.55998884);break;
      case 1:check(101,1);check(109,4.19095982);check(111,5.46637835);break;
      case 2:check(101,1);check(109,6.35237165);check(111,5);shot(w,@"blue-boost");break;
      case 3:check(101,2);check(116,5.63936942);check(118,3.69489);break;
      case 4:check(101,3);check(130,0);check(131,0);break;
      case 5:check(101,2);break;
    }
    state([NSString stringWithFormat:@"factory-%d", i]);
  }
  click(484,740);check(101,0);check(53,1);check(80,1);
  // A stock switch must leave preset navigation ready and track Blue Boost.
  click(519,77);check(101,1);check(132,0);
  click(519,77);check(101,1);check(132,1);
  click(796,740);check(101,3);check(132,0);
  click(588,740);check(101,1);check(132,1);check(109,6.35237165);
  click(485,77);check(101,1);check(132,0);check(109,4.19095982);
  click(484,740);check(101,0);check(53,1);check(80,1);
  click(588,740);check(101,1);check(53,0);check(80,0);check(132,0);check(97,1);
  click(692,740);check(101,2);check(97,0);check(135,6.5);
  click(520,28);click(1108,595);check(132,1);click(1210,219);
  click(484,740);check(132,1);check(135,6.5);check(53,0);
  click(692,740);check(132,1);

  // At 48 kHz one tuner reading needs 4,608 frames. Feed four complete
  // windows per gesture. Capture while the last one is still current,
  // well before the UI clears an idle reading after 400 ms.
  constexpr int window = 4608;
  static_assert(window % kBlockSize == 0);
  in.take.resize(48000*3);
  for (size_t i = 0; i < in.take.size(); ++i)
    in.take[i] = float(.04 * std::sin(i * (6.283185307179586 * 110. / 48000.)));
  UInt64 counter = 0;
  auto audible = [&](bool active) {
    double sum = 0.;
    for (int j = 0; j < 4 * window; j += kBlockSize) {
      std::array<float,kBlockSize> data{};
      AudioBufferList out{};
      out.mNumberBuffers = 1;
      out.mBuffers[0] = {1, UInt32(kBlockSize*sizeof(float)), data.data()};
      AudioTimeStamp stamp{};
      stamp.mFlags = kAudioTimeStampSampleTimeValid;
      stamp.mSampleTime = double(counter);
      AudioUnitRenderActionFlags flags = 0;
      RequireStatus(AudioUnitRender(unit,&flags,&stamp,0,kBlockSize,&out),"tuner render");
      if (j >= 8192) for (float sample : data) sum += sample*sample;
      counter += kBlockSize;
      if ((j + kBlockSize) % window == 0) settle(.060);
    }
    if (!std::isfinite(sum) || (active ? sum < 1e-8 : sum != 0.))
      throw std::runtime_error("Tuner monitoring " + std::to_string(sum));
  };
  audible(true);
  click(760,31);audible(true);click(760,498);audible(false);
  shot(w,@"au-tuner-mute",.065);
  // A nonempty image can still contain the idle prompt or a previous view.
  // Check for the in-tune indicator and lit Mute switch at any display scale.
  NSString* path = [NSString stringWithFormat:@"%s/proof/au-tuner-mute.png", getenv("DESSAMP_TEST_REPORT")];
  NSBitmapImageRep* frame = [[NSBitmapImageRep alloc] initWithData:[NSData dataWithContentsOfFile:path]];
  if (!frame || frame.pixelsWide < 640 || frame.pixelsHigh < 400)
    throw std::runtime_error("Missing or unreadable tuner view");
  auto count = [&](int x, int y, int width, int height, auto match) {
    int hits = 0;
    for (int j = y; j < y + height; j += 2)
      for (int i = x; i < x + width; i += 2) {
        auto* pixel = [frame colorAtX:i*frame.pixelsWide/1280 y:j*frame.pixelsHigh/800];
        NSColor* rgb = [pixel colorUsingColorSpace:[NSColorSpace sRGBColorSpace]];
        if (match(rgb.redComponent, rgb.greenComponent, rgb.blueComponent)) ++hits;
      }
    return hits;
  };
  auto green = [](double r, double g, double b) { return g > .43 && g-r > .19 && b > .31; };
  auto amber = [](double r, double g, double b) { return r > .59 && r-g > .07 && g-b > .08; };
  int note = count(598,328,84,66,green), muted = count(697,463,131,64,amber);
  std::cerr << "Tuner note and Mute samples " << note << " " << muted << "\n";
  if (note < 17 || muted < 16) throw std::runtime_error("Missing in-tune display or Mute");
  click(806,299);audible(true);
  click(760,31);audible(false);click(760,498);audible(true);click(300,300);audible(true);
  check(132,1);
  std::cerr << "Factory tones, user pedal edits, AU mute, close, reopen and unmute passed.\n";
}
