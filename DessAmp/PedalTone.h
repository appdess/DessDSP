#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace dessamp::fx
{
// Normalize the dry and wet coefficients for decorrelated signals. This preserves
// the existing wet-to-dry ratio and both endpoints, including exact bypass.
inline double EqualPower(double dry, double wet, double mix)
{
  const double inv = 1.-mix;
  return (inv*dry + mix*wet) / std::sqrt(inv*inv+mix*mix);
}

// Feed-forward compressor with a soft knee, fixed release and parallel dry path.
// No lookahead: bypass and blend remain phase aligned with the live input.
struct Compressor
{
  void Configure(double sr, double amount, double attack, double makeup)
  {
    rise = 1 - std::exp(-1000 / (attack * sr));
    release = 1 - std::exp(-10 / sr);
    threshold = -6 - .34 * amount;
    slope = .008 * amount;
    output = std::pow(10., makeup / 20.);
  }

  double Tick(double input)
  {
    const double level = std::abs(input);
    envelope += (level > envelope ? rise : release) * (level-envelope);
    if (envelope < 1.e-14) envelope = 0;
    return input * Gain(envelope);
  }

  double Gain(double level) const
  {
    const double over = 20 * std::log10(std::max(1.e-9, level)) - threshold;
    const double reduction = over < -3 ? 0 : over > 3 ? over : (over+3)*(over+3)/12;
    return output * std::pow(10., -slope*reduction/20.);
  }
  double envelope = 0;
private:
  double rise = 0, release = 0, threshold = 0, slope = 0, output = 1;
};

// One set of coefficients for both channels, separate integrator state.
// The peaking stage has unity gain at both ends and Q = 1 at the center.
class ToneEQ
{
  struct Section
  {
    double b = 0, l = 0;
    double Tick(double input, double g, double k, double mixBand, double mixLow, double mixDry)
    {
      const double band = (b + g*(input-l)) / (1 + g*(g+k));
      const double low = l + g*band;
      b = 2*band-b;
      l = 2*low-l;
      return mixDry*input + mixBand*band + mixLow*low;
    }
  };
  std::array<std::array<Section,3>,2> stages{};
  std::array<double,4> coeff{}, target{};
public:
  void Clear() { stages = {}; coeff = target; }
  void Configure(double sr, double low, double freq, double db, double high)
  {
    const auto warp = [sr](double hz) { return std::tan(3.141592653589793*std::min(.45, hz/sr)); };
    target = {warp(low), warp(freq), std::pow(10., db/40.), warp(high)};
  }
  void Advance(double smooth)
  {
    for (int i = 0; i < 4; ++i) coeff[i] += smooth * (target[i]-coeff[i]);
  }
  // Magnitude of the three settled state-variable sections at one digital frequency.
  // Used by the editor preview. The audio path works directly on the states below.
  double Magnitude(double sr, double hz) const
  {
    const double w = std::tan(3.141592653589793*hz/sr);
    const double h=w/target[0], b=w/target[1], a=target[2], l=w/target[3];
    const double d=(1-b*b)*(1-b*b);
    return std::sqrt(h*h*h*h/(1+h*h*h*h)*(d+b*b*a*a)/(d+b*b/(a*a))/(1+l*l*l*l));
  }
  double Tick(int ch, double x)
  {
    auto& filters = stages[ch];
    constexpr double k = 1.414213562373095;
    x = filters[0].Tick(x, coeff[0], k, -k, -1, 1);
    const double a = coeff[2];
    x = filters[1].Tick(x, coeff[1], 1/a, a-1/a, 0, 1);
    return filters[2].Tick(x, coeff[3], k, 0, 1, 0);
  }
};

// Stereo feedback delay network. The orthogonal Householder matrix preserves
// energy, and each line's gain falls by 60 dB in the selected decay time.
// Pre-diffusion reduces the metallic first reflections of sparse input.
class Ambience
{
  struct Line
  {
    std::vector<double> data;
    int pos = 0, used = 0;
    void Prepare(int samples) { data.assign(samples+1, 0); Clear(); }
    void Clear() { pos = used = 0; }
    double Read(int delay) const
    {
      if (delay > used) return 0;
      const int i = pos-delay;
      return data[i < 0 ? i+static_cast<int>(data.size()) : i];
    }
    void Push(double x)
    {
      data[pos] = x;
      if (++pos == static_cast<int>(data.size())) pos = 0;
      if (used < static_cast<int>(data.size())) ++used;
    }
    double Diffuse(double x, int length, double g)
    {
      const double y = Read(length)-g*x;
      Push(x+g*y);
      return y;
    }
  };
  std::array<Line,8> lines;
  std::array<Line,2> pre;
  std::array<Line,6> diffusers;
  std::array<int,8> lengths{};
  std::array<int,6> diffusion{};
  std::array<double,8> filtered{}, feedback{};
  double sampleRate = 48000, absorb = 0, spread = 0;
  bool plate = false;
public:
  void Prepare(double rate)
  {
    sampleRate = rate;
    for (auto& line : lines) line.Prepare(int(rate*.06)+2);
    for (auto& line : pre) line.Prepare(int(rate*.15)+2);
    constexpr double delayMs[] = {2.31, 3.73, 7.19, 2.71, 4.13, 6.37};
    for (int i = 0; i < 6; ++i)
    {
      diffusion[i] = static_cast<int>(std::lround(delayMs[i]*.001*rate));
      diffusers[i].Prepare(diffusion[i]);
    }
    Clear();
  }
  void Clear()
  {
    for (auto& l : lines) l.Clear();
    for (auto& l : pre) l.Clear();
    for (auto& l : diffusers) l.Clear();
    filtered = {};
  }
  void Configure(bool isPlate, double decay, double damping)
  {
    constexpr double ms[] = {17.11, 19.73, 23.41, 27.53, 31.13, 34.93, 39.67, 43.03};
    plate = isPlate;
    spread = plate ? .72 : .57;
    const double hz = (plate ? 15500 : 11500) * std::exp2(-.04*damping);
    absorb = 1 - std::exp(-6.283185307179586*hz/sampleRate);
    for (int i = 0; i < 8; ++i)
    {
      lengths[i] = static_cast<int>(std::lround(ms[i]*(plate ? .00129 : .001)*sampleRate));
      feedback[i] = std::pow(.001, lengths[i] / (decay * sampleRate));
    }
  }

  void Tick(double& left, double& right, bool stereo, double wet, double delayMs)
  {
    const int delay = static_cast<int>(delayMs*sampleRate*.001+.5);
    double source[2] = {left, right};
    for (int ch = 0; ch < 2; ++ch)
    {
      double x = delay ? pre[ch].Read(delay) : source[ch];
      pre[ch].Push(source[ch]);
      for (int j = ch*3; j < ch*3+3; ++j) x = diffusers[j].Diffuse(x, diffusion[j], spread);
      source[ch] = x;
    }
    double sum = 0, l = 0, r = 0;
    for (int i = 0; i < 8; ++i)
    {
      const double x = lines[i].Read(lengths[i]);
      filtered[i] += absorb * (x-filtered[i]);
      if (std::abs(filtered[i]) < 1.e-18) filtered[i] = 0;
      sum += filtered[i];
      l += i&2 ? -x : x;
      r += i&4 ? -x : x;
    }
    for (int i = 0; i < 8; ++i)
    {
      const double input = (i&2 ? -.5 : .5)*source[i&1];
      lines[i].Push(input + (filtered[i] - .25*sum)*feedback[i]);
    }
    const double a = .35*l + .24*source[0], b = .35*r + .24*source[1];
    left = EqualPower(left, stereo ? a : (a+b)*.5, wet);
    right = EqualPower(right, b, wet);
  }
};
} // namespace dessamp::fx
