#include "../StereoDoubler.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

using namespace dessamp::stereo;

namespace
{
constexpr double kRate = 48000.0;
constexpr int kBlock = 128;

// Plucked notes: silence, then a decaying 110 Hz tone every `spacing` seconds.
std::vector<double> Notes(const int count, const double spacing, const double seconds)
{
  std::vector<double> out(static_cast<std::size_t>(seconds * kRate), 0.0);
  std::uint32_t seed = 17U;
  for (int n = 0; n < count; ++n)
  {
    const auto start = static_cast<std::size_t>((0.05 + n * spacing) * kRate);
    for (std::size_t i = start; i < out.size() && i < start + static_cast<std::size_t>(spacing * kRate); ++i)
    {
      const double t = static_cast<double>(i - start) / kRate;
      seed = seed * 1664525U + 1013904223U;
      const double noise = static_cast<double>(seed) / 4294967295.0 * 2.0 - 1.0;
      // Pick-like burst: broadband and aperiodic so the copy's lag is unambiguous.
      out[i] = 0.5 * std::exp(-t * 6.0) * noise;
    }
  }
  return out;
}

void Render(Doubler& doubler, const std::vector<double>& a, const std::vector<double>* b, const Settings& settings,
            std::vector<double>& left, std::vector<double>& right, const bool stereo = true)
{
  left.assign(a.size(), 0.0);
  right.assign(a.size(), 0.0);
  for (std::size_t offset = 0; offset < a.size(); offset += kBlock)
  {
    const int frames = static_cast<int>(std::min<std::size_t>(kBlock, a.size() - offset));
    doubler.Process(a.data() + offset, b == nullptr ? nullptr : b->data() + offset, nullptr, left.data() + offset,
                    right.data() + offset, frames, settings, stereo);
  }
}

// Lag (in samples) of the best match of `y` against `x` over a window.
int BestLag(const std::vector<double>& x, const std::vector<double>& y, const std::size_t from, const std::size_t to,
            const int maxLag)
{
  int best = 0;
  double bestScore = -1.0e300;
  for (int lag = 0; lag <= maxLag; ++lag)
  {
    double score = 0.0;
    for (std::size_t i = from; i < to; ++i)
      score += x[i - static_cast<std::size_t>(lag)] * y[i];
    if (score > bestScore)
    {
      bestScore = score;
      best = lag;
    }
  }
  return best;
}

double MaxAbs(const std::vector<double>& x)
{
  double m = 0.0;
  for (double v : x)
    m = std::max(m, std::abs(v));
  return m;
}
} // namespace

