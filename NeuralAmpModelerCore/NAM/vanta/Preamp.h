#pragma once

#include "Circuit.h"

namespace nam::vanta
{
enum Channel { Green, Blue, Red };
enum Control { Gain, Low, Mid, High, Volume, Presence, Resonance, Count };
using Knobs = std::array<double, Count>; // Panel scale, 0 to 10.
using Settings = std::array<Knobs, 3>;
// Recorded panel positions, in channel order. Keep the unrounded values used by the player.
inline constexpr Settings kDefault{{
  {0.9537149234693882, 4.3, 3.7116350446428577, 5.7, 3.2, 6.5599888392857135, 3.0},
  {4.190959821428572, 5.5, 5.466378348214285, 5.885044642857142, 2.0, 6.09765625, 6.088867187500002},
  {5.639369419642852, 6.683872767857144, 3.6948939732142865, 6.9776785714285685, 2.7, 7.266741071428569, 6.592912946428571}
}};
inline constexpr Knobs kBlueBoost{6.352371651785714, 5.5, 5.0, 5.885044642857142, 2.0, 6.09765625, 6.088867187500002};

// 7700254000 Rev B, sheet 1. The potentiometers are part of the nodal
// solve, including wiper loading. The tone networks are driven by V3B
// or V6B. The output is the volume wiper loaded by the send divider.
struct Tone
{
  Passive<4> filter;

  void set(double fs, int channel, const Knobs& k) noexcept
  {
    const bool green = channel == Green, red = channel == Red;
    Network<9, 4> n(fs);
    n.drive(1, .6 + (green ? 0. : 43.)); // follower Zout + R38 / R43
    n.r(1, 2, green ? 100. : 47.);
    n.c(1, 3, green ? 250.e-12 : 470.e-12);
    n.c(2, 4, red ? 47.e-9 : 100.e-9);
    n.c(2, 5, 22.e-9);
    if (!green)
    {
      n.r(1, 6, red ? 33. : 43.);
      n.c(6, 0, 10.e-9);
    }
    const double high = .1 * k[High];
    n.r(3, 7, 250. * (1. - high));
    n.r(7, 4, 250. * high);
    const double bass = (red ? 1000. : 250.) * pot(.1 * k[Low], red ? .10 : .15);
    const double middle = 2.5 * k[Mid];
    // R13 has its CW pin strapped to its wiper on the S revision.
    n.r(4, 5, bass + (red ? 0. : 25. - middle));
    n.r(5, 0, middle);
    const double volume = 1000. * pot(.1 * k[Volume], .30);
    n.r(7, 8, 1000. - volume);
    n.r(8, 0, volume);
    n.r(8, 0, parallel(10000., 680. + 330.));
    filter.set(n, 8);
  }
  double process(double x) noexcept { return filter.process(x); }
};

struct Preamp
{
  Triode<4> input;
  Triode<7> gain;
  Triode<4> third, fourth, fifth, sixth;
  Triode<3> follower;
  Tone tone;
  Triode<4> send;
  Triode<4> recovery;
  int channel = 0;
  double rate = 0.;

