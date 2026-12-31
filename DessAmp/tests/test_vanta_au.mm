#include "../Pedalboard.h"
#include "../CabinetCuts.h"
#include "../MidiMap.h"
// Exercise a specific staged AU without registration or any audio hardware.
#define DESSAMP_VANTA 1
#define main DessAmpIntegrationTestMain
#include "test_au_player.mm"
#undef main
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <numeric>
#include "NAM/vanta/HeadBank.h"
#include "NAM/vanta/desscab/Microphone.h"

namespace
{
constexpr int channelID = 101;
constexpr int firstKnob = channelID + 1, radiusID = firstKnob + 21, distanceID = radiusID + 1;
constexpr int fireID = distanceID + 1, tightID = fireID + 5, focusID = fireID + 6, driveID = focusID + 1;
constexpr int lowOnID=driveID+6, originalCount=lowOnID+4, total=originalCount+4;
static_assert(driveID==132 && originalCount==142 && total==146);
constexpr int outputID = 6, gateID = 9;
using Samples = std::vector<float>;
using namespace nam::vanta;
void check(bool value, const std::string& msg)
{
  if (!value) throw std::runtime_error(msg);
}

float readParam(AudioUnit unit, int index)
{
  float value = 0.f;
  RequireStatus(AudioUnitGetParameter(unit, index, kAudioUnitScope_Global, 0, &value), "get parameter");
  return value;
}

void setParam(AudioUnit unit, int index, float value)
{
  RequireStatus(AudioUnitSetParameter(unit, index, kAudioUnitScope_Global, 0, value, 0), "set parameter");
  check(std::abs(readParam(unit, index) - value) < .001, "parameter readback " + std::to_string(index));
}

struct Instance
{
  explicit Instance(AudioComponent c) : unit(CreateUnit(c)) {}
  ~Instance() { AudioComponentInstanceDispose(unit); }
  operator AudioUnit() const { return unit; }
  Instance(const Instance&) = delete;
  Instance& operator=(const Instance&) = delete;
  AudioUnit unit;
};

// AU hosts can restore automation before initializing a unit. A legacy control
// must keep its host value even when its optional bank is absent.
void checkHostRetention(AudioComponent component)
{
  for (const bool high : {false, true})
  {
    Instance u(component);
    InputState input;
    ConfigureUnit(u, input);
    std::array<float, total> saved{};
    for (int id = 0; id < total; ++id)
    {
      AudioUnitParameterInfo info{};
      UInt32 size = sizeof(info);
      RequireStatus(AudioUnitGetProperty(u, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global,
          id, &info, &size), "parameter info");
      if (info.cfNameString && (info.flags & kAudioUnitParameterFlag_CFNameRelease))
        CFRelease(info.cfNameString);
      const auto value = high ? info.maxValue : info.minValue;
      RequireStatus(AudioUnitSetParameter(u, id, kAudioUnitScope_Global, 0, value, 0), "set before init");
    }
    for (int id = 0; id < total; ++id) saved[id] = readParam(u, id);
    RequireStatus(AudioUnitInitialize(u), "initialize after restore");
    RequireStatus(AudioUnitReset(u, kAudioUnitScope_Global, 0), "reset after restore");
    std::string changed;
    for (int id = 0; id < total; ++id)
      if (std::abs(saved[id] - readParam(u, id)) > 1e-5f) changed += " " + std::to_string(id);
    RequireStatus(AudioUnitUninitialize(u), "end restore test");
    check(changed.empty(), "host parameter changed during initialization:" + changed);
  }
  std::cout << "AU retained all " << total << " parameter IDs across initialization and reset.\n";
}

std::string cabinet(AudioUnit unit, const std::string& replace = {})
{
  auto state = CopyState(unit);
  auto data = static_cast<CFDataRef>(CFDictionaryGetValue(static_cast<CFDictionaryRef>(state), CFSTR("data")));
  check(data && CFGetTypeID(data) == CFDataGetTypeID(), "missing class data");
  const auto* bytes = CFDataGetBytePtr(data);
  const auto n = CFDataGetLength(data);
  size_t position = 0;
  ReadString(bytes, n, position); ReadString(bytes, n, position);
  check(ReadString(bytes, n, position) == "builtin:vanta-100", "missing circuit identity");
  const auto start = position;
  const auto path = ReadString(bytes, n, position);
  if (!replace.empty())
  {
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

struct Source
{
  const Samples* audio;
  size_t cursor = 0;
};
OSStatus source(void* context, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32, UInt32 n, AudioBufferList* b)
{
  auto& s = *static_cast<Source*>(context);
  if (s.cursor + n > s.audio->size() || !b || !b->mNumberBuffers) return kAudio_ParamError;
  for (UInt32 i = 0; i < b->mNumberBuffers; ++i)
  {
    if (!b->mBuffers[i].mData) return kAudio_ParamError;
    std::memcpy(b->mBuffers[i].mData, s.audio->data() + s.cursor, n * sizeof(float));
    b->mBuffers[i].mDataByteSize = n * sizeof(float);
  }
  s.cursor += n;
  return noErr;
}

double delta(const Samples& x, const Samples& y = {}, double scale = 1.)
{
  check(!x.empty() && (y.empty() || x.size() == y.size()), "bad sample count");
  double energy = 0.;
  for (size_t i = 0; i < x.size(); ++i)
  {
    const double d = x[i] - (y.empty() ? 0. : y[i] * scale);
    energy += d * d;
  }
  return std::sqrt(energy / x.size());
}

using Automation = std::function<void(AudioUnit, size_t)>;
Samples run(AudioUnit unit, const Samples& input, bool realtime = false, bool variable = false,
            const Automation& move = {}, double rate = 48000., UInt32 blockSize = 64)
{
  InputState unused;
  check(blockSize > 0 && (!variable || blockSize >= 64), "invalid AU test format");
  ConfigureUnit(unit, unused, rate, blockSize);
  Source s{&input};
  AURenderCallbackStruct cb{source, &s};
  RequireStatus(AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0,
                                     &cb, sizeof(cb)), "source");
  UInt32 offline = realtime ? 0 : 1;
  RequireStatus(AudioUnitSetProperty(unit, kAudioUnitProperty_OfflineRender, kAudioUnitScope_Global, 0,
                                     &offline, sizeof(offline)), "render mode");
  RequireStatus(AudioUnitInitialize(unit), "initialize");
  // A freshly activated host must not need a UI tick to hear the first note.
  Float64 latency = 0;
  UInt32 len = sizeof(latency);
  RequireStatus(AudioUnitGetProperty(unit, kAudioUnitProperty_Latency, kAudioUnitScope_Global, 0, &latency, &len),
                "latency");
  check(std::abs(latency * rate - HeadBank::latency(rate)) < .01, "incorrect PDC " + std::to_string(latency * rate));
  Samples result(input.size());
  std::vector<double> timings;
  std::vector<double> cpu;
  timings.reserve(input.size() / 16);
  cpu.reserve(input.size() / 16);
  using Clock = std::chrono::steady_clock;
  size_t frame = 0, step = 0;
  while (frame < input.size())
  {
    if (move) move(unit, frame);
    constexpr UInt32 sizes[] = {64, 51, 7, 1, 32, 16, 29};
    const UInt32 n = static_cast<UInt32>(std::min<size_t>(variable ? sizes[step++ % 7] : blockSize, input.size() - frame));
    AudioBufferList buffer{};
    buffer.mNumberBuffers = 1;
    buffer.mBuffers[0] = {1, UInt32(n * sizeof(float)), result.data() + frame};
    AudioTimeStamp time{};
    time.mFlags = kAudioTimeStampSampleTimeValid;
    time.mSampleTime = frame;
    AudioUnitRenderActionFlags flags = 0;
    const auto start = realtime ? clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID) : 0;
    const auto t = Clock::now();
    const auto status = AudioUnitRender(unit, &flags, &time, 0, n, &buffer);
    const auto seconds = std::chrono::duration<double>(Clock::now() - t).count();
    RequireStatus(status, "render");
    check(s.cursor == frame + n, "input callback mismatch");
    if (realtime)
    {
      timings.push_back(seconds * rate / n);
      cpu.push_back((clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID)-start) * rate * 1.e-9 / n);
    }
    frame += n;
  }
  if (realtime)
  {
    std::sort(timings.begin(), timings.end());
    std::sort(cpu.begin(), cpu.end());
    std::cout << rate / 1000. << " kHz, " << blockSize << " samples, " << timings.size() << " callbacks. Time / block duration, median "
              << timings[timings.size() / 2] << ", p99 " << timings[99 * timings.size() / 100]
              << ", max " << timings.back() << '\n';
    std::cout << "Render thread CPU / block duration, median " << cpu[cpu.size() / 2]
              << ", p99 " << cpu[99 * cpu.size() / 100] << ", max " << cpu.back() << '\n';
  }
  for (auto v : result) check(std::isfinite(v), "invalid AU output");
  RequireStatus(AudioUnitUninitialize(unit), "uninitialize");
  return result;
}