int main()
{
  const auto notes = Notes(8, 0.5, 4.2);

  // A delayed pick must never be replayed after a gap, mode change or loss of B.
  for (int transition = 0; transition < 4; ++transition)
  {
    Doubler doubler;
    doubler.Prepare(kRate, kBlock);
    std::vector<double> pick(kBlock, 0.0), silence(1024, 0.0), left, right;
    pick[0] = 0.75;
    Settings settings{Mode::Dual, 12.0, 0.0, 1.0, 0.5};
    Render(doubler, pick, &pick, settings, left, right);
    if (transition == 0)
      Render(doubler, silence, nullptr, Settings{Mode::Off}, left, right);
    if (transition == 1)
      Render(doubler, silence, nullptr, settings, left, right);
    if (transition == 2)
      settings.mode = Mode::Double;
    if (transition == 3)
      Render(doubler, pick, &pick, settings, left, right, false);
    Render(doubler, silence, settings.mode == Mode::Dual ? &silence : nullptr, settings, left, right);
    assert(MaxAbs(left) == 0.0 && MaxAbs(right) == 0.0);
  }

  // Turning Humanize off restores the exact set delay immediately, even mid-fade.
  {
    Doubler doubler;
    doubler.Prepare(kRate, kBlock);
    std::vector<double> signal(kBlock, 0.4), left, right;
    Settings settings{Mode::Double, 0.0, 1.0, 1.0, 0.5};
    Render(doubler, signal, nullptr, settings, left, right);
    assert(doubler.NotesDetected() == 1);
    settings.humanize = 0.0;
    Render(doubler, signal, nullptr, settings, left, right);
    assert(std::abs(doubler.CurrentDelayMs(settings)) < 1.0e-12);
    for (double value : right) assert(std::abs(value - 0.4) < 1.0e-12);
    doubler.Reset();
    assert(doubler.NotesDetected() == 0);
  }

  // Off: A on both sides, bit-exact.
  {
    Doubler doubler;
    doubler.Prepare(kRate, kBlock);
    std::vector<double> left, right;
    Render(doubler, notes, nullptr, Settings{Mode::Off}, left, right);
    for (std::size_t i = 0; i < notes.size(); ++i)
      assert(left[i] == notes[i] && right[i] == notes[i]);
  }

  // Double without humanize: left is the undelayed amp, right is an exact copy
  // delayed by the set time.
  {
    Doubler doubler;
    doubler.Prepare(kRate, kBlock);
    Settings settings{Mode::Double, 12.0, 0.0, 1.0, 0.5};
    std::vector<double> left, right;
    Render(doubler, notes, nullptr, settings, left, right);
    const auto delay = static_cast<std::size_t>(std::lround(0.012 * kRate));
    for (std::size_t i = 0; i < notes.size(); ++i)
    {
      assert(std::abs(left[i] - notes[i]) < 1.0e-12);
      const double expected = i >= delay ? notes[i - delay] : 0.0;
      assert(std::abs(right[i] - expected) < 1.0e-9);
    }
  }

  // Humanize: each note gets its own delay inside the allowed range, and the
  // dry side stays untouched.
  {
    Doubler doubler;
    doubler.Prepare(kRate, kBlock);
    doubler.SetSeed(1234U);
    Settings settings{Mode::Double, 14.0, 1.0, 1.0, 0.5};
    std::vector<double> left, right;
    Render(doubler, notes, nullptr, settings, left, right);
    assert(doubler.NotesDetected() == 8);
    for (std::size_t i = 0; i < notes.size(); ++i)
      assert(std::abs(left[i] - notes[i]) < 1.0e-12);
    std::vector<int> lags;
    for (int n = 0; n < 8; ++n)
    {
      const auto from = static_cast<std::size_t>((0.05 + n * 0.5 + 0.08) * kRate);
      const auto to = from + static_cast<std::size_t>(0.25 * kRate);
      lags.push_back(BestLag(notes, right, from, to, static_cast<int>(0.032 * kRate)));
    }
    int distinct = 0;
    for (std::size_t i = 1; i < lags.size(); ++i)
      distinct += lags[i] != lags[i - 1] ? 1 : 0;
    assert(distinct >= 5);
    const double lowMs = 14.0 * (1.0 - kHumanizeSpread) - kDriftMaxMs - 0.2;
    const double highMs = 14.0 * (1.0 + kHumanizeSpread) + kDriftMaxMs + 0.2;
    for (int lag : lags)
    {
      const double ms = 1000.0 * lag / kRate;
      assert(ms >= lowMs && ms <= highMs);
    }
    // No clicks from the delay jumps: the copy never exceeds the input peak.
    assert(MaxAbs(right) <= MaxAbs(notes) * 1.08);
  }

  // Dual: B is a different signal and only B is delayed; Mix and Width follow
  // their balance laws.
  {
    std::vector<double> b(notes.size());
    for (std::size_t i = 0; i < b.size(); ++i)
      b[i] = -0.7 * notes[i];
    Doubler doubler;
    doubler.Prepare(kRate, kBlock);
    Settings settings{Mode::Dual, 0.0, 0.0, 1.0, 0.5};
    std::vector<double> left, right;
    Render(doubler, notes, &b, settings, left, right);
    for (std::size_t i = 0; i < notes.size(); ++i)
    {
      assert(std::abs(left[i] - notes[i]) < 1.0e-12);
      assert(std::abs(right[i] - b[i]) < 1.0e-12);
    }

    // Width 0 centres both amps at their average.
    settings.width = 0.0;
    doubler.Reset();
    Render(doubler, notes, &b, settings, left, right);
    for (std::size_t i = 0; i < notes.size(); ++i)
    {
      const double expected = 0.5 * (notes[i] + b[i]);
      assert(std::abs(left[i] - expected) < 1.0e-9 && std::abs(right[i] - expected) < 1.0e-9);
    }

    // Mix 0 is A only.
    settings.width = 1.0;
    settings.mix = 0.0;
    doubler.Reset();
    Render(doubler, notes, &b, settings, left, right);
    assert(MaxAbs(right) < 1.0e-12);

    // Mono hosts get the blend with no delay, so the fold never combs.
    settings.mix = 0.5;
    settings.delayMs = 20.0;
    doubler.Reset();
    Render(doubler, notes, &b, settings, left, right, false);
    for (std::size_t i = 0; i < notes.size(); ++i)
      assert(std::abs(left[i] - 0.5 * (notes[i] + b[i])) < 1.0e-12 && left[i] == right[i]);

    // Dual without a ready B passes A through instead of going silent.
    doubler.Reset();
    Render(doubler, notes, nullptr, settings, left, right);
    for (std::size_t i = 0; i < notes.size(); ++i)
      assert(left[i] == notes[i] && right[i] == notes[i]);
  }

  // Mono host in Double mode collapses to the dry amp.
  {
    Doubler doubler;
    doubler.Prepare(kRate, kBlock);
    std::vector<double> left, right;
    Render(doubler, notes, nullptr, Settings{Mode::Double, 15.0, 1.0, 1.0, 0.5}, left, right, false);
    for (std::size_t i = 0; i < notes.size(); ++i)
      assert(left[i] == notes[i] && right[i] == notes[i]);
  }

  // The buffer covers the longest humanised delay at 192 kHz.
  {
    Doubler doubler;
    doubler.Prepare(192000.0, 4096);
    const double longest = kMaxDelayMs * (1.0 + kHumanizeSpread) + kDriftMaxMs;
    assert(doubler.CapacitySamples() > static_cast<std::size_t>(longest * 0.001 * 192000.0));
  }

  std::cout << "DESS AMP stereo doubler tests passed\n";
  return 0;
}
