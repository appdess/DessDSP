#pragma once
// Mono rate bridge adapted from DessAmp Lab. No allocations or filter design on the audio thread.
// The low rate defines the anti-alias limit in both directions. 48 kHz is a
// direct path in the caller, including at a change of host block size.
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <vector>
namespace nam::vanta::rate
{
class Kernel
{
  static constexpr unsigned Half = 20, Phases = 512, Capacity = Half * 32;
  static constexpr double pi = 3.14159265358979323846;
  using Whole = std::uint64_t;
  std::array<double, Capacity * 2> history{};
  std::vector<double> coeff;
  Whole step = 0, base = 1, phase = 0;
  unsigned index = 0, len = 0;
  static double i0(double v)
  {
    double sum = 1., term = 1.;
    for (int k = 1; k <= 25; k++)
    {
      term *= v * v / (4. * k * k);
      sum += term;
    }
    return sum;
  }

public:
  void reset(Whole input, Whole output)
  {
    step = input;
    base = output;
    phase = 0;
    const auto low = std::min(input, output);
    const unsigned h = unsigned((Half * input + low - 1) / low);
    len = 2 * h;
    assert(len <= Capacity);
    coeff.resize((Phases + 1) * len);
    const double bw = .828 * double(low) / double(input), beta = 8.6, norm = 1. / i0(beta);
    for (unsigned p = 0; p <= Phases; p++)
    {
      double* taps = coeff.data() + p * len;
      double sum = 0.;
      for (unsigned j = 0; j < len; j++)
      {
        const double t = double(j) - h + double(p) / Phases, v = t / h;
        const double sinc = std::abs(t) < 1.e-12 ? bw : std::sin(pi * bw * t) / (pi * t);
        const double w = i0(beta * std::sqrt(std::max(0., 1. - v * v))) * norm;
        taps[j] = w * sinc;
        sum += taps[j];
      }
      for (unsigned j = 0; j < len; j++)
        taps[j] /= sum;
    }
    history.fill(0.);
    index = 0;
  }
  void clear() noexcept
  {
    history.fill(0.);
    index = 0;
    phase = 0;
  }
  double delay() const noexcept { return len * .5; }
  void push(double x) noexcept
  {
    index = index ? index - 1 : len - 1;
    history[index] = history[index + len] = std::isfinite(x) ? x : 0.;
  }
  bool ready() const noexcept { return phase < base; }
  void next() noexcept
  {
    assert(phase >= base);
    phase -= base;
  }
  double pop() noexcept
  {
    assert(phase < base);
    const Whole r = phase * Phases;
    const auto i = unsigned(r / base);
    phase += step;
    const double* x = history.data() + index;
    const double* a = coeff.data() + len * i;
    const double* b = a + len;
    const double v = double(r - Whole(i) * base) / double(base);
    // Four-way accumulation retains precision and avoids a serial dependency.
    double s = 0., t = 0., u = 0., w = 0.;
    unsigned j = 0;
    if (v == 0.)
    {
      for (; j + 3 < len; j += 4)
      {
        s += a[j] * x[j];
        t += a[j + 1] * x[j + 1];
        u += a[j + 2] * x[j + 2];
        w += a[j + 3] * x[j + 3];
      }
      for (; j < len; j++)
        s += a[j] * x[j];
    }
    else
    {
      for (; j + 3 < len; j += 4)
      {
        s += (a[j] + v * (b[j] - a[j])) * x[j];
        t += (a[j + 1] + v * (b[j + 1] - a[j + 1])) * x[j + 1];
        u += (a[j + 2] + v * (b[j + 2] - a[j + 2])) * x[j + 2];
        w += (a[j + 3] + v * (b[j + 3] - a[j + 3])) * x[j + 3];
      }
      for (; j < len; j++)
        s += (a[j] + v * (b[j] - a[j])) * x[j];
    }
    return (s + t) + (u + w);
  }
};
template <int Max>
class Bridge
{
  static constexpr int Internal = Max * 6 + 2;
  static constexpr std::uint64_t Core = 48000000000ULL;
  Kernel in, out;
  std::array<double, Internal> src{}, dst{};
  double ratio = 1.;
  // The number of internal samples generated through host frame N is
  // ceil(N*Core/Host). Output frame n needs sample floor(n*Core/Host),
  // always available after processing n+1 inputs.
  std::uint64_t rate = Core;
  unsigned consumed = 0;

public:
  void Reset(double host, int maximum)
  {
    assert(host >= 8000. && host <= 768000. && maximum == Max);
    rate = std::uint64_t(std::llround(host * 1000000.));
    ratio = double(rate) / double(Core);
    in.reset(rate, Core);
    out.reset(Core, rate);
    consumed = 0;
    src.fill(0.);
    dst.fill(0.);
  }
  void clear() noexcept
  {
    in.clear();
    out.clear();
    consumed = 0;
  }
  int latency(double coreFrames) const noexcept
  {
    return int(std::lround(in.delay() + (coreFrames + out.delay()) * ratio));
  }
  template <class Process>
  void ProcessBlock(double** x, double** y, int n, Process&& fn)
  {
    assert(n >= 0 && n <= Max);
    int m = 0;
    for (int i = 0; i < n; ++i)
    {
      in.push(x[0][i]);
      while (in.ready())
      {
        assert(m < Internal);
        src[m++] = in.pop();
      }
      in.next();
    }
    double* a = src.data();
    double* b = dst.data();
    if (m)
      fn(&a, &b, m);
    // Consume every core sample, producing only the host frames requested.
    // Fractional frames held over from a previous block are evaluated before
    // pushing the next core sample into the output ring.
    int i = 0;
    for (int k = 0; k < n; k++)
    {
      while (!consumed || !out.ready())
      {
        if (consumed)
          out.next();
        assert(i < m);
        out.push(dst[i++]);
        consumed = 1;
      }
      y[0][k] = out.pop();
    }
    // Downsampling into a slow host occasionally leaves one extra input
    // sample that is earlier than the start of the next output frame.
    while (i < m)
    {
      assert(!out.ready());
      out.next();
      out.push(dst[i++]);
      consumed = 1;
    }
  }
};
} // namespace nam::vanta::rate
