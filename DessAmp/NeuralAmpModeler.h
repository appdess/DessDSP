#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
#include "../AudioDSPTools/dsp/ImpulseResponse.h"
#include "../AudioDSPTools/dsp/NoiseGate.h"
#include "../AudioDSPTools/dsp/dsp.h"
#include "../AudioDSPTools/dsp/wav.h"
#include "../AudioDSPTools/dsp/ResamplingContainer/ResamplingContainer.h"
#include "../NeuralAmpModelerCore/NAM/dsp.h"
#include "../NeuralAmpModelerCore/NAM/player_manifest.h"
#include "../NeuralAmpModelerCore/NAM/vanta/HeadBank.h"
#include "../NeuralAmpModelerCore/NAM/vanta/desscab/Microphone.h"


#include "Colors.h"
#include "InterfaceInput.h"
#include "GuitarTuner.h"
#include "StereoDoubler.h"
#include "Pedalboard.h"
#include "FactorySounds.h"
#include "MidiMap.h"
#include "CabinetCuts.h"
#include "LivePedals.h"
#include "ToneStack.h"

#include "IPlug_include_in_plug_hdr.h"
#include "ISender.h"


const int kNumPresets = 1;
// The plugin is mono inside
constexpr size_t kNumChannelsInternal = 1;
constexpr int kVerdantDriveIndex = 2;
constexpr int kNumPlayerConditionParams = nam::player::kMaxDAWConditionControls;

class NAMSender : public iplug::IPeakAvgSender<>
{
public:
  NAMSender()
  : iplug::IPeakAvgSender<>(-90.0, true, 5.0f, 1.0f, 300.0f, 500.0f)
  {
  }
};

enum EParams
{
  kInputLevel = 0,
  kGain, // Gain knob (1-10) that loads different NAM models
  kNoiseGateThreshold,
  kToneBass,
  kToneMid,
  kToneTreble,
  kOutputLevel,
  kBoostLevel, // Output/Level knob for Boost
  kBoostTone, // Existing 0-10 host parameter for the conditioned Verdant pedal.
  kNoiseGateActive,
  kEQActive,
  kBoostActive, // Toggle for Boost
  kBoostOutput,
  kIRToggle,
  kBoostModel, // Boost Loader Enum
  kCalibrateInput,
  kInputCalibrationLevel,
  kOutputMode,
  // Keep the historical five host-visible states for project compatibility.
  // The unshipped DessBlock-red slot falls back to the red model, while index 4
  // restores the owner-authored SickDess capture.
  kAmpModel,
  kNAMActive, // Bypass NAM Processing
  // Append-only conditioned-player parameters. The first 20 identifiers above
  // are the released DessMetal 0.1 layout and must never be reordered.
  kPlayerMode,
  kPlayerCondition1,
  kPlayerCondition2,
  kPlayerCondition3,
  kPlayerCondition4,
  kPlayerCondition5,
  kPlayerCondition6,
  kPlayerCondition7,
  kPlayerCondition8,
  // Per-pedal trims are append-only. Historical Boost Level still applies
  // to the selected drive, preserving existing Logic and VST automation.
  kOxideLevel,
  kAmberLevel,
  kVerdantLevel,
  kNocturneLevel,
  // Append-only stereo stage. Side A is never delayed; Delay applies to the
  // Double copy or to Amp B only.
  kStereoMode,
  kStereoDelay,
  kStereoHumanize,
  kStereoWidth,
  kStereoMix,
  // Amp B's conditioned controls, in Amp B's manifest order.
  kAmpBCondition1,
  kAmpBCondition2,
  kAmpBCondition3,
  kAmpBCondition4,
  kAmpBCondition5,
  kAmpBCondition6,
  kAmpBCondition7,
  kAmpBCondition8,
  kFirstFXParam,
  kVantaChannel = kFirstFXParam + dessamp::fx::legacyCount,
  kFirstVantaKnob,
  kMicRadius = kFirstVantaKnob + 3 * nam::vanta::Count,
  kMicDistance,
  kFirstFireKnob,
  kFirstExtraFX = kFirstFireKnob + nam::vanta::Count,
  kCabLowOn = kFirstExtraFX + int(dessamp::fx::Count) - dessamp::fx::legacyCount,
  kCabLow, kCabHighOn, kCabHigh,
  // RC 2 compatibility slots. Kept in host order, never connected to DSP.
  kInterfaceGain, kFireInput, kSeparateFireInput,
  kInstrumentHeadroom, kNumParams
};

constexpr int kFirstPlayerConditionParam = kPlayerCondition1;
constexpr int kFirstAmpBConditionParam = kAmpBCondition1;
constexpr int kFirstStereoParam = kStereoMode;
// Changing the primary amp preserves stereo, Amp B and the entire pedalboard.
constexpr bool IsStereoOrFXParam(int param)
{
  return (param >= kFirstStereoParam && param < kVantaChannel) || (param >= kFirstExtraFX && param < kCabLowOn);
}
constexpr int FXParam(int id)
{
  return id < dessamp::fx::legacyCount ? kFirstFXParam + id : kFirstExtraFX + id - dessamp::fx::legacyCount;
}
constexpr int FXIndex(int param)
{
  return param < kFirstExtraFX ? param - kFirstFXParam : param - kFirstExtraFX + dessamp::fx::legacyCount;
}
static_assert(kVantaChannel==101 && kMicRadius==123 && kFirstFireKnob==125 && kFirstExtraFX==132);
static_assert(kCabLowOn==138 && kInterfaceGain==142 && kFireInput==143 && kSeparateFireInput==144
              && kInstrumentHeadroom==145 && kNumParams==146);
inline constexpr const char* kCabParamNames[] = {
  "Cab Low Cut Active", "Cab Low Cut", "Cab High Cut Active", "Cab High Cut"
};
static_assert(std::size(kCabParamNames) == kInterfaceGain-kCabLowOn);
inline constexpr const char* kInterfaceParamNames[] = {"Reserved 142", "Reserved 143", "Reserved 144"};
static_assert(std::size(kInterfaceParamNames) == kInstrumentHeadroom-kInterfaceGain);
inline constexpr char kHeadroomName[] = "Instrument Headroom";

