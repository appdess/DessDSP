#include <array>
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "NAM/get_dsp.h"
#include "NAM/player_manifest.h"
#include "allocation_tracking.h"
#include "json.hpp"

namespace test_player_manifest
{
namespace
{
class TemporaryDirectory
{
public:
  TemporaryDirectory()
  {
    std::random_device random;
    mPath = std::filesystem::temp_directory_path()
            / ("dessmetal-player-manifest-test-" + std::to_string(random()) + "-" + std::to_string(random()));
    std::filesystem::create_directories(mPath);
  }

  ~TemporaryDirectory()
  {
    std::error_code error;
    std::filesystem::remove_all(mPath, error);
  }

  const std::filesystem::path& Path() const { return mPath; }

private:
  std::filesystem::path mPath;
};

nlohmann::json MakeLstm()
{
  std::vector<float> weights(16U, 0.0f);
  weights.back() = 0.125f;
  return {
    {"version", "0.7.0"},
    {"architecture", "LSTM"},
    {"sample_rate", 48000.0},
    {"metadata", nullptr},
    {"config", {{"input_size", 1}, {"hidden_size", 1}, {"num_layers", 1}}},
    {"weights", weights},
  };
}

class GainDSP final : public nam::DSP
{
public:
  explicit GainDSP(const double gain)
  : nam::DSP(1, 1, 48000.0)
  , mGain(gain)
  {
  }

  void process(NAM_SAMPLE** input, NAM_SAMPLE** output, const int num_frames) override
  {
    for (int frame = 0; frame < num_frames; ++frame)
      output[0][frame] = static_cast<NAM_SAMPLE>(mGain * input[0][frame]);
  }

private:
  double mGain;
};

class ConditionedGainDSP final : public nam::DSP
{
public:
  explicit ConditionedGainDSP(const double base_gain)
  : nam::DSP(1, 1, 48000.0)
  , mBaseGain(base_gain)
  {
  }

  int NumGlobalParams() const override { return 1; }

  void SetDefaultParams(const double* params, const int num_params) override
  {
    if (num_params == 1 && params != nullptr)
      mDefaultGain = params[0];
  }

  void process(NAM_SAMPLE** input, NAM_SAMPLE** output, const int num_frames) override
  {
    process(input, output, num_frames, &mDefaultGain, 1);
  }

