#include <algorithm> // std::clamp, std::min
#include <cctype>
#include <cmath> // pow
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <sstream> // std::stringstream
#include <utility>
#include <vector>

#include "Colors.h"
#include "../NeuralAmpModelerCore/NAM/activations.h"
#include "../NeuralAmpModelerCore/NAM/get_dsp.h"
// clang-format off
// These includes need to happen in this order or else the latter won't know
// a bunch of stuff.
#include "NeuralAmpModeler.h"
#include "IPlug_include_in_plug_src.h"
// clang-format on
#include "architecture.hpp"
#include "../iPlug2/IPlug/IPlugPaths.h"

#if defined(OS_MAC) || defined(OS_IOS)
#include "Tone3000Picker.h"
#include "Tone3000Library.h"
#endif
#include "DessPresetFile.h"
#include "FireDial.h"
#include "NeuralAmpModelerControls.h"
#include <pthread.h>
#include "controls/VantaControls.h"
#include "controls/VantaCabinet.h"
#include "controls/VantaPedals.h"
#include "PlayerMorphPresentation.h"
#include "PlayerShellIdentity.h"
#include "Unserialization.h"
#ifdef OS_IOS
#include <CoreFoundation/CoreFoundation.h>
#include "ImportedCabinet.h"
#endif

namespace
{
int GetBoundedChunkString(const IByteChunk& chunk, WDL_String& output, const int startPos, const int maxLength)
{
  if (startPos < 0 || maxLength < 0 || startPos > chunk.Size() - static_cast<int>(sizeof(int)))
    return -1;

  int length = 0;
  const int stringStart = chunk.Get(&length, startPos);
  if (stringStart < 0 || length < 0 || length > maxLength || length > chunk.Size() - stringStart)
    return -1;

  if (length == 0)
    output.Set("");
  else
    output.Set(reinterpret_cast<const char*>(chunk.GetData() + stringStart), length);
  return stringStart + length;
}

// iPlug locates a Windows bundle by module handle and an Apple bundle by ID.
void PlayerResourcePath(WDL_String& path, const char* bundleId)
{
#if defined(OS_WIN) && defined(APP_API)
  PluginPath(path, gHINSTANCE);
  if (path.GetLength() > 0)
    path.Append("Resources");
#elif defined(OS_WIN)
  BundleResourcePath(path, gHINSTANCE);
#else
  BundleResourcePath(path, bundleId);
#endif
}

using BundledIRChoice = std::pair<std::string, std::string>;

std::vector<BundledIRChoice> GetBundledIRChoices(const char* bundleId)
{
  WDL_String resourcePath;
  PlayerResourcePath(resourcePath, bundleId);
  if (!resourcePath.GetLength()) return {};

  // Persist by resource path. Sheffield is the owner recording. The other three are synthesized.
  const auto directory = std::filesystem::path(resourcePath.Get()) / "IRs";
  const std::pair<const char*, const char*> cabinets[] = {
    {"Sheffield Mix", "SHFLD-Mix.wav"},
    {"Three 412", "Three 412.wav"}, {"BASALT", "BASALT.wav"},
    {"Grove 412", "Grove 412.wav"},
  };
  std::vector<BundledIRChoice> choices;
  for (const auto& cabinet : cabinets)
  {
    const auto path = directory / cabinet.second;
    std::error_code error;
    if (std::filesystem::is_regular_file(path, error))
      choices.emplace_back(cabinet.first, path.string());
  }
  return choices;
}

std::string GetBundledDefaultIRPath(const char* bundleId)
{
  const auto choices = GetBundledIRChoices(bundleId);
  return choices.empty() ? "" : choices.front().second;
}

void AppendBundledAmplifierPaths(const std::filesystem::path& directory, std::vector<std::string>& paths)
{
  std::error_code error;
  if (!std::filesystem::is_directory(directory, error) || error)
    return;

  std::vector<std::filesystem::path> packages;
  for (std::filesystem::directory_iterator iterator(directory, error), end; !error && iterator != end;
       iterator.increment(error))
  {
    const auto& entry = *iterator;
    if (!entry.is_regular_file())
      continue;
    std::string extension = entry.path().extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](const unsigned char character) { return static_cast<char>(std::tolower(character)); });
    if (extension == ".dess")
      packages.push_back(entry.path());
  }
  std::sort(packages.begin(), packages.end());
  for (const auto& package : packages)
    paths.push_back(package.string());
}

std::vector<std::string> GetBundledAmplifierPaths(const char* bundleId)
{
  WDL_String resourcePath;
  PlayerResourcePath(resourcePath, bundleId);
  if (!resourcePath.GetLength())
    return {};
  const std::filesystem::path resources(resourcePath.Get());

  std::vector<std::string> paths;
  AppendBundledAmplifierPaths(resources / "Amplifiers", paths);
  const std::size_t beforePrivate = paths.size();
  AppendBundledAmplifierPaths(resources / "PrivateValidation" / "Amplifiers", paths);

  // Read old one-off private validation bundles without requiring them to be
  // rebuilt. New builds use the catalog directory above.
  if (paths.size() == beforePrivate)
  {
    const auto legacy = resources / "PrivateValidation" / "amp.dess";
    std::error_code error;
    if (std::filesystem::is_regular_file(legacy, error) && !error)
      paths.push_back(legacy.string());
  }
  return paths;
}

double GetVisibleAmpModelValue(const int modelIndex)
{
  switch (modelIndex)
  {
    case 1:
    case 3: return 1.0 / 3.0;
    case 2: return 2.0 / 3.0;
    case 4: return 1.0;
    default: return 0.0;
  }
}

int GetHostAmpModelIndex(const int visibleIndex)
{
  constexpr int hostIndices[] = {0, 1, 2, 4};
  return hostIndices[std::clamp(visibleIndex, 0, 3)];
}
} // namespace

using namespace iplug;
using namespace igraphics;

const double kDCBlockerFrequency = 5.0;

// Styles
const IVColorSpec colorSpec{
  DEFAULT_BGCOLOR, // Background
  PluginColors::NAM_THEMECOLOR, // Foreground
  PluginColors::NAM_THEMECOLOR.WithOpacity(0.3f), // Pressed
  PluginColors::NAM_THEMECOLOR.WithOpacity(0.4f), // Frame
  PluginColors::MOUSEOVER, // Highlight
  DEFAULT_SHCOLOR, // Shadow
  PluginColors::NAM_THEMECOLOR, // Extra 1
  COLOR_RED, // Extra 2 --> color for clipping in meters
  PluginColors::NAM_THEMECOLOR.WithContrast(0.1f), // Extra 3
};

const IVStyle style =
  IVStyle{true, // Show label
          true, // Show value
          colorSpec,
          {DEFAULT_TEXT_SIZE + 10.f, EVAlign::Middle, PluginColors::NAM_THEMEFONTCOLOR}, // Knob label text
          {DEFAULT_TEXT_SIZE + 10.f, EVAlign::Bottom, PluginColors::NAM_THEMEFONTCOLOR}, // Knob value text
          DEFAULT_HIDE_CURSOR,
          DEFAULT_DRAW_FRAME,
          false,
          DEFAULT_EMBOSS,
          0.2f,
          2.f,
          DEFAULT_SHADOW_OFFSET,
          DEFAULT_WIDGET_FRAC,
          DEFAULT_WIDGET_ANGLE};
const IVStyle radioButtonStyle =
  style
    .WithColor(EVColor::kON, PluginColors::NAM_THEMECOLOR) // Pressed buttons and their labels
    .WithColor(EVColor::kOFF, PluginColors::NAM_THEMECOLOR.WithOpacity(0.1f)) // Unpressed buttons
    .WithColor(EVColor::kX1, PluginColors::NAM_THEMECOLOR.WithOpacity(0.6f)); // Unpressed buttons' labels

EMsgBoxResult _ShowMessageBox(iplug::igraphics::IGraphics* pGraphics, const char* str, const char* caption,
                              EMsgBoxType type)
{
#ifdef OS_MAC
  // macOS is backwards?
  return pGraphics->ShowMessageBox(caption, str, type);
#else
  return pGraphics->ShowMessageBox(str, caption, type);
#endif
}

const std::string kCalibrateInputParamName = "CalibrateInput";
const bool kDefaultCalibrateInput = false;
const std::string kInputCalibrationLevelParamName = "InputCalibrationLevel";
const double kDefaultInputCalibrationLevel = dessamp::InterfaceInput::ReferenceDBU;

nam::vanta::Settings NeuralAmpModeler::_VantaSettings() const
{
  nam::vanta::Settings controls;
  int param = kFirstVantaKnob;
  for (auto& channel : controls)
    for (double& value : channel) value = GetParam(param++)->Value();
  return controls;
}

nam::vanta::Knobs NeuralAmpModeler::_FireSettings() const
{
  nam::vanta::Knobs controls;
  for (int j = 0; j < nam::vanta::Count; ++j) controls[j] = GetParam(kFirstFireKnob+j)->Value();
  return controls;
}