void write(const std::filesystem::path& path, const Samples& samples)
{
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(samples.data()), samples.size() * sizeof(float));
  check(bool(out), "failed to save " + path.string());
}

Samples testSignal(double rate = 48000., size_t length = 14400)
{
  Samples samples(length);
  for (size_t i = 0; i < samples.size(); ++i)
  {
    const double t = i * 6.283185307179586 / rate;
    samples[i] = float(.027 * std::sin(82 * t) + .008 * std::sin(451 * t) + .005 * std::cos(3500 * t)
                       + (i % 997 == 0 ? .045 : 0.));
  }
  return samples;
}

// Reconstruct the FIR output before the 5 Hz DC blocker, then run a second
// copy of the portable DessCab filter at the exact requested sample times.
// This catches a second pad, accidental parallel path or smoothing mismatch.
void microphoneChecks(AudioComponent component, const std::filesystem::path& bank)
{
  namespace fs = std::filesystem;
  const auto in = testSignal();
  const auto automatic = [](size_t frame) {
    auto pose = dc::home;
    if (frame >= 2048 && frame < 4352)
    {
      pose[dc::Radius] = 100.f;
      pose[dc::Distance] = 20.f;
    }
    if (frame >= 4352 && frame < 10240)
    {
      const auto t = (frame-4352) / 5888.f;
      pose[dc::Radius] = 100.f * (1.f - t);
      pose[dc::Distance] = 20.f - 19.f * t;
    }
    return pose;
  };
  for (unsigned index = 0; index < dc::cabinetCount; ++index)
  {
    const auto name = std::string(dc::names[index]) + ".wav";
    check(dc::profileForFile(name) == index, "wrong cabinet profile");
    const auto path = bank / name;
    auto listen = [&](const fs::path& file, dc::Values pose, bool moving, bool bypass = false, int filters=0) {
      Instance u(component);
      cabinet(u, file.string());
      setParam(u, gateID, 0.f);
      setParam(u, kAmpEnabled, 0.f);
      setParam(u, kIRToggleParameter, bypass ? 0.f : 1.f);
      setParam(u, lowOnID, filters&1 ? 1.f : 0.f);
      setParam(u, lowOnID+1, 137.f);
      setParam(u, lowOnID+2, filters&2 ? 1.f : 0.f);
      setParam(u, lowOnID+3, 5400.f);
      setParam(u, radiusID, pose[dc::Radius]);
      setParam(u, distanceID, pose[dc::Distance]);
      return run(u, in, false, false, [&](AudioUnit au, size_t frame) {
        if (!moving) return;
        const auto next = automatic(frame);
        setParam(au, radiusID, next[dc::Radius]);
        setParam(au, distanceID, next[dc::Distance]);
      });
    };
    const auto home = listen(path, dc::home, false);
    check(delta(home) > .0001, "empty home cabinet");
    const char* temp = std::getenv("VANTA_TEST_DIR");
    check(temp && *temp, "run via run_vanta_au_test.sh for a private IR directory");
    const auto custom = fs::path(temp) / name;
    fs::copy_file(path, custom);
    check(listen(custom, dc::home, true) == home, "custom WAV was processed twice");
    auto close=dc::home;
    close[dc::Radius]=23.f;
    close[dc::Distance]=1.f;
    const auto closeMic=listen(path,close,false);
    check(delta(closeMic,home)>.00001,"close mic should change response");
    check(listen(custom,close,false)==home,"custom file inherited bundled mic");
    if (index==0)
    {
      for (int mask=1; mask<=3; ++mask)
      {
        const auto customWet=listen(custom,close,false,false,mask);
        const auto stockWet=listen(path,dc::home,false,false,mask);
        check(stockWet==customWet,"custom and bundled filter mismatch");
        check(delta(stockWet,home)>.000001,"filter silent");
        check(listen(path,close,false,true,mask)==listen(custom,close,false,true,0),"bypassed cabinet leaked cuts");
        auto expected=home;
        dessamp::cabinet::Cuts filter;
        filter.process(expected.data(),int(expected.size()),48000.,{bool(mask&1),bool(mask&2),137.,5400.});
        check(delta(stockWet,expected)<1.e-6,"filter output mismatch");
      }
    }
    fs::remove(custom);
    check(listen(path, dc::home, true, true) == listen(path, dc::home, false, true), "mic affected bypass");
    double worst = 0.;
    for (int i = 0; i < 5; ++i)
    {
      const bool moving = i == 4;
      auto pose = dc::home;
      if (!moving)
      {
        pose[dc::Radius] = i & 1 ? 100.f : 0.f;
        pose[dc::Distance] = i & 2 ? 20.f : 1.f;
      }
      const auto actual = listen(path, pose, moving);
      check(delta(actual, home) > .0001, "mic did not affect cabinet");
      dc::Microphone mic;
      mic.prepare(48000., index);
      Samples expected(in.size());
      const double alpha = 1. / (1. + 2. * 3.141592653589793 * 5. / 48000.);
      double raw = 0., priorHome = 0., prior = 0., filtered = 0.;
      for (size_t j = 0; j < in.size(); ++j)
      {
        if (!(j%64)) mic.aim(moving ? automatic(j) : pose);
        raw += home[j] / alpha - priorHome;
        priorHome = home[j];
        mic.advance();
        const double current = mic.tick(0, float(raw));
        filtered = alpha * (filtered + current - prior);
        expected[j] = float(filtered);
        prior = current;
      }
      worst = std::max(worst, delta(actual, expected) / delta(actual));
      if (moving) check(std::equal(actual.end()-2000, actual.end(), home.end()-2000,
          [](float a, float b) { return std::abs(a-b) < .00004f; }), "mic failed to settle at home");
    }
    std::cout << name << " static and moving relative RMS error " << worst << std::endl;
    check(worst < .00002, "DessCab differential response mismatch");
  }
}


