#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "dess_package.h"
#include "dsp.h"
#include "get_dsp.h"
#include "json.hpp"
#include "model_validation.h"
#include "player_morph.h"
#include "sha256.h"
#include "slimmable.h"

namespace nam::player
{
inline constexpr std::size_t kMaxManifestJsonNodes = 16384U;
inline constexpr std::size_t kMaxManifestControls = 64U;
inline constexpr int kMaxDAWConditionControls = 8;

struct Control
{
  std::string id;
  std::string label;
  std::string unit;
  // Capture projects already persist this optional field. Older manifests did
  // not, so linear remains the wire-compatible default.
  std::string taper = "linear";
  double minimum = 0.0;
  double maximum = 1.0;
  double default_value = 0.5;
  double display_minimum = std::numeric_limits<double>::quiet_NaN();
  double display_maximum = std::numeric_limits<double>::quiet_NaN();
  int model_parameter_index = -1;

  double ModelValueFromNormalized(const double normalized) const
  {
    if (!std::isfinite(normalized))
      return default_value;
    return minimum + std::clamp(normalized, 0.0, 1.0) * (maximum - minimum);
  }

  double NormalizedDefault() const { return std::clamp((default_value - minimum) / (maximum - minimum), 0.0, 1.0); }

  bool HasDisplayRange() const
  {
    return std::isfinite(display_minimum) && std::isfinite(display_maximum) && display_minimum < display_maximum;
  }

  double DisplayMinimum() const
  {
    if (HasDisplayRange())
      return display_minimum;
    return unit == "%" && minimum >= 0.0 && maximum <= 1.0 ? minimum * 100.0 : minimum;
  }

  double DisplayMaximum() const
  {
    if (HasDisplayRange())
      return display_maximum;
    return unit == "%" && minimum >= 0.0 && maximum <= 1.0 ? maximum * 100.0 : maximum;
  }

  double DisplayValueFromNormalized(const double normalized) const
  {
    const double safe_normalized = std::isfinite(normalized) ? std::clamp(normalized, 0.0, 1.0) : NormalizedDefault();
    return DisplayMinimum() + safe_normalized * (DisplayMaximum() - DisplayMinimum());
  }

  bool IsSwitch() const { return taper == "switch"; }
};

struct FixedControl
{
  std::string id;
  std::string label;
  std::string taper = "switch";
  double value = 0.0;
  double minimum = 0.0;
  double maximum = 1.0;
  std::string unit;

  bool IsSwitch() const { return taper == "switch"; }
  bool IsLinear() const { return taper == "linear"; }
  bool IsOn() const { return value > 0.5; }
};

struct RuntimeQuality
{
  std::string mode = "fixed";
  double default_size = 1.0;
  std::vector<double> breakpoints;
};

struct Morph
{
  bool enabled = false;
  std::filesystem::path model_path;
  std::string model_sha256;
  std::string parameter_mode = "snapshot";
  int global_condition_size = 0;
  double sample_rate = 48000.0;
  RuntimeQuality runtime_quality;
  MorphSettings settings;
  std::string from_label = "GER";
  std::string to_label = "BRIT";
};

struct Manifest
{
  std::filesystem::path manifest_path;
  std::filesystem::path model_path;
  bool embedded_package = false;
  std::string artifact_id;
  std::string name;
  // Presentation selects one of the player's own original, compiled shells.
  // It never names an arbitrary file, so a package cannot make the UI read
  // unverified image bytes or escape the application bundle.
  std::string head_shell_style = "studio-black-v1";
  // Optional bounded tokens let the player group separately packaged voices
  // into one product experience. They are presentation/catalog metadata only:
  // the selected package path remains the persisted and hash-verified state.
  std::string product_family;
  std::string product_variant;
  std::string model_sha256;
  std::string parameter_mode;
  int global_condition_size = 0;
  double sample_rate = 48000.0;
  // Linear output gains, precomputed off the audio thread at equally spaced
  // positions on the single Gain knob. The amplifier always sees its original DI.
  std::vector<double> gain_output_scales;

  double OutputTrimScale(double gain) const
  {
    if (gain_output_scales.size() < 2U || controls.empty() || !std::isfinite(gain)) return 1.0;
    const auto& knob = controls.front();
    const double span = knob.maximum - knob.minimum;
    if (!std::isfinite(span) || span <= 0.0) return 1.0;
    const double position = std::clamp((gain - knob.minimum) / span, 0.0, 1.0)
                            * static_cast<double>(gain_output_scales.size() - 1U);
    const auto left = std::min(static_cast<size_t>(position), gain_output_scales.size() - 2U);
    return gain_output_scales[left] + (position - static_cast<double>(left))
                                        * (gain_output_scales[left + 1U] - gain_output_scales[left]);
  }

  // When rampFrom holds the previous block's positive scale, the trim moves
  // linearly to the new scale across this block so Gain sweeps do not step.
  // rampFrom is updated to the scale reached at the end of the block.
  void ApplyOutputTrim(NAM_SAMPLE* audio, int frames, double gain, double* rampFrom = nullptr) const
  {
    if (gain_output_scales.empty() || frames <= 0) return;
    const double scale = OutputTrimScale(gain);
    const double start = rampFrom != nullptr && *rampFrom > 0.0 ? *rampFrom : scale;
    if (rampFrom != nullptr) *rampFrom = scale;
    if (start == scale)
    {
      for (int i = 0; i < frames; ++i) audio[i] *= scale;
      return;
    }
    const double step = (scale - start) / static_cast<double>(frames);
    for (int i = 0; i < frames; ++i) audio[i] *= start + step * static_cast<double>(i + 1);
  }

