#pragma once

// Trapezoidal companions for the small RC networks between valve sections.
// Units throughout are V, mA, kOhm, F, Hz. Node 0 is AC ground.
// Only the linear network is eliminated. Capacitor charges, valve currents
// and cathode voltages are stateful and evaluated at the internal rate.

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>

namespace nam::vanta
{
inline double parallel(double a, double b) noexcept { return a * b / (a + b); }

// The service drawings specify the fraction of total resistance at noon.
// Interpolate audio tapers smoothly through both stops and that point.
inline double pot(double x, double noon) noexcept
{
  if (noon == .5) return x;
  const double k = 2. * std::log((1. - noon) / noon);
  return std::expm1(k * x) / std::expm1(k);
}

template <int C>
struct Row
{
  std::array<double, C> h{};
  double input = 0., plate = 0., grid = 0.;

  double linear(const std::array<double, C>& memory, double in) const noexcept
  {
    double y = in * input;
    for (int i = 0; i < C; ++i) y += h[i] * memory[i];
    return y;
  }
};

template <int C>
struct Charge
{
  std::array<Row<C>, C> next{};
  std::array<double, C> h{};

  template <bool Valve>
  void advance(double in, double ip = 0., double ig = 0.) noexcept
  {
    // Voltage history h = v + i/G. For i[n] = G*(v[n] - h[n-1]),
    // h[n] = 2*v[n] - h[n-1]. Preserve it across pot movements.
    std::array<double, C> updated;
    for (int i = 0; i < C; ++i)
    {
      const auto& r = next[i];
      double v = r.linear(h, in);
      if constexpr (Valve) v += ip * r.plate + ig * r.grid;
      updated[i] = 2. * v - h[i];
    }
    h = updated;
  }
};

template <int N, int C>
class Network
{
public:
  explicit Network(double fs) : mRate(fs) {}

  void r(int a, int b, double kOhms) noexcept
  {
    // A milliohm at a shorted pot stop keeps the topology fixed.
    stamp(a, b, 1. / std::max(.000001, kOhms));
  }

  void c(int a, int b, double farads) noexcept
  {
    assert(mCount < C);
    const double g = 2.e3 * mRate * farads;
    stamp(a, b, g);
    mCaps[mCount++] = {a, b, g};
  }

  void drive(int a, double kOhms) noexcept
  {
    mSource = a;
    mG = 1. / std::max(.000001, kOhms);
    stamp(a, 0, mG);
  }

  void reduce(Charge<C>& state, int p = 0, int g = 0, int k = 0) noexcept
  {
    // G is positive definite on connected nodes. Pad unused nodes with
    // a unit diagonal so each topology uses a bounded, fixed-size solve.
    for (int i = 1; i <= N; ++i)
    {
      if (mY[i][i] == 0.) mY[i][i] = 1.;
      mZ[i][i] = 1.;
    }
    for (int i = 1; i <= N; ++i)
    {
      const double scale = 1. / mY[i][i];
      for (int j = 1; j <= N; ++j)
      {
        mY[i][j] *= scale;
        mZ[i][j] *= scale;
      }
      for (int t = 1; t <= N; ++t)
      {
        if (t == i || mY[t][i] == 0.) continue;
        const double f = mY[t][i];
        for (int j = 1; j <= N; ++j)
        {
          mY[t][j] -= f * mY[i][j];
          mZ[t][j] -= f * mZ[i][j];
        }
      }
    }
    mPlate = p;
    mGrid = g;
    mCathode = k;
    for (int i = 0; i < C; ++i) state.next[i] = voltage(mCaps[i].a, mCaps[i].b);
  }

  Row<C> voltage(int a, int b = 0) const noexcept
  {
    const auto z = [&](int t) { return mZ[a][t] - mZ[b][t]; };
    Row<C> result;
    result.input = z(mSource) * mG;
    result.plate = z(mCathode) - z(mPlate);
    result.grid = z(mCathode) - z(mGrid);
    for (int i = 0; i < C; ++i)
    {
      const auto& cap = mCaps[i];
      result.h[i] = (z(cap.a) - z(cap.b)) * cap.g;
    }
    return result;
  }

private:
  void stamp(int a, int b, double g) noexcept
  {
    if (a) mY[a][a] += g;
    if (b) mY[b][b] += g;
    if (a && b)
    {
      mY[a][b] -= g;
      mY[b][a] -= g;
    }
  }

