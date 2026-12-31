// Private bank regression. Only the staged build contains the source models.
#include "NAM/vanta/HeadBank.h"
#include "../FireDial.h"
#include "tools/test/allocation_tracking.h"
#include <iostream>

namespace
{
using namespace nam::vanta;
namespace fs = std::filesystem;
using Block = std::array<double, 64>;
void require(bool ok, const char* message)
{
  if (!ok) throw std::runtime_error(message);
}

void physicalDials()
{
  using namespace dessamp::fire_dial;
  constexpr const char* left[] = {"2.00", "4.00", "4.00", "4.00", "1.00"};
  constexpr const char* right[] = {"8.00", "9.00", "9.00", "9.00", "7.00"};
  for (int j = 0; j < 5; ++j)
  {
    const auto& range = kFireRanges[j];
    char s[20]{};
    double v = -1.;
    format(range, -1., s, sizeof(s));
    require(std::string(s) == left[j], "incorrect lower bound");
    format(range, 11., s, sizeof(s));
    require(std::string(s) == right[j], "incorrect upper bound");
    for (int k = 0; k <= 1000; ++k)
    {
      format(range, k * .01, s, sizeof(s));
      require(parse(range, s, v) && std::abs(v - k * .01) < .014, "fire dial round trip");
    }
    for (const auto* invalid : {"", "0", "7:75", "10abc", "13:", "-1", "3:01", "99", "nan", "5:0", "12:02:12"})
      require(!parse(range, invalid, v), "invalid dial entry accepted");
  }
  double v;
  require(parse(kFireRanges[0], "6.20", v) && std::abs(v - 7.) < 1.e-10, "gain 6.20");
  require(parse(kFireRanges[4], "5.20", v) && std::abs(v - 7.) < 1.e-10, "presence 5.20");
  require(parse(kFireRanges[2], "5,25", v) && std::abs(v - 2.5) < 1.e-10, "tone 5.25");
}

void compareCorners(const fs::path& dir)
{
  const auto base = nam::player::LoadManifest(dir / "Original.dess", 5);
  Fire fire(dir);
  fire.prepare(48000.);
  constexpr const char* names[] = {"Original.dess", "Tight.dess", "Focus.dess", "Both.nam"};
  for (int i = 0; i < 4; ++i)
  {
    auto reference = i == 3
        ? nam::player::detail::LoadVerifiedModel(dir / names[i],
            "3a8bc5ec75b56bcef7c50dcd4313eb7564f7a19a18cd331042a5b186672fa696")
        : nam::player::LoadPlayerDSP(nam::player::LoadManifest(dir / names[i], 5));
    reference->Reset(48000., 64);
    auto knobs = kFireDefault;
    knobs[5] = i & 1 ? 10. : 0.;
    knobs[6] = i & 2 ? 10. : 0.;
    fire.restart(knobs);
    std::array<double, 5> parameters{};
    for (int n = 0; n < 5; ++n)
      parameters[n] = base.controls[n].ModelValueFromNormalized(.1 * knobs[n]);
    Block in{}, out{}, actual{};
    auto* a = in.data();
    auto* b = out.data();
    // Independently warm the reference on real silence for more than its
    // entire receptive field, then remove its stationary output offset.
    for (int n = 0; n < 120; ++n)
      reference->process(&a, &b, 64, parameters.data(), 5);
    base.ApplyOutputTrim(b, 64, parameters[0]);
    const double steady = out.back();
    double difference = 0., power = 0.;
    for (int block = 0; block < 160; ++block)
    {
      for (int j = 0; j < 64; ++j)
      {
        const double t = 64 * block + j;
        in[j] = .08 * std::sin(.016 * t) + .014 * std::cos(.314 * t);
      }
      reference->process(&a, &b, 64, parameters.data(), 5);
      base.ApplyOutputTrim(b, 64, parameters[0]);
      fire.process(a, actual.data(), 64, knobs);
      for (int j = 0; j < 64; ++j)
      {
        const double expected = out[j] - steady;
        const double d = actual[j] - expected;
        difference += d*d;
        power += expected*expected;
      }
    }
    const double error = std::sqrt(difference / power);
    std::cout << names[i] << " relative RMS difference " << error << std::endl;
    require(power > 0. && error < 1.e-4, "DessFire endpoint mismatch");
  }
}

void switches(const fs::path& dir)
{
  HeadBank bank;
  bank.load(dir);
  for (const int sr : {32000, 44100, 48000, 88200, 96000, 176400, 192000})
  {
    const auto latency = HeadBank::latency(sr);
    Block x{}, y{};
    for (const int ch : {int(Red), kFire})
    {
      bank.prepare(sr, kDefault, ch);
      int pos = 0;
      for (int i = 0; i < 8; ++i)
      {
        x.fill(0.);
        if (i == 0) x[0] = .25;
        bank.process(x.data(), y.data(), 64, kDefault, kFireDefault, ch, false);
        for (auto v : y) require(v == (pos++ == latency ? .25 : 0.), "bypass latency");
      }
    }
    // A block boundary after exactly the fill used to re-prime the head.
    // Muting the valve head makes a missed transition unambiguous.
    auto valves = kDefault;
    valves[Red][Volume] = 0.;
    double energy = 0.;
    bank.prepare(sr, valves, Red);
    allocation_tracking::run_allocation_test_no_allocations(nullptr, [&] {
      for (int i = 0, pos = 0; i < 400; ++i)
      {
        int n = i < 220 ? std::min(latency, 40) : 1 + (i*37) % 64;
        for (int j = 0; j < n; ++j) x[j] = ((i / 45) % 2 == 0 ? .08 : .04) * std::sin(.082 * pos++);
        auto k = kFireDefault;
        k[5] = (i / 9) % 11;
        k[6] = (i / 7) % 11;
        const int channel = i < 3 || (i > 120 && i < 220) ? Red : (i <= 220 || i % 39 < 21 ? kFire : Green);
        bank.process(x.data(), y.data(), n, valves, k, channel, true);
        for (int j = 0; j < n; ++j)
        {
          require(std::isfinite(y[j]) && std::abs(y[j]) < 8., "unsafe audio in head change");
          if (i >= 60 && i <= 120) energy += y[j]*y[j];
          if (i >= 190 && i < 220) require(y[j] == 0., "valve head never resumed");
        }
      }
    }, nullptr, "Fire activation, sample-rate conversion, knob movement and switching");
    require(energy > .001, "Fire never activated");
    std::cout << sr << " Hz, " << latency << " samples, bypass and bidirectional switching OK\n";
  }
}
}

int main(int argc, char** argv)
{
  try
  {
    require(argc == 2, "expected the Fire folder in the staged bundle");
    physicalDials();
    static_assert(kFireReferenceDBU == -0.54, "preserve the measured donor metadata");
    std::cout << "Fire dials verified. Full scale and captured limits.\n";
    compareCorners(argv[1]);
    switches(argv[1]);
  }
  catch (const std::exception& e)
  {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
