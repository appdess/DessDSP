// Standalone rig persistence, responsive editor bindings, interface gain, latency, and meters.
// Included into NeuralAmpModeler.cpp so all platform project targets build it uniformly.

NeuralAmpModeler::Calibration NeuralAmpModeler::_Calibration() const
{
  Calibration data{};
  for (int i=0; i<int(data.size()); ++i)
    data[i]=int(GetParam(FXParam(dessamp::fx::PitchCC+i))->Value());
  return data;
}

bool NeuralAmpModeler::_IsRigParam(int param)
{
  if (param >= kInterfaceGain && param < kNumParams) return true;
  if (param>=FXParam(dessamp::fx::PitchCC) && param<=FXParam(dessamp::fx::Invert)) return true;
  return std::find(kRigParams.begin(), kRigParams.end(), param) != kRigParams.end();
}

std::array<double, NeuralAmpModeler::kRigParams.size()> NeuralAmpModeler::_RigValues() const
{
  std::array<double, kRigParams.size()> values{};
  for (size_t i = 0; i < values.size(); ++i)
    values[i] = GetParam(kRigParams[i])->Value();
  return values;
}

void NeuralAmpModeler::_LoadStandaloneRig()
{
#if defined(OS_IOS)
  // The iOS app hosts its own AUv3 code in process. Other AU hosts keep
  // separate instance state in their projects and must never write app prefs.
  const auto bundle = CFBundleGetMainBundle();
  const auto id = bundle ? CFBundleGetIdentifier(bundle) : nullptr;
  if (!id || !CFEqual(id, CFSTR("com.dessdynamics.dessamp"))) return;
#elif !defined(APP_API)
  return;
#endif
  mLastCalibration = _Calibration();
  mRigSettingsFile = mDessPresetRootDirectory.parent_path() / "rig-settings.json";
  mLastRigValues = _RigValues();
  std::error_code ec;
  if (!std::filesystem::is_regular_file(mRigSettingsFile, ec)
      || std::filesystem::file_size(mRigSettingsFile, ec) > 4096 || ec) return;
  try
  {
    std::ifstream input(mRigSettingsFile);
    const auto doc = nlohmann::json::parse(input);
    if (doc.at("version") != 1) return;
    auto values = mLastRigValues;
    for (size_t i = 0; i < values.size(); ++i)
    {
      const auto* param = GetParam(kRigParams[i]);
      // RC 2 and older rigs keep the shared Input at its saved value.
      if (kRigParams[i] == kInstrumentHeadroom && !doc.at("rig").contains(kHeadroomName)) continue;
      const auto value = doc.at("rig").at(param->GetName()).get<double>();
      if (!std::isfinite(value) || value < param->GetMin() || value > param->GetMax()) return;
      values[i] = value;
    }
    for (size_t i = 0; i < values.size(); ++i) GetParam(kRigParams[i])->Set(values[i]);
    mLastRigValues = _RigValues();
    // Only the shared visible trim survives. Older optional fields are ignored.
    if (!doc.contains("customAmp")) GetParam(kCalibrateInput)->Set(0.);
    // Controller setup follows the player's rig across preset changes.
    if (doc.contains("midi") && doc.contains("expression"))
    {
      const auto& map=doc.at("midi");
      const auto& expression=doc.at("expression");
      auto state=dessamp::midi::Factory();
      auto cal=mLastCalibration;
      if (!map.is_array() || map.empty() || !expression.is_array() || expression.size()!=cal.size()) return;
      // The retired cabinet switch added one binding in a development rig.
      // An all-inherited map is unambiguous. Never shift custom assignments.
      if (map.size() > state.size() && (map.size() != state.size()+1 ||
          !std::all_of(map.begin()+1, map.end(), [](const auto& v) {
            return v.is_number_integer() && v == dessamp::midi::Inherit;
          }))) return;
      for (size_t i=0; i<std::min(map.size(), state.size()); ++i)
      {
        if (!map[i].is_number_integer() || map[i]<0 || map[i]>255) return;
        state[i]=map[i].get<uint16_t>();
      }
      if (!dessamp::midi::Valid(state)) return;
      for (int i=0; i<int(cal.size()); ++i)
      {
        const auto& spec=dessamp::fx::controls[dessamp::fx::PitchCC+i];
        if (!expression[i].is_number_integer() || expression[i]<spec.low || expression[i]>spec.high) return;
        cal[i]=expression[i].get<int>();
      }
      mLastCalibration=cal;
      mLastMappings=state;
      for (int i=0; i<int(cal.size()); ++i) GetParam(FXParam(dessamp::fx::PitchCC+i))->Set(cal[i]);
      mMappings.restore(state);
    }
    if (doc.contains("sharedPedal") && doc["sharedPedal"].is_boolean())
    {
      mLastSharedPedal = doc.at("sharedPedal").get<bool>();
      GetParam(FXParam(dessamp::fx::SharedPedal))->Set(mLastSharedPedal ? 1.0 : 0.0);
    }
    _SetInputGain();
    _SetOutputGain();
    if (doc.contains("customAmp") && doc["customAmp"].is_string())
    {
      mLastRigAmpID = doc["customAmp"].get<std::string>();
      auto amp = nam::player::RestoreDessPackage(mRigSettingsFile.parent_path() / "Amplifiers", mLastRigAmpID);
      mLastCustomAmpPath = amp.manifest.manifest_path;
      mImportedAmp = std::make_unique<nam::player::ImportedAmplifier>(std::move(amp));
    }
  }
  catch (const std::exception& e) { std::cerr << "Ignoring invalid DessAmp rig settings: " << e.what() << '\n'; }
}

