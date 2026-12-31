#pragma once

#include <algorithm>
#include <cmath>

namespace dessamp::fx
{
// An input coupling capacitor, two selectable feedback corners, parallel
// clean feed, soft clipper, tone shelf and output level. In the pre chain
// only. The filter following the clipper runs at four times the host rate.
class Overdrive
{
public:
  void prepare(double rate)
  {
    const auto pole = [&](double hz, double fs) { return 1. - std::exp(-6.283185307179586 * hz / fs); };
    coupling = pole(34.,rate);
    full = pole(255.,rate);
    tight = pole(710.,rate);
    tone = pole(1460.,rate);
    treble = pole(std::min(8900.,rate*.22),4.*rate);
    clear();
  }
  void clear() { input = body = last = lp1 = lp2 = low = 0.; }
  double tick(double x, double drive, double color, double level, double cut)
  {
    input += coupling * (x - input);
    x -= input;
    body += (full + cut * (tight - full)) * (x - body);
    const double gain = 1.6 + drive * (.38 + drive * .16);
    const double edge = (x - body) * (gain / .31);
    // Interpolate the feedback signal through the nonlinearity. Keep
    // both recovery poles hot before returning to the host sample rate.
    const double step = (edge - last) * .25;
    for (int j = 0; j < 4; ++j)
    {
      last += step;
      const double clipped = .31 * last / std::sqrt(1. + last * last);
      lp1 += treble * (clipped - lp1);
      lp2 += treble * (lp1 - lp2);
    }
    last = edge;
    const double y = lp2 + .49 * x;
    low += tone * (y - low);
    const double shelf = .18 + .133 * color;
    return (low + shelf * (y - low)) * (.024 * level * level);
  }
private:
  double input = 0., body = 0., last = 0., lp1 = 0., lp2 = 0., low = 0.;
  double coupling = 0., full = 0., tight = 0., tone = 0., treble = 0.;
};
} // namespace dessamp::fx
