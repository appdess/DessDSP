// Preset storage, amplifier scoping, factory catalog defaults, and custom package import.
// Included into NeuralAmpModeler.cpp so all platform project targets build it uniformly.

std::string NeuralAmpModeler::_RebaseBundledResourcePath(const std::string& savedPath, const bool isIR) const
{
  if (savedPath.empty())
    return savedPath;
  const auto original = std::filesystem::u8path(savedPath);
  std::error_code ec;
  // Follow the bundled IR when changing format or upgrading the Vanta preview.
  // A user-selected file with the same basename outside a bundle stays put.
  if (isIR && original.parent_path().filename() == "IRs")
  {
    const auto bundle = original.parent_path().parent_path().parent_path().parent_path();
    if ((bundle.stem() == "DessAmpVanta" || bundle.stem() == "DessAmp") &&
        (bundle.extension() == ".app" || bundle.extension() == ".vst3" || bundle.extension() == ".component"))
    {
      for (const auto& choice : GetBundledIRChoices(GetBundleID()))
        if (std::filesystem::u8path(choice.second).filename() == original.filename()) return choice.second;
      // Retired bundled IRs get the surviving factory cabinet. Never redirect a user's own WAV.
      const auto name = original.filename();
      if (name == "Desfire.wav" || name == "Green.wav" || name == "Gleichrichter.wav"
          || name == "Arc 412.wav" || name == "Crown 412.wav" || name == "Vault 412.wav"
          || name == "Ember 412.wav" || name == "Rift 412.wav")
        return GetBundledDefaultIRPath(GetBundleID());
    }
  }
  if (std::filesystem::is_regular_file(original, ec))
    return savedPath;
  const auto parentName = original.parent_path().filename();
  const auto fileName = original.filename();
  if (fileName.empty())
    return savedPath;

  if (!isIR && parentName == "Amplifiers")
  {
    for (const auto& factory : mBundledAmplifierPaths)
    {
      const auto candidate = std::filesystem::u8path(factory);
      if (candidate.filename() == fileName && std::filesystem::is_regular_file(candidate, ec))
        return candidate.u8string();
    }
    const auto importedCandidate = mDessPresetRootDirectory.parent_path() / "Amplifiers" / fileName;
    if (std::filesystem::is_regular_file(importedCandidate, ec))
      return importedCandidate.u8string();
  }
  else if (isIR && parentName == "IRs")
  {
    for (const auto& choice : GetBundledIRChoices(GetBundleID()))
    {
      const auto candidate = std::filesystem::u8path(choice.second);
      if (candidate.filename() == fileName && std::filesystem::is_regular_file(candidate, ec))
        return choice.second;
    }
  }
  else if (isIR && parentName == "Cabinets")
  {
    const auto importedCab = mDessPresetRootDirectory.parent_path() / "Cabinets" / fileName;
    if (std::filesystem::is_regular_file(importedCab, ec))
      return importedCab.u8string();
  }
  return savedPath;
}

std::string NeuralAmpModeler::_DessPresetAmplifierIDForManifestPath(
  const std::filesystem::path& path) const
{
  if (path == kVantaPath) return kVantaPath;
  if (path.empty())
    return {};
  try
  {
    const auto manifest = nam::player::LoadManifest(path);
    if (path.parent_path().lexically_normal() == (mDessPresetRootDirectory.parent_path() / "Amplifiers").lexically_normal())
      return "custom:" + manifest.artifact_id;
    if (!manifest.product_family.empty())
      return "family:" + manifest.product_family;
    if (!manifest.artifact_id.empty())
      return "artifact:" + manifest.artifact_id;
    if (!manifest.model_sha256.empty())
      return "model:" + manifest.model_sha256;
  }
  catch (const std::exception&)
  {
  }
  return {};
}

