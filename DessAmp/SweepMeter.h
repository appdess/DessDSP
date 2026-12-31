#pragma once

#include "Pedalboard.h"

namespace dessamp::fx
{
// Hosts can suspend the audio callback when stopped. Follow the sample-clock
// reading whenever it is available. While idle, preview the two travel times
// on the editor clock without running the pitch shifter or sending automation.
class SweepMeter
{
public:
  int Update(const Settings& v, BendSwitch& input, bool down, double now)
  {
    const auto block = input.meter.load(std::memory_order_relaxed);
    const auto elapsed = std::max(0., now - lastTime);
    lastTime = now;
    if (block != seen)
    {
      seen = block;
      lastAudio = now;
      position = double(block & 255) * .01;
      returning = false;
    }
    if (!v[BendOn])
    {
      position = 0.;
      returning = false;
      input.uiTap.store(false);
      return 0;
    }
    if (now - lastAudio > 90.)
    {
      // A stopped UI tap must never fire on a later playback. MIDI taps
      // belong to the audio path and cannot be consumed here.
      if (input.uiTap.exchange(false)) returning = true;
      if (down || returning)
      {
        position += elapsed / v[BendRise];
        if (down) returning = false;
        if (position >= 1.) { position = 1.; returning = false; }
      }
      else position = std::max(0., position - elapsed / v[BendReturn]);
    }
    return int(std::lround(100. * position));
  }
private:
  uint32_t seen = 0;
  double lastTime = 0., lastAudio = -1000., position = 0.;
  bool returning = false;
};
}