NeuralAmpModeler::NeuralAmpModeler(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, kNumPresets))
{
  _InitToneStack();
  _InitBoost();
  nam::activations::Activation::enable_fast_tanh();
  GetParam(kInputLevel)->InitGain("Input", 0.0, -20.0, 20.0, 0.1);
  GetParam(kGain)->InitDouble("Gain", 5.0, 2.0, 8.0, 0.1, ""); // Restricted to trained range (2-8)
  GetParam(kAmpModel)->InitEnum(
    "Amp Model", 0, {"DessTortion-blue", "DessTortion-red", "DessBlock-green", "DessBlock-red", "SickDess"});
  GetParam(kToneBass)->InitDouble("Bass", 5.0, 0.0, 10.0, 0.1);
  GetParam(kToneMid)->InitDouble("Middle", 5.0, 0.0, 10.0, 0.1);
  GetParam(kToneTreble)->InitDouble("Treble", 5.0, 0.0, 10.0, 0.1);
  GetParam(kOutputLevel)->InitGain("Output", 0.0, -40.0, 40.0, 0.1);
  GetParam(kBoostLevel)->InitGain("Boost Level", 0.0, -20.0, 20.0, 0.1);
  GetParam(kOxideLevel)->InitGain("Oxide Level", 0.0, -20.0, 20.0, 0.1);
  GetParam(kAmberLevel)->InitGain("Amber Level", 0.0, -20.0, 20.0, 0.1);
  GetParam(kVerdantLevel)->InitGain("Verdant Level", 0.0, -20.0, 20.0, 0.1);
  GetParam(kNocturneLevel)->InitGain("Nocturne Level", 0.0, -20.0, 20.0, 0.1);
  GetParam(kBoostTone)->InitDouble("Boost Tone", 5.0, 0.0, 10.0, 0.1);
  GetParam(kNoiseGateThreshold)->InitGain("Threshold", -68.0, -100.0, 0.0, 0.1);
  GetParam(kNoiseGateActive)->InitBool("NoiseGateActive", true);
  GetParam(kEQActive)->InitBool("ToneStack", false);
  // Raw is the universally safe default. Model-aware options are enabled only
  // when the selected capture publishes the required metadata.
  GetParam(kOutputMode)->InitEnum("OutputMode", 0, {"Raw", "Normalized", "Calibrated"}); // TODO DRY w/ control
  GetParam(kIRToggle)->InitBool("IRToggle", true);
  GetParam(kCalibrateInput)->InitBool(kCalibrateInputParamName.c_str(), kDefaultCalibrateInput);
  GetParam(kInputCalibrationLevel)
    ->InitDouble(kInputCalibrationLevelParamName.c_str(), kDefaultInputCalibrationLevel, -60.0, 60.0, 0.1, "dBu");

  // Drive Params. The restored fixed captures use Boost Level for their actual
  // post-model trim. Boost Tone and BoostOutput remain host-visible only for
  // compatibility with older projects; neither is exposed as a working knob.
  // A portable conditioned amp starts with no separately licensed drive model.
  // Existing sessions can still restore or enable the append-only boost slot.
  // Old sessions and AU automation still own these slots. The built-in rig
  // has no external DessDrive or sampled-head bank. Keep the saved values
  // independent of effective DSP targets so initialization never clears them.
  GetParam(kBoostActive)->InitBool("Boost", false);
  GetParam(kBoostOutput)->InitDouble("BoostOutput", 5.0, 0.0, 10.0, 0.1);
  // Host-visible labels match the pedal faces. States store only the index, so
  // these labels can change; _GetBoostModelName() keeps the bundled file stems.
  GetParam(kBoostModel)->InitEnum("Boost Model", 0, {"Oxide 08", "Amber 01", "Verdant 09", "Nocturne"});

  GetParam(kNAMActive)->InitBool("Amp Enabled", true); // Default Amp On
  // DESS AMP is a conditioned-model player. Keep this append-only compatibility
  // parameter for old state chunks, but make the player path the fresh-instance
  // default and do not expose a mode switch in the product UI.
  GetParam(kPlayerMode)->InitBool("Player Mode", true);
  for (int index = 0; index < kNumPlayerConditionParams; ++index)
  {
    const std::string name = "Player Condition " + std::to_string(index + 1);
    // Preserve the append-only 0..100 host contract, but do not quantize a
    // live Morph sweep to whole percentage points.
    GetParam(kFirstPlayerConditionParam + index)->InitDouble(name.c_str(), 50.0, 0.0, 100.0, 0.01, "%");
    mPlayerConditionTargets[static_cast<std::size_t>(index)].store(0.5, std::memory_order_relaxed);
    mPendingPlayerDefaults[static_cast<std::size_t>(index)].store(0.5, std::memory_order_relaxed);
  }
  static_assert(kFirstFXParam == kFirstStereoParam + dessmetal::state::kStereoParameterNames.size());
  static_assert(kNumParams - kFirstStereoParam == dessmetal::state::kStereoValues);
  for (int i = 0; i < dessamp::fx::Count; ++i)
  {
    const auto& spec = dessamp::fx::controls[i];
    auto* param = GetParam(FXParam(i));
    if (spec.high == 1)
      param->InitBool(spec.name, spec.initial != 0);
    else if (spec.step == 1)
      param->InitInt(spec.name, int(spec.initial), int(spec.low), int(spec.high), spec.unit);
    else
      param->InitDouble(spec.name, spec.initial, spec.low, spec.high, spec.step, spec.unit);
  }
  GetParam(kStereoMode)->InitEnum("Stereo", 0, {"Off", "Double Take", "Dual Amp"});
  GetParam(kStereoDelay)->InitDouble("Stereo Delay", 12.0, 0.0, dessamp::stereo::kMaxDelayMs, 0.1, "ms");
  GetParam(kStereoHumanize)->InitDouble("Stereo Humanize", 50.0, 0.0, 100.0, 0.1, "%");
  GetParam(kStereoWidth)->InitDouble("Stereo Width", 100.0, 0.0, 100.0, 0.1, "%");
  GetParam(kStereoMix)->InitDouble("Stereo Mix", 50.0, 0.0, 100.0, 0.1, "%");
  for (int index = 0; index < kNumPlayerConditionParams; ++index)
  {
    const std::string name = "Amp B Condition " + std::to_string(index + 1);
    GetParam(kFirstAmpBConditionParam + index)->InitDouble(name.c_str(), 50.0, 0.0, 100.0, 0.01, "%");
    mAmpBConditionTargets[static_cast<std::size_t>(index)].store(0.5, std::memory_order_relaxed);
    mPendingAmpBDefaults[static_cast<std::size_t>(index)].store(0.5, std::memory_order_relaxed);
  }

  GetParam(kVantaChannel)->InitEnum(kVantaParamNames[0], nam::vanta::Red, {"Clean", "Crunch", "Lead", "Fire"});
  for (int i = kFirstVantaKnob; i < kMicRadius; ++i)
  {
    const int index = i - kFirstVantaKnob;
    const double value = nam::vanta::kDefault[index / nam::vanta::Count][index % nam::vanta::Count];
    GetParam(i)->InitDouble(kVantaParamNames[i - kVantaChannel], value, 0., 10., .01);
  }
  for (int i = kMicRadius; i <= kMicDistance; ++i)
  {
    const auto& spec = dc::params[i == kMicRadius ? dc::Radius : dc::Distance];
    GetParam(i)->InitDouble(kVantaParamNames[i - kVantaChannel], i == kMicRadius ? 23. : 1., spec.min, spec.max,
                            i == kMicRadius ? .1 : .01, spec.unit);
  }
  for (int i = kFirstFireKnob; i < kFirstExtraFX; ++i)
  {
    auto* param = GetParam(i);
    const int dial = i - kFirstFireKnob;
    param->InitDouble(kVantaParamNames[i - kVantaChannel], nam::vanta::kFireDefault[dial], 0., 10., .00000001);
    if (dial >= int(nam::vanta::kFireRanges.size())) continue;
    const auto range = nam::vanta::kFireRanges[dial];
    param->SetDisplayFunc([range](double v, WDL_String& text) {
      char label[24]{};
      dessamp::fire_dial::format(range, v, label, sizeof(label));
      text.Set(label);
    });
    param->SetParseFunc([range](const char* text, double& v) {
      return dessamp::fire_dial::parse(range, text, v);
    });
  }
  // Keep the numeric slot reserved. Close mic compensation is now intrinsic.
  GetParam(kCabLowOn)->InitBool(kCabParamNames[0], false);
  GetParam(kCabLow)->InitDouble(kCabParamNames[1], 80., 20., 500., 1., "Hz", 0, "", IParam::ShapePowCurve(2.));
  GetParam(kCabHighOn)->InitBool(kCabParamNames[2], false);
  GetParam(kCabHigh)->InitDouble(kCabParamNames[3], 9000., 2000., 20000., 50., "Hz", 0, "", IParam::ShapePowCurve(1.7));
  // Reserve the three draft IDs so an older DAW session cannot shift
  // automation. The only active trim for the built-in amps is Input.
  GetParam(kInterfaceGain)->InitDouble(kInterfaceParamNames[0], 0., 0., 60., .1, "dB", IParam::kFlagCannotAutomate);
  GetParam(kFireInput)->InitGain(kInterfaceParamNames[1], 0., -20., 20., .1, IParam::kFlagCannotAutomate);
  GetParam(kSeparateFireInput)->InitBool(kInterfaceParamNames[2], false, "", IParam::kFlagCannotAutomate);
  GetParam(kInstrumentHeadroom)->InitDouble(kHeadroomName, dessamp::InterfaceInput::ReferenceDBU,
    dessamp::InterfaceInput::MinimumDBU, dessamp::InterfaceInput::MaximumDBU, .1, "dBu");
  for (const int index : {kInputLevel, kInputCalibrationLevel, kInstrumentHeadroom})
  {
    auto* param = GetParam(index);
    param->SetParseFunc([lo=param->GetMin(), hi=param->GetMax()](const char* text, double& v) {
      return dessamp::InterfaceInput::ParseDB(text, lo, hi, v);
    });
  }
  for (int i = 0; i < kNumParams; ++i) mVantaDefaults[i] = GetParam(i)->GetDefault();
  WDL_String assets;
  PlayerResourcePath(assets, GetBundleID());
  try
  {
    if (assets.GetLength()) mVanta.load(std::filesystem::u8path(assets.Get()) / "Fire");
  }
  catch (const std::exception& e)
  {
    DBGMSG("DessFire could not be opened: %s\n", e.what());
  }
  mAmpModelIdx.store(GetParam(kAmpModel)->Int(), std::memory_order_relaxed);
  mPlayerModeTarget.store(GetParam(kPlayerMode)->Bool(), std::memory_order_relaxed);
  mAmpActiveTarget.store(GetParam(kNAMActive)->Bool(), std::memory_order_relaxed);
  mBoostModelIdx.store(GetParam(kBoostModel)->Int(), std::memory_order_relaxed);
  mBoostActiveTarget.store(!_UsesCircuitReference() && GetParam(kBoostActive)->Bool(), std::memory_order_relaxed);
  mIRActiveTarget.store(GetParam(kIRToggle)->Bool(), std::memory_order_relaxed);

  // Ordinary builds with no rights-cleared catalog still start empty. A build
  // may carry multiple verified .dess packages and load the first one without
  // a picker; later selection only changes this path and uses the normal
  // off-audio-thread package loader.
  WDL_String appSupportPath;
  AppSupportPath(appSupportPath, false);
  mDessPresetRootDirectory =
    std::filesystem::u8path(appSupportPath.Get()) / BUNDLE_NAME / "Presets";
  if (appSupportPath.GetLength()) _LoadStandaloneRig();
  for (const auto& ir : GetBundledIRChoices(GetBundleID()))
    if (ir.first == "Sheffield Mix") mFactoryCabinetByAmp[kVantaPath] = ir.second;
  _ApplyBundledFactoryDefaults(kVantaPath, false);
  _SetPlayerManifestPathAndRequest(kVantaPath, false);
  _SetInputGain();
  _SetDessPresetAmplifierScope(kVantaPath);
  mNoiseGateTrigger.AddListener(&mNoiseGateGain);
  mNoiseGateTrigger.AddListener(&mNoiseGateGainB);
  mCurrentParams.resize(kNumPlayerConditionParams, 0.5); // No render-thread growth for conditioned models.
  mCurrentParamsB.resize(kNumPlayerConditionParams, 0.5);
  // AUv2 prunes declared-but-uninitialized factory presets during component
  // construction. Initialize the one advertised preset so ClassInfo rollback
  // and readback always have a valid current preset index.
  MakeDefaultPreset("DessAmp", kNumPresets);

  mMakeGraphicsFunc = [&]() {

#ifdef OS_IOS
    int width = PLUG_WIDTH;
    int height = PLUG_HEIGHT;
    GetScreenDimensions(width, height);
    return MakeGraphics(*this, width, height, PLUG_FPS, 1.f);
#else
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, 1.f);
#endif
  };

  mLayoutFunc = [&](IGraphics* pGraphics) {
#ifdef OS_IOS
    if (pGraphics->NControls())
    {
      _LayoutIOS(pGraphics);
      return;
    }
    pGraphics->SetLayoutOnResize(true);
#else
    pGraphics->AttachCornerResizer(EUIResizerMode::Scale, false);
#endif
#ifndef OS_IOS
    pGraphics->AttachTextEntryControl();
#endif
    pGraphics->EnableMouseOver(true);
    pGraphics->EnableTooltips(true);
    pGraphics->EnableMultiTouch(true);

    pGraphics->LoadFont("Roboto-Regular", ROBOTO_FN);
    pGraphics->LoadFont("Roboto-Semibold", ROBOTO_SEMIBOLD_FN);
    pGraphics->LoadFont("Michroma-Regular", MICHROMA_FN);

    {
      using namespace DessAmpUI;
      const auto bounds = pGraphics->GetBounds();
      const ResponsiveLayout layout(bounds);
      _AttachVantaEditor(pGraphics);

      auto loadPreset = [this](const char* path) { _LoadDessPreset(path); };
      auto savePreset = [this](const char* path, bool createNew) { _SaveDessPreset(path, createNew); };
      auto navigatePreset = [this](const int delta) { _NavigateDessPreset(delta); };
      auto saveScene = [this](int program) {
        _SyncDessPresetScopeToCurrentAmplifier();
        if (mSceneFile.empty() || program != mLive.selected) return;
        if (!_StoreLiveScene(program))
        {
          if (auto* ui = GetUI())
            _ShowMessageBox(ui, "Could not write the selected live slot.", "Live slot was not saved", kMB_OK);
          return;
        }
        if (mPendingRigChange) _FinishRigChange(RigChangeChoice::Continue);
      };
      const auto bundledIRs = GetBundledIRChoices(GetBundleID());
      if (GetParam(kIRToggle)->Bool() && _GetIRPathSnapshot().GetLength() == 0 && !bundledIRs.empty())
      {
        const std::string defaultIRPath = _DefaultCabinetForAmp(std::filesystem::u8path(_GetPlayerManifestPathSnapshot().Get()));
        if (!defaultIRPath.empty())
          _SetIRPathAndRequest(defaultIRPath.c_str());
      }
      auto* modelSelector =
        pGraphics
          ->AttachControl(new DessAmpModelSelectorControl(layout.model, loadPreset, savePreset, navigatePreset, saveScene),
                          kCtrlTagPlayerManifest)
          ->As<DessAmpModelSelectorControl>();
      modelSelector->SetTooltip("Active factory amplifier and presets");
      auto loadIR = [this](const char* path, DessAmpCabSelectorControl::Source source) {
        if (path == nullptr || path[0] == '\0')
          return false;
        std::unique_ptr<dsp::ImpulseResponse::IRData> decoded;
#ifdef OS_IOS
        std::string imported;
        if (source == DessAmpCabSelectorControl::Source::FilePicker)
        {
          try
          {
            imported = dessamp::cabinet::Import(std::filesystem::u8path(path),
                                                mDessPresetRootDirectory.parent_path() / "Cabinets");
            path = imported.c_str();
          }
          catch (const std::exception& error)
          {
            if (auto* ui = GetUI()) _ShowMessageBox(ui, error.what(), "Could not import cabinet", kMB_OK);
            return false;
          }
        }
#else
        // Audition only valid mono WAVs. A rejected file must not change the
        // preset, turn the cabinet off or send an unfiltered amp to the output.
        if (source != DessAmpCabSelectorControl::Source::BuiltIn)
        {
          decoded = std::make_unique<dsp::ImpulseResponse::IRData>();
          auto result = dsp::wav::LoadReturnCode::ERROR_OPENING;
          try
          {
            const auto file = std::filesystem::u8path(path);
            result = dsp::wav::Load(file.string().c_str(), decoded->mRawAudio, decoded->mRawAudioSampleRate);
          }
          catch (const std::filesystem::filesystem_error&)
          {
            // A native path may not be representable by the WAV reader.
          }
          if (result != dsp::wav::LoadReturnCode::SUCCESS)
          {
            if (source == DessAmpCabSelectorControl::Source::FilePicker && GetUI())
              _ShowMessageBox(GetUI(), dsp::wav::GetMsgForLoadReturnCode(result).c_str(), "Could not load cabinet", kMB_OK);
            return false;
          }
        }
#endif
        if (GetParam(kIRToggle)->Bool() && std::string(path) == _GetIRPathSnapshot().Get())
          return false;
        if (!GetParam(kIRToggle)->Bool())
          _SetParameterValueFromMainThread(kIRToggle, 1.0);
        _SetIRPathAndRequest(path, std::move(decoded));
        mDessPresetModified = true;
        _UpdateDessPresetUI();
        return true;
      };
      DessAmpCabSelectorControl::Images cabinetImages{{"", pGraphics->LoadBitmap(DESSAMP_CAB_FN)}};
#if defined(OS_MAC) || defined(OS_IOS) || defined(OS_WIN)
      const std::pair<const char*, const char*> shells[] = {
        {"Sheffield Mix", "blend"},
        {"Three 412", "three"}, {"BASALT", "basalt"},
        {"Grove 412", "grove"},
      };
      for (const auto& shell : shells)
      {
        const auto offered = std::find_if(bundledIRs.begin(), bundledIRs.end(),
          [&](const BundledIRChoice& ir) { return ir.first == shell.first; });
        if (offered == bundledIRs.end())
          continue;
        const auto name = std::filesystem::path(DESSAMP_CAB_FN).parent_path()
                          / (std::string("studio-cab-") + shell.second + "@2x.png");
        // Embedded Windows resources use the same forward-slash names as the RC file.
        cabinetImages.emplace_back(shell.first, pGraphics->LoadBitmap(name.generic_string().c_str()));
      }
#endif
      using CabinetPicker = vanta_ui::Cabinet;
      auto* cabSelector = pGraphics
                            ->AttachControl(new CabinetPicker(
                                              layout.preStage, bundledIRs, std::move(cabinetImages), loadIR,
                                              [this](IControl*) {
                                                _SetParameterValueFromMainThread(kIRToggle, GetParam(kIRToggle)->Bool() ? 0.0 : 1.0);
                                                mDessPresetModified = true;
                                                _UpdateDessPresetUI();
                                              }),
                                            kCtrlTagIRFileBrowser, "CAB_STAGE")
                            ->As<DessAmpCabSelectorControl>();
      cabSelector->SetTooltip("Choose a cabinet IR (Command-I). Scroll a folder to browse, or use the arrows to listen.");
      _AttachVantaMic(pGraphics);
      pGraphics->SetKeyHandlerFunc([this, pGraphics, modelSelector, cabSelector](const IKeyPress& key, bool isUp) {
        auto* choice = pGraphics->GetControlWithTag(kCtrlTagChoicePanel);
        if (choice && !choice->IsHidden())
        {
          if (!isUp && (key.VK == kVK_ESCAPE || key.utf8[0] == 27))
            choice->As<DessAmpChoicePanel>()->Choose(0);
          return true;
        }
        if (auto* tuner = pGraphics->GetControlWithTag(kCtrlTagTunerPanel); tuner && !tuner->IsHidden())
        {
          if (!isUp && (key.VK == kVK_ESCAPE || key.utf8[0] == 27)) _ShowTuner(false);
          return true;
        }
        auto* settings = pGraphics->GetControlWithTag(kCtrlTagSettingsBox);
        if (settings != nullptr && !settings->IsHidden())
        {
          if (!isUp && (key.VK == kVK_ESCAPE || key.utf8[0] == 27))
            settings->As<DessAmpSettingsPanelControl>()->Close();
          // Modal settings must not dispatch amp/preset shortcuts underneath.
          return true;
        }
        if (auto* take = pGraphics->GetControlWithTag(vanta_ui::kTakePanel); take && !take->IsHidden())
        {
          if (!isUp && (key.VK == kVK_ESCAPE || key.utf8[0] == 27)) vanta_ui::showDouble(pGraphics, false);
          return true;
        }
        if (auto* fx = pGraphics->GetControlWithTag(kCtrlTagFXPanel); fx && !fx->IsHidden())
        {
          if (!isUp) fx->As<vanta_ui::Pedalboard>()->HandleKey(key);
          return true;
        }
        if (auto* stereo = pGraphics->GetControlWithTag(kCtrlTagStereoPanel); stereo && !stereo->IsHidden())
        {
          if (!isUp && (key.VK == kVK_ESCAPE || key.utf8[0] == 27)) _ShowStereoPanel(false);
          return true;
        }
#if defined(DESSAMP_VANTA) && defined(APP_API)
        // Leave transport and selection keys to the DAW in plug-in formats.
        if (!isUp && !key.C && !key.A && !key.S && mPlayerPage == kCabPage && !cabSelector->IsHidden()
            && (key.VK == kVK_LEFT || key.VK == kVK_RIGHT || key.VK == kVK_UP || key.VK == kVK_DOWN))
          return cabSelector->As<vanta_ui::Cabinet>()->Navigate(key.VK == kVK_LEFT || key.VK == kVK_UP ? -1 : 1);
#endif
        if (isUp || !key.C)
          return false;

        const char pressed = key.utf8[0];
        if (pressed == 's' || pressed == 'S')
        {
          key.S ? modelSelector->SavePresetAs() : modelSelector->SavePreset();
          return true;
        }
        if (pressed == 'o' || pressed == 'O')
        {
          modelSelector->ImportPreset();
          return true;
        }
        if (pressed == 'i' || pressed == 'I')
        {
          cabSelector->ChooseFile();
          return true;
        }
        return false;
      });

      const vanta_ui::Pedalboard::Art art{pGraphics->LoadBitmap(VANTA_PRE_FN), pGraphics->LoadBitmap(VANTA_POST_FN),
                                           pGraphics->LoadBitmap(VANTA_DIAL_FN),
                                           pGraphics->LoadBitmap(VANTA_TREADLE_FN,11,true)};
      pGraphics->AttachControl(new vanta_ui::Pedalboard(bounds, art, mBend, [this](int index, double value) {
        const int param = FXParam(index);
        const double normalized = GetParam(param)->ToNormalized(value);
        // Switches, shortcuts and resets are user edits just like knob drags.
        BeginInformHostOfParamChangeFromUI(param);
        SendParameterValueFromUI(param, normalized);
        EndInformHostOfParamChangeFromUI(param);
        SendParameterValueFromDelegate(param, normalized, true);
      }, [this](bool arm) {
        _ReleaseController();
        mLearningCC.store(arm ? -2 : -1);
      }, mMappings,
      [this](int action) {
        _LiveAction(action);
        // A second click can arrive before OnIdle, especially on a busy host.
        if (auto* ui = GetUI())
          if (auto* control = ui->GetControlWithTag(kCtrlTagFXPanel))
          {
            auto* panel = control->As<DessAmpFXPanel>();
            panel->SetLive(mLive, !mSceneFile.empty());
            panel->Update(_FXSettings(), mFXHostTempo.load(std::memory_order_relaxed));
          }
      }), kCtrlTagFXPanel)->Hide(true);
      _AttachVantaDoubleTake(pGraphics);
#if defined(APP_API)
      pGraphics->GetControlWithTag(kCtrlTagFXPanel)->As<DessAmpFXPanel>()->SetMidiInputs(
          [this]() { return MidiInputs(); }, [this]() { return MidiInputName(); },
          [this](const std::string& port) { _ReleaseController(); return SelectMidiInputByName(port.c_str()); });
#endif
      auto* settingsPanel = pGraphics->AttachControl(
        new DessAmpSettingsPanelControl(bounds, [this](double rating) { _ApplyInterface(rating); },
                                        [this]() { _UndoInterface(); },
                                        [this]() { _ShowFeedback(); }),
        kCtrlTagSettingsBox);
      settingsPanel->Hide(true);
      pGraphics->AttachControl(new DessAmpTunerPanel(bounds, mTuner, [this](IControl*) { _ShowTuner(false); }),
        kCtrlTagTunerPanel)->Hide(true);
      pGraphics->AttachControl(new DessAmpChoicePanel(bounds), kCtrlTagChoicePanel)->Hide(true);

#ifdef OS_IOS
      // Only passive surfaces accept a page swipe. A drag that begins on a
      // knob goes straight to the knob, even if it ends over another control.
      static_cast<IGraphicsIOS*>(pGraphics)->SetPageSwipeHandler([settingsPanel](IControl* hit) {
        if (!settingsPanel->IsHidden()) return false;
        if (!hit) return true;
        switch (hit->GetTag())
        {
          case kCtrlTagBackground: case kCtrlTagPlayerHead: case kCtrlTagPlayerGlassChrome:
          case kCtrlTagPlayerWordmark: case kCtrlTagPlayerTabs:
          case kCtrlTagPlayerPreStage: case kCtrlTagIRFileBrowser: return true;
          default: return false;
        }
      }, [this, pGraphics](bool forward) {
        const bool phone = ResponsiveLayout(pGraphics->GetBounds()).phone;
        const auto next = static_cast<DessAmpPage>(std::clamp(
          int(mPlayerPage) + (forward ? 1 : -1),
          int(mHasDriveBank ? kPrePage : kAmpPage), int(phone ? kRigPage : kCabPage)));
        if (next == mPlayerPage) return;
        _SetPlayerPage(next);
      });
#endif
      pGraphics->ForControlInGroup("PRE_STAGE", [this](IControl* c) { c->Hide(mPlayerPage != kPrePage); });
      pGraphics->ForControlInGroup("CAB_STAGE", [this](IControl* c) { c->Hide(mPlayerPage != kCabPage); });
      pGraphics->ForAllControlsFunc([](IControl* control) {
        control->SetMouseEventsWhenDisabled(false);
        control->SetMouseOverWhenDisabled(false);
      });
      _UpdatePlayerModeUI();
#ifdef OS_IOS
      _LayoutIOS(pGraphics);
#endif
    }
  };
}