  std::vector<Control> controls;
  std::vector<FixedControl> fixed_controls;
  RuntimeQuality runtime_quality;
  Morph morph;

  std::vector<double> DefaultModelParameters() const
  {
    std::vector<double> result(controls.size(), 0.5);
    for (const auto& control : controls)
      result.at(static_cast<std::size_t>(control.model_parameter_index)) = control.default_value;
    return result;
  }

  int PlayerParameterCount() const { return static_cast<int>(controls.size()); }
};

namespace detail
{
inline bool IsWithin(const std::filesystem::path& base, const std::filesystem::path& candidate)
{
  const auto mismatch = std::mismatch(base.begin(), base.end(), candidate.begin(), candidate.end());
  return mismatch.first == base.end();
}

inline std::string RequiredString(const nlohmann::json& object, const char* key, const std::size_t max_length)
{
  const auto it = object.find(key);
  if (it == object.end() || !it->is_string())
    throw std::invalid_argument(std::string("Manifest ") + key + " must be a string");
  const auto value = it->get<std::string>();
  if (value.empty() || value.size() > max_length)
    throw std::invalid_argument(std::string("Manifest ") + key + " length is invalid");
  return value;
}

inline double RequiredFiniteNumber(const nlohmann::json& object, const char* key)
{
  const auto it = object.find(key);
  if (it == object.end() || !it->is_number())
    throw std::invalid_argument(std::string("Manifest ") + key + " must be numeric");
  const double value = it->get<double>();
  if (!std::isfinite(value))
    throw std::invalid_argument(std::string("Manifest ") + key + " must be finite");
  return value;
}

inline RuntimeQuality ParseRuntimeQuality(const nlohmann::json& model)
{
  RuntimeQuality quality;
  const auto quality_it = model.find("runtime_quality");
  if (quality_it == model.end())
    return quality;
  if (!quality_it->is_object())
    throw std::invalid_argument("Manifest runtime_quality must be an object");
  quality.mode = RequiredString(*quality_it, "mode", 32U);
  if (quality.mode != "fixed" && quality.mode != "slimmable")
    throw std::invalid_argument("Manifest runtime_quality mode is unsupported");
  const auto default_size_it = quality_it->find("default_size");
  if (default_size_it != quality_it->end())
  {
    if (!default_size_it->is_number())
      throw std::invalid_argument("Manifest runtime_quality default_size must be numeric");
    quality.default_size = default_size_it->get<double>();
    if (!std::isfinite(quality.default_size) || quality.default_size < 0.0 || quality.default_size > 1.0)
      throw std::invalid_argument("Manifest runtime_quality default_size must be in [0, 1]");
  }
  const auto breakpoints_it = quality_it->find("breakpoints");
  if (breakpoints_it != quality_it->end())
  {
    if (!breakpoints_it->is_array() || breakpoints_it->size() > 64U)
      throw std::invalid_argument("Manifest runtime_quality breakpoints must be a bounded array");
    for (const auto& breakpoint : *breakpoints_it)
    {
      if (!breakpoint.is_number())
        throw std::invalid_argument("Manifest runtime_quality breakpoints must be numeric");
      const double value = breakpoint.get<double>();
      if (!std::isfinite(value))
        throw std::invalid_argument("Manifest runtime_quality breakpoints must be finite");
      quality.breakpoints.push_back(value);
    }
  }
  return quality;
}

inline std::unique_ptr<nam::DSP> LoadVerifiedModel(const std::filesystem::path& path,
                                                   const std::string& expected_sha256)
{
  if (!IsLowerHexSha256(expected_sha256))
    throw std::invalid_argument("Verified model SHA-256 is invalid");
  if (!std::filesystem::is_regular_file(path))
    throw std::invalid_argument("Verified model path is not a regular file");
  const auto file_size = std::filesystem::file_size(path);
  if (file_size == 0U || file_size > nam::kMaxSerializedModelBytes)
    throw std::invalid_argument("Verified model is empty or exceeds 64 MiB");

  std::ifstream input(path, std::ios::binary);
  if (!input.is_open())
    throw std::runtime_error("Unable to open verified model");
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(file_size));
  input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (input.gcount() != static_cast<std::streamsize>(bytes.size()) || input.peek() != std::char_traits<char>::eof())
    throw std::runtime_error("Verified model changed while it was being read");
  if (DigestHex(Sha256Bytes(bytes.data(), bytes.size())) != expected_sha256)
    throw std::invalid_argument("Verified model SHA-256 does not match the manifest");

