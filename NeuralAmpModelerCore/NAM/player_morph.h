#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <stdexcept>
#include <vector>

#include "dsp.h"

namespace nam::player
{
// The player and its resampler provide one audio buffer in each direction.
inline void RequireMonoModel(const nam::DSP& model)
{
  if (model.NumInputChannels() != 1 || model.NumOutputChannels() != 1)
    throw std::invalid_argument("Player models must have one input and one output channel");
}

// Runtime-only description of a two-head morph. The source models remain
// ordinary NAM payloads; this composite owns their alignment and blend law.
struct MorphSettings
{
  int delay_samples = 0;
  int polarity = 1;
  double level_scale = 1.0;
  double center_gain = 1.0;
  double smoothing_ms = 30.0;
  std::vector<double> primary_gain_output_scales;
  double primary_gain_min = 0.0;
  double primary_gain_max = 1.0;
  std::vector<double> secondary_gain_output_scales;
  double secondary_gain_min = 0.0;
  double secondary_gain_max = 1.0;
};

inline double InterpolateMorphGainScale(const std::vector<double>& scales, const double minimum, const double maximum,
                                        const double gain)
{
  if (scales.size() < 2U || !std::isfinite(gain))
    return 1.0;
  const double span = maximum - minimum;
  if (!std::isfinite(span) || span <= 0.0)
    return 1.0;
  const double position = std::clamp((gain - minimum) / span, 0.0, 1.0) * static_cast<double>(scales.size() - 1U);
  const auto left = std::min(static_cast<std::size_t>(position), scales.size() - 2U);
  return scales[left] + (position - static_cast<double>(left)) * (scales[left + 1U] - scales[left]);
}

// Render two independently loaded amp heads from the same input and expose one
// additional block-constant Morph parameter after the primary (and optional
// secondary) condition vectors. All memory is reserved by Reset(), so process()
// remains allocation-free. Alignment is applied at the models' native sample
// rate, before the plug-in's outer resampler.
class MorphingDSP final : public nam::DSP
{
public:
  MorphingDSP(std::unique_ptr<nam::DSP> primary, std::unique_ptr<nam::DSP> secondary,
              const double expected_sample_rate, const MorphSettings& settings)
  : nam::DSP(1, 1, expected_sample_rate)
  , mPrimary(std::move(primary))
  , mSecondary(std::move(secondary))
  , mSettings(settings)
  {
    if (mPrimary == nullptr || mSecondary == nullptr)
      throw std::invalid_argument("Morph models must both be present");
    RequireMonoModel(*mPrimary);
    RequireMonoModel(*mSecondary);
    if (mSettings.delay_samples < 0 || mSettings.delay_samples > 4096)
      throw std::invalid_argument("Morph delay is outside the supported range");
    if (mSettings.polarity != -1 && mSettings.polarity != 1)
      throw std::invalid_argument("Morph polarity must be -1 or 1");
    if (!std::isfinite(mSettings.level_scale) || mSettings.level_scale <= 0.0
        || mSettings.level_scale > 100.0)
      throw std::invalid_argument("Morph level scale is outside the supported range");
    if (!std::isfinite(mSettings.center_gain) || mSettings.center_gain < 0.25
        || mSettings.center_gain > 4.0)
      throw std::invalid_argument("Morph center gain is outside the supported range");
    if (!std::isfinite(mSettings.smoothing_ms) || mSettings.smoothing_ms < 0.0
        || mSettings.smoothing_ms > 1000.0)
      throw std::invalid_argument("Morph smoothing time is outside the supported range");

    mPrimaryParameterCount = mPrimary->NumGlobalParams();
    mSecondaryParameterCount = mSecondary->NumGlobalParams();
    if (mPrimaryParameterCount < 0 || mSecondaryParameterCount < 0
        || (mPrimaryParameterCount + mSecondaryParameterCount) >= 64)
      throw std::invalid_argument("Morph parameter count is outside the supported range");
    auto validate_gain_trim = [](const std::vector<double>& scales, const double minimum, const double maximum,
                                 const int param_count, const char* label) {
      if (scales.empty())
        return;
      if (param_count != 1 || scales.size() < 2U || !std::isfinite(minimum) || !std::isfinite(maximum)
          || !(minimum < maximum))
        throw std::invalid_argument(std::string("Morph ") + label + " gain trim configuration is invalid");
      for (const double scale : scales)
      {
        if (!std::isfinite(scale) || scale <= 0.0 || scale > 100.0)
          throw std::invalid_argument(std::string("Morph ") + label + " gain trim scale is outside the supported range");
      }
    };
    validate_gain_trim(mSettings.primary_gain_output_scales, mSettings.primary_gain_min, mSettings.primary_gain_max,
                       mPrimaryParameterCount, "primary");
    validate_gain_trim(mSettings.secondary_gain_output_scales, mSettings.secondary_gain_min,
                       mSettings.secondary_gain_max, mSecondaryParameterCount, "secondary");
    mDefaultParameters.assign(static_cast<std::size_t>(NumGlobalParams()), 0.5);

    // The primary capture defines calibration for the composite. The fixed
    // center compensation keeps the selected 50/50 blend close to that level.
    if (mPrimary->HasInputLevel())
      SetInputLevel(mPrimary->GetInputLevel());
    if (mPrimary->HasOutputLevel())
      SetOutputLevel(mPrimary->GetOutputLevel());
    if (mPrimary->HasLoudness())
      SetLoudness(mPrimary->GetLoudness());
  }