  struct Capacitor { int a = 0, b = 0; double g = 0.; };
  double mRate, mG = 0.;
  int mCount = 0, mSource = 0, mPlate = 0, mGrid = 0, mCathode = 0;
  std::array<Capacitor, C> mCaps{};
  double mY[N + 1][N + 1]{}, mZ[N + 1][N + 1]{};
};

template <int C>
struct Passive
{
  Charge<C> state;
  Row<C> out;
  template <int N>
  void set(Network<N, C>& net, int node) noexcept
  {
    net.reduce(state);
    out = net.voltage(node);
  }
  double process(double input) noexcept
  {
    const double result = out.linear(state.h, input);
    state.template advance<false>(input);
    return result;
  }
};

// Smooth 12AX7 plate-current law, after Norman Koren's equations (4).
// The small, immutable tables evaluate the two transcendental functions
// and their derivatives. No waveform or measured amplifier is stored.
struct Law
{
  struct Point { double y, dy; };
  static constexpr int kLogScale = 16, kPowerScale = 256;
  std::array<Point, 48 * kLogScale + 1> log;
  std::array<Point, 12 * kPowerScale + 1> power;

  Law()
  {
    for (std::size_t i = 0; i < log.size(); ++i)
    {
      const double e = std::exp(double(i) / kLogScale - 24.);
      log[i] = {std::log1p(e), e / ((1. + e) * kLogScale)};
    }
    for (std::size_t i = 0; i < power.size(); ++i)
    {
      const double x = double(i) / kPowerScale;
      const double y = (2000. / 1060.) * std::pow(x, 1.4);
      power[i] = {y, i ? 1.4 * y / double(i) : 0.};
    }
  }

  static const Law& instance()
  {
    static const Law law;
    return law;
  }

  static Point interpolate(const Point* table, double x) noexcept
  {
    const auto i = static_cast<int>(x);
    const double f = x - i;
    const auto a = table[i], b = table[i + 1];
    const double c2 = 3. * (b.y - a.y) - 2. * a.dy - b.dy;
    const double c3 = a.dy + b.dy - 2. * (b.y - a.y);
    return {a.y + f * (a.dy + f * (c2 + f * c3)), a.dy + f * (2. * c2 + 3. * f * c3)};
  }

  struct Current { double ma, gp, gm; };
  Current at(double p, double g) const noexcept
  {
    if (!(p > 0.)) return {};
    const double div = 1. / std::sqrt(p * p + 300.);
    const double u = 600. * g * div;
    const double x = 6. + u;
    if (!(x > -24.)) return {};
    const Point s = x >= 23.999 ? Point{x, 1. / kLogScale}
                                 : interpolate(log.data(), (x + 24.) * kLogScale);
    const double e = p * s.y / 600.;
    if (e >= 11.999) return {power.back().y, 0., 0.};
    const auto v = interpolate(power.data(), e * kPowerScale);
    const double a = v.dy * kPowerScale, b = s.dy * kLogScale;
    const double q = p * div;
    return {v.y, a * (s.y - b * u * q * q) / 600., a * b * q};
  }
};

// Solve a triode and the RC network on its input side together. The
// previous plate drives the network via its small-signal source impedance.
// All network voltages and port currents are deviations from DC bias.
template <int C>
class Triode
{
public:
  void prepare(double supply, double ra, double rk, double ck = 0., double gridBias = 0.)
  {
    mLaw = &Law::instance();
    mRa = ra;
    mRk = rk;
    mCk = ck;
    mState.h.fill(0.);
    mDelta = mLastP = mLastG = mSlopeP = mSlopeG = 0.;
    double lo = 0., hi = supply / (ra + rk);
    for (int i = 0; i < 50; ++i)
    {
      const double a = .5 * (lo + hi);
      const auto dc = mLaw->at(supply - (ra + rk) * a, gridBias - rk * a);
      if (a < dc.ma) lo = a;
      else hi = a;
    }
    mIa = .5 * (lo + hi);
    mVp = supply - (ra + rk) * mIa;
    mVg = gridBias - rk * mIa;
    const auto dc = mLaw->at(mVp, mVg);
    const double rp = 1. / std::max(dc.gp, .000001);
    impedance = parallel(ra, rp + (ck ? 0. : rk * (1. + dc.gm * rp)));
    plateDC = supply - ra * mIa;
  }