std::string NeuralAmpModeler::_DessPresetAmplifierIDFromState(
  const std::vector<std::uint8_t>& state, std::string& error) const
{
  error.clear();
  if (state.empty() || state.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
  {
    error = "Preset contains no supported amplifier state";
    return {};
  }

  IByteChunk chunk;
  chunk.PutBytes(state.data(), static_cast<int>(state.size()));
  WDL_String value;
  int pos = GetBoundedChunkString(chunk, value, 0, 64);
  if (pos < 0 || strcmp(value.Get(), "###NeuralAmpModeler###") != 0)
  {
    error = "Preset does not contain a scoped DessAmp amplifier state";
    return {};
  }
  pos = GetBoundedChunkString(chunk, value, pos, 64);
  if (pos < 0)
  {
    error = "Preset is truncated before its state version";
    return {};
  }
  pos = GetBoundedChunkString(chunk, value, pos, 4096);
  if (pos < 0 || value.GetLength() == 0)
  {
    error = "Preset does not identify its amplifier package";
    return {};
  }

  const std::string amplifierId =
    _DessPresetAmplifierIDForManifestPath(std::filesystem::u8path(value.Get()));
  if (amplifierId.empty())
    error = "Preset amplifier package is unavailable or invalid";
  return amplifierId;
}

void NeuralAmpModeler::_SetDessPresetAmplifierScope(const std::string& amplifierId)
{
  if (amplifierId.empty() || amplifierId == mDessPresetAmplifierId)
    return;

  mDessPresetAmplifierId = amplifierId;
  mDessPresetDirectory =
    dessamp::preset::ScopedDirectory(mDessPresetRootDirectory, mDessPresetAmplifierId);
  _ResetScenes();
  mDessPresetPath.clear();
  mDessPresetLabel = "Model Default";
  mDessPresetModified = false;

  std::error_code ignored;
  if (!mDessPresetDirectory.empty())
    std::filesystem::create_directories(mDessPresetDirectory, ignored);
  _UpdateDessPresetUI();
}

void NeuralAmpModeler::_SyncDessPresetScopeToCurrentAmplifier()
{
  const WDL_String manifestPath = _GetPlayerManifestPathSnapshot();
  if (manifestPath.GetLength() == 0)
    return;
  _SetDessPresetAmplifierScope(
    _DessPresetAmplifierIDForManifestPath(std::filesystem::u8path(manifestPath.Get())));
}

void NeuralAmpModeler::_ConfirmRigChange(std::function<void(RigChangeChoice)> change)
{
  const auto path = _GetPlayerManifestPathSnapshot();
  if (!mDessPresetModified || !path.GetLength() || !GetUI())
  {
    change(RigChangeChoice::Continue);
    return;
  }
  if (mPendingRigChange) return;
  mPendingRigChange = std::move(change);
  mPendingRigPath = path.Get();
  auto* panel = GetUI()->GetControlWithTag(kCtrlTagChoicePanel)->As<DessAmpChoicePanel>();
  const bool live = !mSceneFile.empty() && mLive.selected >= 0;
  panel->Present("Save this sound?", live ? "Keep your edits in the selected live slot."
                                          : "Keep your edits in the current amp's preset bank.",
    {"KEEP EDITING", "DISCARD", "SAVE"}, [this](int choice) {
      if (choice == 2 && mPendingRigPath == _GetPlayerManifestPathSnapshot().Get())
      {
        // Keep the prompt open if naming is cancelled or the write fails.
        GetUI()->GetControlWithTag(kCtrlTagPlayerManifest)->As<DessAmpModelSelectorControl>()->SavePreset();
      }
      else
      {
        _FinishRigChange(choice == 1 ? RigChangeChoice::Discard : RigChangeChoice::KeepEditing);
        if (choice == 0) _UpdatePlayerControls();
      }
    });
}

void NeuralAmpModeler::_FinishRigChange(RigChangeChoice choice)
{
  if (!mPendingRigChange) return;
  auto change = std::move(mPendingRigChange);
  mPendingRigChange = {};
  const bool sameRig = mPendingRigPath == _GetPlayerManifestPathSnapshot().Get();
  mPendingRigPath.clear();
  if (auto* ui = GetUI())
    if (auto* panel = ui->GetControlWithTag(kCtrlTagChoicePanel))
      panel->As<DessAmpChoicePanel>()->Dismiss();
  if (choice != RigChangeChoice::KeepEditing && sameRig) change(choice);
}

void NeuralAmpModeler::_ShowFeedback()
{
  auto* ui = GetUI();
  if (!ui || mPendingRigChange) return;
  auto* panel = ui->GetControlWithTag(kCtrlTagChoicePanel)->As<DessAmpChoicePanel>();
  if (!panel->IsHidden()) return;
  panel->PresentFeedback("DessAmp " PLUG_VERSION_STR " Beta     © 2026 Alexander Dess", PLUG_EMAIL_STR,
    [this](int choice) {
      auto* ui = GetUI();
      if (!ui) return;
      ui->GetControlWithTag(kCtrlTagChoicePanel)->As<DessAmpChoicePanel>()->Dismiss();
      if (choice == 0) return;
      if (choice == 4)
      {
        WDL_String path;
        PlayerResourcePath(path, GetBundleID());
        const auto folder = std::filesystem::path(path.Get()) / "THIRD_PARTY_LICENSES";
        if (!path.GetLength() || !ui->OpenURL(folder.string().c_str()))
          _ShowMessageBox(ui, "Open Contents/Resources/THIRD_PARTY_LICENSES in DessAmp.", "Credits", kMB_OK);
        return;
      }
      // Only explicit user actions leave the editor. No device ID, user path, log or audio is attached.
      const char* text = PLUG_EMAIL_STR;
      if (choice == 2)
      {
        text = "https://github.com/appdess/DessDSP/issues";
        if (ui->OpenURL(text)) return;
      }
      if (choice == 3)
      {
#if defined(AU_API)
        constexpr const char* format = "AU";
#elif defined(VST3_API)
        constexpr const char* format = "VST3";
#else
        constexpr const char* format = "Standalone";
#endif
        const auto url = std::string("mailto:" PLUG_EMAIL_STR "?subject=DessAmp%20Beta%20" PLUG_VERSION_STR
          "%20") + format + "%20feedback&body=What%20I%20tried%0D%0A%0D%0AWhat%20I%20heard%0D%0A%0D%0A";
        if (ui->OpenURL(url.c_str())) return;
      }
      const bool copied = ui->SetTextInClipboard(text);
      _ShowMessageBox(ui, text, copied ? "Copied to clipboard" : "DessAmp beta feedback", kMB_OK);
    });
}

void NeuralAmpModeler::_SaveDessPreset(const char* path, bool createNew)
{
  if (path == nullptr || path[0] == '\0')
    return;

  _SyncDessPresetScopeToCurrentAmplifier();
  if (mDessPresetAmplifierId.empty() || mDessPresetDirectory.empty())
  {
    if (auto* ui = GetUI())
      _ShowMessageBox(ui, "Load an amplifier before saving a preset.", "Preset was not saved", kMB_OK);
    return;
  }

  std::error_code directoryError;
  std::filesystem::create_directories(mDessPresetDirectory, directoryError);
  if (directoryError)
  {
    if (auto* ui = GetUI())
      _ShowMessageBox(ui, "The amplifier preset directory could not be created.", "Preset was not saved", kMB_OK);
    return;
  }
  const std::string label = createNew ? dessamp::preset::UserLabel(path) : path;
  const std::filesystem::path requested = label.empty() ? std::filesystem::path{} :
    dessamp::preset::ScopedSavePath(mDessPresetDirectory, std::filesystem::u8path(label));
  if (requested.empty())
  {
    if (auto* ui = GetUI())
      _ShowMessageBox(ui, "Choose a name other than Model Default, without path separators or punctuation used in filenames.", "Preset was not saved", kMB_OK);
    return;
  }

  IByteChunk state;
  if (!_SerializePlayerState(state, true) || state.Size() < 0)
  {
    if (auto* ui = GetUI())
      _ShowMessageBox(ui, "The current amplifier state could not be serialized.", "Preset was not saved", kMB_OK);
    return;
  }

  std::filesystem::path savedPath;
  std::string error;
  if (!dessamp::preset::WriteAtomic(
        requested, state.GetData(), static_cast<std::size_t>(state.Size()), savedPath, error, createNew))
  {
    if (auto* ui = GetUI())
      _ShowMessageBox(ui, error.c_str(), "Preset was not saved", kMB_OK);
    return;
  }

  _SelectNamedPreset(savedPath);
  if (mPendingRigChange) _FinishRigChange(RigChangeChoice::Continue);
}

bool NeuralAmpModeler::_RecallDessPreset(const std::filesystem::path& path, std::string& error, bool allowRelink)
{
  error.clear();
  auto decoded = dessamp::preset::Read(path);
  if (!decoded)
  {
    error = decoded.error;
    return false;
  }

  // iOS may assign a different bundle/container UUID on update; the Mac
  // standalone and AU also have separate factory-resource paths. Rebind only
  // recognized resources in our own per-amp bank. Leave external user IRs alone.
  if (path.parent_path().lexically_normal() == mDessPresetDirectory.lexically_normal()
      && decoded.state.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max()))
  {
    IByteChunk chunk;
    chunk.PutBytes(decoded.state.data(), static_cast<int>(decoded.state.size()));
    WDL_String header, version, model, ir;
    int pos = GetBoundedChunkString(chunk, header, 0, 64);
    pos = GetBoundedChunkString(chunk, version, pos, 64);
    pos = GetBoundedChunkString(chunk, model, pos, 4096);
    pos = GetBoundedChunkString(chunk, ir, pos, 4096);
    if (pos >= 0 && !strcmp(header.Get(), "###NeuralAmpModeler###"))
    {
      const auto original = std::filesystem::u8path(model.Get());
      const auto speaker = std::filesystem::u8path(ir.Get());
      std::error_code ec;
      if (!original.empty() && !std::filesystem::is_regular_file(original, ec)
          && original.parent_path().filename() == "Amplifiers")
      {
        std::vector<std::filesystem::path> candidates;
        for (const auto& factory : mBundledAmplifierPaths) candidates.emplace_back(factory);
        candidates.push_back(mDessPresetRootDirectory.parent_path() / "Amplifiers" / original.filename());
        for (const auto& candidate : candidates)
          if (candidate.filename() == original.filename() && std::filesystem::is_regular_file(candidate, ec)
              && _DessPresetAmplifierIDForManifestPath(candidate) == mDessPresetAmplifierId)
          {
            model.Set(candidate.u8string().c_str());
            break;
          }
      }
      if (!speaker.empty() && speaker.parent_path().filename() == "IRs"
          && !std::filesystem::is_regular_file(speaker, ec))
        for (const auto& choice : GetBundledIRChoices(GetBundleID()))
          if (std::filesystem::u8path(choice.second).filename() == speaker.filename())
          {
            ir.Set(choice.second.c_str());
            break;
          }
      if (model.Get() != original.u8string() || ir.Get() != speaker.u8string())
      {
        IByteChunk rebased;
        rebased.PutStr(header.Get()); rebased.PutStr(version.Get());
        rebased.PutStr(model.Get()); rebased.PutStr(ir.Get());
        rebased.PutBytes(chunk.GetData() + pos, chunk.Size() - pos);
        decoded.state.assign(rebased.GetData(), rebased.GetData() + rebased.Size());
      }
    }
  }
  std::string scopeError;
  std::string storedAmplifierId = _DessPresetAmplifierIDFromState(decoded.state, scopeError);
  if (storedAmplifierId.empty())
  {
    // A preset whose original package has moved cannot be identified by
    // opening that package. Preserve the existing relink workflow only for a
    // preset already stored inside the active amplifier's scoped library. The
    // directory itself is the durable amplifier boundary; an arbitrary file
    // selected from elsewhere must never be allowed to cross that boundary.
    const auto selectedDirectory = path.parent_path().lexically_normal();
    const auto activeDirectory = mDessPresetDirectory.lexically_normal();
    if (allowRelink && scopeError == "Preset amplifier package is unavailable or invalid"
        && !activeDirectory.empty() && selectedDirectory == activeDirectory)
      storedAmplifierId = mDessPresetAmplifierId;
    else
    {
      error = scopeError;
      return false;
    }
  }
  if (mDessPresetAmplifierId.empty() || storedAmplifierId != mDessPresetAmplifierId)
  {
    error = "This preset belongs to another amplifier. Select that amplifier before loading it.";
    return false;
  }

  IByteChunk snapshot;
  if (!SerializeState(snapshot))
  {
    error = "The current state could not be snapshotted safely";
    return false;
  }

  IByteChunk incoming;
  if (!decoded.state.empty())
    incoming.PutBytes(decoded.state.data(), static_cast<int>(decoded.state.size()));
  const int end = _ReadPlayerState(incoming, 0, true);
  if (end != incoming.Size())
  {
    const int rollbackEnd = _ReadPlayerState(snapshot, 0, true);
    error = "Preset state is invalid or was not consumed completely";
    if (rollbackEnd != snapshot.Size())
      error += "; the previous state could not be restored completely";
    OnRestoreState();
    return false;
  }

  OnRestoreState();
  _UpdatePlayerModeUI();
  _UpdatePlayerControls();
  _SelectNamedPreset(path);
  return true;
}