#ifdef OS_IOS
void NeuralAmpModeler::_LayoutIOS(IGraphics* graphics)
{
  if (graphics == nullptr)
    return;

  using namespace DessAmpUI;
  const ResponsiveLayout layout(graphics->GetBounds());
  if (!layout.phone && mPlayerPage == kRigPage)
    mPlayerPage = kAmpPage;
  if (auto* tabs = graphics->GetControlWithTag(kCtrlTagPlayerTabs))
    tabs->As<DessAmpTabsControl>()->Configure(mPlayerPage, layout.phone, mHasDriveBank);
  const auto place = [graphics](const int tag, const IRECT& rect) {
    if (auto* control = graphics->GetControlWithTag(tag))
      control->SetTargetAndDrawRECTs(rect);
  };

  place(kCtrlTagBackground, layout.b);
  place(kCtrlTagPlayerHead, layout.head);
  place(kCtrlTagPlayerGlassChrome, layout.b);
  place(kCtrlTagPlayerWordmark, layout.wordmark);
  place(kCtrlTagPlayerTabs, layout.tabs);
  place(kCtrlTagPlayerSettingsButton, layout.settings);
  place(kCtrlTagTunerButton, layout.tuner);
  place(kCtrlTagFXButton, layout.fx);
  place(kCtrlTagFXPanel, layout.b);
  place(kCtrlTagStereoButton, layout.stereo);
  place(kCtrlTagAmpSideSwitch, layout.ampSide);
  place(kCtrlTagStereoPanel, layout.b);
  if (auto* panel = graphics->GetControlWithTag(kCtrlTagStereoPanel))
    for (int i = 0; i < 4; ++i)
      place(kCtrlTagStereoKnob + i, panel->As<DessAmpStereoPanel>()->KnobBounds(i));
  place(kCtrlTagTunerPanel, layout.b);
  place(kCtrlTagChoicePanel, layout.b);
  place(kCtrlTagPlayerPowerButton, layout.power);

  place(kCtrlTagInputMeter, layout.inputMeter);
  place(kCtrlTagPlayerInputKnob, layout.input);
  place(kCtrlTagPlayerGateKnob, layout.gate);
  place(kCtrlTagPlayerGateToggle, layout.gateToggle);
  place(kCtrlTagPlayerManifest, layout.model);
  place(kCtrlTagIRFileBrowser, layout.preStage);
  place(kCtrlTagPlayerOutputKnob, layout.output);
  place(kCtrlTagOutputMeter, layout.outputMeter);

  for (int index = 0; index < kNumPlayerConditionParams; ++index)
  {
    place(kFirstPlayerConditionCtrlTag + index, layout.conditions[static_cast<std::size_t>(index)]);
    place(kFirstPlayerConditionToggleCtrlTag + index, layout.conditions[static_cast<std::size_t>(index)]);
  }
  place(kCtrlTagPlayerBrightPlaceholder, layout.bright);
  place(kCtrlTagPlayerBottomPlaceholder, layout.bottom);
  place(kCtrlTagPlayerMidBoostPlaceholder, layout.midBoost);
  place(kCtrlTagPlayerVariantSelector, layout.bottom);
  place(kCtrlTagPlayerVariantSelector2, layout.bottom);
  place(kCtrlTagPlayerMode, layout.empty);

  place(kCtrlTagPlayerPreStage, layout.pedals);
  if (auto* bank = graphics->GetControlWithTag(kCtrlTagPlayerPreStage))
  {
    for (int i = 0; i < 4; ++i)
      place(kCtrlTagPlayerDriveKnob + i, bank->As<DessAmpPedalBank>()->LevelBounds(i));
    place(kCtrlTagVerdantTone, bank->As<DessAmpPedalBank>()->ToneBounds());
  }
  place(kCtrlTagPlayerFactoryStrip, layout.factoryStrip);
  place(kCtrlTagPlayerFooterStatus, IRECT(layout.footer.L, layout.footer.T, layout.factoryStrip.L - 5.f, layout.footer.B));
  if (auto* footer = graphics->GetControlWithTag(kCtrlTagPlayerFooterStatus))
    footer->Hide(layout.phone);

  place(kCtrlTagSettingsBox, layout.b);
  _UpdatePlayerModeUI();
  graphics->SetAllControlsDirty();
}

void NeuralAmpModeler::OnParentWindowResize(const int width, const int height)
{
  if (GetUI() != nullptr && width > 0 && height > 0)
    GetUI()->Resize(width, height, 1.f, false);
}

void NeuralAmpModeler::OnHostSelectedViewConfiguration(const int width, const int height)
{
  if (GetUI() != nullptr && width > 0 && height > 0)
    GetUI()->Resize(width, height, 1.f, true);
}
#endif

NeuralAmpModeler::~NeuralAmpModeler()
{
  delete mModel.exchange(nullptr, std::memory_order_acq_rel);
  delete mPendingModel.exchange(nullptr, std::memory_order_acq_rel);
  delete mRetiredModel.exchange(nullptr, std::memory_order_acq_rel);
  delete mIR.exchange(nullptr, std::memory_order_acq_rel);
  delete mPendingIR.exchange(nullptr, std::memory_order_acq_rel);
  delete mRetiredIR.exchange(nullptr, std::memory_order_acq_rel);
  delete mBoostModel.exchange(nullptr, std::memory_order_acq_rel);
  delete mPendingBoostModel.exchange(nullptr, std::memory_order_acq_rel);
  delete mRetiredBoostModel.exchange(nullptr, std::memory_order_acq_rel);
  delete mModelB.exchange(nullptr, std::memory_order_acq_rel);
  delete mPendingModelB.exchange(nullptr, std::memory_order_acq_rel);
  delete mRetiredModelB.exchange(nullptr, std::memory_order_acq_rel);
  delete mIRB.exchange(nullptr, std::memory_order_acq_rel);
  delete mPendingIRB.exchange(nullptr, std::memory_order_acq_rel);
  delete mRetiredIRB.exchange(nullptr, std::memory_order_acq_rel);
}

dessamp::fx::Settings NeuralAmpModeler::_FXSettings() const
{
  dessamp::fx::Settings values;
  for (int i = 0; i < dessamp::fx::Count; ++i)
    values[i] = dessamp::fx::Constrain(i, GetParam(FXParam(i))->Value());
  return values;
}

int NeuralAmpModeler::GetTailSize()
{
  // Hosts can query this after a CC or automation edit without a reset.
  const int base = iplug::Plugin::GetTailSize();
  using namespace dessamp::fx;
  const auto s = _FXSettings();
  const double verb = s[VerbOn] ? .001*s[PreDelay] + 1.5*s[Decay] : 0.;
  const double echo = s[DelayOn] ? EchoSeconds(DelayTime(s, mFXHostTempo.load()), s[Feedback]) : 0.;
  return base + int(std::ceil(GetSampleRate()*verb))
    + std::max(mTrailSamples.load(), int(std::ceil(GetSampleRate()*echo)));
}

void NeuralAmpModeler::_ReleaseController()
{
  mBend.midi.store(false);
  mTapPressed.store(false);
  mLastTap.store(-10);
  mFoot.pressed.store(-1);
  mFoot.down.store(0);
}

