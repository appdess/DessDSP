#pragma once

#include <algorithm>
#include <cmath>

namespace dessamp::cabinet
{
// Two independent 12 dB/octave Butterworth sections after the mic. The
// bypass path is exact. Each prepared IR owns its own integrator history.
struct Cuts
{
  struct Settings
  {
    bool low = false, high = false;
    double lowHz = 80., highHz = 9000.;
  };
  struct Section
  {
    double g = 0., mix = 0., s1 = 0., s2 = 0.;
    static double warp(double rate, double hz)
    {
      return std::tan(3.141592653589793 * std::clamp(hz / rate, .00001, .475));
    }
    void reset(double coefficient, bool on)
    {
      s1 = s2 = 0.;
      g = coefficient;
      mix = on ? 1. : 0.;
    }
    double tick(double input, double coefficient, bool on, bool highPass, double smooth)
    {
      if (!on && !mix) return input;
      if (!mix) g = coefficient;
      g += smooth * (coefficient - g);
      mix += smooth * (double(on) - mix);
      if (std::abs(double(on) - mix) < 1.e-7) mix = double(on);
      if (!mix) { s1 = s2 = 0.; return input; }
      constexpr double qInv = 1.414213562373095;
      const double band = (s1 + g * (input - s2)) / (1. + g * (g + qInv));
      const double low = s2 + g * band;
      s1 = 2. * band - s1;
      s2 = 2. * low - s2;
      if (std::abs(s1) < 1.e-25) s1 = 0.;
      if (std::abs(s2) < 1.e-25) s2 = 0.;
      const double wet = highPass ? input - qInv * band - low : low;
      return input + mix * (wet - input);
    }
  };
  static double responseDB(double rate, double hz, const Settings& p)
  {
    const double f = Section::warp(rate, hz);
    const auto loss = [](double ratio) {
      const double r2 = ratio * ratio;
      return -10. * std::log10(1. + r2 * r2);
    };
    return (p.low ? loss(Section::warp(rate, p.lowHz) / f) : 0.)
         + (p.high ? loss(f / Section::warp(rate, p.highHz)) : 0.);
  }
  template <class Sample>
  void process(Sample* mono, int count, double rate, const Settings& p)
  {
    if (!mono || count <= 0 || !std::isfinite(rate) || rate < 8000.) return;
    if (!fresh && !p.low && !p.high && !hp.mix && !lp.mix) return;
    const double h = Section::warp(rate, p.lowHz);
    const double l = Section::warp(rate, p.highHz);
    if (fresh)
    {
      hp.reset(h, p.low);
      lp.reset(l, p.high);
      fresh = false;
    }
    const double smooth = 1. - std::exp(-1. / (.004 * rate));
    for (int i = 0; i < count; ++i)
    {
      const double y = hp.tick(mono[i], h, p.low, true, smooth);
      mono[i] = static_cast<Sample>(lp.tick(y, l, p.high, false, smooth));
    }
  }
private:
  Section hp, lp;
  bool fresh = true;
};
} // namespace dessamp::cabinet