  void prepare(double fs, int ch, const Knobs& knobs)
  {
    rate = fs;
    channel = ch;
    const bool green = ch == Green, red = ch == Red;
    // W and X rails. V1B feeds ONE. The coax jumper at the vacant
    // C13 pad takes TWO from V1A / C16, sharing the THREE input.
    input.prepare(297., 220., green ? 1.5 : 1.8, 1.e-6);
    Network<4, 4> first(fs);
    if (green) first.drive(1, 10.);
    else
    {
      first.drive(4, 10.);
      first.r(4, 0, 1000.);
      first.c(4, 0, 39.e-12);
      first.r(4, 1, 68.);
    }
    input.connect(first);

    gain.prepare(297., 100., red ? 1.8 : 1.5, red ? 1.e-6 : 22.e-6);
    setGain(knobs[Gain]);

    if (red)
    {
      // V4B, R65 is 5.1k on this revision. C26 is across its plate.
      third.prepare(297., 100., 5.1);
      Network<4, 4> v4b(fs);
      v4b.drive(4, gain.impedance + 470.);
      v4b.c(4, 1, 1.e-9);
      v4b.r(1, 0, 820.);
      v4b.c(2, 0, 1.e-9);
      third.connect(v4b);

      fourth.prepare(341., 220., 1.8, 1.e-6);
      Network<5, 4> v5a(fs);
      v5a.drive(4, third.impedance);
      v5a.c(4, 5, 22.e-9);
      v5a.r(5, 0, 330.);
      v5a.r(5, 1, 220.);
      fourth.connect(v5a);

      fifth.prepare(341., 220., 2.2);
      Network<4, 4> v5b(fs);
      v5b.drive(4, fourth.impedance + 1000.);
      v5b.c(4, 1, 22.e-9);
      v5b.r(1, 0, 100.);
      fifth.connect(v5b);

      // V6A has local plate-to-grid feedback via C37/R72.
      sixth.prepare(341., 100., 2.2);
      Network<5, 4> v6a(fs);
      v6a.drive(4, fifth.impedance + 1000.);
      v6a.c(4, 1, 22.e-9);
      v6a.r(1, 0, 1000.);
      v6a.r(1, 5, 1000.);
      v6a.c(5, 2, 22.e-9);
      sixth.connect(v6a);
    }
    else
    {
      third.prepare(297., 100., 1.5);
      Network<5, 4> v2b(fs);
      v2b.drive(4, gain.impedance);
      v2b.c(4, 5, 4.7e-9); // C35
      v2b.r(5, 1, 390.);
      if (green) v2b.r(1, 0, 68.); // K2B NC
      else v2b.r(5, 0, 100.); // K2B NO. R80 + R35 return the grid to ground, R56 is absent.
      v2b.c(2, 0, 270.e-12);
      third.connect(v2b);

      fourth.prepare(341., 100., 1.5, 22.e-6); // C62 across R37
      Network<4, 4> v3a(fs);
      v3a.drive(4, third.impedance + 390.);
      v3a.c(4, 1, 3.3e-9);
      v3a.r(1, 0, 180.);
      fourth.connect(v3a);
    }

    // DC-coupled cathode followers. R60 / R76 are AC bypassed.
    const double top = red ? 560. : 430., bottom = red ? 330. : 430.;
    const double series = red ? 220. : 150.;
    const double vdc = (red ? sixth.plateDC : fourth.plateDC) * (bottom + series) / (top + bottom + series);
    follower.prepare(341., 0., 100., 0., vdc);
    Network<4, 3> buffer(fs);
    buffer.drive(1, top + (red ? sixth.impedance : fourth.impedance));
    buffer.r(1, 4, series);
    buffer.r(4, 0, bottom);
    buffer.c(4, 0, .22e-6);
    follower.connect(buffer, true);
    tone.filter.state.h.fill(0.);
    tone.set(fs, ch, knobs);

    // V7A send buffer and V7B recovery, with the loop normalled through.
    // Use the 113 V cathode test point for the bootstrapped grid bias.
    send.prepare(341., 0., 101.5, 0., 111.5);
    Network<6, 4> v7a(fs);
    v7a.drive(4, parallel(680., 330.));
    v7a.c(4, 6, 10.e-9);
    v7a.r(6, 1, 10.);
    v7a.r(6, 5, 1000.);
    v7a.r(3, 5, 1.5);
    v7a.r(5, 0, 100.);
    v7a.c(3, 5, 22.e-6);
    send.connect(v7a, true, true);
    recovery.prepare(341., 68., 3.3, 3.3e-9);
    Network<5, 4> v7b(fs);
    v7b.drive(4, .6);
    v7b.c(4, 5, .68e-6);
    v7b.r(5, 0, parallel(100., 220.));
    v7b.r(5, 1, 10.);
    recovery.connect(v7b);
  }

  void setGain(double value) noexcept
  {
    Network<9, 7> n(rate);
    n.drive(4, input.impedance);
    if (channel == Green)
    {
      // ONE, R24 paralleled by C11/R22 into R23 and R1.
      n.c(4, 5, 4.7e-9);
      n.r(5, 6, 330.);
      n.c(5, 7, 220.e-12);
      n.r(7, 6, 220.);
      n.r(6, 0, 33.);
      const double w = 250. * pot(.1 * value, .3);
      n.r(6, 1, 250. - w);
      n.r(1, 0, parallel(w, 500.));
    }
    else
    {
      n.r(4, 5, 68.);
      n.c(5, 0, 830.e-12); // C33 + C34
      n.c(4, 6, 470.e-12); // C16
      n.r(6, 0, 1000.);
      if (channel == Blue)
      {
        n.r(6, 0, 1000.); // R11 load
        n.r(6, 7, 10.);
        const double w = 250. * pot(.1 * value, .3);
        n.r(7, 1, 250. - w);
        n.c(7, 1, 4.7e-9); // C68, across the high side of R6
        n.r(1, 0, parallel(w, 500.));
      }
      else
      {
        n.r(6, 0, 260.); // R25 + R6 load
        const double w = 1000. * pot(.1 * value, .05);
        n.r(6, 7, 1000. - w);
        n.c(6, 7, 1.e-9); // C15
        n.r(7, 0, parallel(w, 1000.));
        n.r(7, 1, 480.);  // R61 and R62
      }
    }
    gain.connect(n);
  }

  // Optional test points for offline comparison with the service sheet.
  template <bool Probe = false>
  double process(double x, double* tp = nullptr) noexcept
  {
    x = input.process(x);
    if constexpr (Probe) tp[0] = x;
    x = gain.process(x);
    if constexpr (Probe) tp[1] = x;
    x = third.process(x);
    if constexpr (Probe) tp[2] = x;
    x = fourth.process(x);
    if constexpr (Probe) tp[3] = x;
    if (channel == Red)
    {
      x = fifth.process(x);
      if constexpr (Probe) tp[4] = x;
      x = sixth.process(x);
      if constexpr (Probe) tp[5] = x;
    }
    x = follower.process(x);
    if constexpr (Probe) tp[6] = x;
    x = tone.process(x);
    if constexpr (Probe) tp[7] = x;
    x = send.process(x * (330. / 1010.));
    if constexpr (Probe) tp[8] = x;
    x = recovery.process(x);
    if constexpr (Probe) tp[9] = x;
    return x;
  }
};
} // namespace nam::vanta