void NeuralAmpModeler::_SelectNamedPreset(const std::filesystem::path& path)
{
  mLive.canReturn = false;
  mLive.selected = -1;
  mDessPresetPath = path.lexically_normal();
  mLastPresetByAmp[mDessPresetAmplifierId] = mDessPresetPath;
  mDessPresetLabel = dessamp::preset::Label(mDessPresetPath);
  mDessPresetModified = false;
  _UpdateDessPresetUI();
}

bool NeuralAmpModeler::_RestoreLastAmpPreset(const std::filesystem::path& amplifierPath)
{
  const auto scope = _DessPresetAmplifierIDForManifestPath(amplifierPath);
  if (scope.empty()) return false;
  _SetDessPresetAmplifierScope(scope);
  const auto found = mLastPresetByAmp.find(mDessPresetAmplifierId);
  if (found == mLastPresetByAmp.end()) return false;
  std::string error;
  if (_RecallDessPreset(found->second, error, false)) return true;
  // A deleted or unreadable preset falls back to this amp's normal defaults.
  mLastPresetByAmp.erase(found);
  return false;
}

void NeuralAmpModeler::_LoadDessPreset(const char* path)
{
  if (!path) return;
  _ConfirmRigChange([this, selected = std::string(path)](RigChangeChoice) { _ApplyDessPreset(selected); });
}

void NeuralAmpModeler::_ApplyDessPreset(const std::string& path)
{
  _SyncDessPresetScopeToCurrentAmplifier();
  if (path.empty())
  {
    _RecallModelDefault(std::filesystem::u8path(_GetPlayerManifestPathSnapshot().Get()));
    return;
  }

  if (mDessPresetAmplifierId == kVantaPath)
    for (const auto& sound : dessamp::factory::bank)
      if (path == sound.key)
      {
        _RecallFactorySound(sound);
        return;
      }

  const std::filesystem::path selected(path);
  std::string error;
  if (!_RecallDessPreset(selected, error))
  {
    if (auto* ui = GetUI())
      _ShowMessageBox(ui, error.c_str(), "Preset was not loaded", kMB_OK);
    _UpdateDessPresetUI();
  }
}

