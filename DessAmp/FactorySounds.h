#pragma once

#include <array>
#include <string_view>
#include "Pedalboard.h"

// Factory entries live in the player. Paths reserved for this menu never go
// through the filesystem, so Save always asks for a new user preset name.
namespace dessamp::factory
{
struct Sound
{
  const char* key;
  const char* label;
  int channel;
  bool boost = false;
};
inline constexpr std::array<Sound, 5> bank{{
  {"factory:clean", "Vanta Clean", 0},
  {"factory:crunch", "Vanta Crunch", 1},
  {"factory:blue-boost", "Vanta Blue Boost", 1, true},
  {"factory:lead", "Vanta Lead", 2},
  {"factory:fire", "Fire", 3}
}};

inline constexpr const Sound& ForChannel(int channel, bool boosted)
{
  for (const auto& sound : bank)
    if (sound.channel == channel && sound.boost == (channel == 1 && boosted)) return sound;
  return bank[3];
}

inline constexpr std::array<int, 7> linkedPedals{{
  fx::ChorusOn, fx::VerbOn, fx::BendOn, fx::DriveOn, fx::DriveGain, fx::DriveTone, fx::DriveLevel
}};

inline constexpr double Pedal(const Sound& sound, int id)
{
  const bool clean = sound.channel == 0;
  const bool blue = sound.channel == 1;
  if (clean || blue)
  {
    switch (id)
    {
      case fx::ChorusOn:
      case fx::VerbOn: return clean;
      case fx::BendOn: return 1.;
      case fx::DriveOn: return sound.boost;
      case fx::DriveGain: return 0.;
      case fx::DriveTone: return 6.;
      case fx::DriveLevel: return 10.;
    }
  }
  return fx::controls[id].initial;
}
}