  // Node 1 = grid, 2 = plate, 3 = cathode. Feedback capacitance is
  // explicit, so the Miller pole moves with gain and operating point.
  template <int N>
  void connect(Network<N, C>& net, bool follower = false, bool externalCathode = false) noexcept
  {
    net.r(2, 0, mRa);
    if (!externalCathode) net.r(3, 0, mRk);
    if (mCk > 0.) net.c(3, 0, mCk);
    net.c(1, 3, 1.6e-12);
    net.c(1, 2, 1.7e-12);
    net.reduce(mState, 2, 1, 3);
    mP = net.voltage(2, 3);
    mG = net.voltage(1, 3);
    mOut = net.voltage(follower ? 3 : 2);
    mInvR = 1. / std::max(.000001, -mP.plate);
  }

  double process(double in) noexcept
  {
    const double vp = mVp + mP.linear(mState.h, in);
    const double vg = mVg + mG.linear(mState.h, in);
    // Predict the current from the local implicit derivatives at the
    // previous solution. The grid and cathode histories are still solved
    // at this sample. Leave the cutoff solution just inside the bracket.
    double lo = -mIa - 1.e-12, hi = std::max(lo, vp * mInvR);
    double ip = std::clamp(mDelta + (vp - mLastP) * mSlopeP + (vg - mLastG) * mSlopeG, lo, hi);
    double ig = 0.;
    constexpr int maxIterations = 16;
    for (int iter = 0; iter < maxIterations; ++iter)
    {
      // Thevenin reduction at the grid. Invert a quadratic knee followed
      // by the 2k conducting region directly, including grid charging.
      double d = 0.;
      ig = 0.;
      const double open = vg + ip * mG.plate;
      const double x = open + .15;
      if (x > 0.)
      {
        const double rg = -mG.grid;
        if (x >= .7 + .175 * rg)
        {
          d = 1. / (2. + rg);
          ig = (x - .35) * d;
        }
        else
        {
          const double t = 2. * x / (1. + std::sqrt(1. + (4. / 2.8) * rg * x));
          ig = t * t / 2.8;
          d = t / (1.4 + rg * t);
        }
      }
      const double p = vp + mP.plate * ip + mP.grid * ig;
      const auto curve = mLaw->at(p, open + mG.grid * ig);
      const double err = ip + mIa - curve.ma;
      const double dig = d * mG.plate;
      const double jac = 1. - curve.gp * (mP.plate + mP.grid * dig)
                            - curve.gm * (mG.plate + mG.grid * dig);
      if (std::abs(err) < 1.e-10 || iter == maxIterations - 1)
      {
        const double inv = 1. / jac;
        mSlopeP = curve.gp * inv;
        mSlopeG = (curve.gm * (1. + mG.grid * d) + curve.gp * mP.grid * d) * inv;
        break;
      }
      if (err > 0.) hi = ip;
      else lo = ip;
      const double trial = ip - err / jac;
      // Across the onset of grid current the incremental load changes
      // rapidly. Land on the knee first. A Newton step back to either
      // tested endpoint would cycle, so insist on a strict interior step.
      const double knee = vg + .15;
      if (x * (knee + trial * mG.plate) < 0. && std::abs(x) > .0001 &&
          -knee > hi * mG.plate && -knee < lo * mG.plate)
        ip = -knee / mG.plate;
      else
        ip = trial > lo && trial < hi ? trial : .5 * (lo + hi);
    }
    mLastP = vp;
    mLastG = vg;
    mDelta = ip;
    const double out = mOut.linear(mState.h, in) + mOut.plate * ip + mOut.grid * ig;
    mState.template advance<true>(in, ip, ig);
    return out;
  }

  double impedance = 0., plateDC = 0.;

private:
  const Law* mLaw = nullptr;
  double mRa{}, mRk{}, mCk{}, mIa{}, mVp{}, mVg{}, mInvR{}, mDelta{};
  double mLastP{}, mLastG{}, mSlopeP{}, mSlopeG{};
  Row<C> mP, mG, mOut;
  Charge<C> mState;
};
} // namespace nam::vanta
