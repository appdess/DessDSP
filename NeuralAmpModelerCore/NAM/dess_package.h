#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "sha256.h"

namespace nam::player
{
inline constexpr std::uintmax_t kMaxManifestBytes = 1024U * 1024U;
inline constexpr std::uintmax_t kMaxDessArtifactBytes = 64U * 1024U * 1024U;

namespace detail
{
using nam::sha256::DigestHex;
using nam::sha256::IsLowerHexSha256;
using nam::sha256::Sha256;
using nam::sha256::Sha256Bytes;
using nam::sha256::Sha256File;

inline std::uint32_t ReadLittleEndian32(const std::uint8_t* bytes)
{
  return static_cast<std::uint32_t>(bytes[0]) | (static_cast<std::uint32_t>(bytes[1]) << 8U)
         | (static_cast<std::uint32_t>(bytes[2]) << 16U) | (static_cast<std::uint32_t>(bytes[3]) << 24U);
}

inline std::uint64_t ReadLittleEndian64(const std::uint8_t* bytes)
{
  std::uint64_t value = 0U;
  for (std::uint32_t index = 0U; index < 8U; ++index)
    value |= static_cast<std::uint64_t>(bytes[index]) << (index * 8U);
  return value;
}

inline bool IsDirectRegularFile(const std::filesystem::path& path)
{
  std::error_code status_error;
  const auto status = std::filesystem::symlink_status(path, status_error);
  return !status_error && status.type() == std::filesystem::file_type::regular;
}

inline void WriteVerifiedCacheFile(const std::filesystem::path& destination, const std::uint8_t* bytes,
                                   const std::size_t size, const std::string& expected_sha256)
{
  std::error_code status_error;
  const auto existing_status = std::filesystem::symlink_status(destination, status_error);
  if (!status_error && existing_status.type() == std::filesystem::file_type::symlink)
    throw std::runtime_error("DessAmp package destination must not be a symbolic link");
  if (!status_error && existing_status.type() == std::filesystem::file_type::regular
      && Sha256File(destination) == expected_sha256)
    return;
  std::random_device random;
  auto temporary = destination;
  temporary += ".tmp-" + std::to_string(random()) + "-" + std::to_string(random());
  {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output.is_open())
      throw std::runtime_error("Unable to create the DessAmp package file");
    output.write(reinterpret_cast<const char*>(bytes), static_cast<std::streamsize>(size));
    output.flush();
    if (!output.good())
    {
      output.close();
      std::error_code remove_error;
      std::filesystem::remove(temporary, remove_error);
      throw std::runtime_error("Unable to finish the DessAmp package file");
    }
  }
  std::error_code rename_error;
  std::filesystem::rename(temporary, destination, rename_error);
  if (rename_error)
  {
    std::error_code remove_error;
    std::filesystem::remove(temporary, remove_error);
    if (!IsDirectRegularFile(destination) || Sha256File(destination) != expected_sha256)
      throw std::runtime_error("Unable to publish the DessAmp package file");
  }
  if (!IsDirectRegularFile(destination) || Sha256File(destination) != expected_sha256)
    throw std::runtime_error("DessAmp package verification failed");
}

struct ParsedDessPackage
{
  std::uint32_t version = 1U;
  std::size_t manifest_offset = 0U;
  std::size_t manifest_size = 0U;
  std::size_t model_offset = 0U;
  std::size_t model_size = 0U;
  std::size_t morph_model_offset = 0U;
  std::size_t morph_model_size = 0U;
  std::string manifest_sha256;
  std::string model_sha256;
  std::string morph_model_sha256;
};

inline ParsedDessPackage SplitAndVerifyDessPackage(const std::vector<std::uint8_t>& bytes)
{
  static constexpr std::array<std::uint8_t, 8> magic{'D', 'E', 'S', 'S', 'A', 'M', 'P', 0U};
  static constexpr std::size_t v1_header_size = 96U;
  static constexpr std::size_t v2_header_size = 136U;
  if (bytes.size() <= v1_header_size || bytes.size() > kMaxDessArtifactBytes)
    throw std::invalid_argument("Invalid DessAmp package size");
  if (!std::equal(magic.begin(), magic.end(), bytes.begin()))
    throw std::invalid_argument("DessAmp package magic is invalid");
  const auto version = ReadLittleEndian32(bytes.data() + 8U);
  if ((version != 1U && version != 2U) || ReadLittleEndian32(bytes.data() + 12U) != 0U)
    throw std::invalid_argument("Unsupported DessAmp package version or flags");
  const std::size_t header_size = version == 1U ? v1_header_size : v2_header_size;
  if (bytes.size() <= header_size)
    throw std::invalid_argument("DessAmp package header is truncated");
  const auto manifest_size = ReadLittleEndian64(bytes.data() + 16U);
  const auto model_size = ReadLittleEndian64(bytes.data() + 24U);
  const auto morph_model_size = version == 2U ? ReadLittleEndian64(bytes.data() + 32U) : 0U;
  if (manifest_size == 0U || manifest_size > kMaxManifestBytes || model_size == 0U || model_size > kMaxDessArtifactBytes
      || (version == 2U && morph_model_size == 0U) || morph_model_size > kMaxDessArtifactBytes)
    throw std::invalid_argument("DessAmp package section sizes or trailing data are invalid");

  const std::size_t payload_budget = bytes.size() - header_size;
  if (manifest_size > payload_budget || model_size > payload_budget - manifest_size
      || morph_model_size != payload_budget - manifest_size - model_size)
    throw std::invalid_argument("DessAmp package section sizes or trailing data are invalid");

  const std::size_t manifest_offset = header_size;
  const std::size_t model_offset = manifest_offset + static_cast<std::size_t>(manifest_size);
  const std::size_t morph_model_offset = model_offset + static_cast<std::size_t>(model_size);

  const auto manifest_digest = Sha256Bytes(bytes.data() + manifest_offset, static_cast<std::size_t>(manifest_size));
  const auto model_digest = Sha256Bytes(bytes.data() + model_offset, static_cast<std::size_t>(model_size));
  const auto morph_model_digest =
    version == 2U ? Sha256Bytes(bytes.data() + morph_model_offset, static_cast<std::size_t>(morph_model_size))
                  : std::array<std::uint8_t, 32>{};
  const std::size_t manifest_digest_offset = version == 1U ? 32U : 40U;
  const std::size_t model_digest_offset = version == 1U ? 64U : 72U;
  if (!std::equal(manifest_digest.begin(), manifest_digest.end(), bytes.begin() + manifest_digest_offset))
    throw std::invalid_argument("DessAmp package manifest hash is invalid");
  if (!std::equal(model_digest.begin(), model_digest.end(), bytes.begin() + model_digest_offset))
    throw std::invalid_argument("DessAmp package model hash is invalid");
  if (version == 2U && !std::equal(morph_model_digest.begin(), morph_model_digest.end(), bytes.begin() + 104U))
    throw std::invalid_argument("DessAmp package morph model hash is invalid");

  ParsedDessPackage parsed;
  parsed.version = version;
  parsed.manifest_offset = manifest_offset;
  parsed.manifest_size = static_cast<std::size_t>(manifest_size);
  parsed.model_offset = model_offset;
  parsed.model_size = static_cast<std::size_t>(model_size);
  parsed.morph_model_offset = morph_model_offset;
  parsed.morph_model_size = static_cast<std::size_t>(morph_model_size);
  parsed.manifest_sha256 = DigestHex(manifest_digest);
  parsed.model_sha256 = DigestHex(model_digest);
  parsed.morph_model_sha256 = version == 2U ? DigestHex(morph_model_digest) : std::string{};
  return parsed;
}
} // namespace detail

inline std::vector<std::uint8_t> ReadDessPackageBytes(const std::filesystem::path& package_path)
{
  static constexpr std::size_t minimum_header_size = 96U;
  if (!std::filesystem::is_regular_file(package_path))
    throw std::invalid_argument("DessAmp package path is not a regular file");
  const auto package_size = std::filesystem::file_size(package_path);
  if (package_size <= minimum_header_size || package_size > kMaxDessArtifactBytes)
    throw std::invalid_argument("DessAmp package is empty or exceeds 64 MiB");
  std::ifstream input(package_path, std::ios::binary);
  if (!input.is_open())
    throw std::runtime_error("Unable to open DessAmp package");
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(package_size));
  input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  if (!input || input.gcount() != static_cast<std::streamsize>(bytes.size())
      || input.peek() != std::char_traits<char>::eof())
    throw std::runtime_error("DessAmp package changed while it was being read");
  return bytes;
}
} // namespace nam::player