// Called by the UI timer and editor close, never by the render callback.
void NeuralAmpModeler::_SaveStandaloneRig(bool flush)
{
  if (mRigSettingsFile.empty()) return;
  const auto now = std::chrono::steady_clock::now();
  if (!flush && now < mNextRigSave) return;
  mNextRigSave = now + std::chrono::milliseconds(150);
  const auto values = _RigValues();
  std::string ampID;
  const auto current = std::filesystem::u8path(_GetPlayerManifestPathSnapshot().Get());
  if (current.extension() == ".dess" && current.parent_path() == mRigSettingsFile.parent_path() / "Amplifiers")
  {
    const auto id = current.stem().u8string();
    if (id.size() == 64 && id.find_first_not_of("0123456789abcdef") == std::string::npos) ampID = id;
  }
  const bool sharedPedal = GetParam(FXParam(dessamp::fx::SharedPedal))->Bool();
  const auto mapping=mMappings.save();
  const auto calibration=_Calibration();
  if (values==mLastRigValues && ampID==mLastRigAmpID && sharedPedal==mLastSharedPedal
      && mapping==mLastMappings && calibration==mLastCalibration) return;
  nlohmann::json doc{{"version", 1}, {"sharedPedal", sharedPedal}};
  doc["midi"]=mapping;
  doc["expression"]=calibration;
  if (!ampID.empty()) doc["customAmp"] = ampID;
  for (size_t i = 0; i < values.size(); ++i) doc["rig"][GetParam(kRigParams[i])->GetName()] = values[i];
  std::error_code ec;
  std::filesystem::create_directories(mRigSettingsFile.parent_path(), ec);
  if (ec) return;
  auto temp = mRigSettingsFile;
  temp += ".tmp-" + std::to_string(now.time_since_epoch().count());
  std::ofstream output(temp, std::ios::trunc);
  output << doc.dump() << '\n';
  output.close();
  if (output) std::filesystem::rename(temp, mRigSettingsFile, ec);
  if (!output || ec) std::filesystem::remove(temp, ec);
  else
  {
    mLastRigValues = values;
    mLastCalibration=calibration;
    mLastMappings=mapping;
    mLastSharedPedal = sharedPedal;
    mLastRigAmpID = ampID;
  }
}

void NeuralAmpModeler::_SetParameterValueFromMainThread(const int paramIdx, const double normalizedValue)
{
  // OnIdle is a non-render thread. Bracket programmatic corrections as a
  // complete host gesture so AU/VST3 generic controls and automation receive
  // the same value used by the DSP and custom editor.
  BeginInformHostOfParamChangeFromUI(paramIdx);
  SetParameterValue(paramIdx, normalizedValue);
  EndInformHostOfParamChangeFromUI(paramIdx);
  SendParameterValueFromDelegate(paramIdx, normalizedValue, true);
}

