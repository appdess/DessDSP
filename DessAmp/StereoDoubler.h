#pragma once

// Stereo stage shared by Double and Dual Amp.
//
// Side A is always rendered without delay so the player's own feel is
// unchanged. Side B is either a copy of A (Double) or a second amp (Dual) and
// is the only side that is delayed. Humanize picks a fresh delay for B at each
// detected pick attack and crossfades to it during the attack, plus a slow,
// slope-limited drift and a small per-note level variation. All memory is
// reserved by Prepare(); Process() never allocates.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dessamp::stereo
{
enum class Mode : int
{
  Off = 0,
  Double = 1,
  Dual = 2,
};

struct Settings
{
  Mode mode = Mode::Off;
  double delayMs = 12.0; // 0..30 ms, B only
  double humanize = 0.5; // 0..1
  double width = 1.0; // 0 = both centred, 1 = A hard left, B hard right
  double mix = 0.5; // 0 = A only, 0.5 = equal, 1 = B only
};

inline constexpr double kMaxDelayMs = 30.0;
// Per-note humanised delays spread up to this fraction around the set delay.
inline constexpr double kHumanizeSpread = 0.45;
// Extra delay range for the slow drift.
inline constexpr double kDriftMaxMs = 0.6;
inline constexpr double kCrossfadeMs = 8.0;

// Balance-law gains that keep a centred source at unity on both sides.
inline void PanGains(const double position, double& left, double& right) noexcept
{
  const double p = std::clamp(position, -1.0, 1.0);
  const double angle = (p + 1.0) * 0.25 * 3.14159265358979323846;
  left = std::min(1.0, std::sqrt(2.0) * std::cos(angle));
  right = std::min(1.0, std::sqrt(2.0) * std::sin(angle));
}

inline void MixGains(const double mix, double& a, double& b) noexcept
{
  const double m = std::clamp(mix, 0.0, 1.0);
  a = std::min(1.0, 2.0 * (1.0 - m));
  b = std::min(1.0, 2.0 * m);
}

class Doubler
{
public:
  void Prepare(const double sampleRate, const int maxBlockSize)
  {
    mSampleRate = sampleRate > 0.0 && std::isfinite(sampleRate) ? sampleRate : 48000.0;
    const double maxMs = kMaxDelayMs * (1.0 + kHumanizeSpread) + kDriftMaxMs + 2.0;
    const auto length = static_cast<std::size_t>(std::ceil(maxMs * 0.001 * mSampleRate)) + 4U;
    mBuffer.resize(length);
    (void)maxBlockSize;
    mWrite = 0U;
    mCrossfadeSamples = std::max(1, static_cast<int>(std::lround(kCrossfadeMs * 0.001 * mSampleRate)));
    mFastCoeff = std::exp(-1.0 / (0.0007 * mSampleRate));
    mSlowCoeff = std::exp(-1.0 / (0.060 * mSampleRate));
    mGainCoeff = std::exp(-1.0 / (0.015 * mSampleRate));
    mDriftCoeff = std::exp(-1.0 / (0.400 * mSampleRate));
    mRefractorySamples = static_cast<int>(0.070 * mSampleRate);
    Reset();
  }

  void Reset() noexcept
  {
    std::fill(mBuffer.begin(), mBuffer.end(), 0.0);
    mWrite = 0U;
    mFast = mSlow = 0.0;
    mRefractory = 0;
    mFadePosition = mCrossfadeSamples;
    mNoteOffsetMs = mPreviousNoteOffsetMs = 0.0;
    mDriftMs = mDriftTargetMs = 0.0;
    mDriftCountdown = 0;
    mNoteGain = mNoteGainTarget = 1.0;
    mNotesDetected = 0;
    mMode = Mode::Off;
  }

  // The host skips Process entirely when stereo is bypassed. Invalidate once
  // on that edge so a later enable cannot play a pick from the previous rig.
  void Bypass() noexcept
  {
    if (mMode != Mode::Off)
      Reset();
  }

  void SetSeed(const std::uint32_t seed) noexcept { mRandom = seed == 0U ? 0x9E3779B9U : seed; }

  std::size_t CapacitySamples() const noexcept { return mBuffer.size(); }
  int NotesDetected() const noexcept { return mNotesDetected; }
  double CurrentDelayMs(const Settings& settings) const noexcept { return BaseDelayMs(settings) + mNoteOffsetMs + mDriftMs; }

  // a: side A (undelayed). b: side B before delay, or nullptr for Double
  // (B is then a copy of A). onset: optional dry/pre-amp signal used to
  // detect pick attacks; A is used when nullptr. Output is always written to
  // both outL and outR. When stereoOutput is false the image is folded to
  // mono without delay so summing never combs.
  void Process(const double* a, const double* b, const double* onset, double* outL, double* outR, const int numFrames,
               const Settings& settings, const bool stereoOutput) noexcept
  {
    if (numFrames <= 0 || mBuffer.empty())
      return;
    const Mode mode = settings.mode;
    if (mode == Mode::Off || (mode == Mode::Dual && b == nullptr))
    {
      Bypass();
      for (int s = 0; s < numFrames; ++s)
        outL[s] = outR[s] = a[s];
      return;
    }
    double gainA = 1.0, gainB = 1.0;
    MixGains(settings.mix, gainA, gainB);
    if (!stereoOutput)
    {
      Bypass();
      // Mono hosts never hear the delay. Skip the detector and delay line.
      for (int s = 0; s < numFrames; ++s)
        outL[s] = outR[s] = mode == Mode::Double ? a[s] : (gainA * a[s] + gainB * b[s]) / (gainA + gainB);
      return;
    }
    if (mMode != mode)
    {
      Bypass();
      mMode = mode;
    }
    const double width = std::clamp(settings.width, 0.0, 1.0);
    double aL = 1.0, aR = 1.0, bL = 1.0, bR = 1.0;
    PanGains(-width, aL, aR);
    PanGains(width, bL, bR);
    // Narrowing folds both sides into each speaker; scale so the centred
    // image is the average of A and B rather than their sum.
    const double overlap = 1.0 / (1.0 + std::min(aR, bL));
    aL *= overlap;
    aR *= overlap;
    bL *= overlap;
    bR *= overlap;
    const double humanize = std::clamp(settings.humanize, 0.0, 1.0);
    const double baseMs = BaseDelayMs(settings);
    const std::size_t length = mBuffer.size();
    const double* source = mode == Mode::Double ? a : b;

    // At zero Humanize, a fixed tap is sufficient. Keep the samples but
    // discard modulation, including a crossfade that was in flight.
    if (humanize == 0.0)
    {
      mFast = mSlow = 0.0;
      mRefractory = mDriftCountdown = 0;
      mFadePosition = mCrossfadeSamples;
      mNoteOffsetMs = mPreviousNoteOffsetMs = mDriftMs = mDriftTargetMs = 0.0;
      mNoteGain = mNoteGainTarget = 1.0;
      const double samples = baseMs * 0.001 * mSampleRate;
      const auto whole = static_cast<std::size_t>(samples);
      const double fraction = samples - static_cast<double>(whole);
      for (int s = 0; s < numFrames; ++s)
      {
        mBuffer[mWrite] = source[s];
        const double sideA = gainA * a[s];
        const double sideB = gainB * ReadTap(whole, fraction);
        mWrite = mWrite + 1U == length ? 0U : mWrite + 1U;
        outL[s] = aL * sideA + bL * sideB;
        outR[s] = aR * sideA + bR * sideB;
      }
      return;
    }

    for (int s = 0; s < numFrames; ++s)
    {
      const double sourceA = a[s];
      const double detect = onset != nullptr ? onset[s] : sourceA;

      // Attack detector: fast envelope rising well above the slow envelope.
      const double rectified = std::abs(detect);
      mFast = rectified + mFastCoeff * (mFast - rectified);
      mSlow = rectified + mSlowCoeff * (mSlow - rectified);
      if (mRefractory > 0)
        --mRefractory;
      else if (mFast > 1.0e-4 && mFast > 2.2 * mSlow + 1.0e-5)
      {
        mRefractory = mRefractorySamples;
        ++mNotesDetected;
        mPreviousNoteOffsetMs = CurrentNoteOffset();
        mNoteOffsetMs = (NextUniform() * 2.0 - 1.0) * kHumanizeSpread * humanize * std::max(baseMs, 4.0);
        mNoteGainTarget = std::pow(10.0, (NextUniform() * 2.0 - 1.0) * 0.6 * humanize / 20.0);
        mFadePosition = 0;
      }

      // Slow drift, slope-limited by its smoothing so pitch stays within a few cents.
      if (--mDriftCountdown <= 0)
      {
        mDriftCountdown = static_cast<int>((0.25 + 0.5 * NextUniform()) * mSampleRate);
        mDriftTargetMs = (NextUniform() * 2.0 - 1.0) * kDriftMaxMs * humanize;
      }
      mDriftMs = mDriftTargetMs + mDriftCoeff * (mDriftMs - mDriftTargetMs);
      mNoteGain = mNoteGainTarget + mGainCoeff * (mNoteGain - mNoteGainTarget);

      mBuffer[mWrite] = source[s];
      double delayedB = Read(baseMs + mNoteOffsetMs + mDriftMs);
      if (mFadePosition < mCrossfadeSamples)
      {
        const double previous = Read(baseMs + mPreviousNoteOffsetMs + mDriftMs);
        const double t = static_cast<double>(mFadePosition) / static_cast<double>(mCrossfadeSamples);
        // Equal-power crossfade between two taps of the same signal.
        const double fadeIn = std::sin(t * 1.5707963267948966);
        const double fadeOut = std::cos(t * 1.5707963267948966);
        delayedB = fadeOut * previous + fadeIn * delayedB;
        if (++mFadePosition >= mCrossfadeSamples)
          mPreviousNoteOffsetMs = mNoteOffsetMs;
      }
      mWrite = mWrite + 1U == length ? 0U : mWrite + 1U;

      const double sideA = gainA * sourceA;
      const double sideB = gainB * mNoteGain * delayedB;
      outL[s] = aL * sideA + bL * sideB;
      outR[s] = aR * sideA + bR * sideB;
    }
  }

private:
  static double BaseDelayMs(const Settings& settings) noexcept
  {
    return std::clamp(std::isfinite(settings.delayMs) ? settings.delayMs : 0.0, 0.0, kMaxDelayMs);
  }

  double CurrentNoteOffset() const noexcept
  {
    if (mFadePosition >= mCrossfadeSamples)
      return mNoteOffsetMs;
    return mFadePosition * 2 < mCrossfadeSamples ? mPreviousNoteOffsetMs : mNoteOffsetMs;
  }

  // Linear-interpolated read `delayMs` behind the sample just written.
  double Read(const double delayMs) const noexcept
  {
    const double maxSamples = static_cast<double>(mBuffer.size() - 2U);
    const double delaySamples = std::clamp(delayMs * 0.001 * mSampleRate, 0.0, maxSamples);
    const auto whole = static_cast<std::size_t>(delaySamples);
    return ReadTap(whole, delaySamples - static_cast<double>(whole));
  }

  double ReadTap(const std::size_t whole, const double fraction) const noexcept
  {
    const std::size_t length = mBuffer.size();
    const std::size_t i0 = (mWrite < whole ? mWrite + length : mWrite) - whole;
    const std::size_t i1 = i0 == 0U ? length - 1U : i0 - 1U;
    return mBuffer[i0] + fraction * (mBuffer[i1] - mBuffer[i0]);
  }

  double NextUniform() noexcept
  {
    // xorshift32: deterministic per instance, allocation- and lock-free.
    mRandom ^= mRandom << 13;
    mRandom ^= mRandom >> 17;
    mRandom ^= mRandom << 5;
    return static_cast<double>(mRandom) / 4294967295.0;
  }

  double mSampleRate = 48000.0;
  std::vector<double> mBuffer;
  std::size_t mWrite = 0U;
  int mCrossfadeSamples = 1;
  int mFadePosition = 1;
  double mFastCoeff = 0.0, mSlowCoeff = 0.0, mGainCoeff = 0.0, mDriftCoeff = 0.0;
  double mFast = 0.0, mSlow = 0.0;
  int mRefractory = 0;
  int mRefractorySamples = 0;
  int mNotesDetected = 0;
  double mNoteOffsetMs = 0.0;
  double mPreviousNoteOffsetMs = 0.0;
  double mDriftMs = 0.0;
  double mDriftTargetMs = 0.0;
  int mDriftCountdown = 0;
  double mNoteGain = 1.0;
  double mNoteGainTarget = 1.0;
  Mode mMode = Mode::Off;
  std::uint32_t mRandom = 0x9E3779B9U;
};
} // namespace dessamp::stereo
