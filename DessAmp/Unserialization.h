#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace dessmetal::state
{
// Commit f55d0201 serialized these values positionally as DessMetal 0.1.0.
// The last destination name is the current name of the historical "Amp Switch"
// parameter; parameter names themselves are not present in an IByteChunk.
inline constexpr std::array<std::string_view, 14> kLegacy010ParameterNames{
  "Input",
  "Gain",
  "Threshold",
  "Bass",
  "Middle",
  "Treble",
  "Output",
  "NoiseGateActive",
  "ToneStack",
  "IRToggle",
  "CalibrateInput",
  "InputCalibrationLevel",
  "OutputMode",
  "Amp Model",
};

// The current order must stay identical to EParams/SerializeParams.
inline constexpr std::array<std::string_view, 20> kCurrent01ParameterNames{
  "Input",
  "Gain",
  "Threshold",
  "Bass",
  "Middle",
  "Treble",
  "Output",
  "Boost Level",
  "Boost Tone",
  "NoiseGateActive",
  "ToneStack",
  "Boost",
  "BoostOutput",
  "IRToggle",
  "Boost Model",
  "CalibrateInput",
  "InputCalibrationLevel",
  "OutputMode",
  "Amp Model",
  "Amp Enabled",
};

// DessMetal 0.2 appends a portable conditioned-player mode. The released
// 0.1 identifiers remain the first 20 values in exactly the same order.
inline constexpr std::array<std::string_view, 29> kCurrent02ParameterNames{
  "Input",
  "Gain",
  "Threshold",
  "Bass",
  "Middle",
  "Treble",
  "Output",
  "Boost Level",
  "Boost Tone",
  "NoiseGateActive",
  "ToneStack",
  "Boost",
  "BoostOutput",
  "IRToggle",
  "Boost Model",
  "CalibrateInput",
  "InputCalibrationLevel",
  "OutputMode",
  "Amp Model",
  "Amp Enabled",
  "Player Mode",
  "Player Condition 1",
  "Player Condition 2",
  "Player Condition 3",
  "Player Condition 4",
  "Player Condition 5",
  "Player Condition 6",
  "Player Condition 7",
  "Player Condition 8",
};

struct NamedDefault
{
  std::string_view name;
  double value;
};

inline constexpr std::array<std::string_view, 4> kPedalLevelNames{
  "Oxide Level", "Amber Level", "Verdant Level", "Nocturne Level",
};

// A legacy project had no drive stage or amp-bypass parameter. Keep the newly
// introduced drive out of its signal path, keep the amp active, and initialize
// the remaining host-visible compatibility parameters deterministically.
inline constexpr std::array<NamedDefault, 6> kLegacy010AddedParameterDefaults{
  NamedDefault{"Boost Level", 0.0},
  NamedDefault{"Boost Tone", 5.0},
  NamedDefault{"Boost", 0.0},
  NamedDefault{"BoostOutput", 5.0},
  NamedDefault{"Boost Model", 0.0},
  NamedDefault{"Amp Enabled", 1.0},
};

enum class ParameterLayout01
{
  Invalid,
  Legacy010_14,
  UnsupportedWip18,
  UnsupportedWip19,
  Current20,
};

inline constexpr std::size_t ParameterBytes(const std::size_t parameterCount)
{
  return parameterCount * sizeof(double);
}

// Stereo / Dual Amp extension (DessAmp 1.x). Written after the 33 values and
// the optional CHG1 trailer: tag, uint32 count, count doubles in this order,
// then Amp B's manifest path. Readers ignore values beyond the names they know.
inline constexpr std::uint32_t kStereoExtensionTag = 0x31525453; // "STR1"
inline constexpr std::array<std::string_view, 13> kStereoParameterNames{
  "Stereo",
  "Stereo Delay",
  "Stereo Humanize",
  "Stereo Width",
  "Stereo Mix",
  "Amp B Condition 1",
  "Amp B Condition 2",
  "Amp B Condition 3",
  "Amp B Condition 4",
  "Amp B Condition 5",
  "Amp B Condition 6",
  "Amp B Condition 7",
  "Amp B Condition 8",
};
inline constexpr std::array<double, 13> kStereoParameterDefaults{
  0.0, 12.0, 50.0, 100.0, 50.0, 50.0, 50.0, 50.0, 50.0, 50.0, 50.0, 50.0, 50.0};
// Keep both private, pre-release layouts distinct from the 109-value bank
// and RC 2’s 112-value extension. Only the new final value sets headroom.
inline constexpr std::uint32_t kCabinetValues = 68 + 22 + 2 + 7 + 6 + 4;
inline constexpr std::uint32_t kDraftVoicingValues = 110;
inline constexpr std::uint32_t kDraftInputValues = 111;
inline constexpr std::uint32_t kStereoValues = kCabinetValues + 4;

// iPlug2's VST3 wrapper appends its own int32 bypass value after the plug-in
// state and expects UnserializeState() to return the position just before it.
inline constexpr std::size_t kVST3BypassSuffixBytes = sizeof(std::int32_t);

// Optional trailer after the ordinary 33 parameters and before the host's bypass suffix.
inline constexpr std::uint32_t kOtherChannelGainTag = 0x31474843; // "CHG1"
inline constexpr std::size_t kOtherChannelGainBytes = sizeof(kOtherChannelGainTag) + sizeof(double);

inline constexpr bool MatchesParameterPayload(const std::size_t remainingBytes, const std::size_t parameterCount,
                                              const bool allowVST3BypassSuffix)
{
  const auto bytes = ParameterBytes(parameterCount);
  return remainingBytes == bytes
         || (allowVST3BypassSuffix && remainingBytes == bytes + kVST3BypassSuffixBytes);
}

enum class ParameterLayout02
{
  Invalid,
  Player29,               // 29 player parameters
  Player33,               // plus the four pedal levels
  Player33WithChannelGain // plus the CHG1 stored-channel Gain trailer
};

// Payload sizes (bytes after the paths, optional VST3 suffix included) are
// 232/236, 264/268 and 276/280; none overlap, so detection is unambiguous.
inline constexpr ParameterLayout02 DetectParameterLayout02(const std::size_t remainingBytes,
                                                            const bool allowVST3BypassSuffix)
{
  constexpr auto fullCount = kCurrent02ParameterNames.size() + kPedalLevelNames.size();
  if (remainingBytes >= kOtherChannelGainBytes
      && MatchesParameterPayload(remainingBytes - kOtherChannelGainBytes, fullCount, allowVST3BypassSuffix))
    return ParameterLayout02::Player33WithChannelGain;
  if (MatchesParameterPayload(remainingBytes, fullCount, allowVST3BypassSuffix))
    return ParameterLayout02::Player33;
  if (MatchesParameterPayload(remainingBytes, kCurrent02ParameterNames.size(), allowVST3BypassSuffix))
    return ParameterLayout02::Player29;
  return ParameterLayout02::Invalid;
}

inline constexpr bool IsValidStoredChannelGain(const std::uint32_t tag, const double normalizedGain)
{
  // NaN and +/-infinity fail the range test.
  return tag == kOtherChannelGainTag && normalizedGain >= 0.0 && normalizedGain <= 1.0;
}

inline constexpr ParameterLayout01 DetectParameterLayout01(const std::size_t remainingBytes,
                                                            const bool allowLegacy010,
                                                            const bool allowVST3BypassSuffix)
{
  if (MatchesParameterPayload(remainingBytes, kCurrent01ParameterNames.size(), allowVST3BypassSuffix))
    return ParameterLayout01::Current20;
  if (allowLegacy010
      && MatchesParameterPayload(remainingBytes, kLegacy010ParameterNames.size(), allowVST3BypassSuffix))
    return ParameterLayout01::Legacy010_14;
  if (allowLegacy010 && MatchesParameterPayload(remainingBytes, 18, allowVST3BypassSuffix))
    return ParameterLayout01::UnsupportedWip18;
  if (allowLegacy010 && MatchesParameterPayload(remainingBytes, 19, allowVST3BypassSuffix))
    return ParameterLayout01::UnsupportedWip19;
  return ParameterLayout01::Invalid;
}

// The original DessMetal enum was DessTortion=0, DessBlock=1. The current
// stable host enum keeps DessTortion-blue at 0 and DessBlock-green at 2.
inline constexpr bool IsSupportedLegacy010AmpModel(const double legacyValue)
{
  return legacyValue == 0.0 || legacyValue == 1.0;
}

inline constexpr double MigrateLegacy010AmpModel(const double legacyValue)
{
  return legacyValue == 1.0 ? 2.0 : legacyValue;
}

enum class StateVersionFormat
{
  Unsupported,
  DessAmp01,
  DessAmp02Plus,
  LegacyNAM_0_7_9,
  LegacyNAM_0_7_10,
  LegacyNAM_0_7_12,
};

// DessAmp 0.2+ (including 0.3.x and 1.0.0+) uses the 0.2+ append-only layout.
// Upstream NAM compatibility chunks are strictly bounded to 0.7.9+ (major == 0,
// minor >= 7) so bumping DessAmp to 1.0.0 never misparses as legacy NAM 0.7.12.
inline constexpr StateVersionFormat ClassifyStateVersion(const int major, const int minor, const int patch)
{
  if (major < 0 || minor < 0 || patch < 0)
    return StateVersionFormat::Unsupported;
  if (major >= 1 || (major == 0 && minor >= 2 && minor < 7))
    return StateVersionFormat::DessAmp02Plus;
  if (major == 0 && minor == 1)
    return StateVersionFormat::DessAmp01;
  if (major == 0 && minor >= 7)
  {
    if (minor > 7 || patch >= 12)
      return StateVersionFormat::LegacyNAM_0_7_12;
    if (patch >= 10)
      return StateVersionFormat::LegacyNAM_0_7_10;
    if (patch >= 9)
      return StateVersionFormat::LegacyNAM_0_7_9;
  }
  return StateVersionFormat::Unsupported;
}
} // namespace dessmetal::state