void NeuralAmpModeler::ProcessMidiMsg(const iplug::IMidiMsg& msg)
{
  using namespace dessamp::fx;
  namespace mid = dessamp::midi;
  if (!mMappings.listens(msg.Channel())) return;
  const auto version = mMappings.version();
  if (mMidiEdges.revision!=version)
  {
    mMidiEdges.revision=version;
    mMidiEdges.held.reset();
    _ReleaseController();
  }
  if (msg.StatusMsg()==iplug::IMidiMsg::kProgramChange && msg.mData1<128)
  {
    if (mLearningCC.load()==-1) mFoot.program.store(msg.mData1);
    return;
  }
  if (msg.StatusMsg()!=iplug::IMidiMsg::kControlChange || msg.mData2>127) return;
  if (msg.mData1==120 || msg.mData1==121 || msg.mData1==123)
  {
    mMidiEdges.held.reset();
    _ReleaseController();
    mBend.Clear();
  }
  if (msg.mData1>=120) return;
  const auto read = [&](int i) { return GetParam(FXParam(i))->Value(); };
  const int binding=mMappings.route(msg.mData1,read);
  const int index=binding<0 ? -1 : mid::targets[binding].id;
  int learn=mLearningCC.load();
  if (learn!=-1)
  {
    if (learn==-2) mLearningCC.compare_exchange_strong(learn,msg.mData1);
    return;
  }
  if (binding<0) return;
  if (index>=mid::SlotA && index<=mid::Tuner)
  {
    mFoot.Control(85+index-mid::SlotA,msg.mData2,dessamp::live::FootInput::Now());
    return;
  }
  const bool rising=mMidiEdges.rising(binding,msg.mData2);
  const bool toggle=mMappings.toggle(binding);
  if (toggle && !rising) return;
  if (index>=mid::Channel)
  {
    // All targets here are scalar controls. IR browsing and preset file
    // access stay on the main thread. A change to a knob follows the head.
    int id=-1;
    double v=msg.mData2/127.;
    const int channel=std::clamp(GetParam(kVantaChannel)->Int(),0,3);
    const int start=channel==3 ? kFirstFireKnob : kFirstVantaKnob+channel*nam::vanta::Count;
    if (index>=mid::Clean && index<=mid::Fire)
    {
      if (!rising) return;
      id=kVantaChannel;
      v=(index-mid::Clean)/3.;
    }
    else if (index==mid::Channel) id=kVantaChannel;
    else if (index>=mid::Gain && index<=mid::Treble) id=start+index-mid::Gain;
    else if (index==mid::Presence) id=start+(channel==3 ? 4 : 5);
    else if (index==mid::VolumeA && channel!=3) id=start+4;
    else if (index==mid::ResonanceA && channel!=3) id=start+6;
    else if (index==mid::Tight && channel==3) id=start+5;
    else if (index==mid::Focus && channel==3) id=start+6;
    else if (index>=mid::Cabinet && index<=mid::BlendB)
    {
      constexpr int params[] = {kIRToggle,kMicRadius,kMicDistance,kCabLowOn,kCabLow,kCabHighOn,kCabHigh,
        kInputLevel,kNoiseGateActive,kNoiseGateThreshold,kOutputLevel,kStereoMode,kStereoDelay,kStereoHumanize,
        kStereoWidth,kStereoMix};
      static_assert(std::size(params)==mid::BlendB-mid::Cabinet+1);
      id=params[index-mid::Cabinet];
    }
    if (id<0) return;
    auto* p=GetParam(id);
    if (mid::Switch(binding))
    {
      const bool on=toggle ? p->Value()==0 : msg.mData2>=64;
      v=on ? p->ToNormalized(1.) : 0.;
    }
    const auto value=p->FromNormalized(v);
    if (std::abs(p->Value()-value)<1.e-7) return;
    p->Set(value);
    OnParamChange(id);
    mMidiUpdates[id/64].fetch_or(uint64_t{1}<<(id%64),std::memory_order_release);
    return;
  }
  const auto write = [&](int i,double v) {
    auto* param = GetParam(FXParam(i));
    if (std::abs(param->Value()-v)<1.e-7) return;
    param->Set(v);
    if (i==BendOn && !v) mBend.Clear();
    mFXMidiChanged.fetch_or(Changes{1} << i,std::memory_order_release);
  };
  if (index == BendInput)
  {
    mBend.midi.store(msg.mData2 >= 64 && read(BendOn) != 0.);
    return;
  }
  if (index == TapInput)
  {
    const bool down = msg.mData2 >= 64;
    if (mTapPressed.exchange(down) || !down) return;
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const double interval = now-mLastTap.exchange(now);
    if (interval >= .25 && interval <= 1.5)
    {
      write(Tempo, std::round(60/interval));
      if (!read(Division)) write(Division, 1);
      write(HostSync, 0);
    }
    return;
  }
  if (index < 0) return;
  if (index == Pitch || index == Wah || index == Volume)
    write(index, Constrain(index, CalibratedPosition(msg.mData2,read(Heel),read(Toe),read(Invert))));
  else write(index, toggle ? !read(index) : MidiValue(index,msg.mData2));
}

void NeuralAmpModeler::ProcessBlock(iplug::sample** inputs, iplug::sample** outputs, int nFrames)
{
  const size_t numChannelsExternalIn = (size_t)NInChansConnected();
  const size_t numChannelsExternalOut = (size_t)NOutChansConnected();
  const size_t numChannelsInternal = kNumChannelsInternal;
  const size_t numFrames = (size_t)nFrames;
  const double sampleRate = GetSampleRate();

  const auto silenceOutputs = [&]() {
    for (size_t c = 0; c < numChannelsExternalOut; ++c)
      if (outputs != nullptr && outputs[c] != nullptr)
        std::fill(outputs[c], outputs[c] + std::max(nFrames, 0), 0.0);
  };

  // Never grow heap-backed buffers from the render callback. Hosts must call
  // OnReset() before processing or increasing the maximum block size.
  if (!mAudioConfigInitialized.load(std::memory_order_acquire) || nFrames < 0
      || nFrames > mAudioMaxBlockSize.load(std::memory_order_acquire))
  {
    silenceOutputs();
    return;
  }

  // One AMP state snapshot governs both handoff adoption and processing for
  // this block. A concurrent automation edge is applied on the next block,
  // never halfway through a fresh-resampler adoption.
  const bool ampActive = mAmpActiveTarget.load(std::memory_order_acquire);
  if (!GetRenderingOffline())
    mTuner.Push(inputs, static_cast<int>(numChannelsExternalIn), nFrames, sampleRate);
  _ApplyDSPStaging(ampActive);

  // Offline bounces may synchronously prepare resources. This does not depend
  // on the UI/main-thread OnIdle timer and never runs in realtime mode.
  if (GetRenderingOffline())
  {
    {
      std::lock_guard<std::mutex> lock(mDSPLoadMutex);
      _ServiceDSPRequests();
      _ApplyDSPStaging(ampActive);
    }
    // Offline hosts may never pump OnIdle. Establish calibration, output
    // normalization, and host-visible latency before rendering this block,
    // but notify the host only after releasing the loader mutex.
    _SetInputGain();
    _SetOutputGain();
    _UpdateLatency();
  }

  const bool boostActive = mBoostActiveTarget.load(std::memory_order_acquire);
  const bool irActive = mIRActiveTarget.load(std::memory_order_acquire);
  const std::uint64_t audioEpoch = mAudioConfigEpoch.load(std::memory_order_acquire);
  auto* model = mModel.load(std::memory_order_acquire);
  auto* boostModel = mBoostModel.load(std::memory_order_acquire);
  auto* ir = mIR.load(std::memory_order_acquire);
  // A target selection can change before its replacement has finished loading.
  // Keep rendering through the already-adopted amp, boost, and cabinet modules
  // until each replacement is ready so live switching does not mute callbacks.
  // Offline rendering has already serviced requests synchronously above.
  const bool modelUsable = model != nullptr && model->GetPreparedEpoch() == audioEpoch;
  const bool circuit = mVantaSelected.load(std::memory_order_acquire);
  const bool ampReady = !ampActive || modelUsable || circuit;
  const bool boostUsable = boostModel != nullptr && boostModel->GetPreparedEpoch() == audioEpoch;
  const bool boostReady = !boostActive || boostUsable;
  const bool irUsable = ir != nullptr && ir->GetPreparedEpoch() == audioEpoch;
  const bool irReady = !irActive || irUsable;
  if (!ampReady || !boostReady || !irReady)
  {
    mDoubler.Bypass();
    mFX.Reset();
    silenceOutputs();
    return;
  }

  // Disable floating point denormals
  std::fenv_t fe_state;
  std::feholdexcept(&fe_state);
  disable_denormals();

  // Input is collapsed to mono in preparation for the NAM.
  _ProcessInput(inputs, numFrames, numChannelsExternalIn, numChannelsInternal);

  // SAFETY: Sanitize inputs to prevent NaN poisoning
  for (size_t c = 0; c < numChannelsInternal; ++c)
  {
    for (size_t s = 0; s < numFrames; ++s)
    {
      if (!std::isfinite(mInputPointers[c][s]))
      {
        mInputPointers[c][s] = 0.0;
      }
    }
  }

  const bool noiseGateActive = GetParam(kNoiseGateActive)->Value();
  const bool toneStackActive = GetParam(kEQActive)->Value();

  // Fade both the signal entering the rig and the final stereo monitor.
  // Plucked tuning notes stay out of the delay and reverb histories.
  const auto tunerFade = mTuner.Monitor(nFrames, sampleRate, GetRenderingOffline());
  // The tuner still sees the instrument at its physical tuning.
  if (nFrames > 0)
  {
    // Meter the leveled input before the shifter and wah modify it in place.
    if (numChannelsExternalIn)
    {
      // The input meter shows the player's level, independent of amp voicing.
      auto* meter = mInputPointers[0];
      if (mLimitDry)
      {
        for (size_t s = 0; s < numFrames; ++s) mMeterInput[s] = meter[s] * mDryScale[s];
        meter = mMeterInput.data();
      }
      mInputSender.ProcessBlock(&meter, nFrames, kCtrlTagInputMeter, 1);
    }
    // A standalone transport without a musical context has no host tempo.
    const double bpm = (GetPPQPos() >= 0 || GetTempo() != 120.) && std::isfinite(GetTempo()) ? GetTempo() : 0.;
    mFXHostTempo.store(bpm, std::memory_order_relaxed);
    mFX.Begin(_FXSettings(), bpm, mBend.Take());
    mTrailSamples.store(mFX.TrailSamples(), std::memory_order_relaxed);
    tunerFade.Apply(mInputPointers[0], nFrames);
    mFX.Pre(mInputPointers[0], nFrames);
    mBend.Publish(mFX.BendPercent());
  }

  // Boost processing
  // The mono processor overwrites every output frame; unused capacity is never
  // consumed. Do not clear the entire maximum-block buffer on every callback.
  sample** ampInput = mInputPointers;
  if (boostActive)
  {
    if (boostModel->NumGlobalParams() == 1)
    {
      const double rawTone = GetParam(kBoostTone)->GetNormalized();
      const double tone = std::isfinite(rawTone) ? std::clamp(rawTone, 0.0, 1.0) : 0.5;
      boostModel->process(mInputPointers, mBoostOutputPointers, nFrames, &tone, 1);
    }
    else
      boostModel->process(mInputPointers, mBoostOutputPointers, nFrames);
    const double boostLeveldB = GetParam(kBoostLevel)->Value()
      + GetParam(kOxideLevel + boostModel->GetPreparedSelection())->Value();
    const double boostLevel = std::pow(10.0, boostLeveldB / 20.0);
    for (int s = 0; s < nFrames; ++s)
      mBoostOutputPointers[0][s] *= boostLevel;
    ampInput = mBoostOutputPointers;

    // SAFETY: Sanitize Boost Output to prevent NaN poisoning in Trigger/Model
    for (size_t c = 0; c < numChannelsInternal; ++c)
    {
      for (size_t s = 0; s < numFrames; ++s)
      {
        if (!std::isfinite(ampInput[c][s]))
        {
          ampInput[c][s] = 0.0;
        }
      }
    }
  }


  // Noise gate trigger
  if (noiseGateActive)
  {
    const double time = 0.01;
    const double threshold = GetParam(kNoiseGateThreshold)->Value(); // GetParam...
    const double ratio = 0.1; // Quadratic...
    const double openTime = circuit ? 0.001 : 0.005;
    const double holdTime = 0.01;
    const double closeTime = 0.05;
    const dsp::noise_gate::TriggerParams triggerParams(time, threshold, ratio, openTime, holdTime, closeTime);
    mNoiseGateTrigger.SetParams(triggerParams);
    mNoiseGateTrigger.SetSampleRate(sampleRate);
    mNoiseGateTrigger.Process(ampInput, numChannelsInternal, numFrames);
  }

  // Alias ampInput to triggerOutput for model compatibility (bypass trigger audio output)
  sample** triggerOutput = ampInput;


  if (circuit)
    mVanta.process(triggerOutput[0], mOutputPointers[0], nFrames, _VantaSettings(), _FireSettings(),
                   GetParam(kVantaChannel)->Int(), ampActive, mLimitDry ? mDryScale.data() : nullptr);
  else
  if (ampActive)
  {
    const int globalParams = model->NumGlobalParams();
    if (model->IsPreparedPlayerMode())
    {
      const auto* manifest = model->GetPlayerManifest();
      if (globalParams > 0 && globalParams <= kNumPlayerConditionParams && manifest != nullptr
          && manifest->controls.size() == static_cast<std::size_t>(globalParams))
      {
        // Serial-number comparison: hold while the live model predates the held request.
        const unsigned int heldRequest = mConditionHoldRequest.load(std::memory_order_acquire);
        const bool holdOutgoing =
          heldRequest != 0U && static_cast<int>(heldRequest - model->GetPreparedRequestToken()) > 0;
        const std::uint64_t modelInstanceId = model->GetInstanceId();
        if (mOutputTrimModelId != modelInstanceId)
        {
          mOutputTrimModelId = modelInstanceId;
          mOutputTrimScale = 0.0; // A newly adopted model starts at its own trim.
        }
        for (int index = 0; !holdOutgoing && index < globalParams; ++index)
        {
          const double normalized =
            mPlayerConditionTargets[static_cast<std::size_t>(index)].load(std::memory_order_relaxed);
          const double mapped =
            manifest->controls[static_cast<std::size_t>(index)].ModelValueFromNormalized(normalized);
          mCurrentParams[static_cast<std::size_t>(index)] =
            std::isfinite(mapped) ? mapped : manifest->controls[static_cast<std::size_t>(index)].default_value;
        }
        for (int index = 0; index < globalParams; ++index)
        {
          if (!std::isfinite(mCurrentParams[static_cast<std::size_t>(index)]))
            mCurrentParams[static_cast<std::size_t>(index)] =
              manifest->controls[static_cast<std::size_t>(index)].default_value;
        }
        model->process(triggerOutput, mOutputPointers, nFrames, mCurrentParams.data(), globalParams);
        manifest->ApplyOutputTrim(mOutputPointers[0], nFrames, mCurrentParams[0], &mOutputTrimScale);
      }
      else
      {
        // Snapshot manifests, including A2 Lite/Full containers, have no amp
        // control vector. A validated conditioned artifact always takes the
        // branch above.
        model->process(triggerOutput, mOutputPointers, nFrames);
      }
    }
    else if (globalParams == 1)
    {
      // Read gain from atomic (written by UI thread) into audio-thread-local buffer.
      const double rawGain = mTargetGain.load(std::memory_order_relaxed);
      mCurrentParams[0] = std::isfinite(rawGain) ? rawGain : 0.5;
      model->process(triggerOutput, mOutputPointers, nFrames, mCurrentParams.data(), 1);
    }
    else
    {
      // Fixed snapshots, including A2 Lite/Full containers, have no amp-control vector.
      model->process(triggerOutput, mOutputPointers, nFrames);
    }
  }

  else
  {
    if (modelUsable)
      model->processBypass(triggerOutput, mOutputPointers, nFrames);
    else
      _FallbackDSP(triggerOutput, mOutputPointers, numChannelsInternal, numFrames);
  }
  // Apply the noise gate after the NAM
  sample** gateGainOutput =
    noiseGateActive ? mNoiseGateGain.Process(mOutputPointers, numChannelsInternal, numFrames) : mOutputPointers;

  const double bass = mToneBassTarget.load(std::memory_order_acquire);
  const double middle = mToneMidTarget.load(std::memory_order_acquire);
  const double treble = mToneTrebleTarget.load(std::memory_order_acquire);
  if (bass != mAppliedToneBass)
  {
    mToneStack->SetParam("bass", bass);
    mToneStackB->SetParam("bass", bass);
    mAppliedToneBass = bass;
  }
  if (middle != mAppliedToneMid)
  {
    mToneStack->SetParam("middle", middle);
    mToneStackB->SetParam("middle", middle);
    mAppliedToneMid = middle;
  }
  if (treble != mAppliedToneTreble)
  {
    mToneStack->SetParam("treble", treble);
    mToneStackB->SetParam("treble", treble);
    mAppliedToneTreble = treble;
  }

  sample** toneStackOutPointers = (toneStackActive && mToneStack != nullptr)
                                    ? mToneStack->Process(gateGainOutput, numChannelsInternal, nFrames)
                                    : gateGainOutput;

  const dessamp::cabinet::Cuts::Settings cuts{GetParam(kCabLowOn)->Bool(), GetParam(kCabHighOn)->Bool(),
                                             GetParam(kCabLow)->Value(), GetParam(kCabHigh)->Value()};
  sample** irPointers = toneStackOutPointers;
  if (irActive)
  {
    irPointers = ir->Process(toneStackOutPointers, numChannelsInternal, numFrames);
    // The mono FIR already applies the bank gain. Run the differential
    // microphone once here, including at unity to keep its histories warm.
    if (circuit && ir->movable)
    {
      auto pose = dc::home;
      pose[dc::Radius] = static_cast<float>(GetParam(kMicRadius)->Value());
      pose[dc::Distance] = static_cast<float>(GetParam(kMicDistance)->Value());
      ir->mic.aim(pose);
      for (size_t s = 0; s < numFrames; ++s)
      {
        ir->mic.advance();
        irPointers[0][s] = ir->mic.tick(0, static_cast<float>(irPointers[0][s]));
      }
    }
    ir->cuts.process(irPointers[0], nFrames, sampleRate, cuts);
  }

  // And the HPF for DC offset (Issue 271)
  // Fixed coefficients are prepared on sample-rate reset, not per callback.
  sample** hpfPointers = mHighPass.Process(irPointers, numChannelsInternal, numFrames);

  // Dual Amp: Amp B hears the same boosted, gated input and runs through its
  // own gate gain, EQ, cabinet and DC filter. Until B (and B's cabinet when
  // the cabinet is on) is ready, the stereo stage passes Amp A alone.
  const int stereoMode = mStereoModeTarget.load(std::memory_order_acquire);
  sample** sideB = nullptr;
  if (stereoMode == 2 && ampActive && !circuit)
  {
    auto* modelB = mModelB.load(std::memory_order_acquire);
    auto* irB = mIRB.load(std::memory_order_acquire);
    const bool modelBUsable = modelB != nullptr && modelB->GetPreparedEpoch() == audioEpoch;
    const bool irBUsable = !irActive || (irB != nullptr && irB->GetPreparedEpoch() == audioEpoch
                                       && irB->GetPreparedRequestToken() == ir->GetPreparedRequestToken());
    const auto* manifestB = modelBUsable ? modelB->GetPlayerManifest() : nullptr;
    const int paramsB = modelBUsable ? modelB->NumGlobalParams() : 0;
    if (modelBUsable && irBUsable && manifestB != nullptr && paramsB <= kNumPlayerConditionParams
        && (paramsB == 0 || manifestB->controls.size() == static_cast<std::size_t>(paramsB)))
    {
      if (mOutputTrimModelIdB != modelB->GetInstanceId())
      {
        mOutputTrimModelIdB = modelB->GetInstanceId();
        mOutputTrimScaleB = 0.0;
      }
      for (int index = 0; index < paramsB; ++index)
      {
        const auto& control = manifestB->controls[static_cast<std::size_t>(index)];
        const double mapped = control.ModelValueFromNormalized(
          mAmpBConditionTargets[static_cast<std::size_t>(index)].load(std::memory_order_relaxed));
        mCurrentParamsB[static_cast<std::size_t>(index)] = std::isfinite(mapped) ? mapped : control.default_value;
      }
      if (paramsB > 0)
      {
        modelB->process(triggerOutput, mOutputBPointers, nFrames, mCurrentParamsB.data(), paramsB);
        manifestB->ApplyOutputTrim(mOutputBPointers[0], nFrames, mCurrentParamsB[0], &mOutputTrimScaleB);
      }
      else
        modelB->process(triggerOutput, mOutputBPointers, nFrames);
      // Level-match B to A from the captures' measured loudness.
      if (model->HasLoudness() && modelB->HasLoudness())
      {
        const double match =
          std::clamp(std::pow(10.0, (model->GetLoudness() - modelB->GetLoudness()) / 20.0), 0.25, 4.0);
        for (int s = 0; s < nFrames; ++s)
          mOutputBPointers[0][s] *= match;
      }
      sample** b = noiseGateActive ? mNoiseGateGainB.Process(mOutputBPointers, numChannelsInternal, numFrames)
                                   : mOutputBPointers;
      if (toneStackActive && mToneStackB != nullptr)
        b = mToneStackB->Process(b, numChannelsInternal, nFrames);
      if (irActive)
      {
        b = irB->Process(b, numChannelsInternal, numFrames);
        irB->cuts.process(b[0], nFrames, sampleRate, cuts);
      }
      sideB = mHighPassB.Process(b, numChannelsInternal, numFrames);
      for (size_t s = 0; s < numFrames; ++s)
        if (!std::isfinite(sideB[0][s]))
          sideB[0][s] = 0.0;
    }
  }

  _ProcessOutput(hpfPointers, sideB, mInputPointers, outputs, numFrames, numChannelsExternalOut, stereoMode);
  if (outputs)
    for (size_t c = 0; c < numChannelsExternalOut; ++c)
      tunerFade.Apply(outputs[c], nFrames);
  // Keep denormal protection through the stereo envelope and delay filters.
  std::feupdateenv(&fe_state);
  if (nFrames > 0 && numChannelsExternalOut && outputs && outputs[0])
    mOutputSender.ProcessBlock(outputs, nFrames, kCtrlTagOutputMeter, 1);
}