void pitchRides(AudioComponent component)
{
  // Cover six full heel-to-toe-to-heel moves and the independent CC21 switch.
  // Change to a descending interval mid-ride. A fixed Shift must survive every event.
  for (const double rate : {44100., 48000., 96000.})
  {
    constexpr size_t step = 512, steps = 48;
    const auto note = testSignal(rate, steps * step);
    for (const int head : {2,3})
    {
      // Check the independently observed dry path too. At 96 kHz Fire's rate
      // conversion requires more samples than the standalone circuit.
      Instance bypass(component);
      setParam(bypass, channelID, float(head));
      setParam(bypass, gateID, 0.f);
      setParam(bypass, kIRToggleParameter, 0.f);
      setParam(bypass, kAmpEnabled, 0.f);
      Samples impulse(8192);
      impulse[2048] = .125f;
      const auto dry = run(bypass,impulse,false,false,{},rate,128);
      const auto onset = std::find_if(dry.begin(),dry.end(),[](float v) { return std::abs(v)>.001f; });
      const auto delay = std::distance(dry.begin(),onset) - 2048;
      std::cout << rate << " Hz, head " << head << ", measured bypass latency " << delay << " frames.\n";
      check(delay == HeadBank::latency(rate), "AU bypass and reported PDC differ");
      Samples reference;
      for (const UInt32 frames : {32u, 64u, 128u, 256u, 512u})
      {
        const auto ride = [&](bool midi, bool enable) {
          Instance u(component);
          setParam(u,46,-2.f);
          setParam(u,47,0.f);
          setParam(u,channelID,float(head));
          size_t events = 0;
          const auto audio = run(u,note,false,false,[&](AudioUnit au, size_t frame) {
            if (frame % step) return;
            const size_t j = frame / step;
            check(j == events++, "missed pitch event");
            const auto control = [&](int parameter, int cc, int value) {
              if (midi) RequireStatus(MusicDeviceMIDIEvent(au,0xb0,cc,value,0), "pitch controller");
              else setParam(au,46+parameter,float(dessamp::fx::MidiValue(parameter,value)));
            };
            if (j == 0 || j == 24)
              control(dessamp::fx::Range,22,j == 0 ? 95 : 32);
            if (j == 0 || j == 2 || j == 18 || j == 24 || j == 42)
              control(dessamp::fx::PitchOn,21,enable && (j == 2 || j == 24) ? 127 : 0);
            constexpr int travel[] = {0, 32, 63, 96, 127, 93, 45, 0};
            control(dessamp::fx::Pitch,4,travel[j % 8]);
          },rate,frames);
          check(events == steps && readParam(u,46) == -2.f && readParam(u,47) == 0.f
                && readParam(u,48) == 0.f && readParam(u,49) == -12.f, "pitch, shift or bypass state after ride");
          return audio;
        };
        const auto mouse = ride(false,true), pedal = ride(true,true), tuningOnly = ride(false,false);
        const double mismatch = delta(mouse,pedal);
        const double bend = delta(mouse,tuningOnly);
        std::cout << rate << " Hz, head " << head << ", " << frames << " frames. Treadle UI and CC4/21/22 difference "
                  << mismatch << ", bend RMS " << bend << std::endl;
        if (reference.empty()) reference = mouse;
        check(delta(reference,mouse) < 1.e-5, "pitch trajectory depends on host block size");
        check(delta(tuningOnly)>.0001 && bend>.0001 && mismatch<1.e-6, "MIDI pedal trajectory mismatch");
      }
    }
  }
}