void NeuralAmpModeler::_RecallFactorySound(const dessamp::factory::Sound& sound)
{
  if (sound.channel == 3 && !mVanta.hasFire()) return;
  // A named factory preset includes the board. Keep the rig, controller map
  // and external presets independent of these settings.
  mApplyingScene = true;
  if (_RecallModelDefault(kVantaPath))
  {
    auto set = [this](int id, double value) {
      auto* param = GetParam(id);
      if (std::abs(param->Value() - value) > 1e-10)
        _SetParameterValueFromMainThread(id, param->ToNormalized(value));
    };
    for (int id = kFirstStereoParam; id < kFirstAmpBConditionParam; ++id)
      set(id, mVantaDefaults[id]);
    for (int i = 0; i < dessamp::fx::Count; ++i)
      if (i != dessamp::fx::SharedPedal && i != dessamp::fx::PitchCC && i != dessamp::fx::WahCC &&
          i != dessamp::fx::SelectCC && i != dessamp::fx::TapCC && i != dessamp::fx::VolumeCC &&
          i != dessamp::fx::Heel && i != dessamp::fx::Toe && i != dessamp::fx::Invert)
        set(FXParam(i), dessamp::factory::Pedal(sound, i));
    mFactoryBlueBoost = sound.boost;
    if (sound.boost)
      for (int i = 0; i < nam::vanta::Count; ++i)
        set(kFirstVantaKnob + nam::vanta::Blue * nam::vanta::Count + i, nam::vanta::kBlueBoost[i]);
    set(kVantaChannel, sound.channel);
    mDessPresetLabel = sound.label;
    mDessPresetModified = false;
    _UpdateDessPresetUI();
  }
  mApplyingScene = false;
}

bool NeuralAmpModeler::_FollowFactoryPedals(int newChannel)
{
  // Only an explicit head click or arrow key may switch a stock board. A
  // user's board edit, session recall, MIDI or host automation owns its FX.
  if (!mFactoryPedals.load() || !mDessPresetPath.empty() || mApplyingScene || mLive.selected >= 0) return false;
  const bool boosted = mFactoryBlueBoost;
  const auto& before = dessamp::factory::ForChannel(GetParam(kVantaChannel)->Int(), boosted);
  const auto& after = dessamp::factory::ForChannel(newChannel, boosted);
  for (int i : dessamp::factory::linkedPedals)
    if (std::abs(GetParam(FXParam(i))->Value() - dessamp::factory::Pedal(before, i)) > 1e-5)
    {
      mFactoryPedals.store(false);
      return false;
    }
  for (int i : dessamp::factory::linkedPedals)
  {
    const auto value = dessamp::factory::Pedal(after, i);
    if (value != dessamp::factory::Pedal(before, i))
      _SetParameterValueFromMainThread(FXParam(i), GetParam(FXParam(i))->ToNormalized(value));
  }
  return true;
}

bool NeuralAmpModeler::_RecallModelDefault(const std::filesystem::path& manifest)
{
  if (!_BundledFactoryDefaults(manifest)) return false;
  mLastPresetByAmp.erase(mDessPresetAmplifierId);
  _ApplyBundledFactoryDefaults(manifest, true);
  mFactoryBlueBoost = false;
  mFactoryPedals.store(manifest == kVantaPath);
  _SetPlayerManifestPathAndRequest(manifest.u8string().c_str(), true);
  mLive.canReturn = false;
  mLive.selected = -1;
  mDessPresetPath.clear();
  mDessPresetLabel = "Model Default";
  mDessPresetModified = false;
  _UpdateDessPresetUI();
  return true;
}

void NeuralAmpModeler::_NavigateDessPreset(const int delta)
{
  const auto files = dessamp::preset::Enumerate(mDessPresetDirectory);
  const auto manifestPath = std::filesystem::u8path(_GetPlayerManifestPathSnapshot().Get());
  if (_BundledFactoryDefaults(manifestPath) && delta != 0)
  {
    const auto selected = std::find(files.begin(), files.end(), mDessPresetPath);
    // Keep saved-preset arrow positions stable. The stock sounds follow the
    // last user file and are directly accessible in the preset menu.
    const int first = static_cast<int>(files.size()) + 1;
    const int extra = manifestPath == kVantaPath ? static_cast<int>(dessamp::factory::bank.size()) : 0;
    int current = selected == files.end() ? 0 : static_cast<int>(selected - files.begin()) + 1;
    if (mDessPresetPath.empty())
      for (int i = 0; i < extra; ++i)
        if (mDessPresetLabel == dessamp::factory::bank[i].label) current = first + i;
    const int count = first + extra;
    const int next = (current + (delta < 0 ? -1 : 1) + count) % count;
    if (next >= first)
      _LoadDessPreset(dessamp::factory::bank[next - first].key);
    else if (next == 0)
      _LoadDessPreset("");
    else
      _LoadDessPreset(files[static_cast<std::size_t>(next - 1)].string().c_str());
    return;
  }
  const auto adjacent = dessamp::preset::Adjacent(files, mDessPresetPath, delta);
  if (adjacent)
    _LoadDessPreset(adjacent->string().c_str());
}

int NeuralAmpModeler::_CurrentBundledAmplifierIndex() const
{
  return _BundledAmplifierIndexForPath(std::filesystem::path(_GetPlayerManifestPathSnapshot().Get()));
}

int NeuralAmpModeler::_BundledAmplifierIndexForPath(const std::filesystem::path& current) const
{
  if (current.empty())
    return -1;
  const auto normalizedCurrent = current.lexically_normal();
  for (std::size_t index = 0; index < mBundledAmplifierPaths.size(); ++index)
  {
    if (std::filesystem::path(mBundledAmplifierPaths[index]).lexically_normal() == normalizedCurrent)
      return static_cast<int>(index);
  }
  return -1;
}

int NeuralAmpModeler::_CurrentBundledAmplifierProductIndex() const
{
  return _BundledProductIndexForBundledIndex(_CurrentBundledAmplifierIndex());
}

int NeuralAmpModeler::_BundledProductIndexForBundledIndex(const int current) const
{
  if (current < 0)
    return -1;
  const std::string& currentFamily = mBundledAmplifierProductFamilies[static_cast<std::size_t>(current)];
  for (std::size_t productIndex = 0; productIndex < mBundledAmplifierProductRootIndices.size(); ++productIndex)
  {
    const std::size_t root = mBundledAmplifierProductRootIndices[productIndex];
    if (!currentFamily.empty())
    {
      if (mBundledAmplifierProductFamilies[root] == currentFamily)
        return static_cast<int>(productIndex);
    }
    else if (root == static_cast<std::size_t>(current))
      return static_cast<int>(productIndex);
  }
  return -1;
}

std::string NeuralAmpModeler::_BundledAmplifierVariantPath(const std::string& productFamily,
                                                           const std::string& productVariant) const
{
  if (productFamily.empty() || productVariant.empty())
    return "";
  for (std::size_t index = 0; index < mBundledAmplifierPaths.size(); ++index)
  {
    if (mBundledAmplifierProductFamilies[index] == productFamily
        && mBundledAmplifierProductVariants[index] == productVariant)
      return mBundledAmplifierPaths[index];
  }
  return "";
}

