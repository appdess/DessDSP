#pragma once

#include "Fire.h"

namespace nam::vanta
{
// Maintain a fixed host latency across the circuit, neural and bypass paths.
// Only transitions run both heads, for the fill time plus a 5 ms crossfade.
class HeadBank
{
  struct Alignment
  {
    std::array<double, 768> ring{};
    int pos = 0, delay = 0;
    void reset(int count)
    {
      pos = 0;
      delay = count;
      ring.fill(0.);
    }
    double tick(double x) noexcept
    {
      if (!delay) return x;
      const double out = ring[pos];
      ring[pos] = x;
      if (++pos >= delay) pos = 0;
      return out;
    }
  };
  Engine mValve;
  std::unique_ptr<Fire> mFire;
  Alignment mValveDelay, mFireDelay, mDry;
  int mLatency = 0, mLastValve = Red, mWaiting = 0;
  bool mFirst = true, mLastTarget = false;
  double mFade = 0., mWet = 1., mStep = 0.;
  static constexpr int block = 64;
  // Fixed post-model calibration (+5.5 dB) from the owner's common DI and
  // SHFLD Mix. This leaves input sensitivity and the FIR's bank pad alone.
  static constexpr double kFireLevel = 1.8836490894898008;
  static double rate(double fs) noexcept
  {
    return std::isfinite(fs) ? std::clamp(fs, 8000., 768000.) : 48000.;
  }

public:
  void load(const std::filesystem::path& path) { mFire = std::make_unique<Fire>(path); }
  bool hasFire() const { return bool(mFire); }
  static int latency(double fs) noexcept
  {
    return std::max(Engine::latency(rate(fs)), Fire::latency(rate(fs)));
  }
  void prepare(double fs, const Settings& initial, int channel)
  {
    fs = rate(fs);
    mLastValve = channel == kFire ? Red : std::clamp(channel, 0, 2);
    mValve.prepare(fs, initial, mLastValve);
    if (mFire) mFire->prepare(fs);
    mLatency = latency(fs);
    mValveDelay.reset(mLatency - Engine::latency(fs));
    mFireDelay.reset(mLatency - Fire::latency(fs));
    mDry.reset(mLatency);
    mStep = 1. / (.005 * fs);
    mWaiting = 0;
    mFirst = true;
  }

  void process(const double* input, double* output, int frames, const Settings& settings,
               const Knobs& fire, int channel, bool enabled, const double* dryScale = nullptr)
  {
    if (channel == kFire && !hasFire()) enabled = false;
    const bool target = channel == kFire && hasFire();
    const double dest = target ? 1. : 0.;
    if (!target && channel >= 0 && channel < 3) mLastValve = channel;
    if (mFirst)
    {
      mFade = dest;
      mWet = enabled ? 1. : 0.;
      if (target) mFire->restart(fire);
      else mValve.restart(settings, mLastValve);
      mFirst = false;
    }
    else if (mFade == dest) mWaiting = 0;
    // A callback can end exactly at the end of the fill. Restart only on
    // a target change, otherwise the next block would refill indefinitely.
    else if (target != mLastTarget && (mFade == 0. || mFade == 1.))
    {
      if (target)
      {
        mFireDelay.reset(mFireDelay.delay);
        mFire->restart(fire);
      }
      else
      {
        mValveDelay.reset(mValveDelay.delay);
        mValve.restart(settings, mLastValve);
      }
      mWaiting = mLatency;
    }
    mLastTarget = target;
    std::array<double, block> source{}, circuit{}, neural{};
    for (int base = 0; base < frames; base += block)
    {
      const int n = std::min(frames - base, block);
      const bool valves = !target || mFade < 1.;
      const bool model = target || mFade > 0.;
      for (int j = 0; j < n; ++j)
      {
        const double x = input[base + j];
        source[j] = std::isfinite(x) ? std::clamp(x, -8., 8.) : 0.;
      }
      if (valves) mValve.process(source.data(), circuit.data(), n, settings, mLastValve, true);
      if (model) mFire->process(source.data(), neural.data(), n, fire);
      for (int j = 0; j < n; ++j)
      {
        if (mWaiting) --mWaiting;
        else mFade = std::clamp(mFade + (target ? mStep : -mStep), 0., 1.);
        const double a = valves ? mValveDelay.tick(circuit[j]) : 0.;
        const double b = model ? mFireDelay.tick(kFireLevel * neural[j]) : 0.;
        // Scale before aligning the dry tap so the last already queued
        // samples cannot spill an amp-specific boost into bypass.
        const double dry = mDry.tick(dryScale ? source[j] * dryScale[base+j] : source[j]);
        const double mixed = (1. - mFade) * a + mFade * b;
        mWet = std::clamp(mWet + (enabled ? mStep : -mStep), 0., 1.);
        output[base + j] = dry + mWet * (mixed - dry);
      }
    }
  }
};
} // namespace nam::vanta
