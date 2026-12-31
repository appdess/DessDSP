#pragma once

#include "../NeuralAmpModelerCore/NAM/dess_package.h"
#include "json.hpp"
#include <cstring>
#include <tuple>

namespace dessamp
{
struct Tone3000Entry
{
  std::filesystem::path path;
  std::string toneID, title, capture, creator;
};

// Read only the small v1 manifest for menu labels. Playback checks the full package and model.
inline Tone3000Entry ReadTone3000Entry(const std::filesystem::path& path)
{
  using namespace nam::player::detail;
  std::ifstream input(path, std::ios::binary);
  std::array<std::uint8_t,96> header{};
  if (!input.read(reinterpret_cast<char*>(header.data()), header.size())
      || std::memcmp(header.data(), "DESSAMP\0", 8) != 0 || ReadLittleEndian32(header.data()+8) != 1)
    return {};
  const auto size = ReadLittleEndian64(header.data()+16);
  if (!size || size > nam::player::kMaxManifestBytes) return {};
  std::vector<std::uint8_t> bytes(size);
  if (!input.read(reinterpret_cast<char*>(bytes.data()), size)) return {};
  const auto digest = Sha256Bytes(bytes.data(), bytes.size());
  if (!std::equal(digest.begin(), digest.end(), header.begin()+32)) return {};
  try
  {
    auto doc = nlohmann::json::parse(bytes, [](int depth, auto, auto&) {
      if (depth > 32) throw std::invalid_argument("Nested manifest metadata");
      return true;
    });
    if (!doc.contains("tone3000")) return {};
    const auto& info = doc.at("tone3000");
    auto id = info.at("tone_id").get<std::string>();
    if (id.empty() || id.size() > 18 || id.find_first_not_of("0123456789") != std::string::npos) return {};
    auto capture = doc.at("name").get<std::string>();
    if (capture.empty() || capture.size() > 256) return {};
    auto title = info.at("title").get<std::string>();
    auto creator = info.value("creator", std::string{});
    if (creator.size() > 256) creator.clear();
    if (title.empty() || title.size() > 512) title = capture;
    return {path, id, std::move(title), std::move(capture), std::move(creator)};
  }
  catch (const std::exception&) { return {}; }
}

inline std::vector<Tone3000Entry> ListTone3000Entries(const std::filesystem::path& library)
{
  std::vector<Tone3000Entry> entries;
  std::error_code ec;
  for (std::filesystem::directory_iterator it(library, ec), end; !ec && it != end; it.increment(ec))
  {
    if (it->path().extension() != ".dess" || !nam::player::detail::IsDirectRegularFile(it->path())) continue;
    auto entry = ReadTone3000Entry(it->path());
    if (!entry.path.empty()) entries.emplace_back(std::move(entry));
  }
  std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
    return std::tie(a.title,a.capture,a.path) < std::tie(b.title,b.capture,b.path);
  });
  return entries;
}
}