void NeuralAmpModeler::_SelectBundledAmplifierVariant(const std::string& productVariant, const int side)
{
  if (_EditingAmpB())
  {
    // Channel switches on Amp B change only B's package; B's dials stay put.
    const std::filesystem::path currentB(_GetAmpBManifestPathSnapshot().Get());
    const int index = _BundledAmplifierIndexForPath(currentB);
    if (index < 0)
      return;
    const auto& family = mBundledAmplifierProductFamilies[static_cast<std::size_t>(index)];
    const auto& currentVariant = mBundledAmplifierProductVariants[static_cast<std::size_t>(index)];
    std::string nextVariant = productVariant;
    const auto dualVoices = dessamp::player::FactoryDualVoices(family);
    if (*dualVoices.left.left)
    {
      const auto pair = dessamp::player::SplitDualVariant(currentVariant);
      const std::string left = side == 0 ? productVariant : std::string(pair.first.empty() ? dualVoices.left.left : pair.first);
      const std::string right =
        side == 1 ? productVariant : std::string(pair.second.empty() ? dualVoices.right.left : pair.second);
      nextVariant = left + "-" + right;
    }
    const auto target = _BundledAmplifierVariantPath(family, nextVariant);
    if (target.empty() || std::filesystem::path(target).lexically_normal() == currentB.lexically_normal())
      return;
    _SetAmpBManifestPathAndRequest(target.c_str(), false);
    mDessPresetModified = true;
    _UpdateDessPresetUI();
    return;
  }
  // Route from the most recently requested channel, even if the previous
  // audio model is still playing while the new one is being prepared.
  std::optional<double> otherChannelGain;
  const auto currentPath = _GetPlayerManifestPathSnapshot(&otherChannelGain);
  const auto current = std::find(mBundledAmplifierPaths.begin(), mBundledAmplifierPaths.end(), currentPath.Get());
  if (current != mBundledAmplifierPaths.end())
  {
    const auto index = static_cast<std::size_t>(current - mBundledAmplifierPaths.begin());
    const auto& family = mBundledAmplifierProductFamilies[index];
    const auto dualVoices = dessamp::player::FactoryDualVoices(family);
    if (*dualVoices.left.left)
    {
      const auto currentPair = dessamp::player::SplitDualVariant(mBundledAmplifierProductVariants[index]);
      const std::string nextLeft =
        side == 0 ? productVariant : std::string(currentPair.first.empty() ? dualVoices.left.left : currentPair.first);
      const std::string nextRight =
        side == 1 ? productVariant
                  : std::string(currentPair.second.empty() ? dualVoices.right.left : currentPair.second);
      const std::string nextVariant = nextLeft + "-" + nextRight;
      const auto target = _BundledAmplifierVariantPath(family, nextVariant);
      if (target.empty() || target == *current) return;
      if (!GetParam(kPlayerMode)->Bool())
        _SetParameterValueFromMainThread(kPlayerMode, 1.0);
      if (!GetParam(kNAMActive)->Bool())
        _SetParameterValueFromMainThread(kNAMActive, 1.0);
      _SetPlayerManifestPathAndRequest(target.c_str(), false);
      mDessPresetModified = true;
      _UpdateDessPresetUI();
      return;
    }
    if (family == "fifty" || family == "shade")
    {
      const auto target = _BundledAmplifierVariantPath(family, productVariant);
      if (target.empty() || target == *current) return;
      if (!otherChannelGain)
      {
        if (const auto* defaults = _BundledFactoryDefaults(target))
          otherChannelGain = GetParam(kPlayerCondition1)->ToNormalized((*defaults)[kPlayerCondition1]);
        else
          otherChannelGain = 0.5; // Both archived gain-only packages have a midpoint manifest default.
      }
      const double outgoingGain = GetParam(kPlayerCondition1)->GetNormalized();
      if (!GetParam(kPlayerMode)->Bool())
        _SetParameterValueFromMainThread(kPlayerMode, 1.0);
      if (!GetParam(kNAMActive)->Bool())
        _SetParameterValueFromMainThread(kNAMActive, 1.0);
      // Request first so the outgoing model is held before its Gain changes.
      mConditionHoldRequest.store(_SetPlayerManifestPathAndRequest(target.c_str(), false, outgoingGain),
                                  std::memory_order_release);
      _SetParameterValueFromMainThread(kPlayerCondition1, *otherChannelGain);
      mDessPresetModified = true;
      _UpdateDessPresetUI();
      return;
    }
  }
  nam::player::Manifest activeManifest;
  bool haveManifest = false;
  {
    std::lock_guard<std::mutex> lock(mDSPLoadMutex);
    if (auto* model = mModel.load(std::memory_order_acquire))
    {
      if (model->IsPreparedPlayerMode() && model->GetPlayerManifest() != nullptr)
      {
        activeManifest = *model->GetPlayerManifest();
        haveManifest = true;
      }
    }
    if (!haveManifest && mStagedPlayerManifestForUI != nullptr)
    {
      activeManifest = *mStagedPlayerManifestForUI;
      haveManifest = true;
    }
  }
  if (!haveManifest || activeManifest.product_family.empty() || activeManifest.product_variant == productVariant)
    return;
  const std::string target = _BundledAmplifierVariantPath(activeManifest.product_family, productVariant);
  if (target.empty())
    return;
  _ConfirmRigChange([this, target](RigChangeChoice choice) {
    if (choice == RigChangeChoice::Discard && _RecallModelDefault(std::filesystem::u8path(target)))
      return;
    // Variant changes share the ordinary player/package load path. Restore the
    // player and amp gates just as catalog navigation does so a saved bypassed
    // or legacy state cannot make the visible selector appear ineffective.
    if (!GetParam(kPlayerMode)->Bool())
      _SetParameterValueFromMainThread(kPlayerMode, 1.0);
    if (!GetParam(kNAMActive)->Bool())
      _SetParameterValueFromMainThread(kNAMActive, 1.0);
    _SetPlayerManifestPathAndRequest(target.c_str(), true);
    mDessPresetModified = true;
    _UpdateDessPresetUI();
  });
}