// Exercise both roles exported by the staged AU. Sweep needs a real CC press and release.
void pedalAudio(void* handle)
{
  auto desc = MakeDescription();
  desc.componentType = kAudioUnitType_MusicEffect;
  desc.componentFlags = kAudioComponentFlag_SandboxSafe;
  const auto factory = reinterpret_cast<AudioComponentFactoryFunction>(dlsym(handle,"DessAmp_Factory"));
  check(factory != nullptr, "missing MIDI factory");
  const auto component = AudioComponentRegister(&desc,CFSTR("DessAmp local pedal test"),0x000205,factory);
  check(component != nullptr, "missing MIDI effect component");
  const auto input = testSignal();
  Instance first(component);
  const auto ref = run(first,input);
  check(delta(ref)>.0001, "empty input for effects");
  struct Effect { const char* name; int power; float on; int dial; float value; };
  const Effect pedals[] = {{"Shift",46,-2,0,0},{"Pitch",47,1,48,68},{"Sweep",97,1,99,50},
                            {"Overdrive",132,1,133,4},{"Wah",50,1,51,63},{"Comp",68,1,69,87},{"EQ",75,1,78,-4},
                            {"Swell (legacy CC)",73,1,74,60},{"Chorus",53,1,56,40},{"Delay",57,1,58,70},
                            {"Reverb",80,1,85,40}};
  for (const auto& effect : pedals)
  {
    Instance wet(component), off(component);
    if (effect.dial)
    {
      setParam(wet,effect.dial,effect.value);
      setParam(off,effect.dial,effect.value);
    }
    setParam(wet,effect.power,effect.on);
    auto perform = [&](AudioUnit u, size_t frame) {
      if (effect.power==97 && (frame==256 || frame==9152))
        RequireStatus(MusicDeviceMIDIEvent(u,0xb0,82,frame==256 ? 127 : 0,0),"Sweep MIDI CC");
    };
    const auto changed = run(wet,input,false,false,perform);
    const auto dry = run(off,input,false,false,perform);
    const double diff = delta(changed,ref);
    const double bypass = delta(dry,ref);
    std::cout << "FX " << effect.name << " changed RMS " << diff << ", bypass " << bypass << std::endl;
    check(std::isfinite(diff) && diff>.00001 && bypass<1.e-6,std::string("effect routing ")+effect.name);
  }
  pitchRides(component);
  Instance edited(component), restored(component);
  for (const auto& effect : pedals)
  {
    if (effect.dial) setParam(edited,effect.dial,effect.value);
    setParam(edited,effect.power,effect.on);
  }
  setParam(edited,134,2.f);
  setParam(edited,135,8.5f);
  setParam(edited,136,0.f);
  setParam(edited,137,503.f);
  for (int id : {66,81,87,88}) setParam(edited,id,1.f);
  setParam(edited,63,2.f);
  setParam(edited,64,143.f);
  auto state=CopyState(edited);
  ApplyState(restored,state);
  CFRelease(state);
  for (int i=46;i<channelID;++i)
    check(std::abs(readParam(edited,i)-readParam(restored,i))<.001,"effect recall "+std::to_string(i));
  const auto wet=run(edited,input);
  const auto reopened=run(restored,input);
  check(delta(wet)>.00001 && delta(wet,reopened)<1.e-6,"reopened pedalboard audio");
  for (int i=driveID;i<lowOnID;++i)
    check(std::abs(readParam(edited,i)-readParam(restored,i))<.001,"drive recall "+std::to_string(i));
  std::cout << "Both banks, MIDI Sweep and all 61 effect parameters passed, recall RMS "
            << delta(wet,reopened) << std::endl;
}