void NeuralAmpModeler::_UpdatePlayerControls()
{
  _UpdateVantaUI();
  return;
  auto* graphics = GetUI();
  if (graphics == nullptr)
    return;

  const bool editB = _EditingAmpB();
  // Knobs and switches edit side A's or Amp B's host parameters.
  const int conditionBase = editB ? kFirstAmpBConditionParam : kFirstPlayerConditionParam;
  mMorphConditionBase = conditionBase;
  const bool playerMode = editB || mPlayerModeTarget.load(std::memory_order_acquire);
  nam::player::Manifest activeManifest;
  bool haveManifest = false;
  bool waitingForReplacement = false;
  const bool hasSelection =
    editB ? _GetAmpBManifestPathSnapshot().GetLength() > 0 : _GetPlayerManifestPathSnapshot().GetLength() > 0;
  if (editB)
  {
    std::lock_guard<std::mutex> lock(mDSPLoadMutex);
    if (auto* modelB = mModelB.load(std::memory_order_acquire))
      if (modelB->GetPlayerManifest() != nullptr
          && modelB->GetPreparedEpoch() == mAudioConfigEpoch.load(std::memory_order_acquire))
      {
        activeManifest = *modelB->GetPlayerManifest();
        haveManifest = true;
        waitingForReplacement = modelB->GetPreparedRequestToken() != mAmpBLoadRequest.load(std::memory_order_acquire);
      }
  }
  else if (playerMode)
  {
    std::lock_guard<std::mutex> lock(mDSPLoadMutex);
    if (auto* model = mModel.load(std::memory_order_acquire))
    {
      if (model->IsPreparedPlayerMode() && model->GetPlayerManifest() != nullptr
          && model->GetPreparedRequestToken() == mAmpLoadRequest.load(std::memory_order_acquire)
          && model->GetPreparedSelection() == mAmpModelIdx.load(std::memory_order_acquire)
          && model->GetPreparedEpoch() == mAudioConfigEpoch.load(std::memory_order_acquire))
      {
        activeManifest = *model->GetPlayerManifest();
        haveManifest = true;
      }
    }
    if (!haveManifest && mStagedPlayerManifestForUI != nullptr
        && mStagedPlayerManifestRequest == mAmpLoadRequest.load(std::memory_order_acquire)
        && mStagedPlayerManifestSelection == mAmpModelIdx.load(std::memory_order_acquire)
        && mStagedPlayerManifestEpoch == mAudioConfigEpoch.load(std::memory_order_acquire))
    {
      activeManifest = *mStagedPlayerManifestForUI;
      haveManifest = true;
    }
    // A selection invalidates the old token before the next package has
    // finished loading. Keep the last validated face on screen until the
    // replacement is ready; it must never become the CUSTOM chooser.
    if (!haveManifest && hasSelection && mStagedPlayerManifestForUI &&
        !(mHandledAmpLoadRequest.load() == mAmpLoadRequest.load() && mAmpRetryNeeded.load()))
    {
      activeManifest = *mStagedPlayerManifestForUI;
      haveManifest = true;
      waitingForReplacement = true;
    }
  }

  const int conditionCount = playerMode && haveManifest
                               ? std::clamp(activeManifest.PlayerParameterCount(), 0, kNumPlayerConditionParams)
                               : 0;

  if (!editB && !waitingForReplacement)
  {
    mLiveGain = -1;
    for (const auto& control : activeManifest.controls)
      if (!control.IsSwitch() && (control.id == "gain" || control.id == "lead_gain" || control.id == "amp_gain"
          || control.id == "primary_gain" || control.id == "preamp_gain"))
      {
        mLiveGain = control.model_parameter_index;
        break;
      }
  }
  const auto normalizeArtifactCode = [](const std::string& rawID) {
    std::string code;
    for (const unsigned char character : rawID)
    {
      if (std::isalnum(character))
        code.push_back(static_cast<char>(std::toupper(character)));
      if (code.size() == 8U)
        break;
    }
    return code;
  };
  const std::string artifactCode = playerMode && haveManifest ? normalizeArtifactCode(activeManifest.artifact_id) : "";
  const auto shellIdentity = playerMode && haveManifest
                               ? dessamp::player::ResolveHeadShellIdentity(
                                   activeManifest.head_shell_style, activeManifest.morph.enabled, artifactCode)
                               : dessamp::player::HeadShellIdentity::Generic;
  const bool forgeShell = shellIdentity == dessamp::player::HeadShellIdentity::Forge;
  const bool fireShell = shellIdentity == dessamp::player::HeadShellIdentity::Fire;
  const bool redlineShell = shellIdentity == dessamp::player::HeadShellIdentity::Redline;
  const auto morphPresentation = dessamp::player::ResolveMorphPresentation(
    shellIdentity, activeManifest.morph.enabled, activeManifest.global_condition_size,
    activeManifest.morph.from_label, activeManifest.morph.to_label, activeManifest.controls,
    activeManifest.global_condition_size + activeManifest.morph.global_condition_size);
  const bool customHead = haveManifest && std::none_of(mBundledAmplifierPaths.begin(), mBundledAmplifierPaths.end(),
    [&](const std::string& path) { return activeManifest.manifest_path == std::filesystem::u8path(path); });
  const auto voices = dessamp::player::FactoryVoices(activeManifest.product_family);
  const bool voiceSelector = !customHead && *voices.left
                          && !_BundledAmplifierVariantPath(activeManifest.product_family, voices.left).empty()
                          && !_BundledAmplifierVariantPath(activeManifest.product_family, voices.right).empty();
  const auto dualVoices = dessamp::player::FactoryDualVoices(activeManifest.product_family);
  const bool dualVoiceSelector =
    !customHead && !voiceSelector && *dualVoices.left.left
    && !_BundledAmplifierVariantPath(activeManifest.product_family,
                                     std::string(dualVoices.left.left) + "-" + dualVoices.right.left).empty()
    && !_BundledAmplifierVariantPath(activeManifest.product_family,
                                     std::string(dualVoices.left.left) + "-" + dualVoices.right.right).empty()
    && !_BundledAmplifierVariantPath(activeManifest.product_family,
                                     std::string(dualVoices.left.right) + "-" + dualVoices.right.left).empty()
    && !_BundledAmplifierVariantPath(activeManifest.product_family,
                                     std::string(dualVoices.left.right) + "-" + dualVoices.right.right).empty();
  const auto dualSplit = dessamp::player::SplitDualVariant(activeManifest.product_variant);
  const std::string activeLeftVariant =
    dualVoiceSelector
      ? std::string(dualSplit.first.empty() ? dualVoices.left.left : dualSplit.first)
      : std::string{};
  const std::string activeRightVariant =
    dualVoiceSelector
      ? std::string(dualSplit.second.empty() ? dualVoices.right.left : dualSplit.second)
      : std::string{};
  const auto channelGlowColor = [](const std::string& variant, const IColor fallback) -> IColor {
    if (variant == "green") return IColor(255, 94, 215, 132);
    if (variant == "blue") return IColor(255, 110, 182, 255);
    if (variant == "red") return DessAmpUI::AccentHot;
    return fallback;
  };
  const IColor morphLeftColor =
    dualVoiceSelector ? channelGlowColor(activeLeftVariant, DessAmpUI::AccentHot) : DessAmpUI::AccentHot;
  const IColor morphRightColor =
    dualVoiceSelector ? channelGlowColor(activeRightVariant, DessAmpUI::MorphBrit) : DessAmpUI::MorphBrit;
  const std::string dualVoiceLabel =
    dualVoiceSelector
      ? std::string(activeLeftVariant == dualVoices.left.right ? dualVoices.left.rightLabel : dualVoices.left.leftLabel)
          + " / "
          + (activeRightVariant == dualVoices.right.right ? dualVoices.right.rightLabel : dualVoices.right.leftLabel)
      : std::string{};
  const std::string voiceLabel =
    dualVoiceSelector
      ? dualVoiceLabel
      : std::string(activeManifest.product_variant == voices.right ? voices.rightLabel : voices.leftLabel);
  const char* headName = dessamp::player::FactoryHeadName(shellIdentity);
  const std::string resolvedShellStyle = forgeShell
                                           ? "forge-streamlined-v1"
                                           : fireShell ? "fire-chrome-v1"
                                                       : playerMode && haveManifest ? activeManifest.head_shell_style
                                                                                   : "studio-black-v1";

  if (auto* head = graphics->GetControlWithTag(kCtrlTagPlayerHead))
  {
    auto* headControl = head->As<DessAmpHeadControl>();
#if defined(OS_MAC) || defined(OS_IOS)
    const bool tone = customHead && activeManifest.artifact_id.rfind("tone3000-", 0) == 0;
    if (tone && mToneLabelPath != activeManifest.manifest_path)
    {
      const auto entry = dessamp::ReadTone3000Entry(activeManifest.manifest_path);
      mToneLabelPath = activeManifest.manifest_path;
      mToneLabel = entry.title.empty() ? activeManifest.name : entry.title;
      mToneCreator = entry.creator;
    }
    headControl->SetCapture(tone ? mToneLabel : "", tone ? activeManifest.name : "", tone ? mToneCreator : "");
#endif
    headControl->SetShellStyle(resolvedShellStyle.c_str());
    const int morphConditionIndex = playerMode && haveManifest && morphPresentation.IsEnabled()
                                      ? morphPresentation.conditionIndex
                                      : -1;
    mPlayerMorphConditionIndex.store(morphConditionIndex, std::memory_order_release);
    const bool showMorph = morphConditionIndex >= 0 && morphConditionIndex < conditionCount;
    headControl->SetMorphPresentation(
      showMorph, showMorph ? GetParam(conditionBase + morphConditionIndex)->GetNormalized() : 0.5,
      showMorph ? morphPresentation.fromLabel.data() : "GER",
      showMorph ? morphPresentation.toLabel.data() : "BRIT",
      morphLeftColor, morphRightColor);
    headControl->SetSubtitle(editB ? (customHead ? "AMP B  /  CUSTOM" : (std::string("AMP B  /  ") + headName).c_str())
                                   : (customHead ? "C U S T O M" : headName));
  }
  else
    mPlayerMorphConditionIndex.store(-1, std::memory_order_release);

  const auto normalizeControlID = [](std::string id) {
    std::transform(
      id.begin(), id.end(), id.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return id;
  };
  const auto isLeadOnlyHiddenControl = [&normalizeControlID](const std::string& rawID) {
    const std::string id = normalizeControlID(rawID);
    return id == "amp_gain_1" || id == "gain_1" || id == "gain1" || id == "clean_gain" || id == "clean_lead"
           || id == "clean_lead_channel" || id == "channel";
  };
  const auto visualRankForID = [&normalizeControlID](const std::string& rawID, const int fallback) {
    const std::string id = normalizeControlID(rawID);
    if (id == "amp_gain_2" || id == "gain_2" || id == "gain2" || id == "lead_gain")
      return 0;
    if (id == "fifty_gain" || id == "primary_gain")
      return 5;
    if (id == "bright" || id == "amp_bright")
      return 10;
    if (id == "bottom" || id == "amp_bottom" || id == "depth" || id == "resonance")
      return 20;
    if (id == "amp_bass" || id == "bass")
      return 30;
    if (id == "amp_middle" || id == "middle" || id == "mid")
      return 40;
    if (id == "amp_treble" || id == "treble")
      return 50;
    if (id == "amp_mvc" || id == "mvc" || id == "master" || id == "lead_volume")
      return 55;
    if (id == "morph")
      return 60;
    if (id == "mid_boost" || id == "midboost" || id == "amp_mid_boost")
      return 70;
    if (id == "shade_gain" || id == "secondary_gain")
      return 75;
    if (id == "amp_presence" || id == "presence")
      return 80;
    return 100 + fallback;
  };
  const auto displayLabelForID = [&normalizeControlID](const nam::player::Control& definition) {
    const std::string id = normalizeControlID(definition.id);
    if (id == "amp_gain_2" || id == "gain_2" || id == "gain2" || id == "lead_gain")
      return std::string("Lead Gain");
    if (id == "amp_bass" || id == "bass")
      return std::string("Bass");
    if (id == "amp_middle" || id == "middle" || id == "mid")
      return std::string("Middle");
    if (id == "amp_treble" || id == "treble")
      return std::string("Treble");
    if (id == "amp_mvc" || id == "mvc" || id == "master" || id == "lead_volume")
      return std::string("Lead Volume");
    if (id == "amp_presence" || id == "presence")
      return std::string("Presence");
    return definition.label;
  };

  struct VisiblePlayerControl
  {
    int modelIndex = 0;
    int visualRank = 0;
  };
  std::vector<VisiblePlayerControl> visibleControls;
  if (activeManifest.controls.size() >= static_cast<std::size_t>(conditionCount))
  {
    visibleControls.reserve(static_cast<std::size_t>(conditionCount));
    for (int modelIndex = 0; modelIndex < conditionCount; ++modelIndex)
    {
      const auto& definition = activeManifest.controls[static_cast<std::size_t>(modelIndex)];
      if (!isLeadOnlyHiddenControl(definition.id))
        visibleControls.push_back({modelIndex, visualRankForID(definition.id, modelIndex)});
    }
    std::stable_sort(visibleControls.begin(), visibleControls.end(), [](const auto& left, const auto& right) {
      return left.visualRank < right.visualRank;
    });
  }

  const std::size_t selectorCount = dualVoiceSelector ? 2U : (voiceSelector ? 1U : 0U);
  const auto boundsForVisiblePosition = [graphics, fireShell, gainHead = dessamp::player::HasGainFaceplate(shellIdentity),
                                         compactPair = redlineShell || voiceSelector,
                                         count = visibleControls.size() + selectorCount](
                                          const std::size_t position, const bool isSwitch) {
    const DessAmpUI::ResponsiveLayout layout(graphics->GetBounds());
    if (layout.phone)
      return layout.PhoneCondition(count, position, fireShell || gainHead);
    return layout.HeadCondition(count, position, isSwitch, compactPair, fireShell, gainHead);
  };

  // Put the physical shell back before applying the model-specific visibility
  // decisions. This also makes AMP restoration after visiting PRE deterministic.
  if (mPlayerPage == kAmpPage)
    graphics->ForControlInGroup("AMP_STAGE", [](IControl* control) { control->Hide(false); });

  for (int index = 0; index < kNumPlayerConditionParams; ++index)
  {
    auto* raw = graphics->GetControlWithTag(kFirstPlayerConditionCtrlTag + index);
    if (raw != nullptr)
    {
      auto* control = raw->As<DessAmpKnobControl>();
      if (control->GetParamIdx() != conditionBase + index)
      {
        control->SetParamIdx(conditionBase + index);
        control->SetValue(GetParam(conditionBase + index)->GetNormalized());
      }
      control->SetIgnoreMouse(waitingForReplacement);
      control->SetDisabled(true);
      control->Hide(true);
    }

    auto* toggleRaw = graphics->GetControlWithTag(kFirstPlayerConditionToggleCtrlTag + index);
    if (toggleRaw != nullptr)
    {
      auto* toggle = toggleRaw->As<DessAmpToggleControl>();
      if (toggle->GetParamIdx() != conditionBase + index)
      {
        toggle->SetParamIdx(conditionBase + index);
        toggle->SetValue(GetParam(conditionBase + index)->GetNormalized());
      }
      toggle->SetPresentation("Condition", false);
      toggle->SetTooltip("Load an amplifier to enable this switch");
      toggle->SetIgnoreMouse(waitingForReplacement);
      toggle->SetDisabled(true);
      toggle->Hide(true);
    }
  }

  for (int slot = 0; slot < 3; ++slot)
  {
    if (auto* placeholder = graphics->GetControlWithTag(kFirstPlayerSwitchPlaceholderCtrlTag + slot))
    {
      placeholder->As<DessAmpReservedToggleControl>()->SetUnavailable();
      placeholder->Hide(true);
    }
  }

  const DessAmpUI::ResponsiveLayout currentLayout(graphics->GetBounds());
  auto* variantRaw = graphics->GetControlWithTag(kCtrlTagPlayerVariantSelector);
  auto* variantSelector = variantRaw == nullptr ? nullptr : variantRaw->As<DessAmpVariantSelectorControl>();
  auto* variantRaw2 = graphics->GetControlWithTag(kCtrlTagPlayerVariantSelector2);
  auto* variantSelector2 = variantRaw2 == nullptr ? nullptr : variantRaw2->As<DessAmpVariantSelectorControl>();
  if (variantSelector != nullptr)
  {
    variantSelector->SetIgnoreMouse(waitingForReplacement);
    if (dualVoiceSelector)
    {
      variantSelector->SetVariants(dualVoices.left, activeLeftVariant, true, dualVoices.leftTitle);
      variantSelector->SetTargetAndDrawRECTs(boundsForVisiblePosition(0U, false));
      variantSelector->Hide(mPlayerPage != kAmpPage);
    }
    else
    {
      variantSelector->SetVariants(voices, activeManifest.product_variant, voiceSelector);
      if (voiceSelector)
        variantSelector->SetTargetAndDrawRECTs(boundsForVisiblePosition(visibleControls.size(), false));
      variantSelector->Hide(mPlayerPage != kAmpPage || !voiceSelector);
    }
  }
  if (variantSelector2 != nullptr)
  {
    variantSelector2->SetIgnoreMouse(waitingForReplacement);
    if (dualVoiceSelector)
    {
      variantSelector2->SetVariants(dualVoices.right, activeRightVariant, true, dualVoices.rightTitle);
      const std::size_t rightSlot = currentLayout.portraitPhone ? 1U : (visibleControls.size() + 1U);
      variantSelector2->SetTargetAndDrawRECTs(boundsForVisiblePosition(rightSlot, false));
      variantSelector2->Hide(mPlayerPage != kAmpPage);
    }
    else
    {
      variantSelector2->SetVariants({}, {}, false);
      variantSelector2->Hide(true);
    }
  }

  auto* selectorRaw = graphics->GetControlWithTag(kCtrlTagPlayerManifest);
  auto* selector = selectorRaw == nullptr ? nullptr : selectorRaw->As<DessAmpModelSelectorControl>();
  if (auto* strip = graphics->GetControlWithTag(kCtrlTagPlayerFactoryStrip))
    strip->As<DessAmpFactoryStrip>()->Select(_AmplifierStripIndex());
  auto* emptyState = graphics->GetControlWithTag(kCtrlTagPlayerMode);

  const bool ready = playerMode && haveManifest
                     && activeManifest.controls.size() >= static_cast<std::size_t>(conditionCount);
  if (selector) selector->SetIgnoreMouse(waitingForReplacement || !ready);
  if (!ready)
  {
    const bool unavailable = hasSelection && mAmpRetryNeeded.load();
    if (selector)
    {
      if (!hasSelection) selector->SetEmpty();
      else if (unavailable) selector->SetError();
      else selector->SetLoading();
    }
    if (emptyState != nullptr)
    {
      emptyState->As<DessAmpEmptyStateControl>()->SetSide(editB);
      emptyState->Hide(hasSelection || mPlayerPage != kAmpPage);
    }
    graphics->ForControlInGroup("PLAYER_FOOTER", [hasSelection, unavailable](IControl* control) {
      if (auto* text = control->As<ITextControl>())
      {
        text->SetStr(!hasSelection ? "NO AMPLIFIER" : unavailable ? "AMPLIFIER UNAVAILABLE" : "LOADING AMPLIFIER");
        text->SetDirty(false);
      }
    });
    if (mPlayerPage != kAmpPage)
      graphics->ForControlInGroup("AMP_STAGE", [](IControl* control) { control->Hide(true); });
    graphics->SetAllControlsDirty();
    return;
  }

  // Show the owner's manifest name for custom heads. Factory identities stay stable.
  const std::string displayName = customHead ? activeManifest.name :
                                  *headName ? std::string("DESS ") + headName :
                                  artifactCode.empty() ? "DESS HEAD" : "DESS HEAD  /  " + artifactCode;

  const int visibleConditionCount = static_cast<int>(visibleControls.size());

  if (selector != nullptr)
  {
    const std::string runtimeLabel = morphPresentation.IsEnabled()
                                       ? "LIVE MORPH"
                                       : conditionCount == 0 ? "SNAPSHOT"
                                       : activeManifest.runtime_quality.mode == "slimmable" ? "SLIMMABLE"
                                                                                           : "CONDITIONED";
    const std::string catalogLabel = !voiceLabel.empty() ? voiceLabel + "  /  " + runtimeLabel : runtimeLabel;
    selector->SetReady(displayName.c_str(), visibleConditionCount, catalogLabel.c_str());
  }
  if (emptyState != nullptr)
    emptyState->Hide(true);

  for (std::size_t position = 0; position < visibleControls.size(); ++position)
  {
    const int modelIndex = visibleControls[position].modelIndex;
    const auto& definition = activeManifest.controls[static_cast<std::size_t>(modelIndex)];
    std::size_t layoutSlot = position;
    if (dualVoiceSelector)
    {
      if (currentLayout.portraitPhone && visibleControls.size() == 3U)
      {
        // Portrait phone 2-column grid:
        // Row 0: [FIFTY CH] [SHADE CH], Row 1: [FIFTY GAIN] [SHADE GAIN], Row 2: [MORPH]
        layoutSlot = position == 0U ? 2U : position == 1U ? 4U : 3U;
      }
      else
      {
        // Horizontal row: [FIFTY CH] [FIFTY GAIN] [MORPH] [SHADE GAIN] [SHADE CH]
        layoutSlot = position + 1U;
      }
    }
    if (definition.IsSwitch())
    {
      auto* raw = graphics->GetControlWithTag(kFirstPlayerConditionToggleCtrlTag + modelIndex);
      if (raw == nullptr)
        continue;
      auto* control = raw->As<DessAmpToggleControl>();
      control->SetTargetAndDrawRECTs(boundsForVisiblePosition(layoutSlot, true));
      control->SetPresentation(definition.label.c_str(), definition.NormalizedDefault() > 0.5);
      control->SetTooltip((definition.label + ": off / on").c_str());
      control->SetDisabled(false);
      control->Hide(mPlayerPage != kAmpPage);
      continue;
    }

    auto* raw = graphics->GetControlWithTag(kFirstPlayerConditionCtrlTag + modelIndex);
    if (raw == nullptr)
      continue;
    auto* control = raw->As<DessAmpKnobControl>();
    control->SetTargetAndDrawRECTs(boundsForVisiblePosition(layoutSlot, false));
    const std::string normalizedID = normalizeControlID(definition.id);
    const bool isMorph = normalizedID == "morph";
    const bool percentAsAmpDial = definition.unit == "%" && !isMorph;
    const bool detentAsAmpDial = definition.unit == "detent";
    const bool clockAsAmpDial = definition.unit == "clock h";
    const bool manifestAmpDial = definition.unit.empty();
    const double displayScale = percentAsAmpDial ? 0.1 : 1.0;
    // Physical capture projects record clock positions as hours. The Fireball
    // convention is the ordinary ten-point face from 07:00 (0) to 17:00 (10).
    const double displayOffset = clockAsAmpDial ? -7.0 : 0.0;
    const double displayMinimum = definition.DisplayMinimum() * displayScale + displayOffset;
    const double displayMaximum = definition.DisplayMaximum() * displayScale + displayOffset;
    const double displayDefault =
      definition.DisplayValueFromNormalized(definition.NormalizedDefault()) * displayScale + displayOffset;
    const bool constrainedAmpDial = displayMinimum >= 0.0 && displayMaximum <= 10.0
                                    && (percentAsAmpDial || detentAsAmpDial || clockAsAmpDial || manifestAmpDial);
    const double dialMinimumNormalized = constrainedAmpDial ? displayMinimum * 0.1 : 0.0;
    const double dialMaximumNormalized = constrainedAmpDial ? displayMaximum * 0.1 : 1.0;
    const std::string label = displayLabelForID(definition);
    const bool ampDialUnit = percentAsAmpDial || detentAsAmpDial || clockAsAmpDial;
    const char* displayUnit = ampDialUnit ? "" : definition.unit.c_str();
    control->SetPresentation(label.c_str(), displayMinimum, displayMaximum, displayDefault, displayUnit,
                             dialMinimumNormalized, dialMaximumNormalized);
    if (isMorph && modelIndex == morphPresentation.conditionIndex)
      control->SetEndpointLabels(
        morphPresentation.fromLabel.data(), morphPresentation.toLabel.data(), morphLeftColor, morphRightColor);
    std::ostringstream tooltip;
    tooltip << label << ": " << displayMinimum << " to " << displayMaximum;
    if (!ampDialUnit && !definition.unit.empty())
      tooltip << " " << definition.unit;
    if (constrainedAmpDial && (displayMinimum > 0.0 || displayMaximum < 10.0))
      tooltip << " (trained range on 0-10 dial)";
    control->SetTooltip(tooltip.str().c_str());
    control->SetDisabled(false);
    control->Hide(mPlayerPage != kAmpPage);
  }

  std::ostringstream footer;
  footer << displayName << "  /  " << visibleConditionCount << (visibleConditionCount == 1 ? " CONTROL" : " CONTROLS")
         << "  /  " << static_cast<int>(std::lround(activeManifest.sample_rate)) << " HZ";
  if (!voiceLabel.empty()) footer << "  /  " << voiceLabel;
  graphics->ForControlInGroup("PLAYER_FOOTER", [&](IControl* control) {
    if (auto* text = control->As<ITextControl>())
    {
      text->SetStr(footer.str().c_str());
      text->SetDirty(false);
    }
  });

  if (mPlayerPage != kAmpPage)
    graphics->ForControlInGroup("AMP_STAGE", [](IControl* control) { control->Hide(true); });
  graphics->SetAllControlsDirty();
}

void NeuralAmpModeler::_SetPlayerPage(DessAmpPage page)
{
  if (page == kPrePage && !mHasDriveBank) page = kAmpPage;
  mPlayerPage = page;
  if (auto* ui = GetUI())
    if (auto* tabs = ui->GetControlWithTag(kCtrlTagPlayerTabs))
      tabs->As<DessAmpTabsControl>()->Configure(page, DessAmpUI::ResponsiveLayout(ui->GetBounds()).phone, mHasDriveBank);
  _UpdatePlayerModeUI();
}

void NeuralAmpModeler::_UpdatePlayerModeUI()
{
  _UpdateVantaUI();
  return;
  auto* graphics = GetUI();
  if (graphics == nullptr)
    return;
  // Player mode is intentionally not a visual choice in DESS AMP. A legacy
  // state may still carry the hidden compatibility value, but the editor always
  // presents the portable-amplifier workflow and enables it on the next load.
  _UpdatePlayerControls();
  const DessAmpUI::ResponsiveLayout layout(graphics->GetBounds());
  if (auto* chrome = graphics->GetControlWithTag(kCtrlTagPlayerGlassChrome))
    chrome->As<DessAmpGlassChromeControl>()->SetPage(mPlayerPage);
  const bool hideRig = layout.phone && mPlayerPage != kRigPage;
  for (int tag : {kCtrlTagPlayerInputKnob, kCtrlTagPlayerGateKnob, kCtrlTagPlayerGateToggle,
                  kCtrlTagInputMeter, kCtrlTagOutputMeter, kCtrlTagPlayerOutputKnob})
    if (auto* control = graphics->GetControlWithTag(tag))
      control->Hide(hideRig);
  if (auto* selector = graphics->GetControlWithTag(kCtrlTagPlayerManifest))
  {
    const bool quick = layout.phone && mPlayerPage != kRigPage;
    selector->As<DessAmpModelSelectorControl>()->SetQuick(quick);
    selector->SetTargetAndDrawRECTs(quick ? layout.quickPreset : layout.model);
  }
  graphics->ForControlInGroup("PRE_STAGE", [this](IControl* control) { control->Hide(mPlayerPage != kPrePage); });
  graphics->ForControlInGroup("CAB_STAGE", [this](IControl* control) { control->Hide(mPlayerPage != kCabPage); });
  _UpdateStereoUI();
  graphics->SetAllControlsDirty();
}

void NeuralAmpModeler::_ApplyInterface(double rating)
{
  double trim = 0.;
  if (!_UsesCircuitReference() || !dessamp::InterfaceInput::Trim(rating, trim)) return;
  auto* p = GetParam(kInstrumentHeadroom);
  const double previous = p->Value();
  if (std::abs(previous-rating) < .001) return;
  _SetParameterValueFromMainThread(kInstrumentHeadroom, p->ToNormalized(rating));
  mInterfaceUndo = InterfaceUndo{mAudioConfigEpoch.load(), previous, p->Value()};
  _UpdateInterfacePanel();
}

void NeuralAmpModeler::_UndoInterface()
{
  _UpdateInterfacePanel();
  if (!mInterfaceUndo) return;
  const auto previous = mInterfaceUndo->previous;
  _ClearInterfaceUndo();
  auto* p = GetParam(kInstrumentHeadroom);
  _SetParameterValueFromMainThread(kInstrumentHeadroom, p->ToNormalized(previous));
  _UpdateInterfacePanel();
}

void NeuralAmpModeler::_ClearInterfaceUndo() { mInterfaceUndo.reset(); }

void NeuralAmpModeler::_UpdateInterfacePanel()
{
  const double rating = GetParam(kInstrumentHeadroom)->Value();
  if (mInterfaceUndo && (mInterfaceUndo->epoch != mAudioConfigEpoch.load()
      || std::abs(mInterfaceUndo->applied-rating) > .001 || !_UsesCircuitReference()))
    _ClearInterfaceUndo();
  if (auto* ui = GetUI())
    if (auto* control = ui->GetControlWithTag(kCtrlTagSettingsBox))
      control->As<DessAmpSettingsPanelControl>()->SetInputState(
        _UsesCircuitReference(), mInterfaceUndo.has_value(), rating);
}

void NeuralAmpModeler::_UpdateLatency()
{
  int latency = 0;
  if (mVantaSelected.load(std::memory_order_acquire)) latency = nam::vanta::HeadBank::latency(GetSampleRate());
  // Latency follows the adopted processing object, not the newest requested
  // selection. A prepared replacement can wait in the handoff slot without
  // changing either the live signal path or host PDC.
  (void) mModelMetadataRequest.load(std::memory_order_acquire);
  if (mModel.load(std::memory_order_acquire) != nullptr
      && mModelMetadataEpoch.load(std::memory_order_relaxed) == mAudioConfigEpoch.load(std::memory_order_acquire))
    latency += mModelMetadataLatency.load(std::memory_order_relaxed);
  {
    // The loader mutex prevents reclamation while inspecting the adopted
    // Boost. Render-thread swaps may retire it, but cannot destroy it here.
    std::lock_guard<std::mutex> lock(mDSPLoadMutex);
    auto* boost = mBoostModel.load(std::memory_order_acquire);
    if (mBoostActiveTarget.load(std::memory_order_acquire) && boost != nullptr
        && boost->GetPreparedEpoch() == mAudioConfigEpoch.load(std::memory_order_acquire))
      latency += boost->GetLatency();
  }

  // Feels weird to have to do this.
  if (GetLatency() != latency)
  {
    SetLatency(latency);
  }
}

// ---------------------------------------------------------------------------
// Stereo stage UI: header button, STEREO panel and the Dual Amp A/B switch.

std::string NeuralAmpModeler::_AmpDisplayName(bool sideB)
{
  const std::string manifestPath = sideB ? _GetAmpBManifestPathSnapshot().Get() : _GetPlayerManifestPathSnapshot().Get();
  if (manifestPath.empty())
    return "";
  const int product = _BundledProductIndexForBundledIndex(_BundledAmplifierIndexForPath(std::filesystem::u8path(manifestPath)));
  if (product >= 0 && static_cast<std::size_t>(product) < mAmplifierSlotNames.size())
    return mAmplifierSlotNames[static_cast<std::size_t>(product)];
  // Use only validated, resident metadata. Opening the panel never needs a
  // package scan, and the two custom slots remain distinguishable.
  std::lock_guard<std::mutex> lock(mDSPLoadMutex);
  const auto* model = (sideB ? mModelB : mModel).load(std::memory_order_acquire);
  const auto request = (sideB ? mAmpBLoadRequest : mAmpLoadRequest).load(std::memory_order_acquire);
  if (model && model->GetPlayerManifest() && model->GetPreparedRequestToken() == request)
    return model->GetPlayerManifest()->name;
  if (!sideB && mStagedPlayerManifestForUI && mStagedPlayerManifestRequest == request)
    return mStagedPlayerManifestForUI->name;
  return "CUSTOM";
}

void NeuralAmpModeler::_EnsureAmpBSelection()
{
  if (GetParam(kStereoMode)->Int() != 2 || _GetAmpBManifestPathSnapshot().GetLength() > 0
      || mBundledAmplifierProductRootIndices.empty())
    return;
  // Start Dual with a different head than A, so the first impression is two amps.
  const int productA = _CurrentBundledAmplifierProductIndex();
  std::size_t choice = 0;
  for (std::size_t product = 0; product < mBundledAmplifierProductRootIndices.size(); ++product)
    if (static_cast<int>(product) != productA)
    {
      choice = product;
      break;
    }
  _SetAmpBManifestPathAndRequest(mBundledAmplifierPaths[mBundledAmplifierProductRootIndices[choice]].c_str(), true);
}

void NeuralAmpModeler::_SetEditedAmpSide(const int side)
{
  const int next = side == 1 && GetParam(kStereoMode)->Int() == 2 ? 1 : 0;
  if (next == 1)
    _EnsureAmpBSelection();
  mEditedAmpSide = next;
  _SetPlayerPage(kAmpPage);
  if (auto* ui = GetUI())
    if (auto* strip = ui->GetControlWithTag(kCtrlTagPlayerFactoryStrip))
      strip->As<DessAmpFactoryStrip>()->Select(_AmplifierStripIndex());
}

void NeuralAmpModeler::_ShowStereoPanel(const bool open)
{
  auto* ui = GetUI();
  if (ui == nullptr)
    return;
  if (auto* panel = ui->GetControlWithTag(kCtrlTagStereoPanel))
    panel->Hide(!open);
  _UpdateStereoUI();
  ui->SetAllControlsDirty();
}

void NeuralAmpModeler::_UpdateStereoUI()
{
  auto* ui = GetUI();
  if (ui == nullptr)
    return;
  const int mode = GetParam(kStereoMode)->Int();
  if (mode != 2 && mEditedAmpSide != 0)
  {
    mEditedAmpSide = 0;
    _UpdatePlayerControls();
    if (auto* strip = ui->GetControlWithTag(kCtrlTagPlayerFactoryStrip))
      strip->As<DessAmpFactoryStrip>()->Select(_AmplifierStripIndex());
  }
  const std::string ampA = mode == 2 ? _AmpDisplayName(false) : "";
  const std::string ampB = mode == 2 ? _AmpDisplayName(true) : "";
  if (auto* button = ui->GetControlWithTag(kCtrlTagStereoButton))
    button->As<DessAmpStereoButtonControl>()->SetMode(mode);
  if (auto* side = ui->GetControlWithTag(kCtrlTagAmpSideSwitch))
  {
    side->As<DessAmpAmpSideSwitch>()->SetState(mEditedAmpSide, ampA, ampB);
    side->Hide(mode != 2 || mPlayerPage != kAmpPage);
  }
  bool panelOpen = false;
  if (auto* panel = ui->GetControlWithTag(kCtrlTagStereoPanel))
  {
    panelOpen = !panel->IsHidden();
    panel->As<DessAmpStereoPanel>()->SetState(mode, ampA, ampB);
    panel->As<DessAmpStereoPanel>()->SetBalance(
      GetParam(kStereoWidth)->Value() / 100.0, GetParam(kStereoMix)->Value() / 100.0);
  }
  ui->ForControlInGroup("STEREO_PANEL", [&](IControl* control) {
    control->Hide(!panelOpen);
    // Off has nothing to adjust; Mix only matters for a separate copy level or B.
    control->SetDisabled(mode == 0);
  });
}