void NeuralAmpModeler::_LoadBundledFactoryDefaults()
{
  mBundledFactoryDefaults.resize(mBundledAmplifierPaths.size());
  mBundledFactoryDefaultsValid.assign(mBundledAmplifierPaths.size(), false);
  WDL_String resourcePath;
  PlayerResourcePath(resourcePath, GetBundleID());
  if (!resourcePath.GetLength())
    return;
  const std::filesystem::path resources(resourcePath.Get());
  auto path = resources / "FactoryDefaults.json";
  if (!std::filesystem::exists(path))
    path = resources / "PrivateValidation" / "FactoryDefaults.json";
  if (!std::filesystem::exists(path))
    return;
  try
  {
    if (std::filesystem::file_size(path) > 65536U)
      throw std::runtime_error("Factory defaults exceed size limit");
    std::ifstream input(path);
    const auto document = nlohmann::json::parse(input);
    if (document.at("schema_version") != 1 || !document.at("amplifiers").is_array()
        || document.at("amplifiers").size() != mBundledAmplifierPaths.size())
      throw std::runtime_error("Factory defaults do not match the bundled catalogue");
    const auto choices = GetBundledIRChoices(GetBundleID());
    std::map<std::filesystem::path, std::string> cabinets;
    // Validate the whole bank before publishing any entry.
    for (std::size_t index = 0; index < mBundledAmplifierPaths.size(); ++index)
    {
      const auto manifest = nam::player::LoadManifest(mBundledAmplifierPaths[index]);
      const auto& entry = document.at("amplifiers").at(index);
      const auto cabinet = entry.value("cabinet", std::string("SHFLD-Mix.wav"));
      const auto choice = std::find_if(choices.begin(), choices.end(), [&](const BundledIRChoice& ir) {
        return std::filesystem::path(ir.second).filename() == cabinet;
      });
      if (choice == choices.end()) throw std::runtime_error("Factory default cabinet is unavailable: " + cabinet);
      cabinets.emplace(std::filesystem::path(mBundledAmplifierPaths[index]).lexically_normal(), choice->second);
      const auto& values = entry.at("parameters");
      if (entry.at("artifact_id") != manifest.artifact_id || entry.at("model_sha256") != manifest.model_sha256
          || !values.is_array()
          || (values.size() != kOxideLevel && values.size() != kFirstStereoParam
              && values.size() != kFirstFXParam
              && values.size() != kFirstFXParam + int(dessamp::fx::HeelBypass)
              && values.size() != kFirstFXParam + int(dessamp::fx::Division)
              && values.size() != kFirstFXParam + int(dessamp::fx::BendOn) && values.size() != kFirstExtraFX
              && values.size() != kInterfaceGain && values.size() != kInstrumentHeadroom && values.size() != kNumParams))
        throw std::runtime_error("Factory default identity mismatch");
      for (int param = 0; param < kNumParams; ++param)
      {
        // The original factory profiles have no per-pedal trim.
        const double value = static_cast<size_t>(param) < values.size() && !IsStereoOrFXParam(param)
                               ? values.at(param).get<double>()
                               : GetParam(param)->GetDefault();
        if (!std::isfinite(value) || value < GetParam(param)->GetMin() || value > GetParam(param)->GetMax())
          throw std::runtime_error("Factory default parameter is outside its host range");
        mBundledFactoryDefaults[index][param] = value;
      }
      if (mBundledFactoryDefaults[index][kNAMActive] != 1.0
          || mBundledFactoryDefaults[index][kPlayerMode] != 1.0
          || mBundledFactoryDefaults[index][kIRToggle] != 1.0)
        throw std::runtime_error("Factory defaults must enable the player and cabinet");
    }
    mFactoryCabinetByAmp = std::move(cabinets);
    mBundledFactoryDefaultsValid.assign(mBundledAmplifierPaths.size(), true);
  }
  catch (const std::exception& error)
  {
    std::cerr << "Factory defaults unavailable: " << error.what() << std::endl;
  }
}

const std::array<double, kNumParams>* NeuralAmpModeler::_BundledFactoryDefaults(
  const std::filesystem::path& path) const
{
  if (path == kVantaPath) return &mVantaDefaults;
  for (std::size_t index = 0; index < mBundledAmplifierPaths.size(); ++index)
    if (index < mBundledFactoryDefaultsValid.size() && mBundledFactoryDefaultsValid[index]
        && path.lexically_normal() == std::filesystem::path(mBundledAmplifierPaths[index]).lexically_normal())
      return &mBundledFactoryDefaults[index];
  return nullptr;
}

std::string NeuralAmpModeler::_DefaultCabinetForAmp(const std::filesystem::path& path) const
{
  const auto found = mFactoryCabinetByAmp.find(path.lexically_normal());
  return found == mFactoryCabinetByAmp.end() ? GetBundledDefaultIRPath(GetBundleID()) : found->second;
}

void NeuralAmpModeler::_ApplyBundledFactoryDefaults(const std::filesystem::path& path, const bool notifyHost)
{
  const auto* defaults = _BundledFactoryDefaults(path);
  if (!defaults)
    return;
  for (int param = 0; param < kNumParams; ++param)
  {
    // The legacy selector is not the conditioned catalogue index.
    if (param == kAmpModel || _IsRigParam(param) || IsStereoOrFXParam(param))
      continue;
    if (notifyHost)
      _SetParameterValueFromMainThread(param, GetParam(param)->ToNormalized(defaults->at(param)));
    else
      GetParam(param)->Set(defaults->at(param));
  }
  if (!notifyHost)
  {
    mBoostModelIdx.store(GetParam(kBoostModel)->Int(), std::memory_order_relaxed);
    mBoostActiveTarget.store(path != kVantaPath && GetParam(kBoostActive)->Bool(), std::memory_order_relaxed);
    for (int index = 0; index < kNumPlayerConditionParams; ++index)
      mPlayerConditionTargets[index].store(defaults->at(kFirstPlayerConditionParam + index) / 100.0,
                                           std::memory_order_relaxed);
  }
  _SetIRPathAndRequest(_DefaultCabinetForAmp(path).c_str());
}

int NeuralAmpModeler::_AmplifierStripIndex() const
{
  if (_EditingAmpB())
  {
    const WDL_String ampB = _GetAmpBManifestPathSnapshot();
    const int factoryB =
      _BundledProductIndexForBundledIndex(_BundledAmplifierIndexForPath(std::filesystem::path(ampB.Get())));
    if (factoryB >= 0 || !ampB.GetLength())
      return factoryB;
    return static_cast<int>(mBundledAmplifierProductRootIndices.size());
  }
  const int factory = _CurrentBundledAmplifierProductIndex();
  if (factory >= 0 || !_GetPlayerManifestPathSnapshot().GetLength())
    return factory;
  return static_cast<int>(mBundledAmplifierProductRootIndices.size());
}

