#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

#include "PedalTone.h"
#include "Overdrive.h"

// Mono before the drive and both amps. Independent L/R histories after the
// cabinet and stereo stage. Only Prepare allocates.
namespace dessamp::fx
{
enum Parameter
{
  Tune, PitchOn, Pitch, Range, WahOn, Wah, Resonance, ChorusOn, Rate, Depth, ChorusMix,
  DelayOn, Time, Feedback, DelayMix, HeelBypass, SharedPedal,
  Division, Tempo, HostSync, Trails, DelayCut,
  CompOn, Amount, Attack, Blend, Makeup, VolumeOn, Volume,
  EQOn, LowCut, MidFreq, MidGain, HighCut,
  VerbOn, Plate, Decay, PreDelay, Damp, VerbMix,
  Width, DeepWah, ThickChorus,
  PitchCC, WahCC, SelectCC, VolumeCC, TapCC, Heel, Toe, Invert,
  BendOn, BendRange, BendRise, BendReturn,
  // Stored after Fire to leave the first 132 host IDs untouched.
  DriveOn, DriveGain, DriveTone, DriveLevel, DriveTight, Mounted, Count
};

struct Control
{
  const char* name;
  const char* label;
  const char* unit;
  double initial, low, high, step;
  int cc;
};

// Append only. These also define the parameter order in the STR1 trailer.
inline constexpr std::array<Control, Count> controls{{
  {"Shift", "Shift", "st", 0, -12, 12, 1, 20},
  {"Pitch Active", "Pitch", "", 0, 0, 1, 1, 21},
  {"Pitch Pedal", "Pedal", "%", 0, 0, 100, 0.1, 4},
  {"Pitch Range", "Range", "st", 12, -24, 24, 1, 22},
  {"Wah Active", "Wah", "", 0, 0, 1, 1, 23},
  {"Wah Pedal", "Pedal", "%", 0, 0, 100, 0.1, 11},
  {"Wah Resonance", "Resonance", "%", 55, 0, 100, 1, 24},
  {"Chorus Active", "Chorus", "", 0, 0, 1, 1, 25},
  {"Chorus Rate", "Rate", "Hz", 0.8, 0.1, 5, 0.1, 26},
  {"Chorus Depth", "Depth", "%", 40, 0, 100, 1, 27},
  {"Chorus Mix", "Mix", "%", 30, 0, 100, 1, 28},
  {"Delay Active", "Delay", "", 0, 0, 1, 1, 29},
  {"Delay Time", "Time", "ms", 380, 30, 1200, 1, 30},
  {"Delay Feedback", "Feedback", "%", 32, 0, 85, 1, 31},
  {"Delay Mix", "Mix", "%", 25, 0, 100, 1, 12},
  {"Heel Bypass", "Heel bypass", "", 1, 0, 1, 1, 14},
  {"Shared Pedal", "Share pedal", "", 0, 0, 1, 1, 15},
  {"Delay Division", "Note", "", 0, 0, 4, 1, 16},
  {"Delay Tempo", "Tempo", "bpm", 120, 40, 240, 1, 17},
  {"Delay Host Sync", "Host", "", 0, 0, 1, 1, 18},
  {"Delay Trails", "Trails", "", 0, 0, 1, 1, 19},
  {"Delay High Cut", "High cut", "Hz", 5400, 1200, 12000, 50, 81},
  {"Compressor Active", "Comp", "", 0, 0, 1, 1, 40},
  {"Compressor Amount", "Amount", "%", 45, 0, 100, 1, 41},
  {"Compressor Attack", "Attack", "ms", 12, 1, 60, 1, 42},
  {"Compressor Blend", "Blend", "%", 75, 0, 100, 1, 43},
  {"Compressor Output", "Makeup", "dB", 0, -6, 12, .5, 44},
  {"Volume Active", "Volume", "", 0, 0, 1, 1, 45},
  {"Volume Pedal", "Level", "%", 100, 0, 100, .1, 7},
  {"Post EQ Active", "EQ", "", 0, 0, 1, 1, 46},
  {"EQ Low Cut", "Low cut", "Hz", 75, 20, 400, 5, 47},
  {"EQ Mid Frequency", "Mid freq", "Hz", 900, 200, 5000, 10, 48},
  {"EQ Mid Gain", "Mid gain", "dB", 0, -12, 12, .5, 49},
  {"EQ High Cut", "High cut", "Hz", 8500, 2000, 18000, 100, 50},
  {"Reverb Active", "Reverb", "", 0, 0, 1, 1, 51},
  {"Reverb Plate", "Plate", "", 0, 0, 1, 1, 52},
  {"Reverb Decay", "Decay", "s", 1.6, .2, 8, .1, 53},
  {"Reverb Pre Delay", "Pre-delay", "ms", 12, 0, 150, 1, 54},
  {"Reverb Damping", "Damping", "%", 45, 0, 100, 1, 55},
  {"Reverb Mix", "Mix", "%", 18, 0, 100, 1, 56},
  {"Chorus Width", "Width", "%", 100, 0, 100, 1, 57},
  {"Wah Low Range", "Low", "", 0, 0, 1, 1, 58},
  {"Chorus Thick", "Thick", "", 0, 0, 1, 1, 59},
  {"Pitch MIDI CC", "Pitch", "", 4, 0, 119, 1, -1},
  {"Wah MIDI CC", "Wah", "", 11, 0, 119, 1, -1},
  {"Selector MIDI CC", "Wah switch", "", 23, 0, 119, 1, -1},
  {"Volume MIDI CC", "Volume", "", 7, 0, 119, 1, -1},
  {"Tap MIDI CC", "Tap tempo", "", 80, 0, 119, 1, -1},
  {"Pedal Minimum", "Minimum", "", 0, 0, 63, 1, -1},
  {"Pedal Maximum", "Maximum", "", 127, 64, 127, 1, -1},
  {"Invert Pedal", "Invert", "", 0, 0, 1, 1, -1},
  {"Sweep Active", "Sweep", "", 0, 0, 1, 1, -1},
  {"Sweep Interval", "Interval", "st", 12, -24, 24, 1, -1},
  {"Sweep Shift", "Shift", "ms", 120, 30, 1200, 10, -1},
  {"Sweep Return", "Return", "ms", 180, 30, 1200, 10, -1},
  {"Overdrive Active", "Overdrive", "", 0, 0, 1, 1, 70},
  {"Overdrive Drive", "Drive", "", 1., 0, 10, .1, 71},
  {"Overdrive Tone", "Tone", "", 5., 0, 10, .1, 72},
  {"Overdrive Level", "Level", "", 6.5, 0, 10, .1, 73},
  {"Overdrive Tight", "Tight", "", 1, 0, 1, 1, 74},
  // Retain the old visibility mask in host state. All pedals are now visible.
  {"Mounted Pedals", "Board", "", 511, 0, 511, 1, -1}
}};
using Changes = std::uint64_t;
static_assert(Count <= 64, "Expand the MIDI change mask before adding more controls");
static_assert(SharedPedal == 16 && Division == 17, "Preserve append-only FX indices");
static_assert(BendOn == 51, "Previously saved MIDI assignments must not move");

inline constexpr int legacyCount = DriveOn;
static_assert(legacyCount == 55 && Mounted == 60);
using BoardSettings = std::array<double, Count - DriveOn>;
inline constexpr BoardSettings DefaultBoard()
{
  BoardSettings b{};
  for (int i=DriveOn; i<Count; ++i) b[i-DriveOn] = controls[i].initial;
  return b;
}

inline double Constrain(int i, double value)
{
  const auto& c = controls[i];
  return std::isfinite(value) ? std::round(std::clamp(value, c.low, c.high) / c.step) * c.step : c.initial;
}

inline int MidiIndex(int cc)
{
  if (cc < 0 || cc >= 120) return -1;
  for (int i = 0; i < Count; ++i)
    if (controls[i].cc == cc) return i;
  return -1;
}

inline double MidiValue(int i, int data)
{
  const auto& c = controls[i];
  return Constrain(i, c.low + (c.high - c.low) * data / 127.);
}

using Settings = std::array<double, Count>;
using BendSettings = std::array<double, BendReturn - BendOn + 1>;
inline BendSettings DefaultBend()
{
  return {controls[BendOn].initial, controls[BendRange].initial,
          controls[BendRise].initial, controls[BendReturn].initial};
}
inline Settings Defaults()
{
  Settings s{};
  for (int i = 0; i < Count; ++i) s[i] = controls[i].initial;
  return s;
}

// A negative target represents the momentary tap input. It never becomes a
// latched parameter in a saved rig. Channel-mode CCs are not assignable.
inline constexpr int TapInput = -2, BendInput = -3, BendCC = 82;
inline constexpr int learned[] = {Pitch, Wah, WahOn, Volume, TapInput};
inline constexpr const char* divisions[] = {"Free", "1/4", "1/8.", "1/8", "1/8T"};
inline int Assignment(int index)
{
  for (int i = PitchCC; i <= TapCC; ++i)
    if (learned[i-PitchCC] == index) return i;
  return -1;
}

inline int AssignedCC(int index, const Settings& s)
{
  const int slot = Assignment(index);
  return slot < 0 ? controls[index].cc : static_cast<int>(s[slot]);
}

// Resolve a learned binding only once. Never send one pedal to two effects.
// Fixed controls keep their reserved CCs, even for malformed host mappings.
template <class Read>
inline int Route(int cc, Read read)
{
  if (cc < 0 || cc >= 120) return -1;
  const int fixed = MidiIndex(cc);
  if (fixed >= 0 && Assignment(fixed) < 0) return fixed;
  for (int slot = PitchCC; slot <= TapCC; ++slot)
    if (cc == read(slot)) return learned[slot-PitchCC];
  // An assignment from a previous version has priority over the new gesture.
  return cc == BendCC ? BendInput : -1;
}

inline bool AvailableCC(int slot, int cc, const Settings& s)
{
  if (slot < PitchCC || slot > TapCC || cc < 0 || cc >= 120 || cc == BendCC || (cc>=85 && cc<=91)) return false;
  const int fixed = MidiIndex(cc);
  if (fixed >= 0 && Assignment(fixed) < 0) return false;
  for (int i = PitchCC; i <= TapCC; ++i)
    if (slot != i && cc == s[i]) return false;
  return true;
}

inline double CalibratedPosition(int data, double minimum, double maximum, bool invert)
{
  const double travel = std::clamp((data-minimum)/std::max(1., maximum-minimum), 0., 1.);
  return 100 * (invert ? 1-travel : travel);
}

inline double DelayTime(const Settings& s, double hostTempo = 0)
{
  if (!s[Division]) return s[Time];
  constexpr double beats[] = {0, 1, .75, .5, 1./3};
  const double bpm = s[HostSync] && std::isfinite(hostTempo) && hostTempo > 0 ? hostTempo : s[Tempo];
  return std::clamp(60000 * beats[static_cast<int>(s[Division])] / bpm, 30., 1500.);
}

// Last interval wins, so a change of song takes just two taps.
class TapTempo
{
public:
  int Tap(double now)
  {
    const double interval = now - last;
    if (interval < .08) return 0;
    last = now;
    return interval >= .25 && interval <= 1.5 ? static_cast<int>(std::lround(60 / interval)) : 0;
  }
private:
  double last = -10;
};

// Keep the stored switch positions separate from what the player hears.
// In shared mode CC23 routes CC4 to wah and temporarily suspends pitch.
// Neither the saved CC11 value nor the independent tuning is overwritten.
struct PedalState
{
  bool pitchSelected;
  double pitchSemitones;
  double wahPosition;
  bool wahActive;
};

inline PedalState ResolvePedals(const Settings& s)
{
  const bool toWah = s[SharedPedal] && s[WahOn];
  const bool pitch = s[PitchOn] && !toWah;
  const double wah = s[s[SharedPedal] ? Pitch : Wah];
  // Ignore a controller that rests one MIDI step above zero. Keep the
  // calibrated travel above the dead band, including exact octave endpoints.
  const auto parked = [&](double position) { return s[HeelBypass] && position <= 1.; };
  return {pitch, pitch && !parked(s[Pitch]) ? s[Pitch] * .01 * s[Range] : 0.,
          wah, s[WahOn] && !parked(wah)};
}

// Expression sweeps and the linked selector are live gestures. Keep their
// values available to host automation and explicit saves, without prompting
// to save a preset after every phrase.
inline bool MidiEditsPreset(Changes changes, bool shared)
{
  const Changes gestures = (Changes{1} << Pitch) | (Changes{1} << Wah) | (Changes{1} << Volume)
                           | (shared ? (Changes{1} << WahOn) : 0);
  return (changes & ~gestures) != 0;
}

// Gestures never become host parameters or scene data. The screen and
// footswitch can be held independently. A tap runs one full excursion.
struct BendTrigger
{
  bool held = false, tap = false, cancel = false;
};

struct BendSwitch
{
  std::atomic<bool> touch{false}, midi{false}, tap{false}, cancel{false};
  std::atomic<bool> uiTap{false};
  // Position and block serial are a single coherent read for the editor.
  std::atomic<uint32_t> meter{0};
  uint32_t audioSerial = 0; // audio thread only
  void Publish(int percent)
  {
    meter.store((++audioSerial << 8) | uint32_t(percent), std::memory_order_relaxed);
  }
  void Clear()
  {
    touch = midi = tap = false;
    uiTap = false;
    meter.store(0);
    cancel = true;
  }
  BendTrigger Take()
  {
    const bool screen = uiTap.exchange(false);
    return {touch.load() || midi.load(), tap.exchange(false) || screen, cancel.exchange(false)};
  }
};

// Linear travel in semitones, measured in samples. No block-dependent
// stepping. A reversal starts at the current position, including short taps.
class BendEnvelope
{
public:
  void Begin(const Settings& s, double rate, BendTrigger trigger)
  {
    if (!s[BendOn] || trigger.cancel)
    {
      *this = {};
      if (!s[BendOn]) return;
    }
    held = trigger.held;
    autoReturn = !held && (trigger.tap || autoReturn);
    rise = 1. / std::max(1., std::round(rate * s[BendRise] * .001));
    fall = 1. / std::max(1., std::round(rate * s[BendReturn] * .001));
  }
  bool Active() const { return held || autoReturn || position > 0.; }
  int Percent() const { return static_cast<int>(position * 100. + .5); }
  double Next()
  {
    if (held || autoReturn)
    {
      position += rise;
      if (position >= 1. - 1.e-10) { position = 1.; autoReturn = false; }
    }
    else
    {
      position -= fall;
      if (position < 1.e-10) position = 0.;
    }
    return position;
  }
private:
  double position = 0., rise = 0., fall = 0.;
  bool held = false, autoReturn = false;
};

inline double BendRatio(double tune, double expression, double interval, double position)
{
  // One shifter. The bend replaces expression pitch at full travel and
  // returns to the current pedal position without doubling the octave.
  return std::exp2((tune + expression + (interval - expression) * position) / 12.);
}

class History
{
public:
  void Prepare(int samples)
  {
    buffer.assign(samples + 8, 0);
    Clear();
  }
  void Clear() { pos = used = 0; }
  void Push(double x)
  {
    if (++pos == static_cast<int>(buffer.size())) pos = 0;
    buffer[pos] = x;
    if (used < static_cast<int>(buffer.size())) ++used;
  }
  double At(int age) const
  {
    if (age < 0 || age >= used) return 0;
    return buffer[pos >= age ? pos - age : pos - age + static_cast<int>(buffer.size())];
  }
  double Read(double age) const
  {
    const int i = static_cast<int>(age);
    const double t = age - i, a = At(i - 1), b = At(i), c = At(i + 1), d = At(i + 2);
    return b + .5 * t * (c - a + t * (2*a - 5*b + 4*c - d + t * (3*(b-c) + d-a)));
  }
private:
  std::vector<double> buffer;
  int pos = 0, used = 0;
};

// A variable-rate reader periodically runs out of history (or catches the
// writer). Splice to a similar piece of waveform instead of wrapping at a
// fixed interval. The search uses real audio, without picking a single F0.
class Shifter
{
public:
  void Prepare(double rate)
  {
    ms = rate * .001;
    history.Prepare(static_cast<int>(ms * 65));
    stride = std::max(1, static_cast<int>(std::round(rate / 12000)));
    Clear();
  }
  void Clear()
  {
    history.Clear();
    age = -1;
    silent = 0;
    fade = 0;
    lastRatio = 0;
    filters = {};
  }
  double Tick(double input, double ratio)
  {
    // Hold the read head at the start of a phrase. Free-running over
    // silence can otherwise drop the first pick or give it a random delay.
    if (std::abs(input) < 1.e-7)
    {
      if (age < 0) return 0;
      if (++silent > 38*ms) { Clear(); return 0; }
    }
    else silent = 0;
    // Cascaded Butterworth sections limit foldback during upward bends.
    if (ratio > 1)
    {
      if (ratio != lastRatio) cutoff = std::tan(3.141592653589793 * .43 / ratio);
      input = filters[0].Low(input, cutoff, 1.847759065);
      input = filters[1].Low(input, cutoff, .765366865);
    }
    else if (lastRatio > 1) filters = {};
    lastRatio = ratio;
    history.Push(input);
    const double drift = 1 - ratio;
    if (age < 0) age = (drift > 0 ? 2 : 14) * ms;
    // Leave room for both readers until the crossfade finishes. Search at
    // about 12 kHz then refine around the winning lag at the original rate.
    if (!fade && ((drift < 0 && age < 4 + 4.5*ms) || (drift > 0 && age > 28*ms)))
    {
      const int direction = drift < 0 ? 1 : -1;
      const double lag = Match(static_cast<int>(age), direction);
      old = age;
      age += direction * lag;
      length = std::max(1, static_cast<int>(std::min(4.0, 4.0 / std::abs(drift)) * ms));
      fade = length;
    }
    double wet = history.Read(age);
    if (fade)
    {
      const double u = double(fade--) / length;
      wet += u*u*(3 - 2*u) * (history.Read(old) - wet);
      old = std::max(2., old + drift);
    }
    age = std::max(2., age + drift);
    return wet;
  }
private:
  struct Filter
  {
    double s1 = 0, s2 = 0;
    double Low(double x, double g, double k)
    {
      const double b = (s1 + g*(x - s2))/(1 + g*(g+k)), l = s2 + g*b;
      s1 = 2*b - s1;
      s2 = 2*l - s2;
      return l;
    }
  };
  double Match(int start, int direction) const
  {
    const int lo = static_cast<int>(ms * 6), hi = static_cast<int>(ms * 26);
    double best = 1.e30;
    int match = lo;
    auto test = [&](int lag, int step) {
      double energy = 1.e-16, distance = 0;
      for (int j = 0; j < static_cast<int>(ms * 6); j += step)
      {
        const double a = history.At(start+j), b = history.At(start+j+direction*lag);
        energy += a*a + b*b;
        distance += (a-b)*(a-b);
      }
      const double score = distance/energy + lag * .002 / hi;
      if (score < best) { best = score; match = lag; }
      return score;
    };
    for (int i = lo; i <= hi; i += stride) test(i, stride*2);
    const int coarse = match;
    best = 1.e30;
    for (int i = std::max(lo, coarse-stride); i <= std::min(hi, coarse+stride); ++i) test(i, stride);
    // Subsample alignment reduces systematic tuning error on sustained notes.
    const int center = match;
    const double a = test(center-1, stride), c = test(center+1, stride);
    const double curvature = a+c-2*best;
    return center + (curvature > 1.e-12 ? std::clamp(.5*(a-c)/curvature, -.5, .5) : 0);
  }
  History history;
  std::array<Filter, 2> filters{};
  double ms = 48, age = -1, old = 0, lastRatio = 0, cutoff = 0;
  int silent = 0, stride = 4, fade = 0, length = 1;
};

inline double EchoSeconds(double timeMs, double feedbackPercent)
{
  const double taps = 1 + std::ceil(std::log(.0001) / std::log(std::clamp(.01*feedbackPercent, .0001, .85)));
  return .001*timeMs*taps;
}

class Board
{
public:
  int BendPercent() const { return bend.Percent(); }
  void Prepare(double rate)
  {
    sr = std::clamp(rate, 8000., 384000.);
    smooth = 1 - std::exp(-1 / (.004*sr));
    spliceLength = std::max(1, int(std::lround(.016*sr)));
    room.Prepare(sr);
    shifter.Prepare(sr);
    overdrive.prepare(sr);
    for (auto& h : chorus) h.Prepare(static_cast<int>(sr * .03));
    for (auto& h : echo) h.Prepare(static_cast<int>(sr * 1.51));
    Reset();
  }
  void Reset()
  {
    shifter.Clear();
    overdrive.clear();
    driveMix = 0.;
    for (auto& h : chorus) h.Clear();
    for (auto& h : echo) h.Clear();
    low = band = phase = pitchMix = wahMix = chorusMix = delayMix = 0;
    repeats = {};
    comp.envelope = 0;
    eq.Clear();
    room.Clear();
    compMix = eqMix = verbMix = 0;
    volume = 1;
    spliceRemaining = 0;
    tail = 0;
    ratio = 1;
    bend = {};
    first = true;
  }
  void Begin(const Settings& settings, double hostTempo = 0, BendTrigger trigger = {})
  {
    if (!first && target[DelayOn] && !settings[DelayOn] && settings[Trails])
      tail = static_cast<int>(std::ceil(sr*EchoSeconds(current[Time], current[Feedback])));
    if (!settings[Trails] || settings[DelayOn]) tail = 0;
    target = settings;
    target[Time] = DelayTime(settings, hostTempo);
    if (!delayMix && !tail) { current[Time] = target[Time]; spliceRemaining = 0; }
    target[Volume] = settings[VolumeOn] ? settings[Volume]*.01 : 1;
    // Keep the original repeat filter exactly at the default setting.
    target[DelayCut] = 1 - std::exp(-(34000./5400.)*settings[DelayCut]/sr);
    if (!driveMix)
      for (int k = DriveGain; k <= DriveTight; ++k) current[k] = target[k];
    if (target[CompOn] || compMix)
      comp.Configure(sr, target[Amount], target[Attack], target[Makeup]);
    if (target[EQOn] || eqMix)
    {
      eq.Configure(sr, target[LowCut], target[MidFreq], target[MidGain], target[HighCut]);
      if (!eqMix) eq.Clear();
    }
    if (!verbMix) plate = settings[Plate] != 0;
    if (target[VerbOn] || verbMix) room.Configure(plate, target[Decay], target[Damp]);
    const auto pedals = ResolvePedals(settings);
    target[Wah] = pedals.wahPosition;
    target[WahOn] = pedals.wahActive;
    bend.Begin(settings, sr, trigger);
    expression = pedals.pitchSemitones;
    ratioTarget = BendRatio(target[Tune], expression, target[BendRange], 0.);
    if (first)
    {
      first = false;
      ratio = ratioTarget;
      pitchMix = ratio != 1;
      wahMix = target[WahOn];
      chorusMix = target[ChorusOn];
      delayMix = target[DelayOn];
      current = target;
      compMix = target[CompOn];
      driveMix = target[DriveOn];
      eqMix = target[EQOn];
      volume = target[Volume];
      verbMix = target[VerbOn];
    }
  }

