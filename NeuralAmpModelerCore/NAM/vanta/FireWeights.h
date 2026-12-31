#pragma once
#include "../a2_fast.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>
// Adapted from the DessAmp Lab FIRE weight bridge. Copy once when the verified, identical-shape banks open.
// The audio thread interpolates only the trained weight groups in place.
// No model swap, state reset, allocation, file access or parallel output blend.
namespace nam::vanta
{
struct FirePoint
{
  float t = 0.f, f = 0.f;
};
inline bool operator==(FirePoint a, FirePoint b) noexcept
{
  return a.t == b.t && a.f == b.f;
}
struct FireRamp
{
  FirePoint start{}, end{};
  int pos = 0;
};
struct FireWeights
{
  FireWeights() = default;
  FireWeights(const FireWeights&) = delete;
  FireWeights& operator=(const FireWeights&) = delete;
  static constexpr int total = 10304;
  struct Stream
  {
    float* target;
    int start, n;
  };
  std::array<Stream, 64> spans{};
  std::array<std::array<float, total>, 4> values{};
  std::array<float, total> prior{};
  std::array<float, 8 * 64> tile{};
  FirePoint previous{};
  int pos = 0;
  bool moving = false;
  bool* cached = nullptr;
  const float* old(int i) const noexcept { return prior.data() + spans[i].start; }
  float alpha(int i) const noexcept { return float(pos + i + 1) * (1.f / 64.f); }
  void begin(FireRamp r) noexcept
  {
    moving = !(r.start == r.end);
    if (!moving)
    {
      set(r.end);
      return;
    }
    if (!(current == r.end && previous == r.start))
    {
      set(r.start);
      for (int i = 0; i < count; i++)
      {
        const auto& s = spans[i];
        std::memcpy(prior.data() + s.start, s.target, sizeof(float) * s.n);
      }
      set(r.end);
      previous = r.start;
    }
    pos = r.pos;
  }
  void finish() noexcept { moving = false; }
  int used = 0, count = 0;
  bool ready = false;
  FirePoint current{};
  void append(int n, float* dst, const float* t, const float* f, const float* both)
  {
    if (n <= 0 || n > total - used || count >= int(spans.size()) || ready)
      throw std::runtime_error("FIRE dimensions");
    const float* banks[4] = {dst, t, f, both};
    for (int j = 0; j < 4; j++)
    {
      for (int k = 0; k < n; k++)
        if (!std::isfinite(banks[j][k]))
          throw std::runtime_error("FIRE value");
      std::copy_n(banks[j], n, values[j].data() + used);
    }
    spans[count++] = {dst, used, n};
    used += n;
  }
  void seal(bool& cache)
  {
    if (used != total || ready || count == 0)
      throw std::runtime_error("FIRE incomplete");
    cached = &cache;
    ready = true;
  }
  void set(FirePoint p) noexcept
  {
    if (current == p || !ready)
      return;
    const float t = p.t, f = p.f;
    if (!(t >= 0.f && t <= 1.f && f >= 0.f && f <= 1.f))
      return;
    if ((t == 0.f || t == 1.f) && (f == 0.f || f == 1.f))
    {
      const float* v = values[int(t) + 2 * int(f)].data();
      for (int i = 0; i < count; i++)
      {
        const auto& s = spans[i];
        std::memcpy(s.target, v + s.start, sizeof(float) * s.n);
      }
    }
    else
    {
      for (int i = 0; i < count; i++)
      {
        const auto& s = spans[i];
        const float *a = values[0].data() + s.start, *b = values[1].data() + s.start;
        const float *c = values[2].data() + s.start, *d = values[3].data() + s.start;
        float* __restrict w = s.target;
        for (int j = 0; j < s.n; j++)
        {
          const float lo = a[j] + t * (b[j] - a[j]);
          const float hi = c[j] + t * (d[j] - c[j]);
          w[j] = lo + f * (hi - lo);
        }
      }
    }
    *cached = false;
    current = p;
    previous = p;
  }
};
void wireFire(FireWeights& w, nam::DSP* stock, const nam::DSP* t, const nam::DSP* f, const nam::DSP* both);
void primeFire(nam::DSP& dsp, const double* params);
// A conditioned A2 produces a small steady DC value even on exact digital
// zero. Once its complete finite receptive field is silent, hold that value
// during knob travel. The existing DC blocker then sees no artificial note.
// Keep every nonzero sample, even the first one after a long pause.
struct FireRest
{
  static constexpr int memory = 6347;
  int quiet = memory, travel = 0;
  bool hold = false, seen = false;
  double last = 0., offset = 0.;
  template <class Sample>
  void process(const Sample* input, Sample* out, int n, bool moving) noexcept
  {
    if (moving)
      travel = memory + n;
    for (int i = 0; i < n; ++i)
    {
      if (input[i] == Sample(0))
        quiet = std::min(memory, quiet + 1);
      else
        quiet = 0;
      if (quiet < memory)
        hold = false;
      else if (seen && travel)
        hold = true;
      if (travel)
        --travel;
      if (hold)
      {
        offset = double(out[i]) - last;
        out[i] = Sample(last);
      }
      else
      {
        if (offset != 0.)
        {
          out[i] = Sample(double(out[i]) - offset);
          offset *= .9992;
          if (std::abs(offset) < 1.e-12)
            offset = 0.;
        }
        last = double(out[i]);
      }
      seen = true;
    }
  }
};
struct FireMotion
{
  FireRamp cmd{};
  void jump(FirePoint p) noexcept { cmd = {p, p, 0}; }
  int limit(int wanted) const noexcept { return std::min(wanted, 64 - cmd.pos); }
  FireRamp advance(FirePoint p, int frames) noexcept
  {
    // One target per 64 frames, independent of host slice size. The native
    // layer evaluates the whole ramp, including the first and final samples.
    if (!cmd.pos)
    {
      const float step = 1.f / 96.f;
      auto go = [&](float a, float b) { return std::abs(b - a) <= step ? b : a + std::copysign(step, b - a); };
      cmd.end = {go(cmd.start.t, p.t), go(cmd.start.f, p.f)};
    }
    const auto now = cmd;
    if (!(cmd.start == cmd.end))
    {
      cmd.pos += frames;
      if (cmd.pos >= 64)
        jump(cmd.end);
    }
    return now;
  }
};
} // namespace nam::vanta