void NeuralAmpModeler::OnReset()
{
  const auto sampleRate = GetSampleRate();
  const int maxBlockSize = std::max(GetBlockSize(), 1);
  const bool hadConfig = mAudioConfigInitialized.load(std::memory_order_acquire);
  const bool configChanged = !hadConfig || mAudioSampleRate.load(std::memory_order_acquire) != sampleRate
                             || mAudioMaxBlockSize.load(std::memory_order_acquire) != maxBlockSize;
  mAudioConfigInitialized.store(false, std::memory_order_release);
  if (configChanged)
  {
    // Odd epochs are transitions and are never accepted by a staging producer.
    mAudioConfigEpoch.fetch_add(1, std::memory_order_acq_rel);
    mAudioSampleRate.store(sampleRate, std::memory_order_release);
    mAudioMaxBlockSize.store(maxBlockSize, std::memory_order_release);
    mAudioConfigEpoch.fetch_add(1, std::memory_order_acq_rel);
  }

  // Tail is because the HPF DC blocker has a decay.
  // 10 cycles should be enough to pass the VST3 tests checking tail behavior.
  // I'm ignoring the model & IR, but it's not the end of the world.
  const int tailCycles = 10;
  SetTailSize(tailCycles * (int)(sampleRate / kDCBlockerFrequency));
  mInputSender.Reset(sampleRate);
  mOutputSender.Reset(sampleRate);

  // Reserve every plugin-owned processing buffer here. DSP modules are built,
  // reset, prewarmed, and published later from OnIdle(). Existing modules are
  // bypassed until their prepared epoch matches this reset.
  for (std::size_t c = 0; c < kNumChannelsInternal; ++c)
  {
    mInputArray[c].resize(maxBlockSize);
    mOutputArray[c].resize(maxBlockSize);
    mBoostOutputArray[c].resize(maxBlockSize);
    mInputPointers[c] = mInputArray[c].data();
    mOutputPointers[c] = mOutputArray[c].data();
    mBoostOutputPointers[c] = mBoostOutputArray[c].data();
    mOutputBArray[c].resize(maxBlockSize);
    mOutputBPointers[c] = mOutputBArray[c].data();
  }
  mStereoLeft.assign(static_cast<std::size_t>(maxBlockSize), 0.0);
  mStereoRight.assign(static_cast<std::size_t>(maxBlockSize), 0.0);
  mDoubler.Prepare(sampleRate, maxBlockSize);
  mDryScale.assign(static_cast<std::size_t>(maxBlockSize), 1.);
  mMeterInput.resize(maxBlockSize);
  mLimitDry = false;
  mRunningInputGain = mTargetInputGain = -1.;
  mInputRamp = 0;
  mVanta.prepare(sampleRate, _VantaSettings(), GetParam(kVantaChannel)->Int());
  mBend.Clear();
  mFX.Prepare(sampleRate);
  mNoiseGateTrigger.PrepareBuffers(kNumChannelsInternal, maxBlockSize);
  mNoiseGateGain.PrepareBuffers(kNumChannelsInternal, maxBlockSize);
  mNoiseGateGainB.PrepareBuffers(kNumChannelsInternal, maxBlockSize);
  mHighPass.PrepareBuffers(kNumChannelsInternal, maxBlockSize);
  mHighPass.SetParams(recursive_linear_filter::HighPassParams(sampleRate, kDCBlockerFrequency));
  mHighPassB.PrepareBuffers(kNumChannelsInternal, maxBlockSize);
  mHighPassB.SetParams(recursive_linear_filter::HighPassParams(sampleRate, kDCBlockerFrequency));

  const double bass = GetParam(kToneBass)->Value();
  const double middle = GetParam(kToneMid)->Value();
  const double treble = GetParam(kToneTreble)->Value();
  mToneBassTarget.store(bass, std::memory_order_release);
  mToneMidTarget.store(middle, std::memory_order_release);
  mToneTrebleTarget.store(treble, std::memory_order_release);
  mAppliedToneBass = bass;
  mAppliedToneMid = middle;
  mAppliedToneTreble = treble;
  mToneStack->Reset(sampleRate, maxBlockSize);
  mToneStack->SetParam("bass", bass);
  mToneStack->SetParam("middle", middle);
  mToneStack->SetParam("treble", treble);
  mToneStackB->Reset(sampleRate, maxBlockSize);
  mToneStackB->SetParam("bass", bass);
  mToneStackB->SetParam("middle", middle);
  mToneStackB->SetParam("treble", treble);

  mAmpModelIdx.store(GetParam(kAmpModel)->Int(), std::memory_order_release);
  mPlayerModeTarget.store(GetParam(kPlayerMode)->Bool(), std::memory_order_release);
  for (int index = 0; index < kNumPlayerConditionParams; ++index)
    mPlayerConditionTargets[static_cast<std::size_t>(index)].store(
      std::clamp(GetParam(kFirstPlayerConditionParam + index)->Value() / 100.0, 0.0, 1.0), std::memory_order_release);
  mAmpActiveTarget.store(GetParam(kNAMActive)->Bool(), std::memory_order_release);
  mAmpRetryNeeded.store(false, std::memory_order_release);
  mBoostModelIdx.store(GetParam(kBoostModel)->Int(), std::memory_order_release);
  mBoostActiveTarget.store(!_UsesCircuitReference() && GetParam(kBoostActive)->Bool(), std::memory_order_release);
  mIRActiveTarget.store(GetParam(kIRToggle)->Bool(), std::memory_order_release);
  for (int param = kFirstStereoParam; param < kNumParams; ++param)
    OnParamChange(param);
  {
    std::lock_guard<std::mutex> lock(mPathMutex);
    unsigned int previous = mAmpBLoadRequest.fetch_add(1, std::memory_order_acq_rel);
    if (previous != 0U)
      mApplyAmpBDefaultsRequest.compare_exchange_strong(previous, previous + 1U, std::memory_order_acq_rel);
  }
  {
    std::lock_guard<std::mutex> lock(mPathMutex);
    unsigned int previous = mAmpLoadRequest.fetch_add(1, std::memory_order_acq_rel);
    const unsigned int next = previous + 1U;
    // A device reset can precede adoption of a freshly selected package.
    // Keep pending manifest defaults, while recalled sessions keep their own values.
    if (previous != 0U)
      mApplyPlayerDefaultsRequest.compare_exchange_strong(previous, next, std::memory_order_acq_rel);
  }
  mBoostLoadRequest.fetch_add(1, std::memory_order_release);
  _RequestIRReload();

  mAudioConfigInitialized.store(true, std::memory_order_release);

  _UpdateLatency();
}

