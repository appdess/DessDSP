#pragma once

#include "Preamp.h"

namespace nam::vanta
{
// Static device curves are prepared off the audio thread. The two sides
// of the splitter, coupling caps, overload, supply and feedback network
// keep their own histories. No captured audio or learned coefficients.
class OutputCurves
{
  struct Pair { double a, b; };
  static constexpr int kSplit = 128, kGrid = 16;
  std::array<Pair, 16 * kSplit + 1> mInverter;
  std::array<double, 160 * kGrid + 1> mCurrent;
  std::array<double, 1025> mLoad;
  static constexpr double kRail = 485., kScreen = 476., kBias = -48.6;

  OutputCurves()
  {
    // V8A/B. Solve common-cathode voltage and the two plate load lines.
    // 402 V supply, 47 V TP30. R148 sets absolute grid bias. The 10k
    // tail participates in the AC solution. Each grid leak loads the
    // corresponding plate through its 47 nF coupling capacitor.
    const auto& law = Law::instance();
    const auto split = [&](double diff, Pair q, bool dc) {
      double lo = -30., hi = 30.;
      Pair p{};
      for (int step = 0; step < 29; ++step)
      {
        const double k = (lo + hi) * .5;
        auto section = [&](double drive, double r, double iq) {
          const double unloaded = 355. - r * iq - (dc ? 0. : k);
          const double z = dc ? r : parallel(r, 220.);
          double a = 0., b = iq + unloaded / z;
          for (int i = 0; i < 29; ++i)
          {
            const double m = .5 * (a + b);
            const auto v = law.at(unloaded - z * (m - iq), drive - k - .47 * (q.a + q.b));
            if (m < v.ma) a = m;
            else b = m;
          }
          return (a + b) * .5;
        };
        p = {section(diff, 82., q.a), section(0., 100., q.b)};
        if (k < (dc ? .47 : 10.47) * (p.a + p.b - q.a - q.b)) lo = k;
        else hi = k;
      }
      return p;
    };
    const Pair q = split(0., {}, true);
    for (size_t i = 0; i < mInverter.size(); ++i)
    {
      const auto p = split(double(i) / kSplit - 8., q, false);
      mInverter[i] = {parallel(82., 220.) * (q.a - p.a), parallel(100., 220.) * (q.b - p.b)};
    }
    const Pair zero = mInverter[8 * kSplit];
    for (auto& v : mInverter) { v.a -= zero.a; v.b -= zero.b; }

    // Koren beam tetrode law. Fit the grid intercept to the nominal
    // 90 mV across R186 (four valves). Screen current is neglected.
    const auto beam = [](double grid) {
      const double e = (kScreen / 48.) * std::log1p(std::exp(48. * (1. / 8.7 + grid / kScreen)));
      return (2000. / 1460.) * std::pow(e, 1.35) * std::atan(kRail / 12.);
    };
    double low = -30., high = 30.;
    for (int i = 0; i < 40; ++i)
    {
      const double offset = .5 * (low + high);
      if (beam(kBias + offset) < 22.5) low = offset;
      else high = offset;
    }
    for (size_t i = 0; i < mCurrent.size(); ++i)
    {
      const double drive = double(i) / kGrid - 96.;
      // Effective screen/grid sensitivity. This and the load factors
      // below are fitted to the service power tests, not tube constants.
      mCurrent[i] = beam(std::min(kBias + .88 * drive, 0.) + low);
    }
    // Solve the conducting half-primary's finite plate voltage knee,
    // atan(Vpk / 12), for normalized open-circuit voltage vs B+.
    for (size_t i = 0; i < mLoad.size(); ++i)
    {
      const double x = double(i) / 256.;
      double a = 0., b = 1.;
      for (int j = 0; j < 32; ++j)
      {
        const double y = (a + b) * .5;
        if (y < x * std::atan((1. - y) * kRail / 12.) / std::atan(kRail / 12.)) a = y;
        else b = y;
      }
      mLoad[i] = a;
    }
  }

public:
  static const OutputCurves& instance()
  {
    static const OutputCurves curves;
    return curves;
  }