  int NumGlobalParams() const override { return mPrimaryParameterCount + mSecondaryParameterCount + 1; }

  std::size_t EstimatedOperationsPerSample() const override
  {
    return mPrimary->EstimatedOperationsPerSample() + mSecondary->EstimatedOperationsPerSample() + 12U;
  }

  void SetDefaultParams(const double* params, const int num_params) override
  {
    if (num_params != NumGlobalParams() || params == nullptr)
      throw std::invalid_argument("Morph default parameter count is invalid");
    for (int index = 0; index < num_params; ++index)
    {
      if (!std::isfinite(params[index]))
        throw std::invalid_argument("Morph default parameters must be finite");
      mDefaultParameters[static_cast<std::size_t>(index)] = params[index];
    }
    mPrimary->SetDefaultParams(
      mPrimaryParameterCount == 0 ? nullptr : mDefaultParameters.data(), mPrimaryParameterCount);
    mSecondary->SetDefaultParams(
      mSecondaryParameterCount == 0 ? nullptr : mDefaultParameters.data() + mPrimaryParameterCount,
      mSecondaryParameterCount);
    mDefaultMorph = std::clamp(mDefaultParameters.back(), 0.0, 1.0);
  }

  void Reset(const double sample_rate, const int max_buffer_size) override
  {
    if (!std::isfinite(sample_rate) || sample_rate <= 0.0 || max_buffer_size <= 0)
      throw std::invalid_argument("Morph reset configuration is invalid");
    if (std::isfinite(GetExpectedSampleRate()) && GetExpectedSampleRate() > 0.0
        && std::abs(sample_rate - GetExpectedSampleRate()) > 1.0e-6)
      throw std::invalid_argument("Morph composite must run at its native sample rate");

    mExternalSampleRate = sample_rate;
    mHaveExternalSampleRate = true;
    SetMaxBufferSize(max_buffer_size);
    mPrimaryOutput.assign(static_cast<std::size_t>(max_buffer_size), 0.0);
    mSecondaryOutput.assign(static_cast<std::size_t>(max_buffer_size), 0.0);
    mPrimaryOutputPointer = mPrimaryOutput.data();
    mSecondaryOutputPointer = mSecondaryOutput.data();
    mDelayLine.assign(static_cast<std::size_t>(mSettings.delay_samples), 0.0);
    mDelayPosition = 0U;
    mCurrentMorph = mDefaultMorph;
    mPrimaryTrimScale = 0.0;
    mSecondaryTrimScale = 0.0;
    mSmoothingCoefficient = mSettings.smoothing_ms <= 0.0
                              ? 0.0
                              : std::exp(-1.0 / (0.001 * mSettings.smoothing_ms * sample_rate));

    mPrimary->Reset(sample_rate, max_buffer_size);
    mSecondary->Reset(sample_rate, max_buffer_size);
  }

  void prewarm() override
  {
    mPrimary->prewarm();
    mSecondary->prewarm();
    std::fill(mDelayLine.begin(), mDelayLine.end(), 0.0);
    mDelayPosition = 0U;
    mCurrentMorph = mDefaultMorph;
    mPrimaryTrimScale = 0.0;
    mSecondaryTrimScale = 0.0;
  }

  void process(NAM_SAMPLE** input, NAM_SAMPLE** output, const int num_frames) override
  {
    process(input, output, num_frames, mDefaultParameters.data(), NumGlobalParams());
  }