#if defined(DESSAMP_VANTA) && (defined(VST3_API) || defined(AU_API))
void NeuralAmpModeler::OnActivate(bool active)
{
  // Prepare the selected IR before the first block, including hosts that
  // start rendering without pumping the editor's message loop. The AU can
  // also issue an activation on a bypass edge from the render thread.
  if (!active || !mAudioConfigInitialized.load(std::memory_order_acquire)) return;
#ifdef AU_API
  if (!pthread_main_np()) return;
#endif
  std::lock_guard<std::mutex> lock(mDSPLoadMutex);
  _ServiceDSPRequests();
}
#endif

void NeuralAmpModeler::_ServiceDSPRequests()
{
  // This service never runs in realtime and is serialized by mDSPLoadMutex.
  // Every non-render dereference either holds that mutex or consumes the
  // immutable metadata cache, so retired objects can be reclaimed here. This
  // also frees each handoff slot for multi-transition offline bounces.
  delete mRetiredModel.exchange(nullptr, std::memory_order_acq_rel);
  delete mRetiredIR.exchange(nullptr, std::memory_order_acq_rel);
  delete mRetiredBoostModel.exchange(nullptr, std::memory_order_acq_rel);
  delete mRetiredModelB.exchange(nullptr, std::memory_order_acq_rel);
  delete mRetiredIRB.exchange(nullptr, std::memory_order_acq_rel);

  const unsigned int ampBRequest = mAmpBLoadRequest.load(std::memory_order_acquire);
  if (ampBRequest != mHandledAmpBLoadRequest.load(std::memory_order_acquire))
  {
    const WDL_String ampBPath = _GetAmpBManifestPathSnapshot();
    std::string errorMsg;
    if (_DualAmpActive() && ampBPath.GetLength() > 0)
      errorMsg = _StageAmpBManifest(ampBPath, ampBRequest);
    else
    {
      // Off, Double, or no Amp B chosen yet: release Amp B entirely.
      delete mPendingModelB.exchange(nullptr, std::memory_order_acq_rel);
      delete mPendingIRB.exchange(nullptr, std::memory_order_acq_rel);
      mShouldRemoveModelB.store(true, std::memory_order_release);
      mShouldRemoveIRB.store(true, std::memory_order_release);
    }
    mHandledAmpBLoadRequest.store(ampBRequest, std::memory_order_release);
    if (!errorMsg.empty() && ampBRequest == mAmpBLoadRequest.load(std::memory_order_acquire))
    {
      delete mPendingModelB.exchange(nullptr, std::memory_order_acq_rel);
      std::lock_guard<std::mutex> pathLock(mPathMutex);
      if (ampBRequest == mAmpBLoadRequest.load(std::memory_order_acquire))
      {
        const auto* playing = mModelB.load(std::memory_order_acquire);
        mAmpBManifestPath.Set(playing ? playing->GetPreparedPath().c_str() : "");
        mDeferredAmpBLoadError = errorMsg;
      }
    }
  }

  const unsigned int ampRequest = mAmpLoadRequest.load(std::memory_order_acquire);
  if (ampRequest != mHandledAmpLoadRequest.load(std::memory_order_acquire))
  {
    const int ampModelInt = mAmpModelIdx.load(std::memory_order_acquire);
    const bool playerMode = mPlayerModeTarget.load(std::memory_order_acquire);
    // Keep the selected amp resident even while bypassed. This makes AMP ON/OFF
    // an immediate DSP switch instead of an asynchronous disk-load operation,
    // and it preloads a model selected while the amp is bypassed.
    std::string errorMsg;
    // A built-in amp has no external sampled-head folder. Do not rewrite the
    // stored player mode of older sessions when routing this request.
    if (playerMode || _UsesCircuitReference())
    {
      const WDL_String manifestPath = _GetPlayerManifestPathSnapshot();
      if (manifestPath.GetLength() > 0
          && strcmp(manifestPath.Get(), kVantaPath)
      )
        errorMsg = _StagePlayerManifest(manifestPath, ampRequest, ampModelInt);
      else
      {
        // A fresh conditioned player intentionally starts empty. Treat that as
        // a stable no-model state rather than a failed load: the UI already
        // presents the model chooser and the dry fallback remains available.
        delete mPendingModel.exchange(nullptr, std::memory_order_acq_rel);
        mShouldRemoveModel.store(true, std::memory_order_release);
        mStagedPlayerManifestForUI.reset();
        mStagedPlayerManifestRequest = 0;
        mStagedPlayerManifestSelection = -1;
        mStagedPlayerManifestEpoch = 0;
        mStagedPlayerManifestUIChanged.store(true, std::memory_order_release);
      }
    }
    else
    {
      mStagedPlayerManifestForUI.reset();
      mStagedPlayerManifestRequest = 0;
      mStagedPlayerManifestSelection = -1;
      mStagedPlayerManifestEpoch = 0;
      mStagedPlayerManifestUIChanged.store(true, std::memory_order_release);
      errorMsg = _LoadModelForGain(_GetAmpModelName(ampModelInt), GetParam(kGain)->Int(), ampRequest, ampModelInt);
    }
    mHandledAmpLoadRequest.store(ampRequest, std::memory_order_release);
    if (!errorMsg.empty() && ampRequest == mAmpLoadRequest.load(std::memory_order_acquire)
        && ampModelInt == mAmpModelIdx.load(std::memory_order_acquire)
        && playerMode == mPlayerModeTarget.load(std::memory_order_acquire))
    {
      delete mPendingModel.exchange(nullptr, std::memory_order_acq_rel);
      // Preserve an already-adopted model as the latency-compensated bypass
      // path. A failed replacement remains recoverable by the next explicit
      // AMP ON request without collapsing the host's PDC in the meantime.
      if (mModel.load(std::memory_order_acquire) == nullptr)
        mShouldRemoveModel.store(true, std::memory_order_release);
      mConditionHoldRequest.store(0U, std::memory_order_release);
      mAmpRetryNeeded.store(true, std::memory_order_release);
      if (mAmpActiveTarget.exchange(false, std::memory_order_acq_rel))
      {
        ENTER_PARAMS_MUTEX
        GetParam(kNAMActive)->Set(false);
        LEAVE_PARAMS_MUTEX
        mAmpDisableNotificationPending.store(true, std::memory_order_release);
      }
      mDeferredAmpLoadError = errorMsg;
    }
    else if (errorMsg.empty())
      mAmpRetryNeeded.store(false, std::memory_order_release);
  }

  const unsigned int boostRequest = mBoostLoadRequest.load(std::memory_order_acquire);
  if (boostRequest != mHandledBoostLoadRequest.load(std::memory_order_acquire))
  {
    std::string errorMsg;
    const int boostModelInt = mBoostModelIdx.load(std::memory_order_acquire);
    if (mBoostActiveTarget.load(std::memory_order_acquire))
      errorMsg = _LoadBoostModel(_GetBoostModelName(boostModelInt), boostRequest, boostModelInt);
    else
    {
      delete mPendingBoostModel.exchange(nullptr, std::memory_order_acq_rel);
      mShouldRemoveBoostModel.store(true, std::memory_order_release);
    }
    mHandledBoostLoadRequest.store(boostRequest, std::memory_order_release);
    if (!errorMsg.empty() && boostRequest == mBoostLoadRequest.load(std::memory_order_acquire)
        && boostModelInt == mBoostModelIdx.load(std::memory_order_acquire)
        && mBoostActiveTarget.load(std::memory_order_acquire))
    {
      delete mPendingBoostModel.exchange(nullptr, std::memory_order_acq_rel);
      mShouldRemoveBoostModel.store(true, std::memory_order_release);
      ENTER_PARAMS_MUTEX
      GetParam(kBoostActive)->Set(false);
      LEAVE_PARAMS_MUTEX
      mBoostActiveTarget.store(false, std::memory_order_release);
      mBoostDisableNotificationPending.store(true, std::memory_order_release);
      mDeferredBoostLoadError = errorMsg;
    }
  }

  unsigned int irRequest = 0;
  WDL_String requestedIRPath;
  std::unique_ptr<dsp::ImpulseResponse::IRData> pickedIR;
  {
    std::lock_guard<std::mutex> lock(mPathMutex);
    irRequest = mIRLoadRequest.load(std::memory_order_acquire);
    requestedIRPath = mIRPath;
    pickedIR = std::move(mPickedIR);
  }
  if (irRequest != mHandledIRLoadRequest.load(std::memory_order_acquire))
  {
    if (!mIRActiveTarget.load(std::memory_order_acquire))
    {
      delete mPendingIR.exchange(nullptr, std::memory_order_acq_rel);
      mShouldRemoveIR.store(true, std::memory_order_release);
      mHandledIRLoadRequest.store(irRequest, std::memory_order_release);
      return;
    }

    if (requestedIRPath.GetLength() == 0)
    {
      const std::string defaultIRPath = _DefaultCabinetForAmp(std::filesystem::u8path(_GetPlayerManifestPathSnapshot().Get()));
      if (!defaultIRPath.empty())
      {
        std::lock_guard<std::mutex> lock(mPathMutex);
        if (irRequest == mIRLoadRequest.load(std::memory_order_acquire) && mIRPath.GetLength() == 0)
          mIRPath.Set(defaultIRPath.c_str());
        requestedIRPath = mIRPath;
      }
    }

    const auto wavState = requestedIRPath.GetLength() > 0 ? _StageIR(requestedIRPath, irRequest, false, pickedIR.get())
                                                         : dsp::wav::LoadReturnCode::ERROR_OTHER;
    mHandledIRLoadRequest.store(irRequest, std::memory_order_release);
    bool failedCurrentRequest = false;
    if (wavState != dsp::wav::LoadReturnCode::SUCCESS)
    {
      std::lock_guard<std::mutex> lock(mPathMutex);
      failedCurrentRequest = irRequest == mIRLoadRequest.load(std::memory_order_acquire);
      if (failedCurrentRequest)
        mIRPath.Set("");
    }
    if (failedCurrentRequest)
    {
      delete mPendingIR.exchange(nullptr, std::memory_order_acq_rel);
      mShouldRemoveIR.store(true, std::memory_order_release);
      mIRActiveTarget.store(false, std::memory_order_release);
      ENTER_PARAMS_MUTEX
      GetParam(kIRToggle)->Set(false);
      LEAVE_PARAMS_MUTEX
      mIRDisableNotificationPending.store(true, std::memory_order_release);
      if (requestedIRPath.GetLength() > 0)
      {
        std::stringstream message;
        message << "Failed to load IR file " << requestedIRPath.Get() << ":\n";
        message << dsp::wav::GetMsgForLoadReturnCode(wavState);
        mDeferredIRLoadError = message.str();
      }
    }
    else if (wavState == dsp::wav::LoadReturnCode::SUCCESS
             && irRequest == mIRLoadRequest.load(std::memory_order_acquire))
    {
      mStagedIRUIChanged.store(true, std::memory_order_release);
      // Keep Amp B's cabinet identical to Amp A's.
      if (_DualAmpActive())
        _StageIR(requestedIRPath, irRequest, true, pickedIR.get());
    }
  }
}

void NeuralAmpModeler::OnRestoreState()
{
  mBend.Clear();
  Plugin::OnRestoreState();
  mHostStateRepublishPending.store(true, std::memory_order_release);
}