  struct Split { double a, b, da, db; };
  struct Point { double y, dy; };
  Split inverter(double x) const noexcept
  {
    const double t = std::clamp(x + 8., 0., 16.) * kSplit;
    const int i = std::min(int(t), 16 * kSplit - 1);
    const auto a = mInverter[i], b = mInverter[i + 1];
    const double d = std::abs(x) < 8. ? kSplit : 0.;
    return {a.a + (b.a - a.a) * (t - i), a.b + (b.b - a.b) * (t - i),
            (b.a - a.a) * d, (b.b - a.b) * d};
  }
  Point current(double x) const noexcept
  {
    const double t = std::clamp(x + 96., 0., 160.) * kGrid;
    const int i = std::min(int(t), 160 * kGrid - 1);
    const double a = mCurrent[i], d = mCurrent[i + 1] - a;
    return {a + d * (t - i), x > -96. && x < 64. ? d * kGrid : 0.};
  }
  Point load(double x) const noexcept
  {
    const double t = std::min(std::abs(x), 4.) * 256.;
    const int i = std::min(int(t), 1023);
    const double a = mLoad[i], d = mLoad[i + 1] - a;
    return {std::copysign(a + d * (t - i), x), 256. * d};
  }
};

class Power
{
  // Trapezoidal one-pole. Split into an affine part and a commit step
  // so only the accepted nonlinear solution advances a capacitor.
  struct Pole
  {
    double g = 0., z = 0.;
    void set(double rate, double tau) noexcept { g = 1. / (1. + 2. * rate * tau); z = 0.; }
    double low(double x) const noexcept { return g * x + z; }
    double high(double x) const noexcept { return (1. - g) * x - z; }
    void commit(double x) noexcept { z = 2. * (1. - g) * low(x) - z; }
  };
  struct Coupler
  {
    Pole c;
    double shift = 0.;
    double grid(double x) const noexcept { return c.high(x) - shift; }
    void commit(double x, double charge, double release) noexcept
    {
      const double hot = std::max(0., grid(x) - 48.6);
      shift += charge * hot - release * shift;
      c.commit(x);
    }
  };
  const OutputCurves* mCurves{};
  Passive<4> mFeedback;
  Pole mCoupling, mMiller, mIron, mLeakage;
  Coupler mA, mB;
  double mRate{}, mCharge{}, mRelease{}, mSagSpeed{}, mSag{}, mLast{};

public:
  void prepare(double rate, const Knobs& k)
  {
    mRate = rate;
    mCurves = &OutputCurves::instance();
    mFeedback.state.h.fill(0.);
    setFeedback(k);
    mCoupling.set(rate, 22.e-9 * 1050000.); // C64/R151
    mMiller.set(rate, 100000. * 47.e-12); // R150, effective input capacitance
    mIron.set(rate, .009); // magnetizing and leakage poles are estimates
    mLeakage.set(rate, 47.e-12 * 70000. + 1.e-6); // C71 + leakage
    mA.c.set(rate, 47.e-9 * 255000.);
    mB.c.set(rate, 47.e-9 * 260000.);
    mA.shift = mB.shift = mSag = mLast = 0.;
    mCharge = -std::expm1(-1. / (rate * 47.e-9 * 35000.));
    mRelease = -std::expm1(-1. / (rate * 47.e-9 * 220000.));
    mSagSpeed = -std::expm1(-1. / (rate * 59. * 100.e-6));
  }

  void setFeedback(const Knobs& k) noexcept
  {
    Network<6, 4> n(mRate);
    n.drive(1, .001);
    n.r(1, 2, 1000. * pot(.1 * k[Resonance], .10));
    n.c(1, 2, 6.8e-9); // C2/3/4, R4/5/6 are unpopulated
    n.c(2, 3, 220.e-6);
    n.r(3, 0, 10000.);
    n.r(3, 4, 39.);
    n.r(4, 0, 4.7);
    n.c(4, 5, 136.e-9); // C1 + C5
    n.r(5, 0, 1000.);
    n.r(5, 0, 10. * (1. - pot(.1 * k[Presence], .20)));
    n.c(4, 6, 47.e-9); // C63
    n.r(6, 0, 1000.);
    mFeedback.set(n, 6);
  }

  // TP29 in volts, output at the 8 ohm feedback tap. Solve the negative
  // feedback loop in this sample, avoiding a rate-dependent delay.
  template <bool Probe = false>
  double process(double x, double* tp = nullptr) noexcept
  {
    const double c = mCoupling.high(x);
    mCoupling.commit(x);
    const double p = mMiller.low(c);
    mMiller.commit(c);
    const double u = p - mFeedback.out.linear(mFeedback.state.h, 0.);
    const double beta = mFeedback.out.input;
    // TP34/35 and TP37 imply 2.62k plate-to-plate. Two 6L6s per side.
    constexpr double z = 2.62 * .5 * .825, tap = 2. * .95 / 18.097;
    const double rail = 485. - mSag;
    const double screen = 1. - mSag / 476.;
    double lower = -64., upper = 64., y = mLast;
    double a = 0., b = 0., winding = 0., draw = 0.;
    for (int i = 0; i < 9; ++i)
    {
      const auto split = mCurves->inverter(u - beta * y);
      a = split.a;
      b = split.b;
      const auto ia = mCurves->current(mA.grid(a)), ib = mCurves->current(mB.grid(b));
      const auto v = mCurves->load(z * screen * (ib.y - ia.y) / rail);
      winding = rail * tap * v.y;
      draw = 2. * screen * (ia.y + ib.y);
      const double value = mLeakage.low(mIron.high(winding));
      const double err = y - value;
      if (std::abs(err) < 1.e-8 || i == 8) { y = value; break; }
      if (err < 0.) lower = y;
      else upper = y;
      const double slope = z * screen * tap * v.dy * mLeakage.g * (1. - mIron.g)
                           * (ib.dy * (1. - mB.c.g) * split.db - ia.dy * (1. - mA.c.g) * split.da);
      const double next = y - err / (1. + beta * slope);
      y = next >= lower && next <= upper ? next : (lower + upper) * .5;
    }
    if constexpr (Probe) { tp[0] = mA.grid(a); tp[1] = mB.grid(b); tp[2] = p - u + beta * y; }
    mA.commit(a, mCharge, mRelease);
    mB.commit(b, mCharge, mRelease);
    mLeakage.commit(mIron.high(winding));
    mIron.commit(winding);
    mSag += mSagSpeed * (std::clamp(.059 * (draw - 90.), 0., 60.) - mSag);
    mFeedback.state.advance<false>(y);
    mLast = y;
    return y;
  }
};
} // namespace nam::vanta