  // Parse the exact bytes that were hashed. Reopening the path here would
  // reintroduce a check/use race for mutable package-cache or loose-model
  // files.
  return nam::get_dsp_from_bytes(bytes);
}

inline bool IsPresentationToken(const std::string& value)
{
  return !value.empty() && value.size() <= 64U
         && std::all_of(value.begin(), value.end(), [](const unsigned char character) {
              return (character >= 'a' && character <= 'z') || (character >= '0' && character <= '9')
                     || character == '-';
            });
}

inline Manifest ParseManifestBytes(const std::filesystem::path& manifest_path, const std::uint8_t* manifest_bytes,
                                   const std::size_t manifest_size, const int max_condition_controls,
                                   const std::string& expected_manifest_sha256,
                                   const ParsedDessPackage* embedded_package)
{
  if (manifest_bytes == nullptr || manifest_size == 0U || manifest_size > kMaxManifestBytes)
    throw std::invalid_argument("Manifest is empty or exceeds the 1 MiB player limit");
  if (!expected_manifest_sha256.empty()
      && (!IsLowerHexSha256(expected_manifest_sha256)
          || DigestHex(Sha256Bytes(manifest_bytes, manifest_size)) != expected_manifest_sha256))
    throw std::invalid_argument("Player manifest SHA-256 does not match its package");

  std::size_t node_count = 0U;
  const auto check_depth_and_nodes = [&node_count](int parent_depth, nlohmann::json::parse_event_t event,
                                                   nlohmann::json&) {
    using Event = nlohmann::json::parse_event_t;
    if (event == Event::object_start || event == Event::array_start)
      model_validation::require_json_depth(static_cast<std::size_t>(parent_depth) + 1U, "Player manifest");
    if (event == Event::object_start || event == Event::array_start || event == Event::value)
    {
      if (++node_count > kMaxManifestJsonNodes)
        throw std::invalid_argument("Player manifest exceeds the supported JSON node limit");
    }
    return true;
  };
  nlohmann::json json =
    nlohmann::json::parse(manifest_bytes, manifest_bytes + manifest_size, check_depth_and_nodes);
  if (!json.is_object())
    throw std::invalid_argument("Unsupported player manifest schema_version");
  const auto schema_it = json.find("schema_version");
  if (schema_it == json.end() || model_validation::json_integer(*schema_it, "schema_version") != 1)
    throw std::invalid_argument("Unsupported player manifest schema_version");

  Manifest manifest;
  manifest.manifest_path = manifest_path;
  manifest.embedded_package = embedded_package != nullptr;
  manifest.artifact_id = RequiredString(json, "artifact_id", 128U);
  manifest.name = RequiredString(json, "name", 256U);

  const auto presentation_it = json.find("presentation");
  if (presentation_it != json.end())
  {
    if (!presentation_it->is_object())
      throw std::invalid_argument("Manifest presentation must be an object");
    const auto head_shell_it = presentation_it->find("head_shell");
    if (head_shell_it != presentation_it->end())
    {
      manifest.head_shell_style = RequiredString(*presentation_it, "head_shell", 64U);
      if (!IsPresentationToken(manifest.head_shell_style))
        throw std::invalid_argument("Manifest presentation head_shell token is invalid");
    }
    const auto product_family_it = presentation_it->find("product_family");
    if (product_family_it != presentation_it->end())
    {
      manifest.product_family = RequiredString(*presentation_it, "product_family", 64U);
      if (!IsPresentationToken(manifest.product_family))
        throw std::invalid_argument("Manifest presentation product_family token is invalid");
    }
    const auto product_variant_it = presentation_it->find("product_variant");
    if (product_variant_it != presentation_it->end())
    {
      manifest.product_variant = RequiredString(*presentation_it, "product_variant", 64U);
      if (!IsPresentationToken(manifest.product_variant))
        throw std::invalid_argument("Manifest presentation product_variant token is invalid");
      if (manifest.product_family.empty())
        throw std::invalid_argument("Manifest presentation product_variant requires product_family");
    }
  }

  const auto model_it = json.find("model");
  if (model_it == json.end() || !model_it->is_object())
    throw std::invalid_argument("Manifest model must be an object");
  const auto& model = *model_it;
  if (RequiredString(model, "format", 16U) != "nam")
    throw std::invalid_argument("Manifest model format must be 'nam'");

  const std::string relative_model_string = RequiredString(model, "path", 512U);
  const std::filesystem::path relative_model_path(relative_model_string);
  if (relative_model_path.is_absolute())
    throw std::invalid_argument("Manifest model path must be relative");

  manifest.model_sha256 = RequiredString(model, "sha256", 64U);
  if (!IsLowerHexSha256(manifest.model_sha256))
    throw std::invalid_argument("Manifest model sha256 must be 64 lowercase hexadecimal characters");

  std::filesystem::path artifact_path;
  if (embedded_package != nullptr)
  {
    if (relative_model_path.lexically_normal() != std::filesystem::path("model.nam"))
      throw std::invalid_argument("DessAmp package manifest does not select its embedded model.nam");
    if (embedded_package->model_sha256 != manifest.model_sha256)
      throw std::invalid_argument("Manifest model SHA-256 does not match model.nam");
    manifest.model_path = manifest_path;
  }
  else
  {
    artifact_path = std::filesystem::weakly_canonical(manifest_path.parent_path());
    manifest.model_path = std::filesystem::weakly_canonical(artifact_path / relative_model_path);
    if (!IsWithin(artifact_path, manifest.model_path))
      throw std::invalid_argument("Manifest model path escapes the artifact directory");
    if (!std::filesystem::is_regular_file(manifest.model_path))
      throw std::invalid_argument("Manifest model path is not a regular file");
    const std::string observed_sha256 = Sha256File(manifest.model_path, nam::kMaxSerializedModelBytes);
    if (observed_sha256 != manifest.model_sha256)
      throw std::invalid_argument("Manifest model SHA-256 does not match model.nam");
  }

  const auto condition_it = model.find("global_condition_size");
  if (condition_it == model.end())
    throw std::invalid_argument("Manifest global_condition_size must be an integer");
  manifest.global_condition_size = model_validation::json_integer(*condition_it, "global_condition_size");
  if (manifest.global_condition_size < 0 || manifest.global_condition_size > max_condition_controls)
    throw std::invalid_argument("Manifest global_condition_size exceeds this player's automation slots");
  manifest.parameter_mode = RequiredString(model, "parameter_mode", 32U);
  if ((manifest.global_condition_size == 0 && manifest.parameter_mode != "snapshot")
      || (manifest.global_condition_size > 0 && manifest.parameter_mode != "global_condition"))
    throw std::invalid_argument("Manifest parameter_mode disagrees with global_condition_size");

  const auto sample_rate_it = model.find("sample_rate");
  if (sample_rate_it != model.end())
  {
    manifest.sample_rate = model_validation::json_double(*sample_rate_it, "sample_rate");
    if (manifest.sample_rate < 8000.0 || manifest.sample_rate > 768000.0)
      throw std::invalid_argument("Manifest sample_rate is outside the supported range");
  }

  nlohmann::json morph_control_json;
  const nlohmann::json* morph_model_json_ptr = nullptr;
  const auto morph_it = json.find("morph");
  if (morph_it != json.end())
  {
    if (!morph_it->is_object())
      throw std::invalid_argument("Manifest morph must be an object");
    if (embedded_package != nullptr && embedded_package->version != 2U)
      throw std::invalid_argument("DessAmp v1 package cannot enable dual-model Morph");
    const auto& morph_json = *morph_it;
    if (RequiredString(morph_json, "mode", 32U) != "dual_model_linear_v1")
      throw std::invalid_argument("Manifest morph mode is unsupported");

    const auto morph_model_it = morph_json.find("model");
    if (morph_model_it == morph_json.end() || !morph_model_it->is_object())
      throw std::invalid_argument("Manifest morph model must be an object");
    const auto& morph_model = *morph_model_it;
    morph_model_json_ptr = &morph_model;
    if (RequiredString(morph_model, "format", 16U) != "nam")
      throw std::invalid_argument("Manifest morph model format must be 'nam'");
    const std::string relative_morph_string = RequiredString(morph_model, "path", 512U);
    const std::filesystem::path relative_morph_path(relative_morph_string);
    if (relative_morph_path.is_absolute())
      throw std::invalid_argument("Manifest morph model path must be relative");
    manifest.morph.model_sha256 = RequiredString(morph_model, "sha256", 64U);
    if (!IsLowerHexSha256(manifest.morph.model_sha256))
      throw std::invalid_argument("Manifest morph model sha256 must be lowercase hexadecimal");
    if (embedded_package != nullptr)
    {
      if (relative_morph_path.lexically_normal() != std::filesystem::path("morph-model.nam"))
        throw std::invalid_argument("DessAmp morph package manifest does not select its embedded morph-model.nam");
      if (embedded_package->morph_model_sha256 != manifest.morph.model_sha256)
        throw std::invalid_argument("Manifest morph model SHA-256 does not match morph-model.nam");
      manifest.morph.model_path = manifest_path;
    }
    else
    {
      manifest.morph.model_path = std::filesystem::weakly_canonical(artifact_path / relative_morph_path);
      if (!IsWithin(artifact_path, manifest.morph.model_path))
        throw std::invalid_argument("Manifest morph model path escapes the artifact directory");
      if (!std::filesystem::is_regular_file(manifest.morph.model_path))
        throw std::invalid_argument("Manifest morph model path is not a regular file");
      if (Sha256File(manifest.morph.model_path, nam::kMaxSerializedModelBytes) != manifest.morph.model_sha256)
        throw std::invalid_argument("Manifest morph model SHA-256 does not match morph-model.nam");
    }
    const auto morph_condition_it = morph_model.find("global_condition_size");
    if (morph_condition_it == morph_model.end())
      throw std::invalid_argument("Manifest morph.model.global_condition_size must be an integer");
    manifest.morph.global_condition_size =
      model_validation::json_integer(*morph_condition_it, "morph.model.global_condition_size");
    if (manifest.morph.global_condition_size < 0 || manifest.morph.global_condition_size > max_condition_controls
        || (manifest.global_condition_size + manifest.morph.global_condition_size) >= max_condition_controls)
      throw std::invalid_argument("Manifest leaves no automation slot for Morph");
    manifest.morph.parameter_mode = RequiredString(morph_model, "parameter_mode", 32U);
    if ((manifest.morph.global_condition_size == 0 && manifest.morph.parameter_mode != "snapshot")
        || (manifest.morph.global_condition_size > 0 && manifest.morph.parameter_mode != "global_condition"))
      throw std::invalid_argument("Manifest morph parameter_mode disagrees with global_condition_size");
    manifest.morph.sample_rate = RequiredFiniteNumber(morph_model, "sample_rate");
    if (std::abs(manifest.morph.sample_rate - manifest.sample_rate) > 1.0e-6)
      throw std::invalid_argument("Manifest morph model sample_rate must match the primary model");
    manifest.morph.runtime_quality = ParseRuntimeQuality(morph_model);

    const auto alignment_it = morph_json.find("alignment");
    if (alignment_it == morph_json.end() || !alignment_it->is_object())
      throw std::invalid_argument("Manifest morph alignment must be an object");
    const auto delay_it = alignment_it->find("delay_samples");
    const auto polarity_it = alignment_it->find("polarity");
    if (delay_it == alignment_it->end())
      throw std::invalid_argument("Manifest morph delay_samples must be an integer");
    if (polarity_it == alignment_it->end())
      throw std::invalid_argument("Manifest morph polarity must be an integer");
    manifest.morph.settings.delay_samples = model_validation::json_integer(*delay_it, "delay_samples");
    manifest.morph.settings.polarity = model_validation::json_integer(*polarity_it, "polarity");
    manifest.morph.settings.level_scale = RequiredFiniteNumber(*alignment_it, "level_scale");
    if (manifest.morph.settings.delay_samples < 0 || manifest.morph.settings.delay_samples > 4096)
      throw std::invalid_argument("Manifest morph delay_samples is outside the supported range");
    if (manifest.morph.settings.polarity != -1 && manifest.morph.settings.polarity != 1)
      throw std::invalid_argument("Manifest morph polarity must be -1 or 1");
    if (manifest.morph.settings.level_scale <= 0.0 || manifest.morph.settings.level_scale > 100.0)
      throw std::invalid_argument("Manifest morph level_scale is outside the supported range");
    const double reference_sample_rate = RequiredFiniteNumber(*alignment_it, "reference_sample_rate");
    if (std::abs(reference_sample_rate - manifest.sample_rate) > 1.0e-6)
      throw std::invalid_argument("Manifest morph alignment reference sample rate must match the models");

    const auto blend_it = morph_json.find("blend");
    if (blend_it == morph_json.end() || !blend_it->is_object())
      throw std::invalid_argument("Manifest morph blend must be an object");
    if (RequiredString(*blend_it, "law", 32U) != "linear")
      throw std::invalid_argument("Manifest morph blend law is unsupported");
    manifest.morph.settings.center_gain = RequiredFiniteNumber(*blend_it, "center_gain");
    manifest.morph.settings.smoothing_ms = RequiredFiniteNumber(*blend_it, "smoothing_ms");
    if (manifest.morph.settings.center_gain < 0.25 || manifest.morph.settings.center_gain > 4.0)
      throw std::invalid_argument("Manifest morph center_gain is outside the supported range");
    if (manifest.morph.settings.smoothing_ms < 0.0 || manifest.morph.settings.smoothing_ms > 1000.0)
      throw std::invalid_argument("Manifest morph smoothing_ms is outside the supported range");
    manifest.morph.from_label = RequiredString(morph_json, "from_label", 16U);
    manifest.morph.to_label = RequiredString(morph_json, "to_label", 16U);

    const auto control_it = morph_json.find("control");
    if (control_it == morph_json.end() || !control_it->is_object())
      throw std::invalid_argument("Manifest morph control must be an object");
    morph_control_json = *control_it;
    morph_control_json["model_parameter_index"] =
      manifest.global_condition_size + manifest.morph.global_condition_size;
    manifest.morph.enabled = true;
  }
  else if (embedded_package != nullptr && embedded_package->version == 2U)
  {
    throw std::invalid_argument("DessAmp morph package manifest does not select its embedded morph-model.nam");
  }

  const auto controls_it = json.find("controls");
  if (controls_it == json.end() || !controls_it->is_array())
    throw std::invalid_argument("Manifest controls must be an array");
  if (controls_it->size() > kMaxManifestControls)
    throw std::invalid_argument("Manifest controls exceeds the supported control count");

  const int total_condition_count =
    manifest.global_condition_size + (manifest.morph.enabled ? manifest.morph.global_condition_size : 0);
  const int player_parameter_count = total_condition_count + (manifest.morph.enabled ? 1 : 0);
  manifest.controls.resize(static_cast<std::size_t>(player_parameter_count));
  std::vector<bool> assigned(static_cast<std::size_t>(player_parameter_count), false);

  auto parse_control = [&](const nlohmann::json& control_json) {
    if (!control_json.is_object())
      throw std::invalid_argument("Manifest controls must contain objects");
    const auto index_it = control_json.find("model_parameter_index");
    if (index_it == control_json.end() || index_it->is_null())
      return;
    const int index = model_validation::json_integer(*index_it, "model_parameter_index");
    if (index < 0 || index >= player_parameter_count)
      throw std::invalid_argument("Control model_parameter_index is outside the parameter vector");
    if (assigned[static_cast<std::size_t>(index)])
      throw std::invalid_argument("Control model_parameter_index is duplicated");

    Control control;
    control.id = RequiredString(control_json, "id", 64U);
    control.label = RequiredString(control_json, "label", 64U);
    const auto unit_it = control_json.find("unit");
    if (unit_it != control_json.end())
    {
      if (!unit_it->is_string() || unit_it->get<std::string>().size() > 24U)
        throw std::invalid_argument("Control unit must be a short string");
      control.unit = unit_it->get<std::string>();
    }
    const auto taper_it = control_json.find("taper");
    if (taper_it != control_json.end())
    {
      if (!taper_it->is_string() || taper_it->get<std::string>().size() > 16U)
        throw std::invalid_argument("Control taper must be a short string");
      control.taper = taper_it->get<std::string>();
      if (control.taper != "linear" && control.taper != "log" && control.taper != "switch")
        throw std::invalid_argument("Control taper is unsupported");
    }
    control.minimum = RequiredFiniteNumber(control_json, "minimum");
    control.maximum = RequiredFiniteNumber(control_json, "maximum");
    control.default_value = RequiredFiniteNumber(control_json, "default_value");
    const auto display_minimum_it = control_json.find("display_minimum");
    const auto display_maximum_it = control_json.find("display_maximum");
    const bool has_display_minimum = display_minimum_it != control_json.end();
    const bool has_display_maximum = display_maximum_it != control_json.end();
    if (has_display_minimum != has_display_maximum)
      throw std::invalid_argument("Control display range must define both minimum and maximum");
    if (has_display_minimum)
    {
      if (!display_minimum_it->is_number() || !display_maximum_it->is_number())
        throw std::invalid_argument("Control display range must be numeric");
      control.display_minimum = display_minimum_it->get<double>();
      control.display_maximum = display_maximum_it->get<double>();
      if (!std::isfinite(control.display_minimum) || !std::isfinite(control.display_maximum)
          || !(control.display_minimum < control.display_maximum))
        throw std::invalid_argument("Control display minimum must be less than maximum");
    }
    control.model_parameter_index = index;
    if (!(control.minimum < control.maximum))
      throw std::invalid_argument("Mapped control minimum must be less than maximum");
    if (control.default_value < control.minimum || control.default_value > control.maximum)
      throw std::invalid_argument("Mapped control default_value is outside its range");
    if (control.IsSwitch() && control.default_value != control.minimum && control.default_value != control.maximum)
      throw std::invalid_argument("Switch control default_value must select one endpoint");
    for (std::size_t existing = 0U; existing < assigned.size(); ++existing)
    {
      if (assigned[existing] && manifest.controls[existing].id == control.id)
        throw std::invalid_argument("Manifest control ids must be unique across mapped controls");
    }
    manifest.controls[static_cast<std::size_t>(index)] = std::move(control);
    assigned[static_cast<std::size_t>(index)] = true;
  };

  for (const auto& control_json : *controls_it)
    parse_control(control_json);
  if (manifest.morph.enabled)
    parse_control(morph_control_json);

  if (std::find(assigned.begin(), assigned.end(), false) != assigned.end())
    throw std::invalid_argument("Manifest does not map every global condition index");
  if (manifest.morph.enabled)
  {
    const bool duplicates_learned_morph = std::any_of(
      manifest.controls.begin(), manifest.controls.begin() + total_condition_count,
      [](const Control& control) { return control.id == "morph"; });
    if (duplicates_learned_morph)
      throw std::invalid_argument("Manifest cannot combine learned Morph with the dual-model Morph slot");
    const auto& morph_control = manifest.controls.back();
    if (morph_control.IsSwitch() || morph_control.minimum != 0.0 || morph_control.maximum != 1.0)
      throw std::invalid_argument("Manifest morph control must be a continuous [0, 1] parameter");
  }

  const auto fixed_controls_it = json.find("fixed_controls");
  if (fixed_controls_it != json.end())
  {
    if (!fixed_controls_it->is_array() || fixed_controls_it->size() > 16U)
      throw std::invalid_argument("Manifest fixed_controls must be a bounded array");
    for (const auto& fixed_json : *fixed_controls_it)
    {
      if (!fixed_json.is_object())
        throw std::invalid_argument("Manifest fixed_controls must contain objects");
      FixedControl fixed;
      fixed.id = RequiredString(fixed_json, "id", 64U);
      fixed.label = RequiredString(fixed_json, "label", 64U);
      fixed.taper = RequiredString(fixed_json, "taper", 16U);
      if (!fixed.IsSwitch() && !fixed.IsLinear())
        throw std::invalid_argument("Fixed controls support switch or linear taper only");
      fixed.value = RequiredFiniteNumber(fixed_json, "value");
      if (fixed.IsSwitch())
      {
        if (fixed.value != 0.0 && fixed.value != 1.0)
          throw std::invalid_argument("Fixed switch value must be 0 or 1");
      }
      else
      {
        fixed.minimum = RequiredFiniteNumber(fixed_json, "minimum");
        fixed.maximum = RequiredFiniteNumber(fixed_json, "maximum");
        if (!(fixed.minimum < fixed.maximum))
          throw std::invalid_argument("Fixed linear control minimum must be less than maximum");
        if (fixed.value < fixed.minimum || fixed.value > fixed.maximum)
          throw std::invalid_argument("Fixed linear control value is outside its range");
        const auto unit_it = fixed_json.find("unit");
        if (unit_it != fixed_json.end())
        {
          if (!unit_it->is_string())
            throw std::invalid_argument("Manifest fixed control unit must be a string");
          fixed.unit = unit_it->get<std::string>();
          if (fixed.unit.size() > 16U)
            throw std::invalid_argument("Manifest fixed control unit length is invalid");
        }
      }
      const bool duplicates_mapped = std::any_of(manifest.controls.begin(), manifest.controls.end(),
                                                 [&fixed](const Control& control) { return control.id == fixed.id; });
      const bool duplicates_fixed =
        std::any_of(manifest.fixed_controls.begin(), manifest.fixed_controls.end(),
                    [&fixed](const FixedControl& existing) { return existing.id == fixed.id; });
      if (duplicates_mapped || duplicates_fixed)
        throw std::invalid_argument("Manifest control ids must be unique across mapped and fixed controls");
      manifest.fixed_controls.push_back(std::move(fixed));
    }
  }

  auto parse_gain_trim_db = [](const nlohmann::json& trims) {
    if (!trims.is_array() || trims.size() < 2U || trims.size() > 9U)
      throw std::invalid_argument("Gain output trim requires 2 to 9 anchors");
    std::vector<double> scales;
    scales.reserve(trims.size());
    for (const auto& value : trims)
    {
      if (!value.is_number()) throw std::invalid_argument("Gain output trim must be numeric");
      const double trim = value.get<double>();
      if (!std::isfinite(trim) || trim < -24.0 || trim > 12.0)
        throw std::invalid_argument("Gain output trim is outside -24 to +12 dB");
      scales.push_back(std::pow(10.0, trim / 20.0));
    }
    return scales;
  };
  if (model.contains("gain_output_trim_db"))
  {
    if (!manifest.morph.enabled)
    {
      if (manifest.controls.size() != 1 || manifest.global_condition_size != 1 || manifest.controls[0].id != "gain"
          || manifest.controls[0].IsSwitch())
        throw std::invalid_argument("Gain output trim requires a single Gain and 2 to 9 anchors");
      manifest.gain_output_scales = parse_gain_trim_db(model.at("gain_output_trim_db"));
    }
    else
    {
      if (manifest.global_condition_size != 1 || manifest.controls[0].IsSwitch())
        throw std::invalid_argument("Primary morph gain output trim requires a single continuous primary control");
      manifest.morph.settings.primary_gain_output_scales = parse_gain_trim_db(model.at("gain_output_trim_db"));
      manifest.morph.settings.primary_gain_min = manifest.controls[0].minimum;
      manifest.morph.settings.primary_gain_max = manifest.controls[0].maximum;
    }
  }
  if (manifest.morph.enabled && morph_model_json_ptr != nullptr && morph_model_json_ptr->contains("gain_output_trim_db"))
  {
    const auto secondary_index = static_cast<std::size_t>(manifest.global_condition_size);
    if (manifest.morph.global_condition_size != 1 || manifest.controls[secondary_index].IsSwitch())
      throw std::invalid_argument("Secondary morph gain output trim requires a single continuous secondary control");
    manifest.morph.settings.secondary_gain_output_scales =
      parse_gain_trim_db(morph_model_json_ptr->at("gain_output_trim_db"));
    manifest.morph.settings.secondary_gain_min = manifest.controls[secondary_index].minimum;
    manifest.morph.settings.secondary_gain_max = manifest.controls[secondary_index].maximum;
  }
  manifest.runtime_quality = ParseRuntimeQuality(model);
  return manifest;
}
} // namespace detail