  void process(NAM_SAMPLE** input, NAM_SAMPLE** output, const int num_frames, const double* params,
               const int num_params) override
  {
    const double scale = mBaseGain * (num_params == 1 && params != nullptr ? params[0] : mDefaultGain);
    for (int frame = 0; frame < num_frames; ++frame)
      output[0][frame] = static_cast<NAM_SAMPLE>(scale * input[0][frame]);
  }

private:
  double mBaseGain;
  double mDefaultGain = 0.5;
};

void AppendLittleEndian32(std::vector<std::uint8_t>& bytes, const std::uint32_t value)
{
  for (std::uint32_t index = 0U; index < 4U; ++index)
    bytes.push_back(static_cast<std::uint8_t>(value >> (index * 8U)));
}

void AppendLittleEndian64(std::vector<std::uint8_t>& bytes, const std::uint64_t value)
{
  for (std::uint32_t index = 0U; index < 8U; ++index)
    bytes.push_back(static_cast<std::uint8_t>(value >> (index * 8U)));
}

void AppendDigest(std::vector<std::uint8_t>& bytes, const std::array<std::uint8_t, 32>& digest)
{
  bytes.insert(bytes.end(), digest.begin(), digest.end());
}

std::vector<std::uint8_t> MakePackage(const nlohmann::json& model_json = MakeLstm(),
                                      nlohmann::json manifest_extension = nullptr)
{
  const std::string model = model_json.dump();
  const auto model_digest =
    nam::player::detail::Sha256Bytes(reinterpret_cast<const std::uint8_t*>(model.data()), model.size());
  nlohmann::json manifest = {
    {"schema_version", 1},
    {"artifact_id", "native-package-test"},
    {"name", "Native package test"},
    {"model",
     {{"path", "model.nam"},
      {"format", "nam"},
      {"sha256", nam::player::detail::DigestHex(model_digest)},
      {"format_version", "0.7.0"},
      {"architecture", model_json.at("architecture")},
      {"sample_rate", 48000.0},
      {"parameter_mode", "snapshot"},
      {"global_condition_size", 0},
      {"runtime_quality", {{"mode", "fixed"}, {"default_size", 1.0}, {"breakpoints", nlohmann::json::array()}}}}},
    {"controls", nlohmann::json::array()},
  };
  if (!manifest_extension.is_null())
    manifest["extension"] = std::move(manifest_extension);
  const std::string manifest_text = manifest.dump();
  const auto manifest_digest =
    nam::player::detail::Sha256Bytes(reinterpret_cast<const std::uint8_t*>(manifest_text.data()), manifest_text.size());

  std::vector<std::uint8_t> package{'D', 'E', 'S', 'S', 'A', 'M', 'P', 0U};
  AppendLittleEndian32(package, 1U);
  AppendLittleEndian32(package, 0U);
  AppendLittleEndian64(package, static_cast<std::uint64_t>(manifest_text.size()));
  AppendLittleEndian64(package, static_cast<std::uint64_t>(model.size()));
  AppendDigest(package, manifest_digest);
  AppendDigest(package, model_digest);
  package.insert(package.end(), manifest_text.begin(), manifest_text.end());
  package.insert(package.end(), model.begin(), model.end());
  return package;
}

std::vector<std::uint8_t> MakeConditionedPackage(const bool include_display_minimum, const bool include_display_maximum,
                                                 const std::string& taper = "linear",
                                                 const double default_value = 0.643164, const bool include_taper = true,
                                                 nlohmann::json fixed_controls = nlohmann::json::array(),
                                                 const std::string& head_shell_style = "",
                                                 const std::string& product_family = "",
                                                 const std::string& product_variant = "",
                                                 nlohmann::json gain_trims = nullptr)
{
  const std::string model = MakeLstm().dump();
  const auto model_digest =
    nam::player::detail::Sha256Bytes(reinterpret_cast<const std::uint8_t*>(model.data()), model.size());
  nlohmann::json control = {
    {"id", "gain"},
    {"label", "Gain"},
    {"unit", "%"},
    {"minimum", 0.35},
    {"maximum", 0.80},
    {"default_value", default_value},
    {"model_parameter_index", 0},
  };
  if (include_taper)
    control["taper"] = taper;
  if (include_display_minimum)
    control["display_minimum"] = 35.0;
  if (include_display_maximum)
    control["display_maximum"] = 80.0;

  nlohmann::json manifest = {
    {"schema_version", 1},
    {"artifact_id", "condition-display-test"},
    {"name", "Condition display test"},
    {"model",
     {{"path", "model.nam"},
      {"format", "nam"},
      {"sha256", nam::player::detail::DigestHex(model_digest)},
      {"format_version", "0.7.0"},
      {"architecture", "LSTM"},
      {"sample_rate", 48000.0},
      {"parameter_mode", "global_condition"},
      {"global_condition_size", 1},
      {"runtime_quality", {{"mode", "fixed"}, {"default_size", 1.0}, {"breakpoints", nlohmann::json::array()}}}}},
    {"controls", nlohmann::json::array({control})},
    {"fixed_controls", std::move(fixed_controls)},
  };
  if (!gain_trims.is_null()) manifest["model"]["gain_output_trim_db"] = std::move(gain_trims);
  if (!head_shell_style.empty() || !product_family.empty() || !product_variant.empty())
  {
    manifest["presentation"] = nlohmann::json::object();
    if (!head_shell_style.empty())
      manifest["presentation"]["head_shell"] = head_shell_style;
    if (!product_family.empty())
      manifest["presentation"]["product_family"] = product_family;
    if (!product_variant.empty())
      manifest["presentation"]["product_variant"] = product_variant;
  }
  const std::string manifest_text = manifest.dump();
  const auto manifest_digest =
    nam::player::detail::Sha256Bytes(reinterpret_cast<const std::uint8_t*>(manifest_text.data()), manifest_text.size());

  std::vector<std::uint8_t> package{'D', 'E', 'S', 'S', 'A', 'M', 'P', 0U};
  AppendLittleEndian32(package, 1U);
  AppendLittleEndian32(package, 0U);
  AppendLittleEndian64(package, static_cast<std::uint64_t>(manifest_text.size()));
  AppendLittleEndian64(package, static_cast<std::uint64_t>(model.size()));
  AppendDigest(package, manifest_digest);
  AppendDigest(package, model_digest);
  package.insert(package.end(), manifest_text.begin(), manifest_text.end());
  package.insert(package.end(), model.begin(), model.end());
  return package;
}

std::vector<std::uint8_t> MakeMorphPackage(const bool include_learned_morph = false)
{
  const std::string primary_model = MakeLstm().dump();
  nlohmann::json secondary_json = MakeLstm();
  secondary_json["weights"][15] = 0.25f;
  const std::string secondary_model = secondary_json.dump();
  const auto primary_digest =
    nam::player::detail::Sha256Bytes(reinterpret_cast<const std::uint8_t*>(primary_model.data()), primary_model.size());
  const auto secondary_digest = nam::player::detail::Sha256Bytes(
    reinterpret_cast<const std::uint8_t*>(secondary_model.data()), secondary_model.size());
  const nlohmann::json runtime_quality = {
    {"mode", "fixed"}, {"default_size", 1.0}, {"breakpoints", nlohmann::json::array()}};
  nlohmann::json manifest = {
    {"schema_version", 1},
    {"artifact_id", "native-morph-package-test"},
    {"name", "DESS FORGE test"},
    {"model",
     {{"path", "model.nam"},
      {"format", "nam"},
      {"sha256", nam::player::detail::DigestHex(primary_digest)},
      {"format_version", "0.7.0"},
      {"architecture", "LSTM"},
      {"sample_rate", 48000.0},
      {"parameter_mode", "snapshot"},
      {"global_condition_size", 0},
      {"runtime_quality", runtime_quality}}},
    {"controls", nlohmann::json::array()},
    {"morph",
     {{"mode", "dual_model_linear_v1"},
      {"from_label", "GER"},
      {"to_label", "BRIT"},
      {"model",
       {{"path", "morph-model.nam"},
        {"format", "nam"},
        {"sha256", nam::player::detail::DigestHex(secondary_digest)},
        {"sample_rate", 48000.0},
        {"parameter_mode", "snapshot"},
        {"global_condition_size", 0},
        {"runtime_quality", runtime_quality}}},
      {"alignment",
       {{"delay_samples", 1},
        {"polarity", -1},
        {"level_scale", 0.6074090625600933},
        {"reference_sample_rate", 48000.0}}},
      {"blend", {{"law", "linear"}, {"center_gain", 1.1137418941545114}, {"smoothing_ms", 30.0}}},
      {"control",
       {{"id", "morph"},
        {"label", "Morph"},
        {"unit", "%"},
        {"taper", "linear"},
        {"minimum", 0.0},
        {"maximum", 1.0},
        {"default_value", 0.5},
        {"display_minimum", 0.0},
        {"display_maximum", 100.0}}}}},
  };
  if (include_learned_morph)
  {
    manifest["model"]["parameter_mode"] = "global_condition";
    manifest["model"]["global_condition_size"] = 1;
    manifest["controls"] = nlohmann::json::array({{
      {"id", "morph"},
      {"label", "Learned Morph"},
      {"unit", "%"},
      {"taper", "linear"},
      {"minimum", 0.0},
      {"maximum", 1.0},
      {"default_value", 0.5},
      {"model_parameter_index", 0},
    }});
  }
  const std::string manifest_text = manifest.dump();
  const auto manifest_digest =
    nam::player::detail::Sha256Bytes(reinterpret_cast<const std::uint8_t*>(manifest_text.data()), manifest_text.size());

  std::vector<std::uint8_t> package{'D', 'E', 'S', 'S', 'A', 'M', 'P', 0U};
  AppendLittleEndian32(package, 2U);
  AppendLittleEndian32(package, 0U);
  AppendLittleEndian64(package, static_cast<std::uint64_t>(manifest_text.size()));
  AppendLittleEndian64(package, static_cast<std::uint64_t>(primary_model.size()));
  AppendLittleEndian64(package, static_cast<std::uint64_t>(secondary_model.size()));
  AppendDigest(package, manifest_digest);
  AppendDigest(package, primary_digest);
  AppendDigest(package, secondary_digest);
  package.insert(package.end(), manifest_text.begin(), manifest_text.end());
  package.insert(package.end(), primary_model.begin(), primary_model.end());
  package.insert(package.end(), secondary_model.begin(), secondary_model.end());
  return package;
}

void WriteBytes(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes)
{
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  output.close();
  assert(output.good());
}

bool LoadThrows(const std::filesystem::path& path)
{
  try
  {
    static_cast<void>(nam::player::LoadManifest(path));
    return false;
  }
  catch (const std::exception&)
  {
    return true;
  }
}

nlohmann::json NestedContainers(const std::size_t depth)
{
  nlohmann::json value = "leaf";
  for (std::size_t level = 0; level < depth; ++level)
  {
    if (level % 2U == 0U)
      value = nlohmann::json::array({std::move(value)});
    else
      value = nlohmann::json{{"child", std::move(value)}};
  }
  return value;
}

template <typename Load>
void ExpectInvalidArgument(Load load, const char* expected)
{
  try
  {
    load();
  }
  catch (const std::invalid_argument& error)
  {
    assert(std::string(error.what()) == expected);
    return;
  }
  assert(false && "Expected model import to reject this input");
}
} // namespace

void test_dess_package_is_self_contained_and_loadable()
{
  TemporaryDirectory temporary;
  const auto package_path = temporary.Path() / "complete-amp.dess";
  WriteBytes(package_path, MakePackage());

  const auto manifest = nam::player::LoadManifest(package_path);
  assert(manifest.manifest_path == std::filesystem::weakly_canonical(package_path));
  assert(manifest.embedded_package);
  assert(manifest.name == "Native package test");
  assert(manifest.global_condition_size == 0);
  assert(manifest.model_path == manifest.manifest_path);

  std::unique_ptr<nam::DSP> model = nam::player::LoadPlayerDSP(manifest);
  assert(model != nullptr);
  nam::player::ValidateAndApplyRuntime(*model, manifest);
}

void test_player_import_requires_mono_models()
{
  TemporaryDirectory temporary;
  const auto package = temporary.Path() / "channels.dess";
  const auto library = temporary.Path() / "library";
  for (const auto& [inputs, outputs] : {std::pair{2, 1}, std::pair{1, 2}})
  {
    auto lstm = MakeLstm();
    lstm["config"].update({{"input_size", inputs}, {"in_channels", inputs}, {"out_channels", outputs}});
    // One hidden unit needs four gate rows, six bias/state values and two weights per output.
    lstm["weights"] = std::vector<float>(4 * (inputs + 1) + 6 + 2 * outputs, 0.0f);
    // Both are valid models for Core clients that supply the declared channels.
    const auto model = nam::get_dsp(lstm);
    assert(model->NumInputChannels() == inputs);
    assert(model->NumOutputChannels() == outputs);
    WriteBytes(package, MakePackage(lstm));
    ExpectInvalidArgument([&] { nam::player::ImportDessPackage(package, library); },
                          "Player models must have one input and one output channel");
    assert(!std::filesystem::exists(library));
  }
}

void test_model_json_nesting_across_import_paths()
{
  TemporaryDirectory temporary;
  const auto path = temporary.Path() / "amp.nam";
  const auto package = temporary.Path() / "amp.dess";
  nlohmann::json model = MakeLstm();
  const auto write_models = [&] {
    const auto text = model.dump();
    WriteBytes(path, {text.begin(), text.end()});
    WriteBytes(package, MakePackage(model));
  };
  const auto load_player = [&] { return nam::player::LoadPlayerDSP(nam::player::LoadManifest(package)); };

  // The model and metadata objects occupy the first two levels.
  constexpr auto remaining_depth = nam::model_validation::kMaxModelJsonDepth - 2U;
  model["metadata"]["detail"] = NestedContainers(remaining_depth);
  write_models();
  nam::dspData data;
  assert(nam::get_dsp(path, data) != nullptr);
  assert(data.metadata == model.at("metadata"));
  assert(nam::get_dsp(data) != nullptr);
  assert(load_player() != nullptr);

  model["metadata"]["detail"] = NestedContainers(remaining_depth + 1U);
  write_models();
  // A file and the exact hash-verified package bytes must both stop in the SAX pass.
  const char* serialized_error = "Serialized model exceeds the supported JSON nesting depth";
  ExpectInvalidArgument([&] { nam::get_dsp(path); }, serialized_error);
  ExpectInvalidArgument(load_player, serialized_error);

  const char* graph_error = "Model graph exceeds the supported JSON nesting depth";
  ExpectInvalidArgument([&] { nam::get_dsp(model); }, graph_error);
  data.metadata = model.at("metadata");
  ExpectInvalidArgument([&] { nam::get_dsp(data); }, graph_error);
}

void test_verified_model_uses_parse_time_node_budget()
{
  TemporaryDirectory temporary;
  const auto package = temporary.Path() / "nodes.dess";
  auto model = MakeLstm();
  model["metadata"]["values"] = std::vector<int>(nam::model_validation::kMaxModelGraphJsonNodes, 0);
  WriteBytes(package, MakePackage(model));
  const auto manifest = nam::player::LoadManifest(package);
  ExpectInvalidArgument([&] { nam::player::LoadPlayerDSP(manifest); },
                        "Model file exceeds the supported parse-time JSON node count");
}

void test_manifest_json_nesting_limit()
{
  TemporaryDirectory temporary;
  const auto path = temporary.Path() / "amp.dess";
  constexpr auto limit = nam::model_validation::kMaxModelJsonDepth;
  WriteBytes(path, MakePackage(MakeLstm(), NestedContainers(limit - 1U)));
  assert(nam::player::LoadManifest(path).name == "Native package test");
  WriteBytes(path, MakePackage(MakeLstm(), NestedContainers(limit)));
  ExpectInvalidArgument([&] { nam::player::LoadManifest(path); },
                        "Player manifest exceeds the supported JSON nesting depth");
}

void test_custom_import_keeps_verified_packages_after_source_moves()
{
  TemporaryDirectory temporary;
  const auto source = temporary.Path() / "my-amp.dess";
  const auto library = temporary.Path() / "library";
  const auto first = MakePackage();
  WriteBytes(source, first);
  const auto imported = nam::player::ImportDessPackage(source, library);
  const auto stored = imported.manifest.manifest_path;
  assert(imported.model && stored.parent_path() == library);
  assert(stored.stem().string() == nam::player::detail::Sha256File(source));
  assert(nam::player::ImportDessPackage(source, library).manifest.manifest_path == stored);

  // Different valid packages can have the same filename.
  WriteBytes(source, MakeMorphPackage());
  const auto second = nam::player::ImportDessPackage(source, library);
  assert(second.manifest.manifest_path != stored);
  auto corrupt = first;
  corrupt.back() ^= 1U;
  WriteBytes(source, corrupt);
  bool rejected = false;
  try { static_cast<void>(nam::player::ImportDessPackage(source, library)); }
  catch (const std::exception&) { rejected = true; }
  assert(rejected);
  // This fixture's manifest is well-formed but its model has the wrong control count.
  WriteBytes(source, MakeConditionedPackage(true, true));
  rejected = false;
  try { static_cast<void>(nam::player::ImportDessPackage(source, library)); }
  catch (const std::exception&) { rejected = true; }
  assert(rejected);
  std::filesystem::remove(source);
  assert(std::distance(std::filesystem::directory_iterator(library), std::filesystem::directory_iterator()) == 2);
  assert(nam::player::LoadPlayerDSP(nam::player::LoadManifest(stored)) != nullptr);
  assert(nam::player::LoadPlayerDSP(nam::player::LoadManifest(second.manifest.manifest_path)) != nullptr);
  const auto id = stored.stem().string();
  assert(nam::player::RestoreDessPackage(library, id).model);
  const auto rejects = [&](const std::string& key) {
    try { nam::player::RestoreDessPackage(library, key); }
    catch (const std::invalid_argument&) { return true; }
    return false;
  };
  assert(rejects("../" + id.substr(3)));
  WriteBytes(stored, MakeMorphPackage());
  assert(rejects(id)); // Valid package with the wrong identity.
  std::filesystem::remove(stored);
  assert(rejects(id));
}

void test_player_dsp_revalidates_the_bytes_it_parses()
{
  TemporaryDirectory temporary;
  const auto package_path = temporary.Path() / "verified-read.dess";
  const auto original_bytes = MakePackage();
  WriteBytes(package_path, original_bytes);

  const auto manifest = nam::player::LoadManifest(package_path);
  auto modified_model = MakeLstm();
  modified_model["weights"][0] = 0.5f;
  WriteBytes(package_path, MakePackage(modified_model));

  bool threw = false;
  try
  {
    static_cast<void>(nam::player::LoadPlayerDSP(manifest));
  }
  catch (const std::exception&)
  {
    threw = true;
  }
  assert(threw);

  // Restoring the original package succeeds again without relying on any /tmp cache.
  WriteBytes(package_path, original_bytes);
  const auto reloaded_manifest = nam::player::LoadManifest(package_path);
  assert(nam::player::LoadPlayerDSP(reloaded_manifest) != nullptr);

  // Also verify loose player-manifest.json + model.nam revalidation on tampering.
  const auto loose_dir = temporary.Path() / "loose";
  std::filesystem::create_directories(loose_dir);
  const std::string model_text = MakeLstm().dump();
  const auto loose_model_path = loose_dir / "model.nam";
  WriteBytes(loose_model_path, std::vector<std::uint8_t>(model_text.begin(), model_text.end()));
  const std::string model_sha =
    nam::player::detail::DigestHex(nam::player::detail::Sha256Bytes(
      reinterpret_cast<const std::uint8_t*>(model_text.data()), model_text.size()));
  const std::string loose_manifest_text = nlohmann::json{
    {"schema_version", 1},
    {"artifact_id", "loose-verified-read"},
    {"name", "Loose test"},
    {"model",
     {{"format", "nam"},
      {"path", "model.nam"},
      {"sha256", model_sha},
      {"global_condition_size", 0},
      {"parameter_mode", "snapshot"},
      {"sample_rate", 48000.0}}},
    {"controls", nlohmann::json::array()},
  }.dump();
  const auto loose_manifest_path = loose_dir / "player-manifest.json";
  WriteBytes(loose_manifest_path, std::vector<std::uint8_t>(loose_manifest_text.begin(), loose_manifest_text.end()));
  const auto loose_manifest = nam::player::LoadManifest(loose_manifest_path);
  const std::string replacement = modified_model.dump();
  WriteBytes(loose_model_path, std::vector<std::uint8_t>(replacement.begin(), replacement.end()));
  threw = false;
  try
  {
    static_cast<void>(nam::player::LoadPlayerDSP(loose_manifest));
  }
  catch (const std::exception&)
  {
    threw = true;
  }
  assert(threw);
}

void test_package_manifest_parser_binds_the_verified_cache_bytes()
{
  TemporaryDirectory temporary;
  const auto loose_dir = temporary.Path() / "loose-hash-bind";
  std::filesystem::create_directories(loose_dir);
  const std::string model_text = MakeLstm().dump();
  const auto model_path = loose_dir / "model.nam";
  WriteBytes(model_path, std::vector<std::uint8_t>(model_text.begin(), model_text.end()));
  const std::string model_sha = nam::player::detail::Sha256File(model_path);
  const std::string manifest_text = nlohmann::json{
    {"schema_version", 1},
    {"artifact_id", "hash-bind"},
    {"name", "Hash bind test"},
    {"model",
     {{"format", "nam"},
      {"path", "model.nam"},
      {"sha256", model_sha},
      {"global_condition_size", 0},
      {"parameter_mode", "snapshot"},
      {"sample_rate", 48000.0}}},
    {"controls", nlohmann::json::array()},
  }.dump();
  const auto manifest_path = loose_dir / "player-manifest.json";
  WriteBytes(manifest_path, std::vector<std::uint8_t>(manifest_text.begin(), manifest_text.end()));
  const std::string expected_sha256 = nam::player::detail::Sha256File(manifest_path);
  const std::vector<std::uint8_t> replacement{'{', '}', '\n'};
  WriteBytes(manifest_path, replacement);

  bool threw = false;
  try
  {
    static_cast<void>(nam::player::LoadManifest(
      manifest_path, nam::player::kMaxDAWConditionControls, expected_sha256));
  }
  catch (const std::exception&)
  {
    threw = true;
  }
  assert(threw);

  // And embedded .dess packages verify and load directly from package bytes.
  const auto package_path = temporary.Path() / "manifest-verified-read.dess";
  WriteBytes(package_path, MakePackage());
  assert(nam::player::LoadPlayerDSP(nam::player::LoadManifest(package_path)) != nullptr);
}

void test_dess_package_rejects_corruption_and_trailing_data()
{
  TemporaryDirectory temporary;
  const auto original = MakePackage();

  auto manifest_corruption = original;
  manifest_corruption[96U] ^= 0x01U;
  const auto manifest_path = temporary.Path() / "manifest-corrupt.dess";
  WriteBytes(manifest_path, manifest_corruption);
  assert(LoadThrows(manifest_path));

  auto model_corruption = original;
  model_corruption.back() ^= 0x01U;
  const auto model_path = temporary.Path() / "model-corrupt.dess";
  WriteBytes(model_path, model_corruption);
  assert(LoadThrows(model_path));

  auto trailing_data = original;
  trailing_data.push_back(0U);
  const auto trailing_path = temporary.Path() / "trailing-data.dess";
  WriteBytes(trailing_path, trailing_data);
  assert(LoadThrows(trailing_path));
}

void test_morph_package_loads_both_models_and_renders()
{
  TemporaryDirectory temporary;
  const auto package_path = temporary.Path() / "forge-morph.dess";
  WriteBytes(package_path, MakeMorphPackage());

  const auto manifest = nam::player::LoadManifest(package_path);
  assert(manifest.morph.enabled);
  assert(manifest.morph.from_label == "GER");
  assert(manifest.morph.to_label == "BRIT");
  assert(manifest.global_condition_size == 0);
  assert(manifest.PlayerParameterCount() == 1);
  assert(manifest.controls[0].id == "morph");
  assert(manifest.controls[0].model_parameter_index == 0);
  assert(std::filesystem::is_regular_file(manifest.model_path));
  assert(std::filesystem::is_regular_file(manifest.morph.model_path));

  auto model = nam::player::LoadPlayerDSP(manifest);
  assert(model != nullptr);
  assert(model->NumGlobalParams() == 1);
  const auto parameters = manifest.DefaultModelParameters();
  model->SetDefaultParams(parameters.data(), static_cast<int>(parameters.size()));
  model->Reset(48000.0, 8);
  std::array<NAM_SAMPLE, 8> input_samples{1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
  std::array<NAM_SAMPLE, 8> output_samples{};
  NAM_SAMPLE* input = input_samples.data();
  NAM_SAMPLE* output = output_samples.data();
  model->process(&input, &output, 8, parameters.data(), static_cast<int>(parameters.size()));
  assert(std::all_of(
    output_samples.begin(), output_samples.end(), [](const NAM_SAMPLE sample) { return std::isfinite(sample); }));

  auto corrupted = MakeMorphPackage();
  corrupted.back() ^= 0x01U;
  const auto corrupted_path = temporary.Path() / "forge-morph-corrupt.dess";
  WriteBytes(corrupted_path, corrupted);
  assert(LoadThrows(corrupted_path));

  const auto duplicate_semantics_path = temporary.Path() / "learned-and-dual-morph.dess";
  WriteBytes(duplicate_semantics_path, MakeMorphPackage(true));
  assert(LoadThrows(duplicate_semantics_path));
}

void test_morph_blend_law_endpoints_center_and_realtime_safety()
{
  nam::player::MorphSettings settings;
  settings.level_scale = 0.5;
  settings.center_gain = 1.2;
  settings.smoothing_ms = 0.0;
  auto model = std::make_unique<nam::player::MorphingDSP>(
    std::make_unique<GainDSP>(1.0), std::make_unique<GainDSP>(3.0), 48000.0, settings);
  std::array<NAM_SAMPLE, 4> input_samples{1.0, -0.5, 0.25, -0.125};
  std::array<NAM_SAMPLE, 4> output_samples{};
  NAM_SAMPLE* input = input_samples.data();
  NAM_SAMPLE* output = output_samples.data();
  std::array<double, 1> parameters{0.0};
  model->SetDefaultParams(parameters.data(), 1);
  model->Reset(48000.0, 4);

  model->process(&input, &output, 4, parameters.data(), 1);
  assert(std::abs(output_samples[0] - 1.0) < 1.0e-12);
  parameters[0] = 1.0;
  model->process(&input, &output, 4, parameters.data(), 1);
  assert(std::abs(output_samples[0] - 1.5) < 1.0e-12);
  parameters[0] = 0.5;
  model->process(&input, &output, 4, parameters.data(), 1);
  assert(std::abs(output_samples[0] - 1.5) < 1.0e-12);

  allocation_tracking::run_allocation_test_no_allocations(
    nullptr, [&]() { model->process(&input, &output, 4, parameters.data(), 1); }, nullptr,
    "MorphingDSP process must not allocate");

  // 30 ms smoothing at 48 kHz must reach the same point across block boundaries.
  settings.smoothing_ms = 30.0;
  nam::player::MorphingDSP smooth(std::make_unique<GainDSP>(1.0), std::make_unique<GainDSP>(3.0),
                                  48000.0, settings);
  parameters[0] = 0.0;
  smooth.SetDefaultParams(parameters.data(), 1);
  smooth.Reset(48000.0, 4);
  parameters[0] = 1.0;
  input_samples.fill(1.0);
  for (int i = 0; i < 360; ++i)
  {
    smooth.process(&input, &output, 1, parameters.data(), 1);
    smooth.process(&input, &output, 3, parameters.data(), 1);
  }
  const auto mix = 1.0 - std::exp(-1.0);
  const double expected = (1.0 + 0.8 * mix * (1.0 - mix)) * (1.0 + 0.5 * mix);
  assert(std::abs(output_samples[2] - expected) < 1.0e-10);
  parameters[0] = std::numeric_limits<double>::quiet_NaN();
  smooth.process(&input, &output, 4, parameters.data(), 1);
  assert(std::abs(output_samples[3] - expected) < 1.0e-10);
}

void test_dual_conditioned_morph_routes_parameters_trims_and_stays_realtime_safe()
{
  nam::player::MorphSettings settings;
  settings.delay_samples = 1;
  settings.polarity = -1;
  settings.level_scale = 1.0;
  settings.center_gain = 1.2;
  settings.smoothing_ms = 0.0;
  settings.primary_gain_output_scales = {0.5, 1.0};
  settings.primary_gain_min = 0.2;
  settings.primary_gain_max = 0.8;
  settings.secondary_gain_output_scales = {2.0, 1.0};
  settings.secondary_gain_min = 0.2;
  settings.secondary_gain_max = 0.8;

  auto model = std::make_unique<nam::player::MorphingDSP>(
    std::make_unique<ConditionedGainDSP>(1.0), std::make_unique<ConditionedGainDSP>(1.0), 48000.0, settings);
  assert(model->NumGlobalParams() == 3);
  std::array<double, 3> parameters{0.2, 0.2, 0.0};
  model->SetDefaultParams(parameters.data(), 3);
  model->Reset(48000.0, 4);

  std::array<NAM_SAMPLE, 4> input_samples{1.0, 1.0, 1.0, 1.0};
  std::array<NAM_SAMPLE, 4> output_samples{};
  NAM_SAMPLE* input = input_samples.data();
  NAM_SAMPLE* output = output_samples.data();

  // Morph=0 selects primary: gain=0.2 * primary_trim(0.2)=0.5 => 0.1.
  model->process(&input, &output, 4, parameters.data(), 3);
  assert(std::abs(output_samples[0] - 0.1) < 1.0e-12);

  parameters = {0.8, 0.8, 0.0};
  model->process(&input, &output, 0, parameters.data(), 3);
  model->process(&input, &output, 4, parameters.data(), 3);
  assert(std::abs(output_samples[0] - 0.5) < 1.0e-12); // First trim step is 0.625.
  parameters = {0.2, 0.2, 0.0};
  model->process(&input, &output, 4, parameters.data(), 3);

  // Morph=1 selects secondary with polarity=-1 and 1-sample delay:
  // gain=0.2 * secondary_trim(0.2)=2.0 => 0.4, polarity -1 => -0.4.
  parameters = {0.2, 0.2, 1.0};
  model->process(&input, &output, 4, parameters.data(), 3);
  assert(std::abs(output_samples[1] - (-0.4)) < 1.0e-12);

  // Morph=0.5 blends both independently conditioned sides with center_gain=1.2.
  // Primary: gain=0.8 * trim(0.8)=1.0 => 0.8. Secondary: gain=0.8 * trim(0.8)=1.0 => -0.8.
  parameters = {0.8, 0.8, 0.5};
  model->process(&input, &output, 4, parameters.data(), 3);
  // Second block settles trim ramp cleanly to exact target trims.
  model->process(&input, &output, 4, parameters.data(), 3);
  assert(std::abs(output_samples[3] - 0.0) < 1.0e-12);

  allocation_tracking::run_allocation_test_no_allocations(
    nullptr, [&]() { model->process(&input, &output, 4, parameters.data(), 3); }, nullptr,
    "Dual-conditioned MorphingDSP process must not allocate");

  // Also verify manifest parsing of a dual-conditioned v2 package with per-side gain_output_trim_db.
  TemporaryDirectory temporary;
  const std::string primary_model = MakeLstm().dump();
  const std::string secondary_model = MakeLstm().dump();
  const auto primary_digest =
    nam::player::detail::Sha256Bytes(reinterpret_cast<const std::uint8_t*>(primary_model.data()), primary_model.size());
  const auto secondary_digest = nam::player::detail::Sha256Bytes(
    reinterpret_cast<const std::uint8_t*>(secondary_model.data()), secondary_model.size());
  nlohmann::json manifest = {
    {"schema_version", 1},
    {"artifact_id", "dual-cond-morph-test"},
    {"name", "Dual Conditioned Morph Test"},
    {"presentation", {{"head_shell", "forge-streamlined-v1"}, {"product_family", "forge"}, {"product_variant", "green-blue"}}},
    {"model",
     {{"path", "model.nam"},
      {"format", "nam"},
      {"sha256", nam::player::detail::DigestHex(primary_digest)},
      {"format_version", "0.7.0"},
      {"architecture", "LSTM"},
      {"sample_rate", 48000.0},
      {"parameter_mode", "global_condition"},
      {"global_condition_size", 1},
      {"gain_output_trim_db", {-6.0, 0.0}},
      {"runtime_quality", {{"mode", "fixed"}, {"default_size", 1.0}, {"breakpoints", nlohmann::json::array()}}}}},
    {"controls",
     nlohmann::json::array({
       {{"id", "fifty_gain"}, {"label", "Fifty Gain"}, {"unit", ""}, {"minimum", 0.2}, {"maximum", 0.8}, {"default_value", 0.5}, {"model_parameter_index", 0}},
       {{"id", "shade_gain"}, {"label", "Shade Gain"}, {"unit", ""}, {"minimum", 0.2}, {"maximum", 0.8}, {"default_value", 0.5}, {"model_parameter_index", 1}},
     })},
    {"morph",
     {{"mode", "dual_model_linear_v1"},
      {"from_label", "FIFTY"},
      {"to_label", "SHADE"},
      {"model",
       {{"path", "morph-model.nam"},
        {"format", "nam"},
        {"sha256", nam::player::detail::DigestHex(secondary_digest)},
        {"format_version", "0.7.0"},
        {"architecture", "LSTM"},
        {"sample_rate", 48000.0},
        {"parameter_mode", "global_condition"},
        {"global_condition_size", 1},
        {"gain_output_trim_db", {2.0, 0.0}},
        {"runtime_quality", {{"mode", "fixed"}, {"default_size", 1.0}, {"breakpoints", nlohmann::json::array()}}}}},
      {"alignment", {{"delay_samples", 4}, {"polarity", -1}, {"level_scale", 1.02}, {"reference_sample_rate", 48000.0}}},
      {"blend", {{"law", "linear"}, {"center_gain", 1.15}, {"smoothing_ms", 30.0}}},
      {"control", {{"id", "morph"}, {"label", "Morph"}, {"unit", "%"}, {"minimum", 0.0}, {"maximum", 1.0}, {"default_value", 0.5}}}}},
  };
  const std::string manifest_text = manifest.dump();
  const auto manifest_digest = nam::player::detail::Sha256Bytes(
    reinterpret_cast<const std::uint8_t*>(manifest_text.data()), manifest_text.size());
  std::vector<std::uint8_t> pkg{'D', 'E', 'S', 'S', 'A', 'M', 'P', 0U};
  AppendLittleEndian32(pkg, 2U);
  AppendLittleEndian32(pkg, 0U);
  AppendLittleEndian64(pkg, static_cast<std::uint64_t>(manifest_text.size()));
  AppendLittleEndian64(pkg, static_cast<std::uint64_t>(primary_model.size()));
  AppendLittleEndian64(pkg, static_cast<std::uint64_t>(secondary_model.size()));
  AppendDigest(pkg, manifest_digest);
  AppendDigest(pkg, primary_digest);
  AppendDigest(pkg, secondary_digest);
  pkg.insert(pkg.end(), manifest_text.begin(), manifest_text.end());
  pkg.insert(pkg.end(), primary_model.begin(), primary_model.end());
  pkg.insert(pkg.end(), secondary_model.begin(), secondary_model.end());
  const auto pkg_path = temporary.Path() / "dual-cond-morph.dess";
  WriteBytes(pkg_path, pkg);
  const auto parsed = nam::player::LoadManifest(pkg_path);
  assert(parsed.morph.enabled);
  assert(parsed.global_condition_size == 1);
  assert(parsed.morph.global_condition_size == 1);
  assert(parsed.PlayerParameterCount() == 3);
  assert(parsed.controls[0].id == "fifty_gain" && parsed.controls[0].model_parameter_index == 0);
  assert(parsed.controls[1].id == "shade_gain" && parsed.controls[1].model_parameter_index == 1);
  assert(parsed.controls[2].id == "morph" && parsed.controls[2].model_parameter_index == 2);
  assert(parsed.gain_output_scales.empty());
  assert(parsed.morph.settings.primary_gain_output_scales.size() == 2U);
  assert(parsed.morph.settings.secondary_gain_output_scales.size() == 2U);
  assert(parsed.morph.settings.delay_samples == 4 && parsed.morph.settings.polarity == -1);
}

void test_condition_control_display_range_preserves_model_mapping()
{
  nam::player::Control control;
  control.unit = "%";
  control.minimum = 0.35;
  control.maximum = 0.80;
  control.default_value = 0.643164;

  const double normalized_default = (control.default_value - control.minimum) / (control.maximum - control.minimum);
  assert(std::abs(control.NormalizedDefault() - normalized_default) < 1.0e-12);
  assert(std::abs(control.DisplayMinimum() - 35.0) < 1.0e-12);
  assert(std::abs(control.DisplayMaximum() - 80.0) < 1.0e-12);
  assert(std::abs(control.DisplayValueFromNormalized(control.NormalizedDefault()) - 64.3164) < 1.0e-9);

  control.display_minimum = 1.0;
  control.display_maximum = 11.0;
  assert(std::abs(control.DisplayMinimum() - 1.0) < 1.0e-12);
  assert(std::abs(control.DisplayMaximum() - 11.0) < 1.0e-12);
  assert(std::abs(control.DisplayValueFromNormalized(0.25) - 3.5) < 1.0e-12);
}

void test_condition_control_display_range_parser()
{
  TemporaryDirectory temporary;

  const auto explicit_path = temporary.Path() / "explicit-display.dess";
  WriteBytes(explicit_path, MakeConditionedPackage(true, true));
  const auto explicit_manifest = nam::player::LoadManifest(explicit_path);
  assert(explicit_manifest.controls.size() == 1U);
  assert(explicit_manifest.controls[0].HasDisplayRange());
  assert(std::abs(explicit_manifest.controls[0].DisplayMinimum() - 35.0) < 1.0e-12);
  assert(std::abs(explicit_manifest.controls[0].DisplayMaximum() - 80.0) < 1.0e-12);

  const auto fallback_path = temporary.Path() / "fallback-display.dess";
  WriteBytes(fallback_path, MakeConditionedPackage(false, false));
  const auto fallback_manifest = nam::player::LoadManifest(fallback_path);
  assert(!fallback_manifest.controls[0].HasDisplayRange());
  assert(std::abs(fallback_manifest.controls[0].DisplayMinimum() - 35.0) < 1.0e-12);
  assert(std::abs(fallback_manifest.controls[0].DisplayMaximum() - 80.0) < 1.0e-12);

  const auto half_range_path = temporary.Path() / "half-display.dess";
  WriteBytes(half_range_path, MakeConditionedPackage(true, false));
  assert(LoadThrows(half_range_path));
}

void test_gain_output_trim_interpolates_and_rejects_invalid_anchors()
{
  TemporaryDirectory temporary;
  const auto path = temporary.Path() / "gain-trim.dess";
  auto write = [&](const nlohmann::json& trims) {
    WriteBytes(path, MakeConditionedPackage(false, false, "linear", 0.5, true,
                                           nlohmann::json::array(), "", "", "", trims));
  };
  write({-6.0, 0.0, 6.0});
  const auto manifest = nam::player::LoadManifest(path);
  const double low = std::pow(10.0, -6.0 / 20.0);
  for (const auto& [gain, expected] : std::vector<std::pair<double,double>>{
         {0.35, low}, {0.4625, (low + 1.0)/2.0}, {0.575, 1.0}, {0.80, 1.0/low}})
  {
    NAM_SAMPLE samples[]{1, -1};
    manifest.ApplyOutputTrim(samples, 2, gain);
    assert(std::abs(samples[0] - expected) < 1.e-6);
    assert(std::abs(samples[1] + expected) < 1.e-6);
  }
  // A Gain change ramps from the previous block's scale to the new one.
  double ramp = manifest.OutputTrimScale(0.35);
  NAM_SAMPLE ones[]{1, 1, 1, 1};
  manifest.ApplyOutputTrim(ones, 4, 0.575, &ramp);
  assert(std::abs(ramp - 1.0) < 1.e-12);
  assert(ones[0] > low && ones[0] < 1.0);
  for (int i = 1; i < 4; ++i) assert(ones[i] > ones[i - 1]);
  assert(std::abs(ones[3] - 1.0) < 1.e-6);
  // An unset ramp (first block after adoption) starts at the target.
  double unset = 0.0;
  NAM_SAMPLE first[]{1, 1};
  manifest.ApplyOutputTrim(first, 2, 0.35, &unset);
  assert(std::abs(first[0] - low) < 1.e-6 && std::abs(unset - low) < 1.e-12);
  write({0.0, 40.0});
  assert(LoadThrows(path));
  write({-3.0});
  assert(LoadThrows(path));
}

void test_condition_control_taper_parser()
{
  TemporaryDirectory temporary;

  const auto switch_path = temporary.Path() / "switch-control.dess";
  WriteBytes(switch_path, MakeConditionedPackage(false, false, "switch", 0.35));
  const auto switch_manifest = nam::player::LoadManifest(switch_path);
  assert(switch_manifest.controls.size() == 1U);
  assert(switch_manifest.controls[0].taper == "switch");
  assert(switch_manifest.controls[0].IsSwitch());

  const auto legacy_path = temporary.Path() / "legacy-linear-control.dess";
  auto legacy_package = MakeConditionedPackage(false, false, "linear", 0.643164, false);
  WriteBytes(legacy_path, legacy_package);
  assert(nam::player::LoadManifest(legacy_path).controls[0].taper == "linear");
  assert(!nam::player::LoadManifest(legacy_path).controls[0].IsSwitch());

  const auto invalid_taper_path = temporary.Path() / "invalid-taper.dess";
  WriteBytes(invalid_taper_path, MakeConditionedPackage(false, false, "momentary", 0.35));
  assert(LoadThrows(invalid_taper_path));

  const auto invalid_default_path = temporary.Path() / "invalid-switch-default.dess";
  WriteBytes(invalid_default_path, MakeConditionedPackage(false, false, "switch", 0.50));
  assert(LoadThrows(invalid_default_path));
}

void test_fixed_switch_control_parser()
{
  TemporaryDirectory temporary;
  const nlohmann::json fixed = nlohmann::json::array({
    {{"id", "bright"}, {"label", "Bright"}, {"taper", "switch"}, {"value", 1.0}},
    {{"id", "bottom"}, {"label", "Bottom"}, {"taper", "switch"}, {"value", 0.0}},
    {{"id", "lead_volume"},
     {"label", "Lead Volume"},
     {"taper", "linear"},
     {"value", 3.5},
     {"minimum", 0.0},
     {"maximum", 10.0},
     {"unit", ""}},
  });
  const auto fixed_path = temporary.Path() / "fixed-switches.dess";
  WriteBytes(fixed_path, MakeConditionedPackage(false, false, "linear", 0.643164, true, fixed));
  const auto manifest = nam::player::LoadManifest(fixed_path);
  assert(manifest.fixed_controls.size() == 3U);
  assert(manifest.fixed_controls[0].id == "bright");
  assert(manifest.fixed_controls[0].IsOn());
  assert(!manifest.fixed_controls[1].IsOn());
  assert(manifest.fixed_controls[2].IsLinear());
  assert(manifest.fixed_controls[2].value == 3.5);
  assert(manifest.fixed_controls[2].minimum == 0.0);
  assert(manifest.fixed_controls[2].maximum == 10.0);

  const auto invalid_value_path = temporary.Path() / "invalid-fixed-value.dess";
  const nlohmann::json invalid_value =
    nlohmann::json::array({{{"id", "bright"}, {"label", "Bright"}, {"taper", "switch"}, {"value", 0.5}}});
  WriteBytes(invalid_value_path, MakeConditionedPackage(false, false, "linear", 0.643164, true, invalid_value));
  assert(LoadThrows(invalid_value_path));

  const auto invalid_linear_path = temporary.Path() / "invalid-fixed-linear.dess";
  const nlohmann::json invalid_linear = nlohmann::json::array({{{"id", "lead_volume"},
                                                                {"label", "Lead Volume"},
                                                                {"taper", "linear"},
                                                                {"value", 11.0},
                                                                {"minimum", 0.0},
                                                                {"maximum", 10.0}}});
  WriteBytes(invalid_linear_path, MakeConditionedPackage(false, false, "linear", 0.643164, true, invalid_linear));
  assert(LoadThrows(invalid_linear_path));

  const auto duplicate_path = temporary.Path() / "duplicate-fixed-id.dess";
  const nlohmann::json duplicate =
    nlohmann::json::array({{{"id", "gain"}, {"label", "Gain"}, {"taper", "switch"}, {"value", 1.0}}});
  WriteBytes(duplicate_path, MakeConditionedPackage(false, false, "linear", 0.643164, true, duplicate));
  assert(LoadThrows(duplicate_path));
}

void test_presentation_head_shell_parser()
{
  TemporaryDirectory temporary;

  const auto default_path = temporary.Path() / "default-presentation.dess";
  WriteBytes(default_path, MakeConditionedPackage(false, false));
  assert(nam::player::LoadManifest(default_path).head_shell_style == "studio-black-v1");

  const auto dual_red_path = temporary.Path() / "dual-red-presentation.dess";
  WriteBytes(dual_red_path, MakeConditionedPackage(
                              false, false, "linear", 0.643164, true, nlohmann::json::array(),
                              "dual-red-modern-v1", "redline", "us"));
  const auto dual_red_manifest = nam::player::LoadManifest(dual_red_path);
  assert(dual_red_manifest.head_shell_style == "dual-red-modern-v1");
  assert(dual_red_manifest.product_family == "redline");
  assert(dual_red_manifest.product_variant == "us");

  const auto invalid_path = temporary.Path() / "invalid-presentation.dess";
  WriteBytes(invalid_path, MakeConditionedPackage(
                             false, false, "linear", 0.643164, true, nlohmann::json::array(), "../untrusted-file"));
  assert(LoadThrows(invalid_path));

  const auto invalid_family_path = temporary.Path() / "invalid-product-family.dess";
  WriteBytes(invalid_family_path, MakeConditionedPackage(
                                    false, false, "linear", 0.643164, true, nlohmann::json::array(),
                                    "dual-red-modern-v1", "../redline", "us"));
  assert(LoadThrows(invalid_family_path));

  const auto orphan_variant_path = temporary.Path() / "orphan-product-variant.dess";
  WriteBytes(orphan_variant_path, MakeConditionedPackage(
                                     false, false, "linear", 0.643164, true, nlohmann::json::array(),
                                     "dual-red-modern-v1", "", "brit"));
  assert(LoadThrows(orphan_variant_path));
}

void test_manifest_hardening_wraparound_duplicates_nodes_and_nan()
{
  TemporaryDirectory temporary;
  const auto pack_raw = [](const std::string& manifest_text, const std::string& model_text) {
    const auto manifest_digest = nam::player::detail::Sha256Bytes(
      reinterpret_cast<const std::uint8_t*>(manifest_text.data()), manifest_text.size());
    const auto model_digest = nam::player::detail::Sha256Bytes(
      reinterpret_cast<const std::uint8_t*>(model_text.data()), model_text.size());
    std::vector<std::uint8_t> package{'D', 'E', 'S', 'S', 'A', 'M', 'P', 0U};
    AppendLittleEndian32(package, 1U);
    AppendLittleEndian32(package, 0U);
    AppendLittleEndian64(package, static_cast<std::uint64_t>(manifest_text.size()));
    AppendLittleEndian64(package, static_cast<std::uint64_t>(model_text.size()));
    AppendDigest(package, manifest_digest);
    AppendDigest(package, model_digest);
    package.insert(package.end(), manifest_text.begin(), manifest_text.end());
    package.insert(package.end(), model_text.begin(), model_text.end());
    return package;
  };
  const std::string model_text = MakeLstm().dump();
  const auto model_sha = nam::player::detail::DigestHex(nam::player::detail::Sha256Bytes(
    reinterpret_cast<const std::uint8_t*>(model_text.data()), model_text.size()));

  // 1. 64-bit integer wraparound on schema_version is rejected.
  {
    nlohmann::json manifest = {
      {"schema_version", (std::uint64_t{1} << 32U) + 1U},
      {"artifact_id", "wrap-schema"},
      {"name", "Wrap"},
      {"model",
       {{"format", "nam"},
        {"path", "model.nam"},
        {"sha256", model_sha},
        {"global_condition_size", 0},
        {"parameter_mode", "snapshot"},
        {"sample_rate", 48000.0}}},
      {"controls", nlohmann::json::array()},
    };
    const auto path = temporary.Path() / "wrap-schema.dess";
    WriteBytes(path, pack_raw(manifest.dump(), model_text));
    assert(LoadThrows(path));
  }

  // 2. Duplicate mapped control ids are rejected.
  {
    nlohmann::json manifest = {
      {"schema_version", 1},
      {"artifact_id", "dup-id"},
      {"name", "Dup ID"},
      {"model",
       {{"format", "nam"},
        {"path", "model.nam"},
        {"sha256", model_sha},
        {"global_condition_size", 2},
        {"parameter_mode", "global_condition"},
        {"sample_rate", 48000.0}}},
      {"controls",
       nlohmann::json::array({
         {{"id", "gain"}, {"label", "Gain 1"}, {"minimum", 0.0}, {"maximum", 1.0}, {"default_value", 0.5},
          {"model_parameter_index", 0}},
         {{"id", "gain"}, {"label", "Gain 2"}, {"minimum", 0.0}, {"maximum", 1.0}, {"default_value", 0.5},
          {"model_parameter_index", 1}},
       })},
    };
    const auto path = temporary.Path() / "dup-id.dess";
    WriteBytes(path, pack_raw(manifest.dump(), model_text));
    assert(LoadThrows(path));
  }

  // 3. Manifest JSON node-count amplification is rejected.
  {
    std::string bloated = "{\"schema_version\":1,\"pad\":[";
    for (std::size_t i = 0; i < nam::player::kMaxManifestJsonNodes + 32U; ++i)
    {
      if (i > 0U) bloated.push_back(',');
      bloated.push_back('0');
    }
    bloated += "]}";
    const auto path = temporary.Path() / "bloated-nodes.dess";
    WriteBytes(path, pack_raw(bloated, model_text));
    assert(LoadThrows(path));
  }

  // 4. NaN safety on Control::ModelValueFromNormalized, Manifest::OutputTrimScale, and MorphingDSP.
  {
    nam::player::Control control;
    control.minimum = 0.0;
    control.maximum = 10.0;
    control.default_value = 4.0;
    assert(control.ModelValueFromNormalized(std::numeric_limits<double>::quiet_NaN()) == 4.0);
    assert(std::isfinite(control.DisplayValueFromNormalized(std::numeric_limits<double>::quiet_NaN())));

    nam::player::Manifest trim_manifest;
    trim_manifest.controls.push_back(control);
    trim_manifest.gain_output_scales = {0.5, 1.0};
    assert(trim_manifest.OutputTrimScale(std::numeric_limits<double>::quiet_NaN()) == 1.0);
    trim_manifest.gain_output_scales = {0.5};
    assert(trim_manifest.OutputTrimScale(5.0) == 1.0);
  }
  {
    const auto morph_path = temporary.Path() / "morph-nan.dess";
    WriteBytes(morph_path, MakeMorphPackage());
    const auto manifest = nam::player::LoadManifest(morph_path);
    auto model = nam::player::LoadPlayerDSP(manifest);
    model->Reset(48000.0, 8);
    std::array<NAM_SAMPLE, 8> in_buf{0.5, 0.2, -0.2, 0.1, 0.0, 0.0, 0.0, 0.0};
    std::array<NAM_SAMPLE, 8> out_buf{};
    NAM_SAMPLE* in_ptr = in_buf.data();
    NAM_SAMPLE* out_ptr = out_buf.data();
    const double nan_param = std::numeric_limits<double>::quiet_NaN();
    model->process(&in_ptr, &out_ptr, 8, &nan_param, 1);
    for (const auto sample : out_buf)
      assert(std::isfinite(sample));
    const double valid_param = 1.0;
    model->process(&in_ptr, &out_ptr, 8, &valid_param, 1);
    for (const auto sample : out_buf)
      assert(std::isfinite(sample));
  }
}
} // namespace test_player_manifest