void NeuralAmpModeler::_SelectCustomAmplifier()
{
  auto* ui = GetUI();
  if (!ui)
    return;
  const bool sideB = _EditingAmpB();
#if defined(OS_MAC) || defined(OS_IOS)
  if (mCancelTonePicker) { mCancelTonePicker(); mCancelTonePicker = {}; }
  if (_ShowToneLibrary(sideB, false)) return;
  auto* panel = ui->GetControlWithTag(kCtrlTagChoicePanel)->As<DessAmpChoicePanel>();
  panel->Present(sideB ? "Custom Amp B" : "Custom Amp A", "Choose an amplifier source.",
    {"CANCEL", "LOCAL AMP", "TONE3000"}, [this, sideB, panel](int choice) {
      panel->Dismiss();
      if (choice == 0) return;
      if (choice == 2) { _OpenTonePicker(sideB); return; }
      std::error_code ec;
      if (!sideB && std::filesystem::is_regular_file(mLastCustomAmpPath, ec))
      {
        panel->Present("Local amplifier", "Open a package or recall your last custom amp.",
          {"CANCEL", "OPEN FILE", "LAST CUSTOM"}, [this, sideB, panel](int local) {
            panel->Dismiss();
            if (local == 1) _ChooseCustomFile(sideB);
            if (local == 2) _LoadCustomAmplifier(mLastCustomAmpPath, sideB);
          });
      }
      else _ChooseCustomFile(sideB);
    });
#else
  std::error_code ec;
  if (!sideB && _CurrentBundledAmplifierIndex() >= 0 && std::filesystem::is_regular_file(mLastCustomAmpPath, ec))
    _LoadCustomAmplifier(mLastCustomAmpPath, sideB);
  else _ChooseCustomFile(sideB);
#endif
}

#if defined(OS_MAC) || defined(OS_IOS)
void NeuralAmpModeler::_OpenTonePicker(bool sideB, const std::string& toneID)
{
  if (mCancelTonePicker) { mCancelTonePicker(); mCancelTonePicker = {}; }
  const std::string original = sideB ? _GetAmpBManifestPathSnapshot().Get() : _GetPlayerManifestPathSnapshot().Get();
  std::weak_ptr<bool> alive = mLifetimeToken;
  mCancelTonePicker = dessamp::OpenTone3000Picker(GetUI()->GetWindow(),
    mDessPresetRootDirectory.parent_path() / "Amplifiers", toneID,
    [this, alive, sideB, original](std::filesystem::path path, std::string error) {
      if (alive.expired() || !GetUI()) return;
      if (!error.empty()) { _ShowMessageBox(GetUI(), error.c_str(), "TONE3000", kMB_OK); return; }
      if (!path.empty() && original == (sideB ? _GetAmpBManifestPathSnapshot().Get() : _GetPlayerManifestPathSnapshot().Get()))
        _UseStoredTone(path, sideB);
    });
}

void NeuralAmpModeler::_UseStoredTone(const std::filesystem::path& path, bool sideB)
{
  if (sideB)
  {
    _SetAmpBManifestPathAndRequest(path.u8string().c_str(), true);
    mDessPresetModified = true;
    _UpdateDessPresetUI();
    _SetPlayerPage(kAmpPage);
    return;
  }
  _ConfirmRigChange([this, path](RigChangeChoice) {
    if (!GetParam(kPlayerMode)->Bool()) _SetParameterValueFromMainThread(kPlayerMode, 1.0);
    if (!GetParam(kNAMActive)->Bool()) _SetParameterValueFromMainThread(kNAMActive, 1.0);
    _SetPlayerManifestPathAndRequest(path.u8string().c_str(), true);
    mLastCustomAmpPath = path;
    _SyncDessPresetScopeToCurrentAmplifier();
    mDessPresetModified = true;
    _UpdateDessPresetUI();
    _SetPlayerPage(kAmpPage);
  });
}

bool NeuralAmpModeler::_ShowToneLibrary(bool sideB, bool fromBadge)
{
  const auto library = mDessPresetRootDirectory.parent_path() / "Amplifiers";
  auto entries = dessamp::ListTone3000Entries(library);
  if (entries.empty() && !fromBadge) return false;
  const auto selected = std::filesystem::u8path(sideB ? _GetAmpBManifestPathSnapshot().Get() : _GetPlayerManifestPathSnapshot().Get());
  const auto current = std::find_if(entries.begin(), entries.end(), [&](const auto& item) { return item.path == selected; });
  const std::string toneID = current == entries.end() ? "" : current->toneID;
  std::vector<std::string> labels{"Browse TONE3000...", "Open local .dess..."};
  if (!toneID.empty()) labels.emplace_back("Other captures from this tone...");
  std::error_code fileError;
  const auto lastLocal = mLastCustomAmpPath;
  const bool offerLastLocal = !sideB && std::filesystem::is_regular_file(lastLocal, fileError)
    && std::none_of(entries.begin(), entries.end(), [&](const auto& entry) { return entry.path == lastLocal; });
  const int lastLocalIndex = offerLastLocal ? static_cast<int>(labels.size()) : -1;
  if (offerLastLocal) labels.emplace_back("Last local amplifier");
  const size_t first = labels.size();
  int checked = -1;
  for (const auto& entry : entries)
  {
    if (entry.path == selected) checked = static_cast<int>(labels.size());
    labels.push_back(entry.title == entry.capture ? entry.title : entry.title + " / " + entry.capture);
  }
  auto* head = GetUI()->GetControlWithTag(kCtrlTagPlayerHead)->As<DessAmpHeadControl>();
  auto* strip = GetUI()->GetControlWithTag(kCtrlTagPlayerFactoryStrip);
  head->ShowCaptureMenu(labels, checked, fromBadge ? head->CapturePlate() : strip->GetRECT(), sideB,
    [this, sideB, selected, toneID, entries = std::move(entries), first, lastLocal, lastLocalIndex](int index) {
      if (index == 0) { _OpenTonePicker(sideB); return; }
      if (index == 1) { _ChooseCustomFile(sideB); return; }
      if (index == 2 && !toneID.empty()) { _OpenTonePicker(sideB, toneID); return; }
      if (index >= 0 && index == lastLocalIndex) { _LoadCustomAmplifier(lastLocal, sideB); return; }
      if (index < 0 || static_cast<size_t>(index) < first) return;
      const auto item = static_cast<size_t>(index) - first;
      if (item >= entries.size() || entries[item].path == selected) return;
      try
      {
        const auto imported = nam::player::ImportDessPackage(entries[item].path, entries[item].path.parent_path());
        _UseStoredTone(imported.manifest.manifest_path, sideB);
      }
      catch (const std::exception& e) { _ShowMessageBox(GetUI(), e.what(), "Capture unavailable", kMB_OK); }
    });
  return true;
}
#endif