inline Manifest LoadManifest(const std::filesystem::path& requested_manifest_path,
                             const int max_condition_controls = kMaxDAWConditionControls,
                             const std::string& expected_manifest_sha256 = {});

inline Manifest ParseDessPackage(const std::filesystem::path& package_path, const std::vector<std::uint8_t>& bytes,
                                 const int max_condition_controls)
{
  const auto parsed = detail::SplitAndVerifyDessPackage(bytes);
  return detail::ParseManifestBytes(package_path, bytes.data() + parsed.manifest_offset, parsed.manifest_size,
                                    max_condition_controls, parsed.manifest_sha256, &parsed);
}

inline Manifest LoadDessPackage(const std::filesystem::path& requested_package_path,
                                const int max_condition_controls = kMaxDAWConditionControls)
{
  if (!std::filesystem::is_regular_file(requested_package_path))
    throw std::invalid_argument("DessAmp package path is not a regular file");
  const auto path = std::filesystem::weakly_canonical(requested_package_path);
  return ParseDessPackage(path, ReadDessPackageBytes(path), max_condition_controls);
}

inline Manifest LoadManifest(const std::filesystem::path& requested_manifest_path, const int max_condition_controls,
                             const std::string& expected_manifest_sha256)
{
  if (!std::filesystem::is_regular_file(requested_manifest_path))
    throw std::invalid_argument("Manifest path is not a regular file");
  std::string extension = requested_manifest_path.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](const unsigned char character) { return static_cast<char>(std::tolower(character)); });
  if (extension == ".dess")
  {
    if (!expected_manifest_sha256.empty())
      throw std::invalid_argument("Nested DessAmp packages cannot be hash-bound as manifests");
    return LoadDessPackage(requested_manifest_path, max_condition_controls);
  }

  const auto manifest_path = std::filesystem::weakly_canonical(requested_manifest_path);
  const auto manifest_size = std::filesystem::file_size(manifest_path);
  if (manifest_size == 0U || manifest_size > kMaxManifestBytes)
    throw std::invalid_argument("Manifest is empty or exceeds the 1 MiB player limit");

  std::ifstream manifest_file(manifest_path, std::ios::binary);
  if (!manifest_file.is_open())
    throw std::runtime_error("Unable to open player manifest");
  std::vector<std::uint8_t> manifest_bytes(static_cast<std::size_t>(manifest_size));
  manifest_file.read(reinterpret_cast<char*>(manifest_bytes.data()),
                     static_cast<std::streamsize>(manifest_bytes.size()));
  if (manifest_file.gcount() != static_cast<std::streamsize>(manifest_bytes.size())
      || manifest_file.peek() != std::char_traits<char>::eof())
    throw std::runtime_error("Player manifest changed while it was being read");

  return detail::ParseManifestBytes(manifest_path, manifest_bytes.data(), manifest_bytes.size(),
                                    max_condition_controls, expected_manifest_sha256, nullptr);
}

