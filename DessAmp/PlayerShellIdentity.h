#pragma once

#include <string_view>

namespace dessamp::player
{
enum class HeadShellIdentity
{
  Generic,
  Forge,
  Fire,
  Redline,
  Fifty,
  Shade,
  Revolt,
  Count,
};

constexpr HeadShellIdentity ResolveHeadShellIdentity(const std::string_view requestedStyle,
                                                      const bool morphEnabled,
                                                      const std::string_view artifactCode) noexcept
{
  // A package's explicit Redline presentation is authoritative even when its
  // model contains a learned Morph control. Other morph-enabled packages keep
  // the Forge identity used by the existing conditioned-morph product.
  if (requestedStyle == "dual-red-modern-v1")
    return HeadShellIdentity::Redline;
  if (requestedStyle == "fifty-v1")
    return HeadShellIdentity::Fifty;
  if (requestedStyle == "shade-v1")
    return HeadShellIdentity::Shade;
  if (requestedStyle == "revolt-v1")
    return HeadShellIdentity::Revolt;
  if (morphEnabled || requestedStyle == "forge-streamlined-v1")
    return HeadShellIdentity::Forge;
  if (requestedStyle == "fire-chrome-v1" || artifactCode == "DESSFIRE")
    return HeadShellIdentity::Fire;
  return HeadShellIdentity::Generic;
}
constexpr bool HasGainFaceplate(HeadShellIdentity identity) noexcept
{
  return identity == HeadShellIdentity::Fifty || identity == HeadShellIdentity::Shade
         || identity == HeadShellIdentity::Revolt;
}

constexpr const char* FactoryHeadName(HeadShellIdentity identity) noexcept
{
  switch (identity)
  {
    case HeadShellIdentity::Fire: return "FIRE";
    case HeadShellIdentity::Forge: return "FORGE";
    case HeadShellIdentity::Redline: return "REDLINE";
    case HeadShellIdentity::Fifty: return "FIFTY";
    case HeadShellIdentity::Shade: return "SHADE";
    case HeadShellIdentity::Revolt: return "REVOLT";
    default: return "";
  }
}

struct VoicePair
{
  const char* left = "";
  const char* right = "";
  const char* leftLabel = "";
  const char* rightLabel = "";
};

struct DualVoicePair
{
  VoicePair left;
  VoicePair right;
  const char* leftTitle = "";
  const char* rightTitle = "";
};

constexpr VoicePair FactoryVoices(std::string_view family) noexcept
{
  if (family == "redline") return {"us", "brit", "US", "BRIT"};
  if (family == "fifty") return {"green", "red", "GREEN", "RED"};
  if (family == "shade") return {"blue", "red", "BLUE", "RED"};
  return {};
}

constexpr DualVoicePair FactoryDualVoices(std::string_view family) noexcept
{
  if (family == "forge")
    return {{"green", "red", "GREEN", "RED"}, {"blue", "red", "BLUE", "RED"}, "FIFTY", "SHADE"};
  return {};
}

constexpr std::pair<std::string_view, std::string_view> SplitDualVariant(std::string_view variant) noexcept
{
  const auto dash = variant.find('-');
  if (dash == std::string_view::npos || dash == 0 || dash + 1 >= variant.size())
    return {};
  return {variant.substr(0, dash), variant.substr(dash + 1)};
}
} // namespace dessamp::player