inline constexpr char kVantaPath[] = "builtin:vanta-100";
inline constexpr const char* kVantaParamNames[] = {
  "Vanta Channel",
  "Green Gain", "Green Low", "Green Mid", "Green High", "Green Volume", "Green Presence", "Green Resonance",
  "Blue Gain", "Blue Low", "Blue Mid", "Blue High", "Blue Volume", "Blue Presence", "Blue Resonance",
  "Red Gain", "Red Low", "Red Mid", "Red High", "Red Volume", "Red Presence", "Red Resonance",
  "Mic Position", "Mic Distance",
  "Fire Gain", "Fire Bass", "Fire Mid", "Fire Treble", "Fire Presence", "Fire Tight", "Fire Focus"
};
static_assert(std::size(kVantaParamNames) == kFirstExtraFX - kVantaChannel);

enum DessAmpPage { kPrePage, kAmpPage, kCabPage, kRigPage };

enum ECtrlTags
{
  kCtrlTagModelFileBrowser = 0,
  kCtrlTagIRFileBrowser,
  kCtrlTagBoostModelFileBrowser, // Added for Boost NAM
  kCtrlTagInputMeter,
  kCtrlTagOutputMeter,
  kCtrlTagSettingsBox,
  kCtrlTagOutputMode,
  kCtrlTagCalibrateInput,
  kCtrlTagInputCalibrationLevel,
  kCtrlTagBackground,
  kCtrlTagAmpModel,
  kCtrlTagPlayerMode,
  kCtrlTagPlayerManifest,
  kCtrlTagPlayerCondition1,
  kCtrlTagPlayerCondition2,
  kCtrlTagPlayerCondition3,
  kCtrlTagPlayerCondition4,
  kCtrlTagPlayerCondition5,
  kCtrlTagPlayerCondition6,
  kCtrlTagPlayerCondition7,
  kCtrlTagPlayerCondition8,
  // Alternate editor widgets for the same append-only learned parameters.
  // These are UI-only tags and do not add or reorder host parameters.
  kCtrlTagPlayerConditionToggle1,
  kCtrlTagPlayerConditionToggle2,
  kCtrlTagPlayerConditionToggle3,
  kCtrlTagPlayerConditionToggle4,
  kCtrlTagPlayerConditionToggle5,
  kCtrlTagPlayerConditionToggle6,
  kCtrlTagPlayerConditionToggle7,
  kCtrlTagPlayerConditionToggle8,
  kCtrlTagPlayerBrightPlaceholder,
  kCtrlTagPlayerBottomPlaceholder,
  kCtrlTagPlayerMidBoostPlaceholder,
  kCtrlTagPlayerVariantSelector,
  kCtrlTagPlayerHead,
  kCtrlTagPlayerGlassChrome,
  kCtrlTagPlayerWordmark,
  kCtrlTagPlayerTabs,
  kCtrlTagPlayerSettingsButton,
  kCtrlTagPlayerPowerButton,
  kCtrlTagPlayerInputKnob,
  kCtrlTagPlayerGateKnob,
  kCtrlTagPlayerGateToggle,
  kCtrlTagPlayerOutputKnob,
  kCtrlTagPlayerPreStage,
  kCtrlTagPlayerDriveKnob,
  kCtrlTagPlayerDriveKnob2,
  kCtrlTagPlayerDriveKnob3,
  kCtrlTagPlayerDriveKnob4,
  kCtrlTagPlayerFooterStatus,
  kCtrlTagPlayerFactoryStrip,
  kCtrlTagVerdantTone,
  kCtrlTagTunerButton,
  kCtrlTagTunerPanel,
  kCtrlTagChoicePanel,
  kCtrlTagPlayerVariantSelector2,
  kCtrlTagStereoPanel,
  kCtrlTagAmpSideSwitch,
  kCtrlTagStereoButton,
  kCtrlTagStereoKnob,
  kCtrlTagStereoKnob2,
  kCtrlTagStereoKnob3,
  kCtrlTagStereoKnob4,
  kCtrlTagFXButton,
  kCtrlTagFXPanel,
  kNumCtrlTags
};

constexpr int kFirstPlayerConditionCtrlTag = kCtrlTagPlayerCondition1;
constexpr int kFirstPlayerConditionToggleCtrlTag = kCtrlTagPlayerConditionToggle1;
constexpr int kFirstPlayerSwitchPlaceholderCtrlTag = kCtrlTagPlayerBrightPlaceholder;

enum EMsgTags
{
  // These tags are used from UI -> DSP
  kMsgTagClearModel = 0,
  kMsgTagClearIR,
  kMsgTagClearBoostModel, // Added
  kMsgTagHighlightColor,
  // The following tags are from DSP -> UI
  kMsgTagLoadFailed,
  kMsgTagLoadedModel,
  kMsgTagLoadedIR,
  kMsgTagLoadedBoostModel, // Added
  kMsgTagClearPlayerManifest,
  kMsgTagLoadedPlayerManifest,
  kMsgTagOpenDocument = DESSAMP_MSG_TAG_OPEN_DOCUMENT,
  kNumMsgTags
};

// Get the sample rate of a NAM model.
// Sometimes, the model doesn't know its own sample rate; this wrapper guesses 48k based on the way that most
// people have used NAM in the past.
double GetNAMSampleRate(const std::unique_ptr<nam::DSP>& model)
{
  // Some models are from when we didn't have sample rate in the model.
  // For those, this wraps with the assumption that they're 48k models, which is probably true.
  const double assumedSampleRate = 48000.0;
  const double reportedEncapsulatedSampleRate = model->GetExpectedSampleRate();
  const double encapsulatedSampleRate =
    reportedEncapsulatedSampleRate <= 0.0 ? assumedSampleRate : reportedEncapsulatedSampleRate;
  return encapsulatedSampleRate;
};