void NeuralAmpModeler::_ChooseCustomFile(bool sideB)
{
  WDL_String fileName, directory;
  std::weak_ptr<bool> alive = mLifetimeToken;
  GetUI()->PromptForFile(fileName, directory, EFileAction::Open, "dess",
    [this, alive, sideB](const WDL_String& selected, const WDL_String&) {
      if (!alive.expired() && selected.GetLength())
        _LoadCustomAmplifier(std::filesystem::u8path(selected.Get()), sideB);
    });
}

void NeuralAmpModeler::_LoadCustomAmplifier(const std::filesystem::path& path)
{
  _LoadCustomAmplifier(path, _EditingAmpB());
}

void NeuralAmpModeler::_LoadCustomAmplifier(const std::filesystem::path& path, const bool sideB)
{
  if (sideB)
  {
    try
    {
      // Validate and copy into the library exactly as for side A, then let the
      // Amp B loader prepare it off the audio thread.
      const auto imported =
        nam::player::ImportDessPackage(path, mDessPresetRootDirectory.parent_path() / "Amplifiers");
      _SetAmpBManifestPathAndRequest(imported.manifest.manifest_path.u8string().c_str(), true);
      mDessPresetModified = true;
      _UpdateDessPresetUI();
      _SetPlayerPage(kAmpPage);
    }
    catch (const std::exception& error)
    {
      if (auto* ui = GetUI())
        _ShowMessageBox(ui, error.what(), "Could not load Amp B", kMB_OK);
    }
    return;
  }
  _ConfirmRigChange([this, path](RigChangeChoice) { _ApplyCustomAmplifier(path); });
}

void NeuralAmpModeler::_ApplyCustomAmplifier(const std::filesystem::path& path)
{
  try
  {
    auto imported = std::make_unique<nam::player::ImportedAmplifier>(
      nam::player::ImportDessPackage(path, mDessPresetRootDirectory.parent_path() / "Amplifiers"));
    const auto libraryPath = imported->manifest.manifest_path;
    // Only change the active rig after the package and its neural runtime pass validation.
    if (!GetParam(kPlayerMode)->Bool())
      _SetParameterValueFromMainThread(kPlayerMode, 1.0);
    if (!GetParam(kNAMActive)->Bool())
      _SetParameterValueFromMainThread(kNAMActive, 1.0);
    {
      std::lock_guard<std::mutex> lock(mDSPLoadMutex);
      mImportedAmp = std::move(imported);
      _SetPlayerManifestPathAndRequest(libraryPath.u8string().c_str(), true);
    }
    mLastCustomAmpPath = libraryPath;
    if (!_RestoreLastAmpPreset(libraryPath))
    {
      mLive.canReturn = false;
      mLive.selected = -1;
      mDessPresetPath.clear();
      mDessPresetLabel = "Model Default";
      mDessPresetModified = false;
      _UpdateDessPresetUI();
    }
    _SetPlayerPage(kAmpPage);
  }
  catch (const std::exception& error)
  {
    if (path == mLastCustomAmpPath)
      mLastCustomAmpPath.clear();
    if (auto* ui = GetUI())
      _ShowMessageBox(ui, error.what(), "Could not load custom amplifier", kMB_OK);
  }
}

void NeuralAmpModeler::_SelectBundledAmplifier(const int next)
{
  if (next < 0 || next >= static_cast<int>(mBundledAmplifierProductRootIndices.size()))
    return;
  if (_EditingAmpB())
  {
    // Amp B keeps the rig, its preset and side A untouched; it only swaps B's head.
    const std::size_t target = mBundledAmplifierProductRootIndices[static_cast<std::size_t>(next)];
    if (_AmplifierStripIndex() != next)
    {
      _SetAmpBManifestPathAndRequest(mBundledAmplifierPaths[target].c_str(), true);
      mDessPresetModified = true;
      _UpdateDessPresetUI();
    }
    if (mPlayerPage != kAmpPage) _SetPlayerPage(kAmpPage);
    _UpdatePlayerControls();
    return;
  }
  if (next == _CurrentBundledAmplifierProductIndex() && GetParam(kPlayerMode)->Bool() && GetParam(kNAMActive)->Bool())
  {
    if (mPlayerPage != kAmpPage) _SetPlayerPage(kAmpPage);
    return;
  }
  _ConfirmRigChange([this, next](RigChangeChoice) {
    _ApplyBundledAmplifier(next);
    _SetPlayerPage(kAmpPage);
  });
}

void NeuralAmpModeler::_ApplyBundledAmplifier(const int next)
{
  const auto previous = _GetPlayerManifestPathSnapshot();
  if (previous.GetLength() && _CurrentBundledAmplifierIndex() < 0)
  {
    const auto path = std::filesystem::u8path(previous.Get());
    if (path.extension() == ".dess")
      mLastCustomAmpPath = path;
  }
  const std::size_t target = mBundledAmplifierProductRootIndices[static_cast<std::size_t>(next)];
  if (_RestoreLastAmpPreset(mBundledAmplifierPaths[target])) return;
  if (!GetParam(kPlayerMode)->Bool())
    _SetParameterValueFromMainThread(kPlayerMode, 1.0);
  if (!GetParam(kNAMActive)->Bool())
    _SetParameterValueFromMainThread(kNAMActive, 1.0);
  _ApplyBundledFactoryDefaults(mBundledAmplifierPaths[target], true);
  _SetPlayerManifestPathAndRequest(mBundledAmplifierPaths[target].c_str(), true);
  mLive.canReturn = false;
  mLive.selected = -1;
  mDessPresetPath.clear();
  mDessPresetLabel = "Model Default";
  mDessPresetModified = false;
  _UpdateDessPresetUI();
}

void NeuralAmpModeler::_UpdateDessPresetUI()
{
  auto* ui = GetUI();
  if (ui == nullptr)
    return;
  auto* raw = ui->GetControlWithTag(kCtrlTagPlayerManifest);
  if (raw == nullptr)
    return;

  std::string directory = mDessPresetDirectory.string();
  if (!directory.empty() && directory.back() != std::filesystem::path::preferred_separator)
    directory.push_back(std::filesystem::path::preferred_separator);
  const bool hasDefault = _BundledFactoryDefaults(std::filesystem::u8path(_GetPlayerManifestPathSnapshot().Get())) != nullptr;
  raw->As<DessAmpModelSelectorControl>()->SetPresetState(
    mDessPresetLabel.c_str(), mDessPresetPath.u8string().c_str(), directory.c_str(), hasDefault, mDessPresetModified,
    mSceneFile.empty() ? -1 : mLive.selected);
}

