#pragma once

#include "../player_manifest.h"
#include "FireWeights.h"
#include "RateBridge.h"
#include "Vanta.h"

namespace nam::vanta
{
// Keep the stored controls in their original 0..10 domain. The corresponding
// physical ranges are part of the recording, independent of host automation units.
struct FireRange
{
  const char* id;
  int low, high;
  bool clock;
  double physical(double normalized) const noexcept
  {
    return low + std::clamp(normalized, 0., 1.) * (high - low);
  }
  double normalized(double position) const noexcept
  {
    return std::clamp((position - low) / (high - low), 0., 1.);
  }
};
inline constexpr std::array<FireRange,5> kFireRanges{{
  {"lead_gain", 9, 15, true}, {"bass", 4, 9, false}, {"middle", 4, 9, false},
  {"treble", 4, 9, false}, {"presence", 8, 14, true}
}};
// Full-scale sine at the input of the reamped head. Verify every donor at load.
inline constexpr double kFireReferenceDBU = -0.54;
inline constexpr Knobs kFireDefault{6.83333333333, 2.5, 7.779134114583, 7.435546875, 7., 0., 0.};
inline constexpr int kFire = 3;

class Fire
{
  using Params = std::array<double, 5>;
  static constexpr int block = 64;
  FireWeights mWeights;
  std::unique_ptr<nam::DSP> mModel;
  nam::player::Manifest mManifest;
  rate::Bridge<block> mRate;
  FireMotion mMotion;
  FireRest mRest;
  Params mParams{};
  double mTrim = 0., mBaseline = 0.;
  bool mConvert = false;

  static FirePoint point(const Knobs& k) noexcept
  {
    auto norm = [](double x) { return std::isfinite(x) ? float(std::clamp(x * .1, 0., 1.)) : 0.f; };
    return {norm(k[5]), norm(k[6])};
  }

  Params parameters(const Knobs& k) const noexcept
  {
    Params out{};
    for (int j = 0; j < 5; ++j)
    {
      const double value = std::isfinite(k[j]) ? std::clamp(k[j], 0., 10.) : kFireDefault[j];
      out[j] = mManifest.controls[j].ModelValueFromNormalized(value * .1);
    }
    return out;
  }

  void render(double* src, double* dst, int n, const Params& params, FirePoint target)
  {
    while (n > 0)
    {
      const int count = mMotion.limit(std::min(n, block));
      const auto xy = mMotion.advance(target, count);
      mWeights.begin(xy);
      mModel->process(&src, &dst, count, params.data(), 5);
      mRest.process(src, dst, count, mWeights.moving || mParams != params);
      mWeights.finish();
      mManifest.ApplyOutputTrim(dst, count, params[0], &mTrim);
      for (int j = 0; j < count; ++j) dst[j] -= mBaseline;
      mParams = params;
      src += count;
      dst += count;
      n -= count;
    }
  }

public:
  // All I/O, validation and construction happen before render. Three donor
  // models are discarded after copying their varying coefficients. Only
  // the original A2 keeps a processing history.
  explicit Fire(const std::filesystem::path& dir)
  {
    constexpr const char* names[] = {"Original.dess", "Tight.dess", "Focus.dess"};
    constexpr const char* modelHashes[] = {
      "2832e5fb72e1402849b83ec22bd8d9ed387809b26cced6007f9e29aebd6ce9b7",
      "2b843db8a2078962623163e397af2cd90a84a376f026b656852a432b596c7860",
      "9ac5aafd660e237a2ec1f092efc6ecc90ac4bd8b439a7d098c6d951f9e8f6a1f",
      "3a8bc5ec75b56bcef7c50dcd4313eb7564f7a19a18cd331042a5b186672fa696"
    };
    std::array<std::unique_ptr<nam::DSP>, 4> bank;
    for (int i = 0; i < 3; ++i)
    {
      auto manifest = nam::player::LoadManifest(dir / names[i], 5);
      if (manifest.model_sha256 != modelHashes[i] || manifest.controls.size() != 5)
        throw std::runtime_error("Unexpected DessFire capture");
      for (int j = 0; j < 5; ++j)
      {
        const auto& c = manifest.controls[j];
        const auto& range = kFireRanges[j];
        if (c.id != range.id || c.model_parameter_index != j || c.minimum != 0. || c.maximum != 1.
            || c.display_minimum != range.low || c.display_maximum != range.high || c.taper != "linear"
            || c.unit != (range.clock ? "clock h" : "detent"))
          throw std::runtime_error("Incompatible DessFire conditioning");
      }
      bank[i] = nam::player::LoadPlayerDSP(manifest);
      if (!i) mManifest = std::move(manifest);
    }
    bank[3] = nam::player::detail::LoadVerifiedModel(dir / "Both.nam", modelHashes[3]);
    for (const auto& model : bank)
      if (!model || model->GetExpectedSampleRate() != 48000. || model->NumGlobalParams() != 5 ||
          model->NumInputChannels() != 1 || model->NumOutputChannels() != 1)
        throw std::runtime_error("Incompatible DessFire engine");
      else if (!model->HasInputLevel() || !std::isfinite(model->GetInputLevel())
               || std::abs(model->GetInputLevel() - kFireReferenceDBU) > 1.e-6)
        throw std::runtime_error("Incompatible DessFire input reference");
    wireFire(mWeights, bank[0].get(), bank[1].get(), bank[2].get(), bank[3].get());
    mModel = std::move(bank[0]);
    mModel->Reset(48000., block);
  }

  static int latency(double fs) noexcept
  {
    if (fs == 48000.) return 0;
    const auto low = std::min(fs, 48000.);
    return int(std::lround(std::ceil(20. * fs / low) + std::ceil(20. * 48000. / low) * fs / 48000.));
  }

  void prepare(double fs)
  {
    mConvert = fs != 48000.;
    if (mConvert) mRate.Reset(fs, block);
  }

  void restart(const Knobs& controls)
  {
    const auto xy = point(controls);
    mMotion.jump(xy);
    mWeights.finish();
    mWeights.set(xy);
    mParams = parameters(controls);
    primeFire(*mModel, mParams.data());
    if (mConvert) mRate.clear();
    mRest = {};
    mTrim = mBaseline = 0.;
    double silent = 0., steady = 0.;
    render(&silent, &steady, 1, mParams, xy);
    mBaseline = steady;
  }

  void process(double* input, double* output, int frames, const Knobs& controls)
  {
    const auto params = parameters(controls);
    const auto target = point(controls);
    if (!mConvert) render(input, output, frames, params, target);
    else mRate.ProcessBlock(&input, &output, frames, [&](double** x, double** y, int n) {
      render(x[0], y[0], n, params, target);
    });
  }
};
} // namespace nam::vanta