inline void ValidateAndApplyRuntime(nam::DSP& model, const int expected_parameter_count,
                                    const RuntimeQuality& runtime_quality)
{
  RequireMonoModel(model);
  if (model.NumGlobalParams() != expected_parameter_count)
    throw std::invalid_argument("Manifest global_condition_size disagrees with the loaded model");

  auto* slimmable = dynamic_cast<nam::SlimmableModel*>(&model);
  const bool manifest_slimmable = runtime_quality.mode == "slimmable";
  if (manifest_slimmable != (slimmable != nullptr))
    throw std::invalid_argument("Manifest runtime_quality mode disagrees with the loaded model");
  if (slimmable == nullptr)
    return;

  const auto actual_breakpoints = slimmable->GetSlimmableSizeBreakpoints();
  if (actual_breakpoints.size() != runtime_quality.breakpoints.size())
    throw std::invalid_argument("Manifest slimmable breakpoints disagree with the loaded model");
  for (std::size_t index = 0; index < actual_breakpoints.size(); ++index)
    if (std::abs(actual_breakpoints[index] - runtime_quality.breakpoints[index]) > 1.0e-12)
      throw std::invalid_argument("Manifest slimmable breakpoints disagree with the loaded model");
  slimmable->SetSlimmableSize(runtime_quality.default_size);
}