class ResamplingNAM : public nam::DSP
{
public:
  // Resampling wrapper around the NAM models
  ResamplingNAM(std::unique_ptr<nam::DSP> encapsulated, const double expected_sample_rate)
  : nam::DSP(1, 1, expected_sample_rate)
  , mEncapsulated(std::move(encapsulated))
  , mResampler(GetNAMSampleRate(mEncapsulated))
  {
    nam::player::RequireMonoModel(*mEncapsulated);
    // Get the other information from the encapsulated NAM so that we can tell the outside world about what we're
    // holding.
    if (mEncapsulated->HasLoudness())
    {
      SetLoudness(mEncapsulated->GetLoudness());
    }
    if (mEncapsulated->HasInputLevel())
    {
      SetInputLevel(mEncapsulated->GetInputLevel());
    }
    if (mEncapsulated->HasOutputLevel())
    {
      SetOutputLevel(mEncapsulated->GetOutputLevel());
    }

    // NOTE: prewarm samples doesn't mean anything--we can prewarm the encapsulated model as it likes and be good to
    // go.
    // _prewarm_samples = 0;
  };

  ~ResamplingNAM() = default;

  void prewarm() override { mEncapsulated->prewarm(); };

  void process(NAM_SAMPLE** input, NAM_SAMPLE** output, const int num_frames) override
  {
    if (num_frames > mMaxExternalBlockSize)
    {
      std::fill(output[0], output[0] + std::max(num_frames, 0), 0.0);
      return;
    }

    if (!NeedToResample())
    {
      mEncapsulated->process(input, output, num_frames);
    }
    else
    {
      mResampler.ProcessBlock(
        input, output, num_frames, [&](NAM_SAMPLE** resampledInput, NAM_SAMPLE** resampledOutput, int resampledFrames) {
          mEncapsulated->process(resampledInput, resampledOutput, resampledFrames);
        });
    }
  };

  void process(NAM_SAMPLE** input, NAM_SAMPLE** output, const int num_frames, const double* params,
               const int num_params) override
  {
    if (num_frames > mMaxExternalBlockSize)
    {
      std::fill(output[0], output[0] + std::max(num_frames, 0), 0.0);
      return;
    }

    if (!NeedToResample())
    {
      mEncapsulated->process(input, output, num_frames, params, num_params);
    }
    else
    {
      // Resampling with parameters is tricky if params change per sample,
      // but here they are block-constant.
      // However, mResampler.ProcessBlock takes a lambda.
      // We need to capture params.
      auto ProcessBlockFunc = [&](NAM_SAMPLE** input, NAM_SAMPLE** output, int numFrames) {
        mEncapsulated->process(input, output, numFrames, params, num_params);
      };
      mResampler.ProcessBlock(input, output, num_frames, ProcessBlockFunc);
    }
  };

  // Keep the same resampling path and therefore the same reported latency when
  // the amp itself is bypassed. This avoids a host PDC transition in the middle
  // of render-thread automation while still bypassing the neural network.
  void processBypass(NAM_SAMPLE** input, NAM_SAMPLE** output, const int num_frames)
  {
    if (num_frames > mMaxExternalBlockSize)
    {
      std::fill(output[0], output[0] + std::max(num_frames, 0), 0.0);
      return;
    }

    if (!NeedToResample())
    {
      std::copy(input[0], input[0] + num_frames, output[0]);
      return;
    }

    mResampler.ProcessBlock(
      input, output, num_frames, [](NAM_SAMPLE** resampledInput, NAM_SAMPLE** resampledOutput, int resampledFrames) {
        std::copy(resampledInput[0], resampledInput[0] + resampledFrames, resampledOutput[0]);
      });
  }

  int GetLatency() const { return NeedToResample() ? mResampler.GetLatency() : 0; };

  void SetDefaultParams(const double* params, const int numParams) override
  {
    mEncapsulated->SetDefaultParams(params, numParams);
  }

  int NumGlobalParams() const override { return mEncapsulated->NumGlobalParams(); }

  void SetPlayerManifest(std::shared_ptr<const nam::player::Manifest> manifest)
  {
    mPlayerManifest = std::move(manifest);
  }
  const nam::player::Manifest* GetPlayerManifest() const { return mPlayerManifest.get(); }
  void SetPreparedPlayerMode(const bool playerMode) { mPreparedPlayerMode = playerMode; }
  bool IsPreparedPlayerMode() const { return mPreparedPlayerMode; }

  void SetPreparedEpoch(const std::uint64_t epoch) { mPreparedEpoch = epoch; }
  std::uint64_t GetPreparedEpoch() const { return mPreparedEpoch; }
  void SetPreparedRequest(const unsigned int token, const int selection)
  {
    mPreparedRequestToken = token;
    mPreparedSelection = selection;
  }
  unsigned int GetPreparedRequestToken() const { return mPreparedRequestToken; }
  int GetPreparedSelection() const { return mPreparedSelection; }
  void SetPreparedPath(const char* path) { mPreparedPath = path == nullptr ? "" : path; }
  const std::string& GetPreparedPath() const { return mPreparedPath; }
  std::uint64_t GetInstanceId() const { return mInstanceId; }

  void Reset(const double sampleRate, const int maxBlockSize) override
  {
    mExpectedSampleRate = sampleRate;
    mMaxExternalBlockSize = maxBlockSize;
    mResampler.Reset(sampleRate, maxBlockSize);

    // Allocations in the encapsulated model (HACK)
    // Stolen some code from the resampler; it'd be nice to have these exposed as methods? :)
    const double mUpRatio = sampleRate / GetEncapsulatedSampleRate();
    const auto maxEncapsulatedBlockSize = static_cast<int>(std::ceil(static_cast<double>(maxBlockSize) / mUpRatio));
    // nam::DSP::Reset() currently prewarms; do not invoke the wrapper that
    // would prewarm the same model a second time.
    mEncapsulated->Reset(GetEncapsulatedSampleRate(), maxEncapsulatedBlockSize);
  };