// Re-create the previous beta layout from host readbacks. No personal presets
// or IR data belong in the repository. Recall over an already edited instance.
void checkPreviousLayout(AudioComponent component)
{
  Instance origin(component), target(component);
  setParam(origin, channelID, 3);
  setParam(origin, fireID + 1, 2.33f);
  setParam(origin, radiusID, 35);
  setParam(origin, distanceID, 5.1f);
  const auto factory = cabinet(origin);
  std::array<double, kParameterCount> base{};
  for (std::size_t i = 0; i < base.size(); ++i) base[i] = readParam(origin, int(i));
  auto bytes = MakeStateChunk("builtin:vanta-100", factory, base);
  AppendNative(bytes, kStereoExtensionTag);
  AppendNative(bytes, std::uint32_t(driveID - kFirstStereoParameter));
  for (int i = kFirstStereoParameter; i < driveID; ++i) AppendNative(bytes, double(readParam(origin, i)));
  AppendString(bytes, "");
  const auto apply = [&](const std::vector<std::uint8_t>& data, bool valid) {
    auto state = MakeStateDictionaryFromBytes(data);
    auto status = AudioUnitSetProperty(target, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0,
                                       &state, sizeof(state));
    CFRelease(state);
    if (valid) RequireStatus(status, "legacy recall");
  };
  setParam(target, driveID, 1);
  setParam(target, driveID + 5, 1);
  for (int id : {138, 140}) setParam(target, id, 1);
  apply(bytes, true);
  for (int i = kFirstStereoParameter; i < driveID; ++i)
    check(std::abs(readParam(target, i) - readParam(origin, i)) < .001, "0.2.0 recall " + std::to_string(i));
  for (int id : {132, 138, 140}) check(readParam(target, id) == 0, "legacy recall changed bypass");
  check(readParam(target, 137) == 511, "old board lost its sockets");

  // The saved voicings supplied for the factory bank contain a retired
  // switch before the cuts. It must not be interpreted as a cutoff value.
  auto voicing = MakeStateChunk("builtin:vanta-100", factory, base);
  AppendNative(voicing, kStereoExtensionTag);
  AppendNative(voicing, std::uint32_t(110));
  for (int i = kFirstStereoParameter; i < lowOnID; ++i) AppendNative(voicing, double(readParam(origin, i)));
  for (double v : {0.,1.,93.,1.,7900.}) AppendNative(voicing, v);
  AppendString(voicing, "");
  apply(voicing, true);
  check(readParam(target,138)==1 && readParam(target,139)==93 && readParam(target,140)==1 &&
        readParam(target,141)==7900, "cut frequencies shifted on import");

  // Trial calibration slots are still readable. Recall the actual Input
  // knob once, independent of the retired jack setting or strum estimate.
  for (const int head : {2,3})
  {
    for (const int variant : {0,1,2,3,4})
    {
      auto saved = base;
      saved[0] = variant == 1 ? -2. : 0.;
      saved[15] = variant == 3 ? 0. : 1.;
      saved[16] = 16.;
      const bool trial = variant == 1 || variant == 2;
      auto state = MakeStateChunk("builtin:vanta-100", factory, saved);
      AppendNative(state, kStereoExtensionTag);
      AppendNative(state, std::uint32_t(originalCount - kFirstStereoParameter + (trial ? 2 : variant == 4 ? 3 : 0)));
      for (int i = kFirstStereoParameter; i < originalCount; ++i)
        AppendNative(state, i == channelID ? double(head) : double(readParam(origin, i)));
      if (trial)
      {
        AppendNative(state, 6.);
        AppendNative(state, variant == 2 ? .7 : -6.1);
      }
      if (variant == 4)
      {
        for (double value : {0.,16.5,1.}) AppendNative(state, value);
      }
      AppendString(state, "");
      setParam(target,143,17); setParam(target,144,1); setParam(target,145,12);
      apply(state, true);
      check(readParam(target,144)==0 && readParam(target,143)==0 && readParam(target,142)==0 && readParam(target,145)==16,
            "old input recall leaked interface trim");
      const float expected = variant == 1 ? -2.f : 0.f;
      const float matched = 0.f;
      const float rating = 16.f;
      check(readParam(target,0) == expected && readParam(target,15) == matched &&
            readParam(target,16) == rating && readParam(target,channelID) == head, "input conversion");
      auto reopened = CopyState(target);
      setParam(target,0,8.f);
      ApplyState(target,reopened);
      CFRelease(reopened);
      check(readParam(target,0) == expected && readParam(target,15) == matched && readParam(target,16) == rating, "stacked input correction");
    }
  }
  std::cout << "Input recall and repeat saves passed for Vanta and Fire.\n";

  // Truncated length, bad channel, wrong field count and illegal assignment.
  // None may partially apply the otherwise valid head, cab, knobs or switches.
  setParam(target, channelID, 1);
  setParam(target, driveID, 1);
  for (int variant = 0; variant < 4; ++variant)
  {
    auto broken = bytes;
    AppendNative(broken, std::uint32_t(0x3150414d));
    if (variant != 0)
    {
      AppendNative(broken, std::uint32_t(dessamp::midi::N + (variant == 2 ? 2 : 1)));
      AppendNative(broken, std::uint16_t(variant == 1 ? 17 : 1));
      for (int i = 0; i < dessamp::midi::N; ++i) AppendNative(broken, std::uint16_t(i == 1 && variant == 3 ? 0xffff : 121));
    }
    apply(broken, false);
    check(readParam(target, channelID) == 1 && readParam(target, driveID) == 1, "invalid state partially applied");
  }
  for (const char* ir : {"Desfire.wav", "Gleichrichter.wav", "Green.wav", "Arc 412.wav", "Crown 412.wav", "Vault 412.wav", "Ember 412.wav", "Rift 412.wav"})
  {
    const auto retired = std::string("/Archive/DessAmpVanta.component/Contents/Resources/IRs/") + ir;
    cabinet(target, retired);
    check(cabinet(target) == factory, "retired factory fallback");
  }
  std::cout << "AU retained 99 legacy values, reset appended effects and rejected four invalid controller maps.\n";
}