void NeuralAmpModeler::OnIdle()
{
  _SaveStandaloneRig();
  _PollFootswitch();
  for (int word=0; word<3; ++word)
  {
    auto flags=mMidiUpdates[word].exchange(0,std::memory_order_acq_rel);
    for (int id=word*64; flags; ++id,flags>>=1)
    {
      if (!(flags & 1)) continue;
      const auto value=GetParam(id)->GetNormalized();
#if defined(VST3_API)
      SetVST3ParamNormalized(id,value);
#endif
      SendParameterValueFromDelegate(id,value,true);
      if (!_IsRigParam(id) && !mDessPresetModified)
      {
        mDessPresetModified=true;
        _UpdateDessPresetUI();
      }
#ifdef OS_IOS
      InformHostOfParamChange(id,value);
#endif
    }
  }
  if (const auto changed = mFXMidiChanged.exchange(0, std::memory_order_acq_rel))
  {
#if defined(OS_IOS) || defined(VST3_API)
    // Controller caches must follow MIDI without feeding it back as host automation.
    for (int i=0; i<dessamp::fx::Count; ++i)
    {
      if (!(changed & (dessamp::fx::Changes{1} << i))) continue;
      const int id=FXParam(i);
#if defined(VST3_API)
      SetVST3ParamNormalized(id,GetParam(id)->GetNormalized());
#else
      InformHostOfParamChange(id,GetParam(id)->GetNormalized());
#endif
    }
#endif
    if (changed & (dessamp::fx::Changes{1} << dessamp::fx::Tune))
      SendParameterValueFromDelegate(FXParam(dessamp::fx::Tune),GetParam(FXParam(dessamp::fx::Tune))->GetNormalized(),true);
    const bool shared = GetParam(kFirstFXParam + int(dessamp::fx::SharedPedal))->Bool();
    if (!mDessPresetModified && dessamp::fx::MidiEditsPreset(changed, shared))
    {
      mDessPresetModified = true;
      _UpdateDessPresetUI();
    }
  }
  if (auto* ui = GetUI())
  {
    const auto values = _FXSettings();
    if (auto* panel = ui->GetControlWithTag(kCtrlTagFXPanel))
    {
      auto* fx = panel->As<DessAmpFXPanel>();
      fx->SetLive(mLive, !mSceneFile.empty());
      fx->Update(values, mFXHostTempo.load(std::memory_order_relaxed));
      const int learned = mLearningCC.load();
      if (learned >= 0 && mLearningCC.exchange(-1) == learned && !panel->IsHidden()) fx->AcceptCC(learned);
      if (panel->IsHidden()) mLearningCC.store(-1);
    }
    if (auto* button = ui->GetControlWithTag(kCtrlTagFXButton))
      button->As<DessAmpFXButton>()->Update(values);
  }
  if (auto* ui = GetUI())
    if (auto* panel = ui->GetControlWithTag(kCtrlTagTunerPanel); panel && !panel->IsHidden())
      panel->As<DessAmpTunerPanel>()->Update(mTuner);
  _UpdateInterfacePanel();
  std::string ampLoadError;
  std::string boostLoadError;
  std::string irLoadError;
  std::string ampBLoadError;
  {
    std::lock_guard<std::mutex> lock(mDSPLoadMutex);
    _ServiceDSPRequests();
    ampBLoadError.swap(mDeferredAmpBLoadError);
    ampLoadError.swap(mDeferredAmpLoadError);
    boostLoadError.swap(mDeferredBoostLoadError);
    irLoadError.swap(mDeferredIRLoadError);
  }

  const unsigned int playerDefaultsRequest = mPendingPlayerDefaultsRequest.exchange(0U, std::memory_order_acq_rel);
  if (playerDefaultsRequest != 0U && playerDefaultsRequest == mAmpLoadRequest.load(std::memory_order_acquire)
      && mPlayerModeTarget.load(std::memory_order_acquire))
  {
    // Publishing the selected model's defaults is not a player edit. Preserve
    // any genuine edit already made while the asynchronous model load finished.
    const bool presetWasModified = mDessPresetModified;
    for (int index = 0; index < kNumPlayerConditionParams; ++index)
      _SetParameterValueFromMainThread(
        kFirstPlayerConditionParam + index,
        mPendingPlayerDefaults[static_cast<std::size_t>(index)].load(std::memory_order_acquire));
    mDessPresetModified = presetWasModified;
    _UpdateDessPresetUI();
  }

  const unsigned int ampBDefaultsRequest = mPendingAmpBDefaultsRequest.exchange(0U, std::memory_order_acq_rel);
  if (ampBDefaultsRequest != 0U && ampBDefaultsRequest == mAmpBLoadRequest.load(std::memory_order_acquire))
  {
    const bool presetWasModified = mDessPresetModified;
    for (int index = 0; index < kNumPlayerConditionParams; ++index)
      _SetParameterValueFromMainThread(
        kFirstAmpBConditionParam + index,
        mPendingAmpBDefaults[static_cast<std::size_t>(index)].load(std::memory_order_acquire));
    mDessPresetModified = presetWasModified;
  }
  if (GetParam(kStereoMode)->Int() == 2 && _GetAmpBManifestPathSnapshot().GetLength() == 0)
    _EnsureAmpBSelection();
  const bool loadedB = mNewModelBLoadedInDSP.exchange(false, std::memory_order_acq_rel);
  const bool clearedB = mModelBCleared.exchange(false, std::memory_order_acq_rel);
  const bool stagedA = mStagedPlayerManifestUIChanged.exchange(false, std::memory_order_acq_rel);
  if (loadedB || clearedB || stagedA || !ampBLoadError.empty())
  {
    _UpdatePlayerControls();
    _UpdateStereoUI();
  }

  if (mStagedIRUIChanged.exchange(false, std::memory_order_acq_rel))
  {
    const WDL_String loadedPath = _GetIRPathSnapshot();
    if (GetUI() && GetUI()->GetControlWithTag(kCtrlTagIRFileBrowser) && loadedPath.GetLength() > 0)
      SendControlMsgFromDelegate(kCtrlTagIRFileBrowser, kMsgTagLoadedIR, loadedPath.GetLength(), loadedPath.Get());
  }

  {
    // Automatic disable fallbacks after a load error are not user preset edits.
    const bool presetWasModified = mDessPresetModified;
    if (mAmpDisableNotificationPending.exchange(false, std::memory_order_acq_rel))
      _SetParameterValueFromMainThread(kNAMActive, 0.0);
    if (mBoostDisableNotificationPending.exchange(false, std::memory_order_acq_rel))
      _SetParameterValueFromMainThread(kBoostActive, 0.0);
    if (mIRDisableNotificationPending.exchange(false, std::memory_order_acq_rel))
      _SetParameterValueFromMainThread(kIRToggle, 0.0);
    mDessPresetModified = presetWasModified;
  }

  // Never present modal UI while holding mDSPLoadMutex. Apart from avoiding
  // user-controlled loader stalls, this permits timer/modal-loop re-entry.
  if (auto* ui = GetUI())
  {
    if (!ampLoadError.empty())
    {
      if (auto* selector = ui->GetControlWithTag(kCtrlTagPlayerManifest))
      {
        const WDL_String requestedPath = _GetPlayerManifestPathSnapshot();
        std::error_code pathError;
        const bool missing = requestedPath.GetLength() > 0
                             && !std::filesystem::exists(std::filesystem::u8path(requestedPath.Get()), pathError);
        if (missing && !pathError)
          selector->As<DessAmpModelSelectorControl>()->SetMissing();
        else
          selector->As<DessAmpModelSelectorControl>()->SetError();
        if (!missing || pathError)
          _ShowMessageBox(ui, ampLoadError.c_str(), "Failed to load model!", kMB_OK);
      }
    }
    if (!boostLoadError.empty())
      _ShowMessageBox(ui, boostLoadError.c_str(), "Boost model unavailable", kMB_OK);
    if (!ampBLoadError.empty())
      _ShowMessageBox(ui, ampBLoadError.c_str(), "Amp B unavailable", kMB_OK);
    if (!irLoadError.empty())
    {
      if (ui->GetControlWithTag(kCtrlTagIRFileBrowser))
        SendControlMsgFromDelegate(kCtrlTagIRFileBrowser, kMsgTagLoadFailed);
      _ShowMessageBox(ui, irLoadError.c_str(), "Failed to load IR!", kMB_OK);
    }
  }

  mInputSender.TransmitData(*this);
  mOutputSender.TransmitData(*this);

  if (mNewModelLoadedInDSP.exchange(false, std::memory_order_acq_rel))
  {
    std::string preparedPath;
    {
      std::lock_guard<std::mutex> lock(mDSPLoadMutex);
      if (auto* model = mModel.load(std::memory_order_acquire))
        preparedPath = model->GetPreparedPath();
    }
    if (!preparedPath.empty())
      _SetNAMPath(preparedPath.c_str());
    _UpdateLatency();
    _SetInputGain();
    _SetOutputGain();
    if (mPlayerModeTarget.load(std::memory_order_acquire))
      _SyncDessPresetScopeToCurrentAmplifier();
    if (GetUI())
    {
      _UpdatePlayerControls();
      const WDL_String manifestPath = _GetPlayerManifestPathSnapshot();
      if (mPlayerModeTarget.load(std::memory_order_acquire) && manifestPath.GetLength()
          && GetUI()->GetControlWithTag(kCtrlTagPlayerManifest))
        SendControlMsgFromDelegate(
          kCtrlTagPlayerManifest, kMsgTagLoadedPlayerManifest, manifestPath.GetLength(), manifestPath.Get());
    }
  }
  if (mNewIRLoadedInDSP.exchange(false, std::memory_order_acq_rel))
  {
    const WDL_String loadedPath = _GetIRPathSnapshot();
    if (GetUI() && GetUI()->GetControlWithTag(kCtrlTagIRFileBrowser) && loadedPath.GetLength() > 0)
      SendControlMsgFromDelegate(kCtrlTagIRFileBrowser, kMsgTagLoadedIR, loadedPath.GetLength(), loadedPath.Get());
  }
  if (mModelCleared.exchange(false, std::memory_order_acq_rel))
  {
    _SetNAMPath("");
    _UpdateLatency();
    _SetInputGain();
    _SetOutputGain();
    if (auto* pGraphics = GetUI())
      _UpdatePlayerControls();
  }

  if (mNewBoostModelLoadedInDSP.exchange(false, std::memory_order_acq_rel))
  {
    std::string preparedPath;
    {
      std::lock_guard<std::mutex> lock(mDSPLoadMutex);
      if (auto* model = mBoostModel.load(std::memory_order_acquire))
      {
        preparedPath = model->GetPreparedPath();
        if (model->GetPreparedSelection() == kVerdantDriveIndex)
          mVerdantHasTone = model->NumGlobalParams() == 1;
      }
    }
    if (auto* ui = GetUI())
      if (auto* bank = ui->GetControlWithTag(kCtrlTagPlayerPreStage))
        bank->As<DessAmpPedalBank>()->SetHasTone(mVerdantHasTone.value_or(false));
    if (!preparedPath.empty())
    {
      _SetBoostNAMPath(preparedPath.c_str());
      const WDL_String loadedPath = _GetBoostNAMPathSnapshot();
      if (GetUI() && GetUI()->GetControlWithTag(kCtrlTagBoostModelFileBrowser))
        SendControlMsgFromDelegate(
          kCtrlTagBoostModelFileBrowser, kMsgTagLoadedBoostModel, loadedPath.GetLength(), loadedPath.Get());
    }
  }
  if (mBoostModelCleared.exchange(false, std::memory_order_acq_rel))
  {
    _SetBoostNAMPath("");
  }
  // Boost enable/disable changes the processing path independently of amp
  // adoption. Notify host PDC here, never from the realtime render callback.
  _UpdateLatency();
  if (auto* graphics = GetUI())
    if (auto* settings = graphics->GetControlWithTag(kCtrlTagSettingsBox))
      settings->As<DessAmpSettingsPanelControl>()->SetAudioStatus(GetSampleRate(), GetBlockSize(), GetLatency());

  if (mHostStateRepublishPending.exchange(false, std::memory_order_acq_rel))
    DirtyParametersFromUI();
}

bool NeuralAmpModeler::SerializeState(IByteChunk& chunk) const
{
  return _SerializePlayerState(chunk, false);
}

bool NeuralAmpModeler::_SerializePlayerState(IByteChunk& chunk, bool ampPreset) const
{
  // If this isn't here when unserializing, then we know we're dealing with something before v0.8.0.
  WDL_String header("###NeuralAmpModeler###"); // Don't change this!
  chunk.PutStr(header.Get());
  // Plugin version, so we can load legacy serialized states in the future!
  WDL_String version(PLUG_VERSION_STR);
  chunk.PutStr(version.Get());
  // The historical NAMPath slot is now the portable player-manifest path.
  // Fixed DessMetal amps still load from bundle resources and ignore it.
  std::optional<double> otherChannelGain;
  const WDL_String namPath = _GetPlayerManifestPathSnapshot(&otherChannelGain);
  const WDL_String irPath = _GetIRPathSnapshot();
  chunk.PutStr(namPath.Get());
  chunk.PutStr(irPath.Get()); // Still serialize IR path
  // The first 33 values keep the 0.2 layout byte-for-byte. Stereo and Amp B
  // values follow in a tagged extension so older readers' size checks for the
  // 0.2 layouts never match a partial interpretation.
  for (int i = 0; i < kFirstStereoParam; ++i)
  {
    const auto* param = GetParam(i);
    const bool reset = ampPreset && _IsRigParam(i);
    const double value = reset ? param->GetDefault() : param->Value();
    if (chunk.Put(&value) <= 0) return false;
  }
  if (otherChannelGain
      && (chunk.Put(&dessmetal::state::kOtherChannelGainTag) <= 0 || chunk.Put(&*otherChannelGain) <= 0))
    return false;
  const std::uint32_t count = static_cast<std::uint32_t>(kNumParams - kFirstStereoParam);
  if (chunk.Put(&dessmetal::state::kStereoExtensionTag) <= 0 || chunk.Put(&count) <= 0) return false;
  for (int i = kFirstStereoParam; i < kNumParams; ++i)
  {
    // Round AUValue (float) back to the same grid the DSP actually hears.
    const bool reserved = i >= kInterfaceGain && i < kInstrumentHeadroom;
    const double value = (reserved || (ampPreset && _IsRigParam(i))) ? GetParam(i)->GetDefault()
                         : i >= kFirstFXParam && IsStereoOrFXParam(i)
                           ? dessamp::fx::Constrain(FXIndex(i), GetParam(i)->Value())
                           : GetParam(i)->Value();
    if (chunk.Put(&value) <= 0) return false;
  }
  const WDL_String ampBPath = _GetAmpBManifestPathSnapshot();
  if (chunk.PutStr(ampBPath.Get())<=0) return false;
  const auto mapping=mMappings.save();
  if (!ampPreset && mapping!=dessamp::midi::Factory())
  {
    const uint32_t size=uint32_t(mapping.size());
    if (chunk.Put(&dessamp::midi::MapTag)<=0 || chunk.Put(&size)<=0) return false;
    for (const auto value : mapping) if (chunk.Put(&value)<=0) return false;
  }
  return true;
}

int NeuralAmpModeler::UnserializeState(const IByteChunk& chunk, int startPos)
{
  return _ReadPlayerState(chunk, startPos, false);
}

int NeuralAmpModeler::_ReadPlayerState(const IByteChunk& chunk, int startPos, bool ampPreset)
{
  try
  {
    // Look for the expected header. If it's there, then we'll know what to do.
    WDL_String header;
    int pos = GetBoundedChunkString(chunk, header, startPos, 64);
    if (pos < 0)
      return -1;

    const char* kExpectedHeader = "###NeuralAmpModeler###";
    if (strcmp(header.Get(), kExpectedHeader) == 0)
      return _UnserializeStateWithKnownVersion(chunk, pos, ampPreset);
    return _UnserializeStateWithUnknownVersion(chunk, startPos, ampPreset);
  }
  catch (const std::exception& e)
  {
    std::cerr << "Ignoring invalid DessAmp preset state: " << e.what() << std::endl;
    return -1;
  }
}


void NeuralAmpModeler::_ShowTuner(bool open)
{
  if (auto* ui = GetUI())
    if (auto* panel = ui->GetControlWithTag(kCtrlTagTunerPanel))
    {
      mTuner.Enable(open);
      panel->As<DessAmpTunerPanel>()->Clear();
      panel->Hide(!open);
      ui->SetAllControlsDirty();
    }
}

void NeuralAmpModeler::OnUIClose()
{
  _ClearInterfaceUndo();
  mBend.touch.store(false);
  mLearningCC.store(-1);
#if defined(OS_MAC) || defined(OS_IOS)
  if (mCancelTonePicker) { mCancelTonePicker(); mCancelTonePicker = {}; }
#endif
  _SaveStandaloneRig(true);
  _FinishRigChange(RigChangeChoice::KeepEditing);
  _ShowTuner(false);
  mTuner.Enable(false);
  Plugin::OnUIClose();
}