  // So that we can let the world know if we're resampling (useful for debugging)
  double GetEncapsulatedSampleRate() const { return GetNAMSampleRate(mEncapsulated); };

private:
  bool NeedToResample() const { return GetExpectedSampleRate() != GetEncapsulatedSampleRate(); };
  // The encapsulated NAM
  std::unique_ptr<nam::DSP> mEncapsulated;

  // The resampling wrapper
  dsp::ResamplingContainer<NAM_SAMPLE, 1, 12> mResampler;

  // Used to check that we don't get too large a block to process.
  int mMaxExternalBlockSize = 0;
  std::uint64_t mPreparedEpoch = 0;
  unsigned int mPreparedRequestToken = 0;
  int mPreparedSelection = -1;
  std::string mPreparedPath;
  std::shared_ptr<const nam::player::Manifest> mPlayerManifest;
  bool mPreparedPlayerMode = false;
  std::uint64_t mInstanceId = NextInstanceId();

  static std::uint64_t NextInstanceId()
  {
    static std::atomic<std::uint64_t> counter{1U};
    return counter.fetch_add(1U, std::memory_order_relaxed);
  }
};

class NeuralAmpModeler final : public iplug::Plugin
{
public:
  NeuralAmpModeler(const iplug::InstanceInfo& info);
  ~NeuralAmpModeler();

  void ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames) override;
  int GetTailSize() override;
  void ProcessMidiMsg(const iplug::IMidiMsg& msg) override;
  void OnReset() override;
#if defined(DESSAMP_VANTA) && (defined(VST3_API) || defined(AU_API))
  void OnActivate(bool active) override;
#endif
  void OnIdle() override;
  void OnRestoreState() override;

  bool SerializeState(iplug::IByteChunk& chunk) const override;
  int UnserializeState(const iplug::IByteChunk& chunk, int startPos) override;
  void OnUIOpen() override;
  void OnUIClose() override;
  bool OnHostRequestingSupportedViewConfiguration(int width, int height) override { return true; }
#ifdef OS_IOS
  void OnParentWindowResize(int width, int height) override;
  void OnHostSelectedViewConfiguration(int width, int height) override;
#endif

  void OnParamChange(int paramIdx) override;
  void OnParamChangeUI(int paramIdx, iplug::EParamSource source) override;
  bool OnMessage(int msgTag, int ctrlTag, int dataSize, const void* pData) override;

private:
#ifdef OS_IOS
  void _LayoutIOS(iplug::igraphics::IGraphics* graphics);
