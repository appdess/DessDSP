#include "../SweepMeter.h"
#include "../Pedalboard.h"
#include <cassert>
#include <iostream>
#include <string_view>

using namespace dessamp::fx;

// Exercise the control path without generating or processing audio.
static void CheckSweep(int rate, int block, int shift, int back)
{
  auto s = Defaults();
  s[BendOn] = 1;
  s[BendRise] = shift;
  s[BendReturn] = back;
  const int up = int(std::round(rate * .001 * shift));
  const int down = int(std::round(rate * .001 * back));
  BendEnvelope envelope;
  BendSwitch button;
  button.tap.store(true);
  for (int i = 0; i < up + down + block; ++i)
  {
    if (i % block == 0) envelope.Begin(s, rate, button.Take());
    const double position = envelope.Next();
    const double expected = i < up ? (i + 1.) / up : std::max(0., 1. - (i + 1. - up) / down);
    assert(std::abs(position - expected) < 1.e-8);
    assert(position >= 0. && position <= 1.);
  }
  assert(!envelope.Active());
  button.midi.store(true);
  envelope.Begin(s, rate, button.Take());
  for (int i = 0; i < up + block; ++i) envelope.Next();
  assert(envelope.Next() == 1.);
  button.touch.store(true);
  button.midi.store(false);
  envelope.Begin(s, rate, button.Take());
  assert(envelope.Next() == 1.);
  button.touch.store(false);
  envelope.Begin(s, rate, button.Take());
  for (int i = 0; i < down; ++i) envelope.Next();
  assert(!envelope.Active());
  button.touch.store(true);
  envelope.Begin(s, rate, button.Take());
  double before = 0.;
  for (int i = 0; i < up / 3; ++i) before = envelope.Next();
  button.touch.store(false);
  envelope.Begin(s, rate, button.Take());
  assert(std::abs(before - envelope.Next() - 1. / down) < 1.e-9);
  button.Clear();
  envelope.Begin(s, rate, button.Take());
  assert(!envelope.Active() && envelope.Next() == 0.);
  s[BendOn] = 0;
  envelope.Begin(s, rate, {true, true});
  assert(!envelope.Active());
}

int main()
{
  auto s = Defaults();
  assert(!s[BendOn] && s[BendRange] == 12 && s[BendRise] == 120 && s[BendReturn] == 180);
  for (int i = BendOn; i <= BendReturn; ++i)
    assert(std::string_view(controls[i].name).find("Sweep ") == 0);
  {
    auto values = s;
    values[BendOn] = 1;
    BendSwitch button;
    SweepMeter meter;
    assert(meter.Update(values,button,false,0) == 0);
    assert(meter.Update(values,button,true,60) == 50);
    assert(meter.Update(values,button,true,120) == 100);
    assert(meter.Update(values,button,false,210) == 50);
    assert(meter.Update(values,button,false,300) == 0);
    button.uiTap = true;
    button.tap = true;
    assert(meter.Update(values,button,false,360) == 50);
    assert(meter.Update(values,button,false,420) == 100);
    assert(meter.Update(values,button,false,600) == 0);
    assert(!button.uiTap.load() && button.Take().tap);
    button.Publish(63);
    assert(meter.Update(values,button,true,620) == 63);
    assert(meter.Update(values,button,false,638) == 63);
    button.Publish(22);
    assert(meter.Update(values,button,false,650) == 22);
    button.uiTap = true;
    assert(button.Take().tap && !button.Take().tap);
    values[BendOn] = 0;
    assert(meter.Update(values,button,false,668) == 0);
  }
  const auto route = [&](int cc) { return Route(cc,[&](int i) { return s[i]; }); };
  assert(route(4) == Pitch && route(11) == Wah && route(80) == TapInput && route(82) == BendInput);
  assert(!AvailableCC(PitchCC, BendCC, s));
  s[PitchCC] = BendCC;
  assert(route(BendCC) == Pitch); // An older mapping must still win.
  for (int interval : {-24,-12,7,12,24})
  {
    const double tuned = std::exp2(-2. / 12.);
    assert(BendRatio(-2., 0., interval, 0.) == tuned);
    assert(BendRatio(-2., 6., interval, 1.) == std::exp2((interval - 2.) / 12.));
    assert(BendRatio(0., 0., interval, .5) == std::exp2(interval / 24.));
  }
  for (int rate : {8000,44100,48000,96000,192000,384000})
    for (int block : {1,63,128,1024})
    {
      CheckSweep(rate,block,120,180);
      CheckSweep(rate,block,30,30);
      CheckSweep(rate,block,1200,1200);
    }
  std::cout << "Sweep passed: 72 timing cases, release, cancellation, MIDI conflicts and pitch ratios\n";
}