inline void ValidateAndApplyRuntime(nam::DSP& model, const Manifest& manifest)
{
  ValidateAndApplyRuntime(model, manifest.global_condition_size, manifest.runtime_quality);
}

inline void ValidateExpectedSampleRate(nam::DSP& model, const double manifest_sample_rate)
{
  const double expected_sample_rate = model.GetExpectedSampleRate();
  if (std::isfinite(expected_sample_rate) && expected_sample_rate > 0.0
      && std::abs(expected_sample_rate - manifest_sample_rate) > 1.0e-6)
    throw std::invalid_argument("Manifest sample_rate disagrees with the loaded model");
}

inline std::unique_ptr<nam::DSP> LoadPlayerDSPFromBytes(const Manifest& manifest,
                                                        const std::vector<std::uint8_t>& package_bytes)
{
  const auto parsed = detail::SplitAndVerifyDessPackage(package_bytes);
  if (parsed.model_sha256 != manifest.model_sha256)
    throw std::invalid_argument("Verified model SHA-256 does not match the manifest");
  if (manifest.morph.enabled
      && (parsed.version != 2U || parsed.morph_model_sha256 != manifest.morph.model_sha256))
    throw std::invalid_argument("Verified morph model SHA-256 does not match the manifest");

  std::vector<std::uint8_t> primary_bytes(
    package_bytes.begin() + static_cast<std::ptrdiff_t>(parsed.model_offset),
    package_bytes.begin() + static_cast<std::ptrdiff_t>(parsed.model_offset + parsed.model_size));
  auto primary = nam::get_dsp_from_bytes(primary_bytes);
  primary_bytes.clear();
  primary_bytes.shrink_to_fit();
  if (primary == nullptr)
    throw std::runtime_error("NAM Core returned no primary model");
  ValidateAndApplyRuntime(*primary, manifest);
  ValidateExpectedSampleRate(*primary, manifest.sample_rate);
  if (!manifest.morph.enabled)
    return primary;

  std::vector<std::uint8_t> secondary_bytes(
    package_bytes.begin() + static_cast<std::ptrdiff_t>(parsed.morph_model_offset),
    package_bytes.begin() + static_cast<std::ptrdiff_t>(parsed.morph_model_offset + parsed.morph_model_size));
  auto secondary = nam::get_dsp_from_bytes(secondary_bytes);
  secondary_bytes.clear();
  secondary_bytes.shrink_to_fit();
  if (secondary == nullptr)
    throw std::runtime_error("NAM Core returned no morph model");
  ValidateAndApplyRuntime(*secondary, manifest.morph.global_condition_size, manifest.morph.runtime_quality);
  ValidateExpectedSampleRate(*secondary, manifest.morph.sample_rate);
  return std::make_unique<MorphingDSP>(
    std::move(primary), std::move(secondary), manifest.sample_rate, manifest.morph.settings);
}