  template <class Sample>
  void Pre(Sample* mono, int count)
  {
    if (!bend.Active() && ratioTarget == 1 && !pitchMix && !target[WahOn] && !wahMix && !compMix && !target[CompOn]
        && !target[DriveOn] && !driveMix) return;
    for (int i = 0; i < count; ++i)
    {
      double x = mono[i];
      const double pitch = bend.Active() ? BendRatio(target[Tune], expression, target[BendRange], bend.Next()) : ratioTarget;
      if (pitch != 1 || pitchMix)
      {
        Follow(ratio, pitch);
        Follow(pitchMix, pitch != 1);
        x += pitchMix * (shifter.Tick(x, ratio) - x);
        if (!pitchMix) shifter.Clear();
      }
      if (target[WahOn] || wahMix)
      {
        Follow(wahMix, target[WahOn]);
        Follow(current[Wah], target[Wah]);
        Follow(current[Resonance], target[Resonance]);
        // Topology-preserving state variable filter. Exponential foot travel
        // keeps the bass end of the sweep playable.
        Follow(current[DeepWah], target[DeepWah]);
        const double f = (330 - 130*current[DeepWah]) * std::exp2(.028 * current[Wah]);
        const double g = std::tan(3.141592653589793 * f / sr);
        const double k = 1 / (1.4 + .045 * current[Resonance]);
        const double b = (band + g*(x - low))/(1 + g*(g+k));
        const double l = low + g*b;
        band = 2*b - band;
        low = 2*l - low;
        x += wahMix * (.48*b - .69*x);
        if (!wahMix) low = band = 0;
      }
      if (target[CompOn] || compMix)
      {
        Follow(compMix, target[CompOn]);
        Follow(current[Blend], target[Blend]);
        x += compMix * current[Blend] * .01 * (comp.Tick(x)-x);
        if (!compMix) comp.envelope = 0;
      }
      if (target[DriveOn] || driveMix)
      {
        Follow(driveMix, target[DriveOn]);
        for (int k = DriveGain; k <= DriveTight; ++k)
        {
          if (!driveMix) current[k] = target[k];
          else Follow(current[k], target[k]);
        }
        const double wet = overdrive.tick(x, current[DriveGain], current[DriveTone], current[DriveLevel], current[DriveTight]);
        x += driveMix * (wet - x);
        if (!driveMix) overdrive.clear();
      }
      mono[i] = x;
    }
  }

