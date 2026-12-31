#include "NAM/vanta/Vanta.h"
#include "NAM/vanta/desscab/Microphone.h"
#include "tools/test/allocation_tracking.h"
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace
{
using namespace nam::vanta;
constexpr double tau = 6.283185307179586;
void check(bool value, const char* message)
{
  if (!value) throw std::runtime_error(message);
}

template <class F>
double rms(int count, F fn)
{
  double sum = 0.;
  for (int i = 0; i < count; ++i)
  {
    const double x = fn(i);
    check(std::isfinite(x), "non-finite sample");
    if (i >= count / 2) sum += x * x;
  }
  return std::sqrt(2. * sum / count);
}

void powerChecks()
{
  // AC at TP29, measured at the 16 ohm tap (the model outputs the 8 ohm tap).
  auto measure = [](Knobs knobs, double drive, double hz) {
    Power power;
    power.prepare(192000., knobs);
    return rms(38400, [&](int i) {
      return std::sqrt(2.) * power.process(drive * std::sqrt(2.) * std::sin(i * hz * tau / 192000.));
    });
  };
  Knobs k;
  k.fill(5.);
  const double voltage = measure(k, 1.29, 1000.);
  k[Presence] = 0.;
  const double full = measure(k, 3.8, 1000.);
  const double watts = full * full / 16.;
  std::cout << "TP37 " << voltage << " Vrms, driven " << watts << " W\n";
  check(std::abs(voltage - 15.4) < .6, "TP37 amplitude");
  check(std::abs(watts - 100.) < 8., "high-drive output");

  // Sheet 1 output test, including the loop recovery valve. Drive the
  // return at 270 mV RMS, presence down. Use whole cycles after settling.
  Preamp pre;
  Power power;
  pre.prepare(192000., Green, k);
  power.prepare(192000., k);
  constexpr int window = 48000;
  double dc = 0., sine = 0., cosine = 0., meanSquare = 0.;
  for (int i = 0; i < 2 * window; ++i)
  {
    const double phase = tau * i / 192.;
    const double drive = pre.recovery.process(.270 * std::sqrt(2.) * std::sin(phase));
    const double y = std::sqrt(2.) * power.process(drive);
    if (i < window) continue;
    dc += y / window;
    sine += y * std::sin(phase) / window;
    cosine += y * std::cos(phase) / window;
    meanSquare += y * y / window;
  }
  const double ac = meanSquare - dc * dc;
  const double fundamental = 2. * (sine * sine + cosine * cosine);
  check(fundamental > 0. && ac >= fundamental, "invalid return test waveform");
  const double thd = 100. * std::sqrt((ac - fundamental) / fundamental);
  std::cout << "270 mV return, " << ac / 16. << " W at " << thd << "% THD\n";
  check(std::abs(ac / 16. - 100.) < 5., "return to output power");
  check(std::abs(thd - 5.) < 1.5, "return to output distortion");

  for (int i : {Presence, Resonance})
  {
    k.fill(5.);
    k[i] = 1.;
    const double frequency = i == Presence ? 4000. : 80.;
    const double low = measure(k, .012, frequency);
    k[i] = 9.;
    const double high = measure(k, .012, frequency);
    std::cout << frequency << " Hz feedback control travel " << 20 * std::log10(high / low) << " dB\n";
    check(high > 1.08 * low, "feedback response must rise");
  }
}

void sampleRates()
{
  constexpr int length = 4096;
  std::array<double, length> x{}, a{}, b{};
  Engine e;
  for (int sr : {32000, 44100, 48000, 88200, 96000, 176400, 192000, 384000})
  {
    const int latency = Engine::latency(sr);
    check(latency == (sr <= 48000 ? 40 : sr <= 96000 ? 32 : 0), "latency contract");
    x.fill(0.);
    x[10] = .25;
    e.prepare(sr, kDefault, Green, false);
    e.process(x.data(), a.data(), length, kDefault, Green, false);
    for (int i = 0; i < length; ++i)
      check(a[i] == (i == latency + 10 ? .25 : 0.), "dry path alignment");
    for (int i = 0; i < length; ++i)
      x[i] = .035 * std::sin(86. * tau * i / sr) + .012 * std::cos(2813. * tau * i / sr);
    for (int ch = 0; ch < 3; ++ch)
    {
      e.prepare(sr, kDefault, ch);
      e.process(x.data(), a.data(), length, kDefault, ch, true);
      e.prepare(sr, kDefault, ch);
      int pos = 0, index = 0;
      constexpr int sizes[] = {17, 1, 128, 5, 64, 512, 33};
      while (pos < length)
      {
        int n = std::min(length - pos, sizes[index++ % 7]);
        e.process(x.data() + pos, b.data() + pos, n, kDefault, ch, true);
        pos += n;
      }
      check(a == b, "reset or host block size altered waveform");
      const double level = rms(length, [&](int i) { return a[i]; });
      check(level > .0001 && level < 1., "bad nominal output level");
    }
  }
}

void microphones()
{
  check(dc::profileForFile("/old/SHFLD-Mix.wav") == 0, "legacy IR profile");
  std::array<double, dc::cabinetCount> responses{};
  for (int sr : {32000, 44100, 48000, 88200, 96000, 176400, 192000})
  {
    for (unsigned i = 0; i < dc::cabinetCount; ++i)
    {
      const auto path = std::string("/IRs/") + dc::names[i] + ".wav";
      check(dc::profileForFile(path) == i, "IR profile dispatch");
      dc::Microphone mic;
      mic.prepare(sr, dc::profileForFile(path));
      auto pose = dc::home;
      double energy = 0.;
      allocation_tracking::run_allocation_test_no_allocations(nullptr, [&] {
        for (int n = 0; n < sr / 6; ++n)
        {
          if (n == 128) { pose[dc::Radius] = 100.f; pose[dc::Distance] = 20.f; }
          if (n == sr / 12) pose = dc::home;
          if (!(n % 32)) mic.aim(pose);
          mic.advance();
          const float in = float(.2 * std::sin(n * 624. * tau / sr));
          const float out = mic.tick(0, in);
          check(mic.tick(1, 0.f) == 0.f, "mic leaked into silent channel");
          check(std::isfinite(out) && std::abs(out) < 4.f, "mic failed during motion");
          if (n < 128 || n > sr / 8) check(out == in, "reference pose changed a sample");
          energy += (out - in) * (out - in);
        }
      }, nullptr, "mic pose smoothing");
      check(energy > .0001, "inactive mic");
      // All three drivers have distinct baffle dimensions and dispersion.
      for (unsigned j = 0; j < i; ++j)
        check(std::abs(energy-responses[j]) > 1.e-4 * responses[j], "duplicate mic profile");
      responses[i] = energy;
      mic.reset();
      mic.aim(dc::home);
      mic.advance();
      check(mic.tick(0, 0.f) == 0.f, "mic reset retained signal");
    }
  }
  std::cout << dc::cabinetCount << " mic profiles, 7 sample rates, neutral return and channel isolation passed\n";
}

void stress()
{
  Engine amp;
  Settings settings = kDefault;
  std::array<double, 64> audio{};
  amp.prepare(48000.);
  amp.process(audio.data(), audio.data(), 64, settings, Red, true);
  for (double y : audio) check(y == 0., "silence at startup");
  allocation_tracking::run_allocation_test_no_allocations(nullptr, [&] {
    for (int i = 0; i < 300; ++i)
    {
      for (int ch = 0; ch < 3; ++ch)
        for (int j = 0; j < Count; ++j)
          settings[ch][j] = ((i / 9 + j + ch) % 3) * 5.;
      for (int j = 0; j < 64; ++j) audio[j] = std::sin(.083 * (64 * i + j));
      audio[0] = std::numeric_limits<double>::quiet_NaN();
      audio[1] = -std::numeric_limits<double>::infinity();
      audio[2] = 1.e15;
      settings[i % 3][Mid] = audio[0];
      amp.process(audio.data(), audio.data(), 64, settings, i % 3, (i / 13) % 2 == 0);
      for (double y : audio) check(std::isfinite(y) && std::abs(y) <= 8.001, "unstable automation");
    }
  }, nullptr, "Vanta: automation, oversampling and channel transitions");
  for (int ch = 0; ch < 3; ++ch)
    for (int mute : {Gain, Volume})
    {
      settings = kDefault;
      settings[ch][mute] = 0.;
      amp.prepare(44100., settings, ch);
      audio.fill(.1);
      amp.process(audio.data(), audio.data(), 64, settings, ch, true);
      for (double y : audio) check(y == 0., "muted channel leaked signal");
    }
}
} // namespace

int main()
{
  powerChecks();
  sampleRates();
  microphones();
  stress();
  std::cout << "Vanta circuit, feedback, block invariance, bypass and real-time allocation checks passed\n";
}