void stateAndAudio(AudioComponent component)
{
  // The head and host use the same numeric dial positions. Stored
  // automation keeps its 0..10 domain over each captured range.
  {
    Instance display(component);
    const auto verify = [&](int id, float value, CFStringRef expected)
    {
      AudioUnitParameterStringFromValue fmt{UInt32(id), &value, nullptr};
      UInt32 size = sizeof(fmt);
      RequireStatus(AudioUnitGetProperty(display, kAudioUnitProperty_ParameterStringFromValue,
                                          kAudioUnitScope_Global, 0, &fmt, &size), "Fire AU display");
      check(fmt.outString && CFEqual(fmt.outString, expected), "Fire physical range " + std::to_string(id));
      AudioUnitParameterValueFromString parse{UInt32(id),fmt.outString,0.f};
      size = sizeof(parse);
      RequireStatus(AudioUnitGetProperty(display, kAudioUnitProperty_ParameterValueFromString,
                                          kAudioUnitScope_Global, 0, &parse, &size), "Fire AU text");
      CFRelease(fmt.outString);
      check(std::abs(parse.outValue - value) < 1.e-5, "Fire host round trip");
    };
    verify(125, 0, CFSTR("2.00")); verify(125, 7, CFSTR("6.20")); verify(125, 10, CFSTR("8.00"));
    verify(129, 0, CFSTR("1.00")); verify(129, 7, CFSTR("5.20")); verify(129, 10, CFSTR("7.00"));
    for (int id : {126,127,128})
    {
      verify(id, 0, CFSTR("4.00")); verify(id, 2.5, CFSTR("5.25")); verify(id, 10, CFSTR("9.00"));
    }
  }
  {
    const auto signal = testSignal();
    auto amp = [&](int ch, float trim, float maximum, bool match, bool power=true)
    {
      Instance u(component);
      setParam(u, gateID, 0);
      setParam(u, channelID, float(ch));
      setParam(u, kAmpEnabled, power);
      setParam(u, 16, maximum);
      setParam(u, 0, trim);
      setParam(u, 15, match);
      return run(u, signal);
    };
    for (int c : {int(Red), int(kFire)})
    {
      const auto baseline = amp(c,0,13,false);
      check(baseline == amp(c,0,16,false), "match off changed the signal");
      check(baseline == amp(c,0,-16,true), "dBFS mistaken for dBu");
      const auto boost = amp(c,3,16,false);
      check(delta(boost,baseline) > 1.e-6, "manual input did not drive amp");
      check(baseline == amp(c,0,16,true), "retired interface trim changed the signal");
      check(boost == amp(c,3,13,true) && boost == amp(c,3,16,true), "extra trim on the way to the amp");
      check(amp(c,-3,16,true) == amp(c,-3,13,false), "negative input trim");
    }
    check(amp(kFire,0,16,true,false)==amp(Red,0,13,false,false), "correction reached bypass");
    auto byInterface = [&](int head, bool power, bool realtime)
    {
      Instance u(component);
      setParam(u, gateID, 0);
      setParam(u, 16, 16); setParam(u, 142, 4);
      setParam(u, 0, 0); setParam(u, 143, 16.5); setParam(u, 144, 1); setParam(u, 145, 12);
      setParam(u, channelID, float(head));
      setParam(u, kAmpEnabled, power);
      return run(u, signal, realtime);
    };
    for (int head : {0, 1, 2, 3})
    {
      // An interface rated +12 dBu changes every head by the same amount.
      // Writing all three legacy slots must have no audible effect.
      const float expected = -4.f;
      check(amp(head,expected,16,false) == byInterface(head,true,false), "wrong offline interface trim");
      check(amp(head,expected,16,false) == byInterface(head,true,true), "wrong realtime interface trim");
      check(amp(head,-4,16,false,false) == byInterface(head,false,true), "Fire boost leaked to bypass");
    }
    // A cold bypass test misses the five milliseconds in which the trim
    // and power crossfades run together. Include the delay history.
    for (double rate : {44100.,48000.,96000.})
    {
      Instance u(component);
      setParam(u, gateID, 0);
      setParam(u, channelID, kFire);
      setParam(u, kAmpEnabled, 1);
      setParam(u, kIRToggleParameter, 0);
      setParam(u, 0, 0); setParam(u, 143, 16.5); setParam(u, 144, 1);
      constexpr size_t off = 8192, on = off * 2;
      Samples notes(on+off);
      for (size_t j=0; j<notes.size(); ++j)
        notes[j] = .5 * std::cos((double(j)-off)*2.*M_PI*370./rate);
      const auto y = run(u,notes,true,false,[](AudioUnit unit, size_t frame) {
        if (frame == off || frame == on) setParam(unit, kAmpEnabled, frame == on);
      }, rate, 64);
      double peak = 0.;
      for (size_t j=off; j<on+1000; ++j) peak = std::max(peak,std::abs(double(y[j])));
      check(peak < .9, "Fire Input leaked into the dry power crossfade");
    }
    std::cout << "Interface input on all heads equals the manual position. Dry bypass and power crossfade verified.\n";
    std::cout << "Shared Input, neutral +16 dBu reference and dry bypass verified.\n";
  }
  const Samples in = testSignal();
  Instance first(component);
  UInt32 bytes = 0;
  RequireStatus(AudioUnitGetPropertyInfo(first, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0,
                                         &bytes, nullptr), "parameter list");
  check(bytes == total * sizeof(AudioUnitParameterID), "unexpected parameter count");
  check(readParam(first, channelID) == Red && readParam(first, kAmpEnabled) == 1, "wrong startup");
  check(readParam(first,0)==0 && readParam(first,15)==0 && readParam(first,16)==16 && readParam(first,145)==16,"fresh interface setup");
  check(readParam(first,radiusID)==23 && readParam(first,distanceID)==1,"mic defaults");
  check(readParam(first,fireID+1)==2.5f && readParam(first,fireID+4)==7.f && readParam(first,tightID)==0 && readParam(first,focusID)==0,"Fire defaults");
  check(readParam(first,lowOnID)==0 && readParam(first,lowOnID+2)==0,"cut defaults");
  check(readParam(first,driveID)==0 && readParam(first,driveID+5)==511,"drive defaults");
  const auto ir = std::filesystem::path(cabinet(first));
  check(ir.filename() == "SHFLD-Mix.wav" && std::filesystem::is_regular_file(ir), "wrong initial IR " + ir.string());
  const auto ref = run(first, in, true);
  check(delta(ref) > .001 && delta(ref) < .75, "bad output in realtime mode");
  Instance fresh(component);
  auto offline = run(fresh, in, false, true);
  std::cout << "Cold AU RMS " << delta(ref) << ", irregular-block difference " << delta(offline, ref) << '\n';
  check(delta(offline, ref) < 1.e-5, "offline vs realtime recall");
  Instance trim(component);
  setParam(trim, outputID, -6.f);
  check(delta(run(trim, in), ref, std::pow(10., -6. / 20.)) < 1.e-5, "output trim altered tone");

  Instance edited(component);
  setParam(edited, channelID, Blue);
  for (int i = firstKnob; i < radiusID; ++i) setParam(edited, i, 1.24f + (i - firstKnob) * .32f);
  setParam(edited, radiusID, 86.4f);
  setParam(edited, distanceID, 15.7f);
  for (int i = fireID; i < driveID; ++i) setParam(edited, i, 1.65f + (i - fireID) * .55f);
  setParam(edited,0,3.f);setParam(edited,16,16.f);
  setParam(edited,15,0);
  setParam(edited,145,14.5f);
  setParam(edited,138,1);setParam(edited,139,115);
  setParam(edited,140,1);setParam(edited,141,7500);
  for (int i : {0, 2, 1, 3}) setParam(edited, channelID, float(i));
  for (int i = firstKnob; i < radiusID; ++i)
    check(std::abs(readParam(edited, i) - (1.24f + (i - firstKnob) * .32f)) < .001, "knob lost on switching");
  auto saved = CopyState(edited);
  Instance restored(component);
  ApplyState(restored, saved);
  CFRelease(saved);
  check(cabinet(restored) == ir.string(), "cabinet lost on recall");
  check(readParam(restored,0)==3.f && readParam(restored,15)==0.f && readParam(restored,16)==16.f && readParam(restored,145)==14.5f,
        "manual boost and interface values must round trip");
  for (int i = channelID; i < total; ++i)
    check(std::abs(readParam(edited, i) - readParam(restored, i)) < .001, "knob lost on recall " + std::to_string(i));
  const auto editedAudio = run(edited, in);
  const auto restoredAudio = run(restored, in);
  check(delta(editedAudio, restoredAudio) < 1.e-5, "restored sound differs");
  std::cout << "All 31 head and mic parameters survived a fresh instance, difference "
            << delta(editedAudio, restoredAudio) << '\n';
  check(readParam(first, tightID) == 0.f && readParam(first, focusID) == 0.f, "Fire knobs are not at zero");
  std::array<Samples, 4> heads;
  for (int ch = 0; ch < 4; ++ch)
  {
    auto vary = [&](int id, float value) {
      Instance u(component);
      setParam(u, gateID, 0);
      setParam(u, kIRToggleParameter, 0);
      setParam(u, channelID, float(ch));
      if (id >= 0) setParam(u, id, value);
      return run(u, in);
    };
    heads[ch] = vary(-1, 0.f);
    check(delta(heads[ch]) > .001, "silent channel");
    for (int i = 0; i < ch; ++i) check(delta(heads[ch], heads[i]) > .001, "duplicate channel");
    check(delta(heads[ch], vary(ch == 3 ? firstKnob : fireID, 9.9f)) < 1.e-7, "inactive channel leaked");
    for (int i = 0; i < Count; ++i)
    {
      const int id = ch == 3 ? fireID + i : firstKnob + ch * Count + i;
      const auto a = vary(id, i == Gain ? .1f : 1.f);
      const auto b = vary(id, 9.f);
      std::cout << "Parameter " << id << " difference RMS " << delta(a, b) << '\n';
      check(delta(a, b) > .00001, "inaudible control " + std::to_string(id));
      if (ch != 3 && (i == Gain || i == Volume)) check(delta(vary(id, 0.f)) < 1.e-7, "stop did not mute");
    }
  }
  std::vector<Samples> choices;
  for (const auto& entry : std::filesystem::directory_iterator(ir.parent_path()))
  {
    if (entry.path().extension() != ".wav") continue;
    Instance u(component);
    cabinet(u, entry.path().string());
    check(cabinet(u) == entry.path().string(), "cabinet did not load");
    auto sound = run(u, in);
    check(delta(sound) > .001 && delta(sound) < .75, "bad cabinet level");
    for (const auto& test : choices) check(delta(sound, test) > .001, "duplicate cabinet");
    std::cout << entry.path().filename().string() << " RMS " << delta(sound) << '\n';
    choices.push_back(std::move(sound));
  }
  check(choices.size() == 4, "incomplete IR bank");
  microphoneChecks(component, ir.parent_path());
  std::cout << "Exact Audio Unit passed. " << choices.size() << " cabinets, 28 independent knobs, 4 heads.\n";
}