#endif
  // Atomically adopts fully constructed DSP modules on the render thread and
  // defers reclamation to the serialized non-realtime loader service.
  void _ApplyDSPStaging(bool ampActiveForBlock);
  // Copies immutable facts from an adopted model into a lock-free cache.
  // The request token is stored last as the release publication word.
  void _PublishModelMetadata(ResamplingNAM& model) noexcept;
  // Loads or removes the latest requested modules. Called by OnIdle for
  // realtime operation and synchronously by offline rendering, never by the
  // realtime render path.
  void _ServiceDSPRequests();
  // Fallback that just copies inputs to outputs if mDSP doesn't hold a model.
  void _FallbackDSP(iplug::sample** inputs, iplug::sample** outputs, const size_t numChannels, const size_t numFrames);
  void _InitToneStack();
  void _InitBoost();
  // Helper to get amp model name from parameter value
  std::string _GetAmpModelName(int ampModelValue);
  // Loads a NAM model from embedded resources based on amp model and gain value (1-10)
  // Returns an empty string on success, or an error message on failure.
  std::string _LoadModelForGain(const std::string& ampModel, int gainValue, unsigned int requestToken,
                                int requestedAmpIndex);
  // Loads a self-contained .dess amp or a legacy player-manifest.json and hash-bound NAM model.
  std::string _StagePlayerManifest(const WDL_String& manifestPath, unsigned int requestToken, int requestedAmpIndex);
  // Loads a NAM model and stores it to mStagedNAM
  // ampModel: "DessBlock" or "DessCut"
  // gainValue: 1-10
  // Returns an empty string on success, or an error message on failure.
  std::string _StageModel(const WDL_String& dspFile, unsigned int requestToken, int requestedAmpIndex);
  // Boost model helpers
  std::string _GetBoostModelName(int index);
  std::string _LoadBoostModel(const std::string& modelName, unsigned int requestToken, int requestedBoostIndex);
  std::string _StageBoostModel(const WDL_String& dspFile, unsigned int requestToken, int requestedBoostIndex);
  // Loads an IR completely, then publishes it to the atomic pending slot.
  // Return status code so that error messages can be relayed if
  // it wasn't successful.
  dsp::wav::LoadReturnCode _StageIR(const WDL_String& irPath, unsigned int requestToken, bool forAmpB = false,
                                    const dsp::ImpulseResponse::IRData* decoded = nullptr);

  // Copy the input buffer to the object, applying input level.
  // :param nChansIn: In from external
  // :param nChansOut: Out to the internal of the DSP routine
  void _ProcessInput(iplug::sample** inputs, const size_t nFrames, const size_t nChansIn, const size_t nChansOut);
  std::optional<double> _ModelInputReferenceDBU() const;
  bool _UsesCircuitReference() const
  {
    return mVantaSelected.load(std::memory_order_acquire);
  }
  double _SharedInputDB() const;
  void _SetInputGain();
  void _SetOutputGain();
  WDL_String _GetNAMPathSnapshot() const;
  WDL_String _GetPlayerManifestPathSnapshot(std::optional<double>* otherChannelGain = nullptr) const;
  WDL_String _GetIRPathSnapshot() const;
  WDL_String _GetBoostNAMPathSnapshot() const;
  void _SetNAMPath(const char* path);
  void _SetPlayerManifestPath(const char* path);
  // Returns the amp-load request token this selection created.
  unsigned int _SetPlayerManifestPathAndRequest(const char* path, bool applyManifestDefaults,
                                                std::optional<double> otherChannelGain = std::nullopt);
  void _SetIRPath(const char* path);
  void _SetIRPathAndRequest(const char* path, std::unique_ptr<dsp::ImpulseResponse::IRData> decoded = {});
  void _RequestIRReload();
  void _SetBoostNAMPath(const char* path);
  // Dual Amp side B.
  WDL_String _GetAmpBManifestPathSnapshot() const;
  void _SetAmpBManifestPathAndRequest(const char* path, bool applyManifestDefaults);
  std::string _StageAmpBManifest(const WDL_String& manifestPath, unsigned int requestToken);
  bool _DualAmpActive() const { return mStereoModeTarget.load(std::memory_order_acquire) == 2; }
  void _SetEditedAmpSide(int side);
  bool _EditingAmpB() const { return mEditedAmpSide == 1 && GetParam(kStereoMode)->Int() == 2; }
  void _UpdateStereoUI();
  void _ShowStereoPanel(bool open);
  void _EnsureAmpBSelection();
  std::string _AmpDisplayName(bool sideB);
  void _ProcessOutput(iplug::sample** sideA, iplug::sample** sideB, iplug::sample** onset,
                      iplug::sample** outputs, size_t nFrames, size_t nChansOut, int stereoMode);

  // See: Unserialization.cpp
  void _UnserializeApplyConfig(nlohmann::json& config, bool ampPreset);
  bool _SerializePlayerState(iplug::IByteChunk& chunk, bool ampPreset) const;
  int _ReadPlayerState(const iplug::IByteChunk& chunk, int startPos, bool ampPreset);
  // 0.7.9 and later
  int _UnserializeStateWithKnownVersion(const iplug::IByteChunk& chunk, int startPos, bool ampPreset);
  // Hopefully 0.7.3-0.7.8, but no gurantees
  int _UnserializeStateWithUnknownVersion(const iplug::IByteChunk& chunk, int startPos, bool ampPreset);

  // Validate model-dependent parameters from a non-render thread and keep the
  // host-visible value aligned with the effective DSP behavior.
  static constexpr std::array<int, 8> kRigParams{
    kInputLevel, kNoiseGateActive, kNoiseGateThreshold, kOutputLevel, kCalibrateInput, kInputCalibrationLevel, kOutputMode,
    kInstrumentHeadroom};
  static bool _IsRigParam(int param);
  std::array<double, kRigParams.size()> _RigValues() const;
  void _LoadStandaloneRig();
  void _SaveStandaloneRig(bool flush = false);
  std::filesystem::path mRigSettingsFile;
  std::string mLastRigAmpID;
  std::array<double, kRigParams.size()> mLastRigValues{};
  bool mLastSharedPedal = false;
  std::chrono::steady_clock::time_point mNextRigSave{};
  // Apply a normalized value from OnIdle as a complete host-visible gesture.
  void _SetParameterValueFromMainThread(int paramIdx, double normalizedValue);

  // Update all custom-UI controls that depend on a model.
  void _UpdatePlayerControls();
  void _SetPlayerPage(DessAmpPage page);
  void _UpdatePlayerModeUI();
  // UI-thread disk preset operations. They serialize the existing 29-parameter
  // state unchanged and never run from ProcessBlock.
  void _SaveDessPreset(const char* path, bool createNew);
  enum class RigChangeChoice { KeepEditing, Continue, Discard };
  void _ConfirmRigChange(std::function<void(RigChangeChoice)> change);
  void _FinishRigChange(RigChangeChoice choice);
  void _ShowFeedback();
  void _LoadDessPreset(const char* path);
  void _ApplyDessPreset(const std::string& path);
  bool _RecallModelDefault(const std::filesystem::path& manifest);
  void _NavigateDessPreset(int delta);
  void _RecallFactorySound(const dessamp::factory::Sound& sound);
  bool _FollowFactoryPedals(int newChannel);
  bool mFactoryBlueBoost = false;
  std::atomic<bool> mFactoryPedals{true};
  void _SelectBundledAmplifier(int index);
  void _ApplyBundledAmplifier(int index);
  int _AmplifierStripIndex() const;
  void _SelectCustomAmplifier();
  void _ChooseCustomFile(bool sideB);
  void _LoadCustomAmplifier(const std::filesystem::path& path, bool sideB);
#if defined(OS_MAC) || defined(OS_IOS)
  void _OpenTonePicker(bool sideB, const std::string& toneID = {});
  void _UseStoredTone(const std::filesystem::path& path, bool sideB);
  bool _ShowToneLibrary(bool sideB, bool fromBadge);
  std::filesystem::path mToneLabelPath;
  std::string mToneLabel, mToneCreator;
  std::function<void()> mCancelTonePicker;
