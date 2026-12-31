#pragma once

#include "Pedalboard.h"
#include <bitset>

namespace dessamp::midi
{
using namespace dessamp::fx;

// Targets are independent of host parameter order. Append entries to the end of
// the list. Both saved projects and standalone settings use this same order.
enum Action
{
  Channel = 100, Gain, Bass, Middle, Treble, Presence, VolumeA, ResonanceA, Tight, Focus,
  Cabinet, Position, Distance, LowOn, LowHz, HighOn, HighHz,
  Input, GateOn, Gate, Output, DoubleTake, Delay, Humanize, Spread, BlendB,
  SlotA, SlotB, SlotC, SlotD, Previous, Next, Tuner, Clean, Crunch, Lead, Fire
};
enum Page
{
  PitchBank, SweepBank, WahBank, CompBank, DriveBank, AmpBank, CabBank,
  EQBank, ChorusBank, DelayBank, ReverbBank, RigBank, StereoBank, LiveBank, Banks
};
inline constexpr const char* bankNames[] = {
  "Pitch", "Sweep", "Wah", "Compressor", "Overdrive", "Amplifier", "Cabinet",
  "Equalizer", "Chorus", "Delay", "Reverb", "Input & output", "Double Take", "Live"
};
static_assert(std::size(bankNames)==Banks);
struct Target
{
  int id;
  Page page;
  const char* label;
  int initial = -1;
  bool isSwitch = false;
};
inline constexpr Target targets[] = {
  {PitchOn,PitchBank,"On / off"}, {Pitch,PitchBank,"Expression"}, {Range,PitchBank,"Interval"},
  {HeelBypass,PitchBank,"Heel bypass"}, {SharedPedal,PitchBank,"Share with wah"},
  {BendOn,SweepBank,"On / off"}, {BendInput,SweepBank,"Hold",82}, {BendRange,SweepBank,"Interval"},
  {BendRise,SweepBank,"Rise"}, {BendReturn,SweepBank,"Return"},
  {WahOn,WahBank,"On / off"}, {Wah,WahBank,"Expression"}, {Resonance,WahBank,"Resonance"},
  {DeepWah,WahBank,"Low range"},
  {CompOn,CompBank,"On / off"}, {Amount,CompBank,"Amount"}, {Attack,CompBank,"Attack"},
  {Blend,CompBank,"Blend"}, {Makeup,CompBank,"Makeup"},
  {DriveOn,DriveBank,"On / off"}, {DriveGain,DriveBank,"Drive"}, {DriveTone,DriveBank,"Tone"},
  {DriveLevel,DriveBank,"Level"}, {DriveTight,DriveBank,"Tight"},
  {Channel,AmpBank,"Channel"}, {Gain,AmpBank,"Gain"}, {Bass,AmpBank,"Bass"}, {Middle,AmpBank,"Mid"},
  {Treble,AmpBank,"Treble"}, {Presence,AmpBank,"Presence"}, {VolumeA,AmpBank,"Volume · Vanta"},
  {ResonanceA,AmpBank,"Resonance · Vanta"}, {Tight,AmpBank,"Tight · Fire"}, {Focus,AmpBank,"Focus · Fire"},
  {Cabinet,CabBank,"On / off",-1,true}, {Position,CabBank,"Mic position"}, {Distance,CabBank,"Mic distance"},
  {LowOn,CabBank,"Low cut on",-1,true}, {LowHz,CabBank,"Low cut"},
  {HighOn,CabBank,"High cut on",-1,true}, {HighHz,CabBank,"High cut"},
  {EQOn,EQBank,"On / off"}, {LowCut,EQBank,"Low cut"}, {MidFreq,EQBank,"Mid frequency"},
  {MidGain,EQBank,"Mid gain"}, {HighCut,EQBank,"High cut"},
  {ChorusOn,ChorusBank,"On / off"}, {Rate,ChorusBank,"Rate"}, {Depth,ChorusBank,"Depth"},
  {ChorusMix,ChorusBank,"Mix"}, {Width,ChorusBank,"Width"}, {ThickChorus,ChorusBank,"Thick"},
  {DelayOn,DelayBank,"On / off"}, {Time,DelayBank,"Time"}, {Feedback,DelayBank,"Feedback"},
  {DelayMix,DelayBank,"Mix"}, {DelayCut,DelayBank,"High cut"}, {TapInput,DelayBank,"Tap tempo",80},
  {Division,DelayBank,"Division"}, {Tempo,DelayBank,"Tempo"}, {HostSync,DelayBank,"Host sync"},
  {Trails,DelayBank,"Trails"},
  {VerbOn,ReverbBank,"On / off"}, {Plate,ReverbBank,"Plate"}, {Decay,ReverbBank,"Decay"},
  {PreDelay,ReverbBank,"Pre-delay"}, {Damp,ReverbBank,"Damping"}, {VerbMix,ReverbBank,"Mix"},
  {Input,RigBank,"Input"}, {GateOn,RigBank,"Gate on",-1,true}, {Gate,RigBank,"Threshold"},
  {Tune,RigBank,"Shift"}, {Output,RigBank,"Output"}, {VolumeOn,RigBank,"Swell on"}, {Volume,RigBank,"Swell pedal"},
  {DoubleTake,StereoBank,"On / off",-1,true}, {Delay,StereoBank,"Delay"}, {Humanize,StereoBank,"Humanize"},
  {Spread,StereoBank,"Width"}, {BlendB,StereoBank,"Mix"},
  {SlotA,LiveBank,"Slot A",85}, {SlotB,LiveBank,"Slot B",86}, {SlotC,LiveBank,"Slot C",87},
  {SlotD,LiveBank,"Slot D / hold",88}, {Previous,LiveBank,"Bank down",89}, {Next,LiveBank,"Bank up",90},
  {Tuner,LiveBank,"Tuner",91},
  {Clean,AmpBank,"Select Clean"}, {Crunch,AmpBank,"Select Crunch"},
  {Lead,AmpBank,"Select Lead"}, {Fire,AmpBank,"Select Fire"}
};
constexpr int N = int(std::size(targets));
constexpr int Index(int id)
{
  for (int i=0; i<N; ++i) if (targets[i].id==id) return i;
  return -1;
}
constexpr bool Switch(int i)
{
  const auto& t = targets[i];
  return t.id >= 0 && t.id < Count ? controls[t.id].high==1 : t.isSwitch;
}
constexpr int DefaultCC(int i)
{
  const auto& t = targets[i];
  return t.id >= 0 && t.id < Count ? controls[t.id].cc : t.initial;
}

// Inherit also follows the five historical automatable CC parameters. Off is
// explicit, so unmapping a pedal never falls back to its factory number.
inline constexpr uint16_t Off = 120, Inherit = 121, Toggle = 128;
inline constexpr uint32_t MapTag = 0x3150414d; // MAP1
using State = std::array<uint16_t, N+1>; // input channel (0 = omni), bindings
inline constexpr State Factory()
{
  State state{};
  for (int i=1; i<=N; ++i) state[i]=Inherit;
  return state;
}
inline bool Valid(const State& state)
{
  if (state[0]>16) return false;
  for (int i=0; i<N; ++i)
    if ((state[i+1] & ~Toggle) > Inherit || ((state[i+1] & Toggle) && !Switch(i))) return false;
  return true;
}
class Map
{
public:
  Map() { restore(Factory()); }
  State save() const
  {
    State state{};
    for (int i=0; i<=N; ++i) state[i]=data[i].load(std::memory_order_relaxed);
    return state;
  }
  void restore(const State& s)
  {
    if (!Valid(s)) return;
    for (int i=0; i<=N; ++i) data[i].store(s[i],std::memory_order_relaxed);
    revision.fetch_add(1,std::memory_order_release);
  }
  int channel() const { return data[0].load(std::memory_order_relaxed); }
  bool listens(int zeroBasedChannel) const
  {
    const auto c=channel();
    return !c || c==zeroBasedChannel+1;
  }
  bool toggle(int i) const { return data[i+1].load(std::memory_order_relaxed) & Toggle; }
  template<class Read> int cc(int i, Read read) const
  {
    const int value=data[i+1].load(std::memory_order_relaxed) & ~Toggle;
    if (value==Off) return -1;
    if (value!=Inherit) return value;
    const int assignment=Assignment(targets[i].id);
    return assignment<0 ? DefaultCC(i) : int(read(assignment));
  }
  template<class Read> int route(int number, Read read) const
  {
    if (number<0 || number>=120) return -1;
    int match=-1, best=-1;
    for (int i=0; i<N; ++i)
    {
      if (number!=cc(i,read)) continue;
      const int id=targets[i].id;
      // Preserve old CC reservations in old sessions. An existing expression
      // assignment wins over the new drive defaults or a later hold gesture.
      const int priority=(data[i+1].load(std::memory_order_relaxed)&~Toggle)!=Inherit ? 3 :
        (id==BendInput || (id>=DriveOn && id<Count)) ? 0 : Assignment(id)>=0 ? 1 : 2;
      if (priority>best) { best=priority; match=i; }
    }
    return match;
  }
  template<class Read> int effective(int id, Read read) const
  {
    int i=Index(id);
    if (i<0) return -1;
    int number=cc(i,read);
    return route(number,read)==i ? number : -1;
  }
  unsigned version() const { return revision.load(std::memory_order_acquire); }
private:
  std::array<std::atomic<uint16_t>,N+1> data{};
  std::atomic<unsigned> revision{0};
};

// Only the MIDI processing thread touches edge history. A footswitch that
// repeats 127 while held must toggle just once, even with MIDI running status.
struct Edges
{
  std::bitset<N> held{};
  unsigned revision=0;
  bool rising(int i,int data)
  {
    const bool down=data>=64;
    const bool pressed=down && !held[i];
    held[i]=down;
    return pressed;
  }
};
} // namespace dessamp::midi