void NeuralAmpModeler::OnUIOpen()
{
  Plugin::OnUIOpen();
  _SyncDessPresetScopeToCurrentAmplifier();
  _UpdatePlayerModeUI();
  _UpdateDessPresetUI();

  // Map the historical five-state host parameter onto the four distinct
  // visible models. State 3 remains a legacy alias for the red capture.
  if (auto* ampModelControl = GetUI()->GetControlWithTag(kCtrlTagAmpModel))
  {
    const int modelIndex = GetParam(kAmpModel)->Int();
    ampModelControl->SetValueFromDelegate(GetVisibleAmpModelValue(modelIndex));
  }

  // Note: Model file browser control was removed in favor of amp model selector
  const WDL_String irPath = _GetIRPathSnapshot();
  if (irPath.GetLength() && GetUI()->GetControlWithTag(kCtrlTagIRFileBrowser))
  {
    SendControlMsgFromDelegate(kCtrlTagIRFileBrowser, kMsgTagLoadedIR, irPath.GetLength(), irPath.Get());
    if (mIR.load(std::memory_order_acquire) == nullptr && mPendingIR.load(std::memory_order_acquire) == nullptr
        && mHandledIRLoadRequest.load(std::memory_order_acquire) == mIRLoadRequest.load(std::memory_order_acquire))
      SendControlMsgFromDelegate(kCtrlTagIRFileBrowser, kMsgTagLoadFailed);
  }

  if (mModel.load(std::memory_order_acquire) != nullptr)
  {
    _UpdatePlayerControls();
  }

  const WDL_String playerManifestPath = _GetPlayerManifestPathSnapshot();
  if (playerManifestPath.GetLength() && GetUI()->GetControlWithTag(kCtrlTagPlayerManifest))
    SendControlMsgFromDelegate(
      kCtrlTagPlayerManifest, kMsgTagLoadedPlayerManifest, playerManifestPath.GetLength(), playerManifestPath.Get());

  const WDL_String boostPath = _GetBoostNAMPathSnapshot();
  if (boostPath.GetLength() && GetUI()->GetControlWithTag(kCtrlTagBoostModelFileBrowser))
  {
    SendControlMsgFromDelegate(
      kCtrlTagBoostModelFileBrowser, kMsgTagLoadedBoostModel, boostPath.GetLength(), boostPath.Get());
    if (mBoostModel.load(std::memory_order_acquire) == nullptr
        && mPendingBoostModel.load(std::memory_order_acquire) == nullptr)
      SendControlMsgFromDelegate(kCtrlTagBoostModelFileBrowser, kMsgTagLoadFailed);
  }
}

void NeuralAmpModeler::OnParamChange(int paramIdx)
{
  if (paramIdx == FXParam(dessamp::fx::BendOn) && !GetParam(paramIdx)->Bool()) mBend.Clear();
  if (paramIdx >= kFirstPlayerConditionParam && paramIdx < kFirstPlayerConditionParam + kNumPlayerConditionParams)
  {
    const auto conditionIndex = static_cast<std::size_t>(paramIdx - kFirstPlayerConditionParam);
    mPlayerConditionTargets[conditionIndex].store(
      std::clamp(GetParam(paramIdx)->Value() / 100.0, 0.0, 1.0), std::memory_order_release);
    return;
  }
  if (paramIdx >= kFirstAmpBConditionParam && paramIdx < kFirstAmpBConditionParam + kNumPlayerConditionParams)
  {
    const auto conditionIndex = static_cast<std::size_t>(paramIdx - kFirstAmpBConditionParam);
    mAmpBConditionTargets[conditionIndex].store(
      std::clamp(GetParam(paramIdx)->Value() / 100.0, 0.0, 1.0), std::memory_order_release);
    return;
  }

  switch (paramIdx)
  {
    case kStereoMode:
    {
      const int mode = std::clamp(GetParam(kStereoMode)->Int(), 0, 2);
      const int previous = mStereoModeTarget.exchange(mode, std::memory_order_acq_rel);
      // Amp B is loaded only while Dual is on and released when it is off.
      if ((previous == 2) != (mode == 2))
        mAmpBLoadRequest.fetch_add(1, std::memory_order_release);
      break;
    }
    case kStereoDelay: mStereoDelayTarget.store(GetParam(paramIdx)->Value(), std::memory_order_release); break;
    case kStereoHumanize:
      mStereoHumanizeTarget.store(GetParam(paramIdx)->Value() / 100.0, std::memory_order_release);
      break;
    case kStereoWidth: mStereoWidthTarget.store(GetParam(paramIdx)->Value() / 100.0, std::memory_order_release); break;
    case kStereoMix: mStereoMixTarget.store(GetParam(paramIdx)->Value() / 100.0, std::memory_order_release); break;
    // Load model when amp model changes
    case kAmpModel:
    {
      int ampModelInt = GetParam(kAmpModel)->Int();
      mAmpModelIdx = ampModelInt; // Update atomic index for audio thread
      mAmpRetryNeeded.store(false, std::memory_order_release);

      // Parameter callbacks may execute on the render thread. Loading is
      // coalesced and performed from OnIdle(); this callback remains wait-free.
      mAmpLoadRequest.fetch_add(1, std::memory_order_release);

      break;
    }
    case kGain:
    {
      double gainVal = GetParam(kGain)->Value();
      // Direct mapping: knob 2 = param 0.2, knob 8 = param 0.8 (matches training data)
      // Clamp to training range [0.2, 0.8] to avoid extrapolation
      mTargetGain.store(std::clamp(gainVal / 10.0, 0.2, 0.8), std::memory_order_relaxed);
      break;
    }
    case kPlayerMode:
    {
      mPlayerModeTarget.store(GetParam(kPlayerMode)->Bool(), std::memory_order_release);
      mAmpRetryNeeded.store(false, std::memory_order_release);
      mApplyPlayerDefaultsRequest.store(0U, std::memory_order_release);
      mAmpLoadRequest.fetch_add(1, std::memory_order_release);
      break;
    }
    case kBoostModel:
    {
      mBoostModelIdx.store(GetParam(kBoostModel)->Int(), std::memory_order_release);
      if (mBoostActiveTarget.load(std::memory_order_acquire))
        mBoostLoadRequest.fetch_add(1, std::memory_order_release);
      break;
    }
    case kBoostActive:
    {
      mBoostActiveTarget.store(!_UsesCircuitReference() && GetParam(kBoostActive)->Bool(), std::memory_order_release);
      mBoostLoadRequest.fetch_add(1, std::memory_order_release);
      break;
    }
    case kNAMActive:
    {
      const bool active = GetParam(kNAMActive)->Bool();
      mAmpActiveTarget.store(active, std::memory_order_release);
      // Ordinary bypass automation never reloads. Only a user attempt to
      // recover from a prior verified load failure schedules another load.
      if (active && mAmpRetryNeeded.exchange(false, std::memory_order_acq_rel))
        mAmpLoadRequest.fetch_add(1, std::memory_order_release);
      _SetInputGain();
      _SetOutputGain();
      break;
    }
    case kIRToggle:
    {
      mIRActiveTarget.store(GetParam(kIRToggle)->Bool(), std::memory_order_release);
      mIRLoadRequest.fetch_add(1, std::memory_order_release);
      break;
    }

    // A head change updates the internal voicing, never a host control.
    case kVantaChannel:
    case kInstrumentHeadroom:
    case kCalibrateInput:
    case kInputCalibrationLevel:
    case kInputLevel: _SetInputGain(); break;
    // Changes to the output gain
    case kOutputLevel: _SetOutputGain(); break;
    case kOutputMode:
      _SetOutputGain();
      break;
    // Tone stack:
    case kToneBass: mToneBassTarget.store(GetParam(paramIdx)->Value(), std::memory_order_release); break;
    case kToneMid: mToneMidTarget.store(GetParam(paramIdx)->Value(), std::memory_order_release); break;
    case kToneTreble: mToneTrebleTarget.store(GetParam(paramIdx)->Value(), std::memory_order_release); break;
    default: break;
  }
}

void NeuralAmpModeler::OnParamChangeUI(int paramIdx, EParamSource source)
{
  if (!mApplyingScene && !_IsRigParam(paramIdx) && (source == EParamSource::kUI || source == EParamSource::kHost))
  {
    mDessPresetModified = true;
    _UpdateDessPresetUI();
  }
  if (auto pGraphics = GetUI())
  {
    bool active = GetParam(paramIdx)->Bool();

    switch (paramIdx)
    {
      case kVantaChannel:
        if (auto* picker = pGraphics->GetControlWithTag(kCtrlTagPlayerManifest)) picker->SetDirty(false);
        [[fallthrough]];
      case kNAMActive: _UpdateVantaUI(); break;
      case kMicRadius:
      case kMicDistance:
      case kCabLowOn:
      case kCabLow:
      case kCabHighOn:
      case kCabHigh:
        if (auto* cab = pGraphics->GetControlWithTag(kCtrlTagIRFileBrowser)) cab->SetDirty(false);
        break;
      case kNoiseGateActive:
        if (auto* gate = pGraphics->GetControlWithTag(kCtrlTagPlayerGateKnob)) gate->SetDirty(false);
        // Keep threshold editable while bypassed so the next engage is
        // predictable, and so the persistent strip and PRE mirror agree.
        break;
      case kEQActive:
        pGraphics->ForControlInGroup("EQ_KNOBS", [active](IControl* pControl) { pControl->SetDisabled(!active); });
        break;
      case kBoostActive:
        // Drive settings remain editable while bypassed.
        break;
      case kIRToggle:
        _UpdateVantaUI();
        if (auto* cabinet = pGraphics->GetControlWithTag(kCtrlTagIRFileBrowser))
          cabinet->SetDirty(false);
        break;
      case kPlayerMode: _UpdatePlayerModeUI(); break;
      case kStereoMode:
        if (auto* delay = pGraphics->GetControlWithTag(vanta_ui::kDoubleTime)) delay->SetDirty(false);
        _EnsureAmpBSelection();
        _UpdateStereoUI();
        break;
      case kStereoWidth:
      case kStereoMix:
        if (auto* panel = pGraphics->GetControlWithTag(kCtrlTagStereoPanel))
          panel->As<DessAmpStereoPanel>()->SetBalance(
            GetParam(kStereoWidth)->Value() / 100.0, GetParam(kStereoMix)->Value() / 100.0);
        break;
      case kAmpModel:
        // The historical selector remains host-compatible but is intentionally
        // absent from the independent conditioned-player UI.
        break;

      default: break;
    }

    const int morphConditionIndex = mPlayerMorphConditionIndex.load(std::memory_order_acquire);
    if (morphConditionIndex >= 0 && morphConditionIndex < kNumPlayerConditionParams
        && paramIdx == mMorphConditionBase + morphConditionIndex)
    {
      if (auto* head = pGraphics->GetControlWithTag(kCtrlTagPlayerHead))
        head->As<DessAmpHeadControl>()->SetMorphValue(GetParam(paramIdx)->GetNormalized());
    }
  }
}

bool NeuralAmpModeler::OnMessage(int msgTag, int ctrlTag, int dataSize, const void* pData)
{
  switch (msgTag)
  {
    case kMsgTagClearModel:
      mAmpActiveTarget.store(false, std::memory_order_release);
      _SetParameterValueFromMainThread(kNAMActive, 0.0);
      mHandledAmpLoadRequest.store(
        mAmpLoadRequest.fetch_add(1, std::memory_order_acq_rel) + 1, std::memory_order_release);
      delete mPendingModel.exchange(nullptr, std::memory_order_acq_rel);
      mShouldRemoveModel = true;
      return true;
    case kMsgTagClearIR:
      mIRActiveTarget.store(false, std::memory_order_release);
      _SetParameterValueFromMainThread(kIRToggle, 0.0);
      {
        std::lock_guard<std::mutex> lock(mPathMutex);
        mPickedIR.reset();
        mIRPath.Set("");
        mHandledIRLoadRequest.store(mIRLoadRequest.load(std::memory_order_acquire), std::memory_order_release);
      }
      delete mPendingIR.exchange(nullptr, std::memory_order_acq_rel);
      mShouldRemoveIR = true;
      return true;
    case kMsgTagClearBoostModel:
      mBoostActiveTarget.store(false, std::memory_order_release);
      _SetParameterValueFromMainThread(kBoostActive, 0.0);
      mHandledBoostLoadRequest.store(mBoostLoadRequest.load(std::memory_order_acquire), std::memory_order_release);
      delete mPendingBoostModel.exchange(nullptr, std::memory_order_acq_rel);
      mShouldRemoveBoostModel = true;
      return true;
    case kMsgTagClearPlayerManifest:
      _SetPlayerManifestPath("");
      mApplyPlayerDefaultsRequest.store(0U, std::memory_order_release);
      _SetParameterValueFromMainThread(kPlayerMode, 0.0);
      _UpdatePlayerModeUI();
      return true;
    case kMsgTagOpenDocument:
      if (pData != nullptr && dataSize > 0)
      {
        std::string docPath(static_cast<const char*>(pData), static_cast<size_t>(dataSize));
        while (!docPath.empty() && docPath.back() == '\0')
          docPath.pop_back();
        if (!docPath.empty())
        {
          _LoadCustomAmplifier(std::filesystem::u8path(docPath));
          return true;
        }
      }
      return false;
    case kMsgTagHighlightColor:
    {
      if (pData == nullptr || dataSize <= 0 || dataSize > 32)
        return false;
      std::string colorCode(static_cast<const char*>(pData), static_cast<size_t>(dataSize));
      if (!colorCode.empty() && colorCode.back() == '\0')
        colorCode.pop_back();
      if (colorCode.empty())
        return false;
      mHighLightColor.Set(colorCode.c_str());

      if (GetUI())
      {
        GetUI()->ForStandardControlsFunc([&](IControl* pControl) {
          if (auto* pVectorBase = pControl->As<IVectorBase>())
          {
            IColor color = IColor::FromColorCodeStr(mHighLightColor.Get());

            pVectorBase->SetColor(kX1, color);
            pVectorBase->SetColor(kPR, color.WithOpacity(0.3f));
            pVectorBase->SetColor(kFR, color.WithOpacity(0.4f));
            pVectorBase->SetColor(kX3, color.WithContrast(0.1f));
          }
          pControl->GetUI()->SetAllControlsDirty();
        });
      }

      return true;
    }
    default: return false;
  }
}

// Private methods ============================================================


#include "PresetAndCatalog.inl"
#include "DspStaging.inl"
#include "PlayerEditorUI.inl"
#include "VantaEditor.inl"
#include "LiveScenes.inl"
#include "Unserialization.cpp"