inline std::unique_ptr<nam::DSP> LoadPlayerDSP(const Manifest& manifest)
{
  if (manifest.embedded_package)
    return LoadPlayerDSPFromBytes(manifest, ReadDessPackageBytes(manifest.manifest_path));

  auto primary = detail::LoadVerifiedModel(manifest.model_path, manifest.model_sha256);
  if (primary == nullptr)
    throw std::runtime_error("NAM Core returned no primary model");
  ValidateAndApplyRuntime(*primary, manifest);
  ValidateExpectedSampleRate(*primary, manifest.sample_rate);
  if (!manifest.morph.enabled)
    return primary;

  auto secondary = detail::LoadVerifiedModel(manifest.morph.model_path, manifest.morph.model_sha256);
  if (secondary == nullptr)
    throw std::runtime_error("NAM Core returned no morph model");
  ValidateAndApplyRuntime(*secondary, manifest.morph.global_condition_size, manifest.morph.runtime_quality);
  ValidateExpectedSampleRate(*secondary, manifest.morph.sample_rate);
  return std::make_unique<MorphingDSP>(
    std::move(primary), std::move(secondary), manifest.sample_rate, manifest.morph.settings);
}

struct ImportedAmplifier
{
  Manifest manifest;
  std::unique_ptr<nam::DSP> model;
};