void render(AudioComponent component, const std::string& path, const std::filesystem::path& out)
{
  const auto size = std::filesystem::file_size(path);
  check(size && size % 4 == 0 && size < 48000 * 4 * 180, "expected raw mono 48 kHz float32 input");
  Samples in(size / 4);
  std::ifstream input(path, std::ios::binary);
  input.read(reinterpret_cast<char*>(in.data()), size);
  check(bool(input), "short audio read");
  std::filesystem::create_directories(out);
  const auto folder = std::filesystem::path(cabinet(Instance(component))).parent_path();
  for (int ch = 0; ch < 4; ++ch)
  {
    Instance u(component);
    setParam(u, channelID, float(ch));
    const auto rendered = run(u, in, true);
    std::cout << "Channel " << ch << ", RMS " << delta(rendered) << std::endl;
    write(out / ("channel-" + std::to_string(ch) + ".f32"), rendered);
  }
  Instance dry(component);
  setParam(dry, kIRToggleParameter, 0.f);
  write(out / "direct.f32", run(dry, in));
  for (int i = 0; i < 3; ++i)
  {
    Instance u(component);
    setParam(u, channelID, 3.f);
    setParam(u, tightID, i == 1 ? 0.f : 10.f);
    setParam(u, focusID, i == 0 ? 0.f : 10.f);
    write(out / (std::string("fire-") + std::to_string(i) + ".f32"), run(u, in));
  }
  for (const char* cab : dc::names)
  {
    for (int i = 0; i < 2; ++i)
    {
      Instance u(component);
      cabinet(u, (folder / (std::string(cab) + ".wav")).string());
      setParam(u, radiusID, i ? 88.f : 5.f);
      setParam(u, distanceID, i ? 15.2f : 2.f);
      const auto pose = i ? "rim.f32" : "cap.f32";
      const auto prefix = std::string(cab) == "Three 412" ? "" : std::string(cab) + "-";
      write(out / (prefix + pose), run(u, in));
    }
  }
  for (const auto& e : std::filesystem::directory_iterator(folder))
  {
    if (e.path().extension() != ".wav") continue;
    Instance u(component);
    cabinet(u, e.path().string());
    write(out / (e.path().stem().string() + ".f32"), run(u, in));
  }
}
} // namespace

int main(int argc, char** argv)
{
  try
  {
    check((argc == 3 || argc == 5) && std::string(argv[1]) == "--component-binary",
          "Usage: test_vanta_au --component-binary /absolute/DessAmp [guitar-48k-mono.f32 output-folder]");
    void* handle = nullptr;
    auto component = RegisterComponentBinary(argv[2], handle);
    checkHostRetention(component);
    if (argc == 5) render(component, argv[3], argv[4]);
    else { checkPreviousLayout(component); pedalAudio(handle); stateAndAudio(component); }
    return 0;
  }
  catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
