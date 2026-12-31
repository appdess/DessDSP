#pragma once

#include "Power.h"

namespace nam::vanta
{
// Polyphase, linear phase 2:1 converter. The even phase is a pure delay.
// The odd phase uses the nonzero taps of a Blackman-windowed half band.
// Both paths decimate on even frames, for exact integer host latency.
template <int N>
class HalfBand
{
  static_assert(N % 2 == 0);
  struct History
  {
    std::array<double, N> x{};
    void push(double a) noexcept
    {
      for (int i = N - 1; i > 0; --i) x[i] = x[i - 1];
      x[0] = a;
    }
  };
  History mUp, mEven, mOdd;
  std::array<double, N> mFilter{};

  double phase(const History& h) const noexcept
  {
    double y = 0.;
    for (int i = 0; i < N / 2; ++i) y += mFilter[i] * (h.x[i] + h.x[N - i - 1]);
    return y;
  }

public:
  void clear() noexcept { mUp = mEven = mOdd = {}; }
  void prepare()
  {
    clear();
    constexpr double pi = 3.14159265358979323846;
    double sum = 0.;
    for (int i = 0; i < N; ++i)
    {
      const double x = (2 * i + 1 - N) * pi, window = .42 + .5 * std::cos(x / N) + .08 * std::cos(2. * x / N);
      mFilter[i] = window * 2. * std::sin(.5 * x) / x;
      sum += mFilter[i];
    }
    for (auto& f : mFilter) f /= sum;
  }

  template <class Processor>
  double process(double x, Processor&& fn) noexcept
  {
    mUp.push(x);
    mEven.push(fn(mUp.x[N / 2]));
    const double y = .5 * (mEven.x[N / 2] + phase(mOdd));
    mOdd.push(fn(phase(mUp)));
    return y;
  }
};

class Engine
{
  struct Voice
  {
    Preamp pre;
    Power power;
    Knobs knobs;
    void prepare(double rate, int channel, const Knobs& initial)
    {
      knobs = initial;
      pre.prepare(rate, channel, knobs);
      power.prepare(rate, knobs);
    }

    void adjust(const Knobs& target, double step) noexcept
    {
      if (knobs == target) return;
      const auto before = knobs;
      for (int i = 0; i < Count; ++i)
      {
        const double delta = target[i] - before[i];
        knobs[i] = std::abs(delta) < .0001 ? target[i] : before[i] + step * delta;
      }
      if (before[Gain] != knobs[Gain]) pre.setGain(knobs[Gain]);
      if (before[Volume] != knobs[Volume] || before[High] != knobs[High] ||
          before[Mid] != knobs[Mid] || before[Low] != knobs[Low]) pre.tone.set(pre.rate, pre.channel, knobs);
      if (before[Presence] != knobs[Presence] || before[Resonance] != knobs[Resonance]) power.setFeedback(knobs);
    }

    double process(double x) noexcept
    {
      const double out = power.process(pre.process(x));
      return knobs[Gain] == 0. || knobs[Volume] == 0. ? 0. : out;
    }
  };

  static constexpr int kFirst = 32, kSecond = 16, kInterval = 8;
  static constexpr int kMaxDelay = kFirst + kSecond / 2;
  HalfBand<kFirst> mOuter;
  HalfBand<kSecond> mInner;
  std::array<Voice, 3> mVoices{}, mSilent{};
  std::array<double, kMaxDelay> mDry{};
  double mFade = 0., mWet = 1., mStep = 0., mSmoothing = 0.;
  int mActive = Red, mNext = Red, mPhase = 0, mRateFactor = 0, mWrite = 0, mDelay = 0;

  static Settings limit(Settings k) noexcept
  {
    for (int ch = 0; ch < 3; ++ch)
      for (int i = 0; i < Count; ++i)
        k[ch][i] = std::isfinite(k[ch][i]) ? std::clamp(k[ch][i], 0., 10.) : kDefault[ch][i];
    return k;
  }

public:
  static constexpr double kFullScaleDBU = 13.;
  static int latency(double hostRate) noexcept
  {
    return hostRate < 80000. ? kMaxDelay : hostRate < 160000. ? kFirst : 0;
  }

  // Return from the neural head without waking any old valve or FIR tails.
  void restart(const Settings& controls, int channel) noexcept
  {
    mOuter.clear();
    mInner.clear();
    mDry.fill(0.);
    mActive = mNext = std::clamp(channel, 0, 2);
    mVoices[mActive] = mSilent[mActive];
    mVoices[mActive].adjust(limit(controls)[mActive], 1.);
    mFade = 0.;
    mWet = 1.;
    mWrite = mPhase = 0;
  }

  // Called at reset, never from process. A charged old voice cannot
  // surface on the next channel switch. Its cold image is ready to copy.
  void prepare(double hostRate, const Settings& initial = kDefault, int channel = Red, bool enabled = true)
  {
    const auto knobs = limit(initial);
    const double fs = std::isfinite(hostRate) ? std::clamp(hostRate, 8000., 768000.) : 48000.;
    mDelay = latency(fs);
    mRateFactor = mDelay == kMaxDelay ? 4 : mDelay == kFirst ? 2 : 1;
    mOuter.prepare();
    mInner.prepare();
    for (int i = 0; i < 3; ++i) mSilent[i].prepare(fs * mRateFactor, i, knobs[i]);
    mVoices = mSilent;
    mDry.fill(0.);
    mActive = mNext = std::clamp(channel, 0, 2);
    mWet = enabled ? 1. : 0.;
    mStep = 1. / (.005 * fs);
    mSmoothing = -std::expm1(-kInterval / (fs * .004));
    mFade = 0.;
    mWrite = mPhase = 0;
  }

  template <typename Sample>
  void process(const Sample* input, Sample* output, int frames, const Settings& controls, int channel, bool enabled) noexcept
  {
    const auto settings = limit(controls);
    const int requested = std::clamp(channel, 0, 2);
    for (int i = 0; i < frames; ++i)
    {
      const double in = std::isfinite(input[i]) ? std::clamp(double(input[i]), -8., 8.) : 0.;
      const double dry = mDelay ? mDry[mWrite] : in;
      mDry[mWrite] = in;
      if (++mWrite >= mDelay) mWrite = 0;
      // Finish the running transition before adopting the most recent
      // request, so even dense automation needs at most two valve solves.
      if (mActive == mNext && requested != mActive)
      {
        mNext = requested;
        mVoices[mNext] = mSilent[mNext];
        mVoices[mNext].adjust(settings[mNext], 1.);
      }
      if (!mPhase)
      {
        mVoices[mActive].adjust(settings[mActive], mSmoothing);
        if (mActive != mNext) mVoices[mNext].adjust(settings[mNext], mSmoothing);
      }
      mPhase = (mPhase + 1) % kInterval;
      auto amp = [&](double x) {
        const double a = mVoices[mActive].process(x);
        return mActive == mNext ? a : a + mFade * (mVoices[mNext].process(x) - a);
      };
      auto second = [&](double x) { return mRateFactor == 4 ? mInner.process(x, amp) : amp(x); };
      // A full-scale sine corresponds to +13 dBu (4.896 V peak).
      const double volts = in * 4.8957;
      const double tap = mRateFactor == 1 ? amp(volts) : mOuter.process(volts, second);
      if (mActive != mNext && (mFade += mStep) >= 1.) { mActive = mNext; mFade = 0.; }
      mWet = std::clamp(mWet + (enabled ? mStep : -mStep), 0., 1.);
      const double wet = tap / 80.;
      output[i] = static_cast<Sample>(dry + mWet * (wet - dry));
    }
  }
};
} // namespace nam::vanta