  void process(NAM_SAMPLE** input, NAM_SAMPLE** output, const int num_frames, const double* params,
               const int num_params) override
  {
    if (num_frames < 0 || static_cast<std::size_t>(num_frames) > mPrimaryOutput.size())
      throw std::invalid_argument("Morph process block exceeds the prepared size");
    if (num_params != NumGlobalParams() || params == nullptr)
      throw std::invalid_argument("Morph process parameter count is invalid");
    if (input == nullptr || output == nullptr || input[0] == nullptr || output[0] == nullptr)
      throw std::invalid_argument("Morph process buffers are invalid");

    if (num_frames == 0)
      return; // A host probe must not consume the next trim ramp.

    mPrimary->process(
      input, &mPrimaryOutputPointer, num_frames, mPrimaryParameterCount == 0 ? nullptr : params,
      mPrimaryParameterCount);
    if (mSecondaryParameterCount == 0)
      mSecondary->process(input, &mSecondaryOutputPointer, num_frames);
    else
      mSecondary->process(
        input, &mSecondaryOutputPointer, num_frames, params + mPrimaryParameterCount, mSecondaryParameterCount);

    const double primary_target_trim =
      mSettings.primary_gain_output_scales.empty()
        ? 1.0
        : InterpolateMorphGainScale(mSettings.primary_gain_output_scales, mSettings.primary_gain_min,
                                    mSettings.primary_gain_max, params[0]);
    const double secondary_target_trim =
      mSettings.secondary_gain_output_scales.empty()
        ? 1.0
        : InterpolateMorphGainScale(mSettings.secondary_gain_output_scales, mSettings.secondary_gain_min,
                                    mSettings.secondary_gain_max, params[mPrimaryParameterCount]);
    const double primary_start_trim = mPrimaryTrimScale > 0.0 ? mPrimaryTrimScale : primary_target_trim;
    const double secondary_start_trim = mSecondaryTrimScale > 0.0 ? mSecondaryTrimScale : secondary_target_trim;
    const double inv_frames = 1.0 / static_cast<double>(num_frames);
    const double primary_trim_step = (primary_target_trim - primary_start_trim) * inv_frames;
    const double secondary_trim_step = (secondary_target_trim - secondary_start_trim) * inv_frames;
    mPrimaryTrimScale = primary_target_trim;
    mSecondaryTrimScale = secondary_target_trim;

    const double raw_morph = params[mPrimaryParameterCount + mSecondaryParameterCount];
    const double target_morph =
      std::isfinite(raw_morph) ? std::clamp(raw_morph, 0.0, 1.0) : mCurrentMorph;
    // Keep both models warm, including at the endpoints. Once the controls
    // settle, the undelayed mix has constant coefficients across this block.
    const double secondary_scale = static_cast<double>(mSettings.polarity) * mSettings.level_scale;
    if (mDelayLine.empty() && target_morph == mCurrentMorph && primary_trim_step == 0.0 && secondary_trim_step == 0.0)
    {
      const double compensation = 1.0 + 4.0 * (mSettings.center_gain - 1.0) * target_morph * (1.0 - target_morph);
      for (int frame = 0; frame < num_frames; ++frame)
      {
        const double primary = mPrimaryOutput[frame] * primary_target_trim;
        const double secondary = mSecondaryOutput[frame] * secondary_target_trim * secondary_scale;
        output[0][frame] = static_cast<NAM_SAMPLE>(
          compensation * ((1.0 - target_morph) * primary + target_morph * secondary));
      }
      return;
    }
    for (int frame = 0; frame < num_frames; ++frame)
    {
      const double step_index = static_cast<double>(frame + 1);
      const double primary =
        mPrimaryOutput[static_cast<std::size_t>(frame)] * (primary_start_trim + primary_trim_step * step_index);
      double secondary =
        mSecondaryOutput[static_cast<std::size_t>(frame)] * (secondary_start_trim + secondary_trim_step * step_index);
      if (!mDelayLine.empty())
      {
        const double delayed = mDelayLine[mDelayPosition];
        mDelayLine[mDelayPosition] = secondary;
        if (++mDelayPosition == mDelayLine.size()) mDelayPosition = 0U;
        secondary = delayed;
      }
      secondary *= secondary_scale;

      mCurrentMorph = target_morph + mSmoothingCoefficient * (mCurrentMorph - target_morph);
      if (std::abs(mCurrentMorph - target_morph) < 1.0e-12)
        mCurrentMorph = target_morph;
      const double compensation =
        1.0 + 4.0 * (mSettings.center_gain - 1.0) * mCurrentMorph * (1.0 - mCurrentMorph);
      output[0][frame] = static_cast<NAM_SAMPLE>(
        compensation * ((1.0 - mCurrentMorph) * primary + mCurrentMorph * secondary));
    }
  }

private:
  std::unique_ptr<nam::DSP> mPrimary;
  std::unique_ptr<nam::DSP> mSecondary;
  MorphSettings mSettings;
  int mPrimaryParameterCount = 0;
  int mSecondaryParameterCount = 0;
  std::vector<double> mDefaultParameters;
  std::vector<NAM_SAMPLE> mPrimaryOutput;
  std::vector<NAM_SAMPLE> mSecondaryOutput;
  NAM_SAMPLE* mPrimaryOutputPointer = nullptr;
  NAM_SAMPLE* mSecondaryOutputPointer = nullptr;
  std::vector<NAM_SAMPLE> mDelayLine;
  std::size_t mDelayPosition = 0U;
  double mDefaultMorph = 0.5;
  double mCurrentMorph = 0.5;
  double mPrimaryTrimScale = 0.0;
  double mSecondaryTrimScale = 0.0;
  double mSmoothingCoefficient = 0.0;
};
} // namespace nam::player
