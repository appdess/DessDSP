#pragma once

#include "../NeuralAmpModelerCore/NAM/player_manifest.h"

namespace dessamp
{
// Freeze the exact downloaded weights in the same content-addressed library as local CUSTOM amps.
inline std::filesystem::path StoreTone3000Snapshot(const std::filesystem::path& library,
  const std::vector<std::uint8_t>& weights, const std::string& id, const std::string& name,
  const nlohmann::json& credit)
{
  using namespace nam::player;
  if (!library.is_absolute() || weights.empty() || weights.size() >= kMaxDessArtifactBytes)
    throw std::invalid_argument("Invalid TONE3000 model size or library");
  const auto dsp = nam::get_dsp_from_bytes(weights);
  RequireMonoModel(*dsp);
  if (dsp->NumGlobalParams() != 0)
    throw std::invalid_argument("This capture requires conditioning controls.");
  const auto modelDigest = nam::sha256::Sha256Bytes(weights.data(), weights.size());
  const double rate = dsp->GetExpectedSampleRate();
  nlohmann::json model = {{"path", "model.nam"}, {"format", "nam"},
    {"sha256", nam::sha256::DigestHex(modelDigest)}, {"global_condition_size", 0},
    {"parameter_mode", "snapshot"}, {"sample_rate", rate > 0 ? rate : 48000.0}};
  if (auto* slim = dynamic_cast<nam::SlimmableModel*>(dsp.get()))
    model["runtime_quality"] = {{"mode","slimmable"}, {"default_size",1.0},
                                {"breakpoints",slim->GetSlimmableSizeBreakpoints()}};
  const std::string manifest = nlohmann::json{{"schema_version",1}, {"artifact_id",id}, {"name",name},
    {"controls",nlohmann::json::array()}, {"model",model}, {"tone3000",credit}}.dump();
  if (96U + manifest.size() + weights.size() > kMaxDessArtifactBytes)
    throw std::invalid_argument("TONE3000 capture exceeds the package size limit.");
  std::vector<std::uint8_t> bytes{'D','E','S','S','A','M','P',0, 1,0,0,0, 0,0,0,0};
  bytes.reserve(96U + manifest.size() + weights.size());
  for (std::uint64_t size : {manifest.size(), weights.size()})
    for (unsigned shift = 0; shift < 64; shift += 8)
      bytes.push_back(static_cast<std::uint8_t>(size >> shift));
  const auto digest = nam::sha256::Sha256Bytes(reinterpret_cast<const std::uint8_t*>(manifest.data()), manifest.size());
  bytes.insert(bytes.end(), digest.begin(), digest.end());
  bytes.insert(bytes.end(), modelDigest.begin(), modelDigest.end());
  bytes.insert(bytes.end(), manifest.begin(), manifest.end());
  bytes.insert(bytes.end(), weights.begin(), weights.end());
  const auto hash = nam::sha256::DigestHex(nam::sha256::Sha256Bytes(bytes.data(), bytes.size()));
  const auto path = library / (hash + ".dess");
  ParseDessPackage(path, bytes, kMaxDAWConditionControls);
  std::filesystem::create_directories(library);
  detail::WriteVerifiedCacheFile(path, bytes.data(), bytes.size(), hash);
  return path;
}
}
