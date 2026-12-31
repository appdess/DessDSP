#pragma once

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <unistd.h>

#include "../AudioDSPTools/dsp/wav.h"
#include "../NeuralAmpModelerCore/NAM/sha256.h"

namespace dessamp::cabinet
{
namespace fs = std::filesystem;
inline constexpr std::string_view kPrefix = "dessamp-cabinet:";
// Includes RIFF headers and metadata. The existing decoder separately limits audio data to 16 MiB.
inline constexpr std::uintmax_t kMaxFileBytes = 32U * 1024U * 1024U;

inline std::string SafeFilename(const fs::path& source)
{
  auto stem = source.stem().u8string();
  // Keep the original display name, including complete UTF-8 characters, within one short path component.
  if (stem.size() > 96U)
  {
    std::size_t end = 96U;
    while (end > 0 && (static_cast<unsigned char>(stem[end]) & 0xc0U) == 0x80U) --end;
    stem.resize(end);
  }
  constexpr std::string_view reserved = "/\\:*?\"<>|";
  for (char& ch : stem)
    if (static_cast<unsigned char>(ch) < 0x20U || ch == 0x7f || reserved.find(ch) != std::string_view::npos)
      ch = '_';
  stem.erase(0, stem.find_first_not_of(" ."));
  if (stem.empty()) return "Cabinet.wav";
  stem.erase(stem.find_last_not_of(" .") + 1U);
  return stem + ".wav";
}

// Only an explicit Files import creates this reference. Older session paths pass through unchanged.
inline fs::path Resolve(const std::string& reference, const fs::path& library)
{
  if (reference.compare(0, kPrefix.size(), kPrefix) != 0) return fs::u8path(reference);
  const auto value = reference.substr(kPrefix.size());
  const auto slash = value.find('/');
  if (!library.is_absolute() || slash != 64U || !nam::sha256::IsLowerHexSha256(value.substr(0, slash)))
    throw std::invalid_argument("Invalid imported cabinet reference");
  const auto filename = fs::u8path(value.substr(slash + 1U));
  if (filename.has_parent_path() || filename.empty() || SafeFilename(filename) != filename.u8string())
    throw std::invalid_argument("Invalid imported cabinet name");
  const auto directory = library / value.substr(0, slash);
  const auto path = directory / filename;
  if (!fs::is_directory(fs::symlink_status(library)) || !fs::is_directory(fs::symlink_status(directory))
      || !fs::is_regular_file(fs::symlink_status(path)))
    throw std::invalid_argument("The imported cabinet is unavailable");
  return path;
}

inline std::string Import(const fs::path& source, const fs::path& library)
{
  if (!library.is_absolute() || !fs::is_regular_file(source))
    throw std::invalid_argument("Select a regular cabinet WAV file");
  const auto size = fs::file_size(source);
  if (size == 0 || size > kMaxFileBytes)
    throw std::invalid_argument("Cabinet WAV files must be nonempty and at most 32 MiB");
  fs::create_directories(library);
  if (!fs::is_directory(fs::symlink_status(library)))
    throw std::runtime_error("Cabinet library is not a directory");

  // A private staging directory keeps concurrent picker imports independent.
  std::string staging = (library / ".import-XXXXXX").string();
  if (!::mkdtemp(staging.data())) throw std::runtime_error("Could not prepare the cabinet import");
  struct Cleanup
  {
    const std::string& path;
    ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); }
  } cleanup{staging};
  const auto name = SafeFilename(source);
  const auto staged = fs::path(staging) / fs::u8path(name);
  std::ifstream input(source, std::ios::binary);
  std::ofstream output(staged, std::ios::binary);
  nam::sha256::Sha256 hash;
  std::array<char, 16384> buffer;
  for (std::uintmax_t left = size; left > 0;)
  {
    const auto count = static_cast<std::streamsize>(std::min<std::uintmax_t>(left, buffer.size()));
    if (!input.read(buffer.data(), count) || !output.write(buffer.data(), count))
      throw std::runtime_error("Could not copy the complete cabinet WAV");
    hash.Update(reinterpret_cast<const std::uint8_t*>(buffer.data()), static_cast<std::size_t>(count));
    left -= static_cast<std::uintmax_t>(count);
  }
  output.close();
  if (!output || input.peek() != std::char_traits<char>::eof() || input.bad())
    throw std::runtime_error("Cabinet WAV changed or could not be copied");

  double rate = 0.0;
  std::vector<float> samples;
  const auto status = dsp::wav::Load(staged.c_str(), samples, rate);
  if (status != dsp::wav::LoadReturnCode::SUCCESS)
    throw std::invalid_argument(dsp::wav::GetMsgForLoadReturnCode(status));
  const auto digest = nam::sha256::DigestHex(hash.Finalize());
  const auto directory = library / digest;
  fs::create_directory(directory);
  if (!fs::is_directory(fs::symlink_status(directory)))
    throw std::runtime_error("Cabinet destination is not a directory");
  // An identical import can atomically replace the same bytes. Changed WAVs have a different directory.
  fs::rename(staged, directory / fs::u8path(name));
  return std::string(kPrefix) + digest + "/" + name;
}
} // namespace dessamp::cabinet