// Only a content ID is portable across app container moves. Never resolve an
// arbitrary path from preferences or silently accept a replaced library file.
inline ImportedAmplifier RestoreDessPackage(const std::filesystem::path& library, const std::string& id)
{
  if (!library.is_absolute() || id.size() != 64 || id.find_first_not_of("0123456789abcdef") != std::string::npos)
    throw std::invalid_argument("Invalid amplifier library ID");
  const auto path = library / (id + ".dess");
  if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path)))
    throw std::invalid_argument("Stored amplifier is unavailable");
  const auto bytes = ReadDessPackageBytes(path);
  if (detail::DigestHex(detail::Sha256Bytes(bytes.data(), bytes.size())) != id)
    throw std::invalid_argument("Stored amplifier content changed");
  auto manifest = ParseDessPackage(path, bytes, kMaxDAWConditionControls);
  auto model = LoadPlayerDSPFromBytes(manifest, bytes);
  return {std::move(manifest), std::move(model)};
}

// The picker can return a temporary file on mobile. Publish the exact validated
// bytes under a stable path for host recall and for concurrent plugin instances.
inline ImportedAmplifier ImportDessPackage(const std::filesystem::path& source, const std::filesystem::path& library)
{
  if (!library.is_absolute())
    throw std::invalid_argument("Custom amplifier library needs an absolute path");
  const auto bytes = ReadDessPackageBytes(source);
  const auto hash = detail::DigestHex(detail::Sha256Bytes(bytes.data(), bytes.size()));
  const auto destination = library / (hash + ".dess");
  auto manifest = ParseDessPackage(destination, bytes, kMaxDAWConditionControls);
  auto model = LoadPlayerDSPFromBytes(manifest, bytes);
  std::filesystem::create_directories(library);
  detail::WriteVerifiedCacheFile(destination, bytes.data(), bytes.size(), hash);
  return {std::move(manifest), std::move(model)};
}
} // namespace nam::player