#endif
  void _LoadCustomAmplifier(const std::filesystem::path& path);
  void _ApplyCustomAmplifier(const std::filesystem::path& path);
  void _LoadBundledFactoryDefaults();
  const std::array<double, kNumParams>* _BundledFactoryDefaults(const std::filesystem::path& path) const;
  std::string _DefaultCabinetForAmp(const std::filesystem::path& path) const;
  void _ApplyBundledFactoryDefaults(const std::filesystem::path& path, bool notifyHost);
  int _CurrentBundledAmplifierIndex() const;
  int _CurrentBundledAmplifierProductIndex() const;
  int _BundledAmplifierIndexForPath(const std::filesystem::path& path) const;
  int _BundledProductIndexForBundledIndex(int bundledIndex) const;
  std::string _BundledAmplifierVariantPath(const std::string& productFamily,
                                           const std::string& productVariant) const;
  void _SelectBundledAmplifierVariant(const std::string& productVariant, int side = 0);
  std::string _DessPresetAmplifierIDForManifestPath(const std::filesystem::path& path) const;
  std::string _RebaseBundledResourcePath(const std::string& savedPath, bool isIR) const;
  std::string _DessPresetAmplifierIDFromState(const std::vector<std::uint8_t>& state,
                                              std::string& error) const;
  void _SetDessPresetAmplifierScope(const std::string& amplifierId);
  void _SyncDessPresetScopeToCurrentAmplifier();
  void _UpdateDessPresetUI();
  bool _RestoreLastAmpPreset(const std::filesystem::path& amplifierPath);
  void _SelectNamedPreset(const std::filesystem::path& path);
  bool _RecallDessPreset(const std::filesystem::path& path, std::string& error, bool allowRelink = true);

  // Make sure that the latency is reported correctly.
  void _UpdateLatency();
  void _ApplyInterface(double rating);
  void _UndoInterface();
  void _ClearInterfaceUndo();
  void _UpdateInterfacePanel();
  struct InterfaceUndo
  {
    std::uint64_t epoch;
    double previous, applied;
  };
  std::optional<InterfaceUndo> mInterfaceUndo;
  dessamp::GuitarTuner mTuner;
  void _ShowTuner(bool open);

  // Member data

  // Input arrays to NAM
  std::array<std::vector<iplug::sample>, kNumChannelsInternal> mInputArray;
  // Output from NAM
  std::array<std::vector<iplug::sample>, kNumChannelsInternal> mOutputArray;
  // Boost Output
  std::array<std::vector<iplug::sample>, kNumChannelsInternal> mBoostOutputArray;
  // Pointer versions
  iplug::sample* mInputPointers[kNumChannelsInternal]{};
  iplug::sample* mOutputPointers[kNumChannelsInternal]{};
  iplug::sample* mBoostOutputPointers[kNumChannelsInternal]{};

  // Input and output gain
  std::atomic<double> mInputGain{1.0};
  double mRunningInputGain = -1., mTargetInputGain = -1.;
  std::vector<double> mDryScale;
  std::vector<iplug::sample> mMeterInput;
  bool mLimitDry = false;
  int mInputRamp = 0;
  std::atomic<double> mOutputGain{1.0};
  // Immutable model facts are copied by OnIdle while lifetime is protected,
  // then published for lock-free parameter callbacks. Request token is the
  // release/acquire publication word and invalidates the cache on every load.
  std::atomic<std::uint64_t> mModelMetadataEpoch{0};
  std::atomic<unsigned int> mModelMetadataRequest{0};
  std::atomic<int> mModelMetadataSelection{-1};
  std::atomic<int> mModelMetadataLatency{0};
  std::atomic<bool> mModelMetadataHasInputLevel{false};
  std::atomic<bool> mModelMetadataHasOutputLevel{false};
  std::atomic<bool> mModelMetadataHasLoudness{false};
  std::atomic<double> mModelMetadataInputLevel{0.0};
  std::atomic<double> mModelMetadataOutputLevel{0.0};
  std::atomic<double> mModelMetadataLoudness{0.0};
  // Host automation and generic editors can select a model-dependent output
  // mode while OnParamChange is running on the render thread. Defer capability
  // validation and any host notification to OnIdle().
  // State migration can canonicalize host-visible values while the host is
  // still inside its restore callback. Republish them from the next OnIdle.
  std::atomic<bool> mHostStateRepublishPending{false};

  // Noise gates
  dsp::noise_gate::Trigger mNoiseGateTrigger;
  dsp::noise_gate::Gain mNoiseGateGain;
  // Live DSP pointers are owned by the plug-in, but are intentionally raw:
  // ProcessBlock may swap them without running a destructor. Producers publish
  // complete objects through the atomic pending slots; the serialized loader
  // service reclaims objects returned through the retired slots.
  // The mic and its FIR move together through the staging slots. In particular
  // a pending file or a failed replacement cannot change the active mic path.
  struct CabinetResponse final : dsp::ImpulseResponse
  {
    using ImpulseResponse::ImpulseResponse;
    dc::Microphone mic;
    dessamp::cabinet::Cuts cuts;
    bool movable = false;
  };
  std::atomic<ResamplingNAM*> mModel{nullptr};
  std::atomic<CabinetResponse*> mIR{nullptr};
  std::atomic<ResamplingNAM*> mPendingModel{nullptr};
  std::atomic<ResamplingNAM*> mRetiredModel{nullptr};
  std::atomic<CabinetResponse*> mPendingIR{nullptr};
  std::atomic<CabinetResponse*> mRetiredIR{nullptr};
  // Flags to take away the modules at a safe time.
  std::atomic<bool> mShouldRemoveModel = false;
  std::atomic<bool> mShouldRemoveIR = false;
  std::atomic<bool> mShouldRemoveBoostModel = false;

  // The boost model uses the same publish/adopt/retire ownership protocol.
  std::atomic<ResamplingNAM*> mBoostModel{nullptr};
  std::atomic<ResamplingNAM*> mPendingBoostModel{nullptr};
  std::atomic<ResamplingNAM*> mRetiredBoostModel{nullptr};

  // Dual Amp: Amp B and its own cabinet instance (same cabinet file as A) use
  // the same publish/adopt/retire protocol. They exist only in Dual mode.
  std::atomic<ResamplingNAM*> mModelB{nullptr};
  std::atomic<ResamplingNAM*> mPendingModelB{nullptr};
  std::atomic<ResamplingNAM*> mRetiredModelB{nullptr};
  std::atomic<CabinetResponse*> mIRB{nullptr};
  std::atomic<CabinetResponse*> mPendingIRB{nullptr};
  std::atomic<CabinetResponse*> mRetiredIRB{nullptr};
  std::atomic<bool> mShouldRemoveModelB{false};
  std::atomic<bool> mShouldRemoveIRB{false};
  std::atomic<unsigned int> mAmpBLoadRequest{0};
  std::atomic<unsigned int> mHandledAmpBLoadRequest{0};
  std::atomic<unsigned int> mApplyAmpBDefaultsRequest{0};
  std::atomic<unsigned int> mPendingAmpBDefaultsRequest{0};
  std::array<std::atomic<double>, kNumPlayerConditionParams> mAmpBConditionTargets;
  std::array<std::atomic<double>, kNumPlayerConditionParams> mPendingAmpBDefaults;
  std::atomic<bool> mNewModelBLoadedInDSP{false};
  std::atomic<bool> mModelBCleared{false};
  std::string mDeferredAmpBLoadError; // Protected by mDSPLoadMutex.
  WDL_String mAmpBManifestPath; // Protected by mPathMutex.
  std::atomic<int> mStereoModeTarget{0};
  std::atomic<double> mStereoDelayTarget{12.0};
  std::atomic<double> mStereoHumanizeTarget{0.5};
  std::atomic<double> mStereoWidthTarget{1.0};
  std::atomic<double> mStereoMixTarget{0.5};
  struct LiveSound
  {
    std::array<double, kNumPlayerConditionParams + int(dessamp::fx::PitchCC)> values{};
    dessamp::fx::BendSettings bend = dessamp::fx::DefaultBend();
    dessamp::fx::BoardSettings board = dessamp::fx::DefaultBoard();
    std::optional<std::array<double, kMicRadius - kVantaChannel>> amp;
    std::optional<nam::vanta::Knobs> fire;
    std::optional<std::array<double, 2+kInterfaceGain-kCabLowOn>> cab;
  };
  LiveSound _CurrentSound() const;
  void _ResetScenes();
  void _RefreshScenes();
  bool _StoreLiveScene(int program);
  void _LiveAction(int action);
  void _PollFootswitch();
  dessamp::live::FootInput mFoot;
  dessamp::fx::BendSwitch mBend;
  dessamp::live::Display mLive;
  std::map<int, LiveSound> mLiveSounds;
  LiveSound mBeforeLive{};
  bool mBeforeLiveModified = false;
  bool mSceneReadFailed = false;
  std::filesystem::path mSceneFile;
  bool mApplyingScene = false;
  int mLiveGain = -1;
  double mLastProgramAt = -10;
  dessamp::fx::Board mFX;
  std::atomic<dessamp::fx::Changes> mFXMidiChanged{0};
  dessamp::midi::Map mMappings;
  dessamp::midi::Edges mMidiEdges;
  dessamp::midi::State mLastMappings = dessamp::midi::Factory();
  using Calibration = std::array<int, dessamp::fx::Invert-dessamp::fx::PitchCC+1>;
  Calibration _Calibration() const;
  Calibration mLastCalibration{};
  std::atomic<uint64_t> mMidiUpdates[3]{{0},{0},{0}};
  static_assert(kNumParams <= 192);
  void _ReleaseController();
  std::atomic<int> mLearningCC{-1}; // -1 idle, -2 waiting, otherwise captured
  std::atomic<int> mTrailSamples{0};
  std::atomic<double> mFXHostTempo{0};
  std::atomic<double> mLastTap{-10};
  std::atomic<bool> mTapPressed{false};
  dessamp::fx::Settings _FXSettings() const;
  dessamp::stereo::Doubler mDoubler; // Render thread after OnReset().
  std::array<std::vector<iplug::sample>, kNumChannelsInternal> mOutputBArray;
  iplug::sample* mOutputBPointers[kNumChannelsInternal]{};
  std::vector<iplug::sample> mStereoLeft;
  std::vector<iplug::sample> mStereoRight;
  std::vector<double> mCurrentParamsB;
  double mOutputTrimScaleB = 0.0;
  std::uint64_t mOutputTrimModelIdB = 0;
  dsp::noise_gate::Gain mNoiseGateGainB;
  std::unique_ptr<dsp::tone_stack::AbstractToneStack> mToneStackB;
  recursive_linear_filter::HighPass mHighPassB;
  // UI-only: which amp the AMP page edits while Dual is on (0 = A, 1 = B).
  std::atomic<int> mEditedAmpSide{0};
  int mMorphConditionBase = kFirstPlayerConditionParam; // UI thread.

  std::atomic<bool> mNewModelLoadedInDSP = false;
  std::atomic<bool> mNewIRLoadedInDSP = false;
  std::atomic<bool> mModelCleared = false;
  std::atomic<bool> mNewBoostModelLoadedInDSP = false;
  std::atomic<bool> mBoostModelCleared = false;
  std::atomic<unsigned int> mAmpLoadRequest{0};
  std::atomic<unsigned int> mBoostLoadRequest{0};
  std::atomic<unsigned int> mIRLoadRequest{0};
  std::atomic<unsigned int> mHandledAmpLoadRequest{0};
  // A channel switch writes the incoming channel's Gain before its model is
  // adopted. Until a model prepared for this request (or a newer one) is live,
  // the outgoing model keeps its last condition values. 0 means no hold.
  std::atomic<unsigned int> mConditionHoldRequest{0};
  std::atomic<unsigned int> mHandledBoostLoadRequest{0};
  std::atomic<unsigned int> mHandledIRLoadRequest{0};
  std::atomic<bool> mAmpDisableNotificationPending{false};
  std::atomic<bool> mBoostDisableNotificationPending{false};
  std::atomic<bool> mIRDisableNotificationPending{false};
  // A validated IR can update the editor before the first audio callback
  // adopts its pending DSP object (important for a standalone with no device).
  std::atomic<bool> mStagedIRUIChanged{false};
  // A load failure leaves the amp bypassed. The next explicit AMP ON request
  // consumes this flag and retries without turning ordinary bypass automation
  // into disk I/O.
  std::atomic<bool> mAmpRetryNeeded{false};
  // Accessed only while holding mDSPLoadMutex. Loader failures are presented
  // by OnIdle after releasing that mutex so modal UI cannot block loading.
  std::string mDeferredAmpLoadError;
  std::string mDeferredBoostLoadError;
  std::string mDeferredIRLoadError;
  WDL_String mBoostNAMPath;

  // Tone stack modules
  std::unique_ptr<dsp::tone_stack::AbstractToneStack> mToneStack;


  // Post-IR filters
  recursive_linear_filter::HighPass mHighPass;
  //  recursive_linear_filter::LowPass mLowPass;

  // Path to model's config.json or model.nam
  WDL_String mNAMPath;
  // Portable artifact path, serialized independently from the currently
  // adopted model path so switching back to a fixed amp does not forget it.
  WDL_String mPlayerManifestPath;
  nam::vanta::HeadBank mVanta;
  std::atomic<bool> mVantaSelected{false};
  std::array<double, kNumParams> mVantaDefaults{};
  nam::vanta::Settings _VantaSettings() const;
  nam::vanta::Knobs _FireSettings() const;
  void _AttachVantaEditor(iplug::igraphics::IGraphics* g);
  void _AttachVantaDoubleTake(iplug::igraphics::IGraphics* g);
  void _AttachVantaMic(iplug::igraphics::IGraphics* g);
  void _UpdateVantaUI();
  std::optional<double> mOtherChannelGain; // Normalized, paired with the selected path under mPathMutex.
  // Path to IR (.wav file)
  WDL_String mIRPath;
  // Protected by mPathMutex. Consumed on the loading side, never by ProcessBlock's realtime path.
  std::unique_ptr<dsp::ImpulseResponse::IRData> mPickedIR;

  WDL_String mHighLightColor{PluginColors::NAM_THEMECOLOR.ToColorCode()};

  std::atomic<int> mAmpModelIdx{0};
  std::atomic<bool> mPlayerModeTarget{false};
  std::atomic<bool> mAmpActiveTarget{true};
  std::optional<bool> mVerdantHasTone; // UI thread; fixed-setting captures have no Tone control.
  std::atomic<int> mBoostModelIdx{0};
  std::atomic<bool> mBoostActiveTarget{false};
  std::atomic<bool> mIRActiveTarget{true};
  std::atomic<double> mTargetGain{0.5};
  std::array<std::atomic<double>, kNumPlayerConditionParams> mPlayerConditionTargets;
  std::array<std::atomic<double>, kNumPlayerConditionParams> mPendingPlayerDefaults;
  std::atomic<int> mPlayerMorphConditionIndex{-1};
  std::atomic<unsigned int> mApplyPlayerDefaultsRequest{0};
  std::atomic<unsigned int> mPendingPlayerDefaultsRequest{0};
  // A successfully parsed package can drive the editor before the first audio
  // callback adopts its DSP object. These fields are protected by
  // mDSPLoadMutex; the atomic is only a main-thread refresh notification.
  std::shared_ptr<const nam::player::Manifest> mStagedPlayerManifestForUI;
  unsigned int mStagedPlayerManifestRequest = 0;
  int mStagedPlayerManifestSelection = -1;
  std::uint64_t mStagedPlayerManifestEpoch = 0;
  std::atomic<bool> mStagedPlayerManifestUIChanged{false};
  std::atomic<double> mAudioSampleRate{48000.0};
  std::atomic<int> mAudioMaxBlockSize{2048};
  std::atomic<std::uint64_t> mAudioConfigEpoch{0};
  std::atomic<bool> mAudioConfigInitialized{false};
  std::atomic<double> mToneBassTarget{5.0};
  std::atomic<double> mToneMidTarget{5.0};
  std::atomic<double> mToneTrebleTarget{5.0};
  double mAppliedToneBass = 5.0;
  double mAppliedToneMid = 5.0;
  double mAppliedToneTreble = 5.0;
  mutable std::mutex mPathMutex;
  std::mutex mDSPLoadMutex;
  std::vector<double> mCurrentParams;
  // Render-thread only: the previous block's output-trim scale and the monotonic model instance ID.
  double mOutputTrimScale = 0.0;
  std::uint64_t mOutputTrimModelId = 0;
  // UI-only page selection. The audio state remains entirely parameter-driven.
  DessAmpPage mPlayerPage = kAmpPage;
  bool mHasDriveBank = false;
  // Disk-preset selection is editor state, not another host parameter. Host
  // state compatibility therefore remains exactly the existing 29 values.
  std::map<std::string, std::filesystem::path> mLastPresetByAmp;
  std::filesystem::path mDessPresetPath;
  std::filesystem::path mDessPresetRootDirectory;
  std::filesystem::path mDessPresetDirectory;
  std::string mDessPresetAmplifierId;
  std::string mDessPresetLabel{"Model Default"};
  bool mDessPresetModified = false;
  std::function<void(RigChangeChoice)> mPendingRigChange;
  std::string mPendingRigPath;
  // Paths point into this exact app/plugin bundle. Model bytes remain external
  // to Git and are copied into a private or rights-cleared resource catalog at
  // build time.
  std::vector<std::string> mBundledAmplifierPaths;
  std::vector<std::array<double, kNumParams>> mBundledFactoryDefaults;
  std::vector<bool> mBundledFactoryDefaultsValid;
  std::map<std::filesystem::path, std::string> mFactoryCabinetByAmp;
  std::vector<std::string> mBundledAmplifierProductFamilies;
  std::vector<std::string> mBundledAmplifierProductVariants;
  std::vector<std::size_t> mBundledAmplifierProductRootIndices;
  std::vector<std::string> mAmplifierSlotNames;
  std::filesystem::path mLastCustomAmpPath; // Last successful UI selection in this instance.
  std::unique_ptr<nam::player::ImportedAmplifier> mImportedAmp; // Protected by mDSPLoadMutex.
  std::shared_ptr<bool> mLifetimeToken = std::make_shared<bool>(true);
  NAMSender mInputSender, mOutputSender;
};