  int TrailSamples() const { return tail; }

  bool PostActive() const
  {
    return target[ChorusOn] || chorusMix || target[DelayOn] || delayMix || tail > 0
           || target[EQOn] || eqMix || volume != 1 || target[Volume] != 1 || target[VerbOn] || verbMix;
  }

  template <class Sample>
  void Post(Sample* left, Sample* right, int count, int stride = 1)
  {
    if (!PostActive()) return;
    for (int i = 0; i < count; ++i)
    {
      Follow(eqMix, target[EQOn]);
      if (eqMix) eq.Advance(smooth);
      Follow(volume, target[Volume]);
      Follow(chorusMix, target[ChorusOn]);
      Follow(delayMix, target[DelayOn]);
      if (chorusMix)
      {
        for (int j : {Rate, Depth, ChorusMix, Width, ThickChorus}) Follow(current[j], target[j]);
        phase += current[Rate] / sr;
        if (phase >= 1) phase -= 1;
      }
      double splice = 0.;
      if (delayMix || tail)
      {
        for (int j : {Feedback, DelayMix, DelayCut}) Follow(current[j], target[j]);
        // A stepped tempo/tap change must not sweep through the history at many times
        // real speed. Finish the current equal-amplitude splice before chasing another tap.
        if (!spliceRemaining && current[Time]!=target[Time])
        {
          if (std::abs(current[Time]-target[Time]) < .125) Follow(current[Time],target[Time]);
          else { newTime = target[Time]; spliceRemaining = spliceLength; }
        }
        if (spliceRemaining)
        {
          const double t = 1. - double(spliceRemaining)/spliceLength;
          splice = t*t*(3.-2.*t);
        }
      }

      double pair[2] = {left[i*stride], right ? static_cast<double>(right[i*stride]) : 0.};
      for (int c = 0; c < (right ? 2 : 1); ++c)
      {
        double& x = pair[c];
        if (eqMix) x += eqMix*(eq.Tick(c,x)-x);
        x *= volume;
        if (chorusMix)
        {
          chorus[c].Push(x);
          const double wave = std::sin(6.283185307179586 * (phase + c*.0025*current[Width]));
          const double sweep = .000045 * current[Depth] * wave;
          double voice = chorus[c].Read(sr * (.014 + sweep));
          if (current[ThickChorus])
            voice = EqualPower(voice,chorus[c].Read(sr * (.021 - sweep)),.5*current[ThickChorus]);
          x = EqualPower(x,voice,chorusMix * current[ChorusMix] * .01);
        }
        else chorus[c].Clear();
        if (delayMix || tail)
        {
          double tap = echo[c].Read(sr * current[Time] * .001 - 1);
          if (spliceRemaining) tap += splice*(echo[c].Read(sr * newTime * .001 - 1)-tap);
          repeats[c] += current[DelayCut] * (tap - repeats[c]);
          // Trails close the input and keep only the feedback history alive.
          echo[c].Push((target[DelayOn] ? x : 0.) + current[Feedback] * .01 * repeats[c]);
          // Fade the dry path back to unity on bypass. With trails the wet tap
          // keeps its previous gain while the delay line drains.
          const double mix = current[DelayMix]*.01;
          const double gain = 1./std::sqrt((1.-mix)*(1.-mix)+mix*mix);
          const double dry = 1.+delayMix*((1.-mix)*gain-1.);
          x = dry*x + (tail ? 1. : delayMix)*mix*gain*tap;
        }
        else { echo[c].Clear(); repeats[c] = 0; }
      }
      if (spliceRemaining && --spliceRemaining == 0) current[Time] = newTime;
      if (tail && --tail == 0) ClearEcho();
      if (verbMix || target[VerbOn])
      {
        const bool switching = plate != (target[Plate] != 0);
        Follow(verbMix, switching ? 0 : target[VerbOn]);
        Follow(current[VerbMix], target[VerbMix]);
        Follow(current[PreDelay], target[PreDelay]);
        if (verbMix)
        {
          if (!right) pair[1] = pair[0];
          room.Tick(pair[0], pair[1], right != nullptr, .01*verbMix*current[VerbMix], current[PreDelay]);
        }
        else
        {
          room.Clear();
          if (switching)
          {
            plate = target[Plate] != 0;
            room.Configure(plate, target[Decay], target[Damp]);
          }
        }
      }
      left[i*stride] = static_cast<Sample>(pair[0]);
      if (right) right[i*stride] = static_cast<Sample>(pair[1]);
    }
  }
private:
  void ClearEcho()
  {
    for (auto& h : echo) h.Clear();
    repeats = {};
  }
  Overdrive overdrive;
  double driveMix = 0.;
  Compressor comp;
  ToneEQ eq;
  Ambience room;
  bool plate = false;
  double compMix = 0, eqMix = 0, volume = 1, verbMix = 0;
  int tail = 0, spliceLength = 1, spliceRemaining = 0;
  double newTime = 0.;
  void Follow(double& x, double to) const
  {
    x += smooth * (to-x);
    if (std::abs(to-x) < 1.e-7) x = to;
  }
  Settings target{}, current{};
  BendEnvelope bend;
  double expression = 0;
  Shifter shifter;
  std::array<History, 2> chorus, echo;
  std::array<double, 2> repeats{};
  double sr = 48000, smooth = 0, low = 0, band = 0, phase = 0;
  double ratio = 1, ratioTarget = 1, pitchMix = 0, wahMix = 0, chorusMix = 0, delayMix = 0;
  bool first = true;
};
} // namespace dessamp::fx
