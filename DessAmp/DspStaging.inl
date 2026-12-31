// Off-audio-thread DSP staging, atomic module handoff, calibration, and boost/IR loading.
// Included into NeuralAmpModeler.cpp so all platform project targets build it uniformly.

WDL_String NeuralAmpModeler::_GetNAMPathSnapshot() const
{
  std::lock_guard<std::mutex> lock(mPathMutex);
  return mNAMPath;
}

WDL_String NeuralAmpModeler::_GetPlayerManifestPathSnapshot(std::optional<double>* otherChannelGain) const
{
  std::lock_guard<std::mutex> lock(mPathMutex);
  if (otherChannelGain) *otherChannelGain = mOtherChannelGain;
  return mPlayerManifestPath;
}

WDL_String NeuralAmpModeler::_GetIRPathSnapshot() const
{
  std::lock_guard<std::mutex> lock(mPathMutex);
  return mIRPath;
}

WDL_String NeuralAmpModeler::_GetBoostNAMPathSnapshot() const
{
  std::lock_guard<std::mutex> lock(mPathMutex);
  return mBoostNAMPath;
}

void NeuralAmpModeler::_SetNAMPath(const char* path)
{
  std::lock_guard<std::mutex> lock(mPathMutex);
  mNAMPath.Set(path == nullptr ? "" : path);
}

void NeuralAmpModeler::_SetPlayerManifestPath(const char* path)
{
  std::lock_guard<std::mutex> lock(mPathMutex);
  mOtherChannelGain.reset();
  mPlayerManifestPath.Set(path == nullptr ? "" : path);
  mVantaSelected.store(!strcmp(mPlayerManifestPath.Get(), kVantaPath), std::memory_order_release);
}

unsigned int NeuralAmpModeler::_SetPlayerManifestPathAndRequest(const char* path, const bool applyManifestDefaults,
                                                                const std::optional<double> otherChannelGain)
{
  std::lock_guard<std::mutex> lock(mPathMutex);
  mOtherChannelGain = otherChannelGain;
  mPlayerManifestPath.Set(path == nullptr ? "" : path);
  mVantaSelected.store(!strcmp(mPlayerManifestPath.Get(), kVantaPath), std::memory_order_release);
  const unsigned int request = mAmpLoadRequest.fetch_add(1, std::memory_order_acq_rel) + 1U;
  mApplyPlayerDefaultsRequest.store(applyManifestDefaults ? request : 0U, std::memory_order_release);
  return request;
}

void NeuralAmpModeler::_SetIRPath(const char* path)
{
  std::lock_guard<std::mutex> lock(mPathMutex);
  mPickedIR.reset();
  mIRPath.Set(path == nullptr ? "" : path);
}

void NeuralAmpModeler::_SetIRPathAndRequest(const char* path, std::unique_ptr<dsp::ImpulseResponse::IRData> decoded)
{
  std::lock_guard<std::mutex> lock(mPathMutex);
  mPickedIR = std::move(decoded);
  mIRPath.Set(path == nullptr ? "" : path);
  mIRLoadRequest.fetch_add(1, std::memory_order_release);
}

void NeuralAmpModeler::_RequestIRReload()
{
  std::lock_guard<std::mutex> lock(mPathMutex);
  mIRLoadRequest.fetch_add(1, std::memory_order_release);
}

void NeuralAmpModeler::_SetBoostNAMPath(const char* path)
{
  std::lock_guard<std::mutex> lock(mPathMutex);
  mBoostNAMPath.Set(path == nullptr ? "" : path);
}

void NeuralAmpModeler::_ApplyDSPStaging(const bool ampActiveForBlock)
{
  // Never destroy DSP objects on the render thread. A swap/clear is deferred
  // while its single retirement slot is awaiting main-thread reclamation.
  if (mRetiredModel.load(std::memory_order_acquire) == nullptr
      && mShouldRemoveModel.exchange(false, std::memory_order_acq_rel))
  {
    ResamplingNAM* old = mModel.exchange(nullptr, std::memory_order_acq_rel);
    if (old != nullptr)
      mRetiredModel.store(old, std::memory_order_release);
    mModelCleared = true;
  }
  if (mRetiredIR.load(std::memory_order_acquire) == nullptr
      && mShouldRemoveIR.exchange(false, std::memory_order_acq_rel))
  {
    auto* old = mIR.exchange(nullptr, std::memory_order_acq_rel);
    if (old != nullptr)
      mRetiredIR.store(old, std::memory_order_release);
  }
  if (mRetiredBoostModel.load(std::memory_order_acquire) == nullptr
      && mShouldRemoveBoostModel.exchange(false, std::memory_order_acq_rel))
  {
    auto* old = mBoostModel.exchange(nullptr, std::memory_order_acq_rel);
    if (old != nullptr)
      mRetiredBoostModel.store(old, std::memory_order_release);
    mBoostModelCleared = true;
  }

  const std::uint64_t audioEpoch = mAudioConfigEpoch.load(std::memory_order_acquire);
  if (mRetiredModel.load(std::memory_order_acquire) == nullptr)
  {
    auto* current = mModel.load(std::memory_order_acquire);
    const bool currentModelUsable = current != nullptr && current->GetPreparedEpoch() == audioEpoch;
    // A model chosen while AMP is bypassed is fully prepared off the render
    // thread, but adoption waits until AMP is re-enabled. Retaining the live
    // object keeps one continuous identity-resampler history and prevents a
    // bypass-only selection from causing a phase reset or dropout.
    const bool deferBypassedReplacement = !ampActiveForBlock && currentModelUsable;
    if (!deferBypassedReplacement)
    {
      if (auto* pending = mPendingModel.exchange(nullptr, std::memory_order_acq_rel))
      {
        if (pending->GetPreparedEpoch() != audioEpoch
            || pending->GetPreparedRequestToken() != mAmpLoadRequest.load(std::memory_order_acquire)
            || pending->GetPreparedSelection() != mAmpModelIdx.load(std::memory_order_acquire)
            || pending->IsPreparedPlayerMode() != mPlayerModeTarget.load(std::memory_order_acquire))
          mRetiredModel.store(pending, std::memory_order_release);
        else
        {
          auto* old = mModel.exchange(pending, std::memory_order_acq_rel);
          if (old != nullptr)
            mRetiredModel.store(old, std::memory_order_release);
          _PublishModelMetadata(*pending);
          // Publish model-dependent level changes before this same render block
          // reads mInputGain/mOutputGain. Deferring these calls to OnIdle would
          // process one block using metadata from the previous model.
          _SetInputGain();
          _SetOutputGain();
          mModelCleared = false;
          mNewModelLoadedInDSP = true;
        }
      }
    }
  }
  if (mRetiredBoostModel.load(std::memory_order_acquire) == nullptr)
  {
    if (auto* pending = mPendingBoostModel.exchange(nullptr, std::memory_order_acq_rel))
    {
      if (pending->GetPreparedEpoch() != audioEpoch
          || pending->GetPreparedRequestToken() != mBoostLoadRequest.load(std::memory_order_acquire)
          || pending->GetPreparedSelection() != mBoostModelIdx.load(std::memory_order_acquire)
          || !mBoostActiveTarget.load(std::memory_order_acquire))
        mRetiredBoostModel.store(pending, std::memory_order_release);
      else
      {
        auto* old = mBoostModel.exchange(pending, std::memory_order_acq_rel);
        if (old != nullptr)
          mRetiredBoostModel.store(old, std::memory_order_release);
        mBoostModelCleared = false;
        mNewBoostModelLoadedInDSP = true;
      }
    }
  }
  // Amp B and its cabinet. Removal and adoption never destroy on this thread.
  if (mRetiredModelB.load(std::memory_order_acquire) == nullptr
      && mShouldRemoveModelB.exchange(false, std::memory_order_acq_rel))
  {
    if (auto* old = mModelB.exchange(nullptr, std::memory_order_acq_rel))
      mRetiredModelB.store(old, std::memory_order_release);
    mModelBCleared.store(true, std::memory_order_release);
  }
  if (mRetiredIRB.load(std::memory_order_acquire) == nullptr
      && mShouldRemoveIRB.exchange(false, std::memory_order_acq_rel))
  {
    if (auto* old = mIRB.exchange(nullptr, std::memory_order_acq_rel))
      mRetiredIRB.store(old, std::memory_order_release);
  }
  if (mRetiredModelB.load(std::memory_order_acquire) == nullptr)
  {
    if (auto* pending = mPendingModelB.exchange(nullptr, std::memory_order_acq_rel))
    {
      if (pending->GetPreparedEpoch() != audioEpoch
          || pending->GetPreparedRequestToken() != mAmpBLoadRequest.load(std::memory_order_acquire)
          || mStereoModeTarget.load(std::memory_order_acquire) != 2)
        mRetiredModelB.store(pending, std::memory_order_release);
      else
      {
        if (auto* old = mModelB.exchange(pending, std::memory_order_acq_rel))
          mRetiredModelB.store(old, std::memory_order_release);
        mNewModelBLoadedInDSP.store(true, std::memory_order_release);
      }
    }
  }
  if (mRetiredIRB.load(std::memory_order_acquire) == nullptr)
  {
    if (auto* pending = mPendingIRB.exchange(nullptr, std::memory_order_acq_rel))
    {
      if (pending->GetPreparedEpoch() != audioEpoch
          || pending->GetPreparedRequestToken() != mIRLoadRequest.load(std::memory_order_acquire)
          || !_DualAmpActive())
        mRetiredIRB.store(pending, std::memory_order_release);
      else if (auto* old = mIRB.exchange(pending, std::memory_order_acq_rel))
        mRetiredIRB.store(old, std::memory_order_release);
    }
  }

  if (mRetiredIR.load(std::memory_order_acquire) == nullptr)
  {
    if (auto* pending = mPendingIR.exchange(nullptr, std::memory_order_acq_rel))
    {
      if (pending->GetPreparedEpoch() != audioEpoch
          || pending->GetPreparedRequestToken() != mIRLoadRequest.load(std::memory_order_acquire))
        mRetiredIR.store(pending, std::memory_order_release);
      else
      {
        auto* old = mIR.exchange(pending, std::memory_order_acq_rel);
        if (old != nullptr)
          mRetiredIR.store(old, std::memory_order_release);
        mNewIRLoadedInDSP = true;
      }
    }
  }
}

void NeuralAmpModeler::_PublishModelMetadata(ResamplingNAM& model) noexcept
{
  mModelMetadataEpoch.store(model.GetPreparedEpoch(), std::memory_order_relaxed);
  mModelMetadataSelection.store(model.GetPreparedSelection(), std::memory_order_relaxed);
  mModelMetadataLatency.store(model.GetLatency(), std::memory_order_relaxed);
  mModelMetadataHasInputLevel.store(model.HasInputLevel(), std::memory_order_relaxed);
  mModelMetadataHasOutputLevel.store(model.HasOutputLevel(), std::memory_order_relaxed);
  mModelMetadataHasLoudness.store(model.HasLoudness(), std::memory_order_relaxed);
  mModelMetadataInputLevel.store(model.HasInputLevel() ? model.GetInputLevel() : 0.0, std::memory_order_relaxed);
  mModelMetadataOutputLevel.store(model.HasOutputLevel() ? model.GetOutputLevel() : 0.0, std::memory_order_relaxed);
  mModelMetadataLoudness.store(model.HasLoudness() ? model.GetLoudness() : 0.0, std::memory_order_relaxed);
  mModelMetadataRequest.store(model.GetPreparedRequestToken(), std::memory_order_release);
}

void NeuralAmpModeler::_FallbackDSP(iplug::sample** inputs, iplug::sample** outputs, const size_t numChannels,
                                    const size_t numFrames)
{
  for (auto c = 0; c < numChannels; c++)
    for (auto s = 0; s < numFrames; s++)
      outputs[c][s] = inputs[c][s];
}

std::optional<double> NeuralAmpModeler::_ModelInputReferenceDBU() const
{
  if (_UsesCircuitReference()) return std::nullopt;
  // Acquire the metadata publication before reading its relaxed fields. The
  // metadata describes the currently adopted object, which remains the DSP
  // source while a replacement selection is loading or parked in bypass.
  const unsigned int metadataRequest = mModelMetadataRequest.load(std::memory_order_acquire);
  const bool haveCurrentModel =
    mAmpActiveTarget.load(std::memory_order_acquire) && mModel.load(std::memory_order_acquire) != nullptr
    && metadataRequest == mAmpLoadRequest.load(std::memory_order_acquire)
    && mModelMetadataSelection.load(std::memory_order_relaxed) == mAmpModelIdx.load(std::memory_order_acquire)
    && mModelMetadataEpoch.load(std::memory_order_relaxed) == mAudioConfigEpoch.load(std::memory_order_acquire);
  if (!haveCurrentModel) return std::nullopt;
  // Use the documented 0 dBu fallback for models without a measured reference.
  return mModelMetadataHasInputLevel.load(std::memory_order_relaxed)
    ? mModelMetadataInputLevel.load(std::memory_order_relaxed) : 0.0;
}

double NeuralAmpModeler::_SharedInputDB() const
{
  const double manual = GetParam(kInputLevel)->Value();
  if (!_UsesCircuitReference()) return manual;
  double correction = 0.;
  dessamp::InterfaceInput::Trim(GetParam(kInstrumentHeadroom)->Value(), correction);
  const double value = manual + correction;
  const double step = std::round(value * 10.) * .1;
  return std::abs(value - step) < 1.e-10 ? step : value;
}

void NeuralAmpModeler::_SetInputGain()
{
  double inputGainDB = _SharedInputDB();
  if (_UsesCircuitReference())
  {
    if (GetParam(kVantaChannel)->Int() == nam::vanta::kFire && GetParam(kNAMActive)->Bool())
      inputGainDB += dessamp::InterfaceInput::FireDriveDB;
  }
  else if (GetParam(kCalibrateInput)->Bool())
    if (const auto reference = _ModelInputReferenceDBU())
      inputGainDB += GetParam(kInputCalibrationLevel)->Value() - *reference;
  mInputGain.store(DBToAmp(inputGainDB), std::memory_order_release);
}

void NeuralAmpModeler::_SetOutputGain()
{
  double gainDB = GetParam(kOutputLevel)->Value();
  const auto metadataRequest = mModelMetadataRequest.load(std::memory_order_acquire);
  const bool haveCurrentMetadata =
    mAmpActiveTarget.load(std::memory_order_acquire) && mModel.load(std::memory_order_acquire) != nullptr
    && metadataRequest == mAmpLoadRequest.load(std::memory_order_acquire)
    && mModelMetadataSelection.load(std::memory_order_relaxed) == mAmpModelIdx.load(std::memory_order_acquire)
    && mModelMetadataEpoch.load(std::memory_order_relaxed) == mAudioConfigEpoch.load(std::memory_order_acquire);
  if (haveCurrentMetadata)
  {
    const int outputMode = GetParam(kOutputMode)->Int();
    switch (outputMode)
    {
      case 1: // Normalized
        if (mModelMetadataHasLoudness.load(std::memory_order_relaxed))
        {
          const double targetLoudness = -18.0;
          gainDB += targetLoudness - mModelMetadataLoudness.load(std::memory_order_relaxed);
        }
        break;
      case 2: // Calibrated
        if (mModelMetadataHasOutputLevel.load(std::memory_order_relaxed))
          gainDB +=
            mModelMetadataOutputLevel.load(std::memory_order_relaxed) - GetParam(kInputCalibrationLevel)->Value();
        break;
      case 0: // Raw
      default: break;
    }
  }
  mOutputGain.store(DBToAmp(gainDB), std::memory_order_release);
}

std::string NeuralAmpModeler::_GetAmpModelName(int ampModelValue)
{
  // State 3 is the historical unshipped DessBlock-red slot. It previously
  // fell back to DessTortion-red, so preserve that sound for saved sessions.
  switch (ampModelValue)
  {
    case 0: return "DessTortion-blue";
    case 1:
    case 3: return "DessTortion-red";
    case 2: return "DessBlock-green";
    case 4: return "SickDess";
    default: return "DessTortion-blue";
  }
}

std::string NeuralAmpModeler::_LoadModelForGain(const std::string& ampModel, int gainValue,
                                                const unsigned int requestToken, const int requestedAmpIndex)
{
  // Clamp gain value to valid range
  if (gainValue < 0)
    gainValue = 0;
  if (gainValue > 10)
    gainValue = 10;

  if (ampModel == "Custom")
    return ""; // Custom model handled separately

  // Handle DessTortion-blue (Index 2)
  if (ampModel == "DessTortion-blue")
  {
    // Load static model: DessParametric.nam (remapped)
    // It handles gain via mCurrentParams
    WDL_String resourcePath;
    PlayerResourcePath(resourcePath, GetBundleID());
    WDL_String modelPath;
    modelPath.Set(resourcePath.Get());
    modelPath.Append("/models/DessTortion-blue/DessTortion-blue.nam");

    if (!std::filesystem::exists(modelPath.Get()))
    {
      std::string errorMsg = "DessTortion-blue model not found: " + std::string(modelPath.Get());
      std::cerr << errorMsg << std::endl;
      return errorMsg;
    }
    return _StageModel(modelPath, requestToken, requestedAmpIndex);
  }

  // Handle DessTortion-red (Index 1 in new enum)
  if (ampModel == "DessTortion-red")
  {
    WDL_String resourcePath;
    PlayerResourcePath(resourcePath, GetBundleID());
    WDL_String modelPath;
    modelPath.Set(resourcePath.Get());
    modelPath.Append("/models/DessTortion-red/DessTortion-red.nam");

    if (!std::filesystem::exists(modelPath.Get()))
    {
      std::string errorMsg = "DessTortion-red model not found: " + std::string(modelPath.Get());
      std::cerr << errorMsg << std::endl;
      return errorMsg;
    }
    return _StageModel(modelPath, requestToken, requestedAmpIndex);
  }

  // Handle DessBlock-green (Index 2 in the enum)
  if (ampModel == "DessBlock-green")
  {
    WDL_String resourcePath;
    PlayerResourcePath(resourcePath, GetBundleID());
    WDL_String modelPath;
    modelPath.Set(resourcePath.Get());
    modelPath.Append("/models/DessBlock-green/model.nam");

    if (!std::filesystem::exists(modelPath.Get()))
    {
      return "DessBlock-green model not found: " + std::string(modelPath.Get());
    }
    return _StageModel(modelPath, requestToken, requestedAmpIndex);
  }

  if (ampModel == "SickDess")
  {
    WDL_String resourcePath;
    PlayerResourcePath(resourcePath, GetBundleID());
    WDL_String modelPath;
    modelPath.Set(resourcePath.Get());
    modelPath.Append("/models/SickDess/SickDess.nam");

    if (!std::filesystem::exists(modelPath.Get()))
    {
      return "SickDess model not found: " + std::string(modelPath.Get());
    }
    return _StageModel(modelPath, requestToken, requestedAmpIndex);
  }

  // Legacy code for non-parametric models (should not be reached with new enum)
  // Lock gain for DessTortion (Only 5 and 6 available)
  if (ampModel == "DessTortion")
  {
    if (gainValue <= 5)
      gainValue = 5;
    else
      gainValue = 6;
  }

  // Build model filename: {ampModel}-{gainValue} (e.g., "DessBlock-1", "DessCut-5")
  std::stringstream ss;
  ss << ampModel << "-" << gainValue;
  std::string modelBaseName = ss.str();

  // Get resource path - iPlug2 stores resources in the bundle
  WDL_String resourcePath;
  PlayerResourcePath(resourcePath, GetBundleID());

  // Build path: models/{ampModel}/{ampModel}-{gainValue}.nam
  WDL_String modelPath;
  modelPath.Set(resourcePath.Get());
  modelPath.Append("/models/");
  modelPath.Append(ampModel.c_str());
  modelPath.Append("/");
  modelPath.Append(modelBaseName.c_str());
  modelPath.Append(".nam");

  // Check if .nam file exists
  if (!std::filesystem::exists(modelPath.Get()))
  {
    // Try directory format (config.json + weights.npy)
    modelPath.Set(resourcePath.Get());
    modelPath.Append("/models/");
    modelPath.Append(ampModel.c_str());
    modelPath.Append("/");
    modelPath.Append(modelBaseName.c_str());
    modelPath.Append("/config.json");
    if (!std::filesystem::exists(modelPath.Get()))
    {
      std::string errorMsg = "Model file not found: " + modelBaseName;
      std::cerr << errorMsg << std::endl;
      return errorMsg;
    }
    // Remove /config.json to get directory path
    modelPath.remove_filepart();
  }

  return _StageModel(modelPath, requestToken, requestedAmpIndex);
}

std::string NeuralAmpModeler::_StagePlayerManifest(const WDL_String& manifestPath, const unsigned int requestToken,
                                                   const int requestedAmpIndex)
{
  const std::uint64_t preparedEpoch = mAudioConfigEpoch.load(std::memory_order_acquire);
  if ((preparedEpoch & 1U) != 0U)
    return "";
  const double sampleRate = mAudioSampleRate.load(std::memory_order_acquire);
  const int maxBlockSize = mAudioMaxBlockSize.load(std::memory_order_acquire);
  try
  {
    auto imported = std::move(mImportedAmp);
    const auto path = std::filesystem::u8path(manifestPath.Get());
    const bool useImport = imported && imported->manifest.manifest_path == path;
    auto manifest = std::make_shared<nam::player::Manifest>(
      useImport ? std::move(imported->manifest) : nam::player::LoadManifest(path, kNumPlayerConditionParams));
    // Factory voicing is a product setting, not a new trained artifact. Keep
    // immutable package bytes intact; only this instance's defaults change.
    if (const auto* defaults = _BundledFactoryDefaults(std::filesystem::u8path(manifestPath.Get())))
      for (std::size_t index = 0; index < manifest->controls.size(); ++index)
        manifest->controls[index].default_value = manifest->controls[index].ModelValueFromNormalized(
          defaults->at(kFirstPlayerConditionParam + index) / 100.0);
    std::unique_ptr<nam::DSP> model = useImport ? std::move(imported->model) : nam::player::LoadPlayerDSP(*manifest);
    const double modelSampleRate = model->GetExpectedSampleRate();
    if (std::isfinite(modelSampleRate) && modelSampleRate > 0.0
        && std::abs(modelSampleRate - manifest->sample_rate) > 1.0e-6)
      throw std::invalid_argument("Manifest sample_rate disagrees with the loaded model");

    const bool applyDefaults = requestToken == mApplyPlayerDefaultsRequest.load(std::memory_order_acquire);
    const int playerParameterCount = manifest->PlayerParameterCount();
    std::vector<double> modelParameters(static_cast<std::size_t>(playerParameterCount), 0.5);
    std::array<double, kNumPlayerConditionParams> normalizedValues{};
    for (int index = 0; index < playerParameterCount; ++index)
    {
      const auto& control = manifest->controls[static_cast<std::size_t>(index)];
      const double normalized =
        applyDefaults ? control.NormalizedDefault()
                      : mPlayerConditionTargets[static_cast<std::size_t>(index)].load(std::memory_order_acquire);
      normalizedValues[static_cast<std::size_t>(index)] = normalized;
      modelParameters[static_cast<std::size_t>(index)] = control.ModelValueFromNormalized(normalized);
    }
    model->SetDefaultParams(
      modelParameters.empty() ? nullptr : modelParameters.data(), static_cast<int>(modelParameters.size()));

    auto temp = std::make_unique<ResamplingNAM>(std::move(model), sampleRate);
    temp->SetPlayerManifest(manifest);
    temp->SetPreparedPlayerMode(true);
    temp->Reset(sampleRate, maxBlockSize);
    temp->SetPreparedEpoch(preparedEpoch);
    temp->SetPreparedRequest(requestToken, requestedAmpIndex);
    temp->SetPreparedPath(manifest->manifest_path.u8string().c_str());

    if (preparedEpoch != mAudioConfigEpoch.load(std::memory_order_acquire)
        || requestToken != mAmpLoadRequest.load(std::memory_order_acquire)
        || requestedAmpIndex != mAmpModelIdx.load(std::memory_order_acquire)
        || !mPlayerModeTarget.load(std::memory_order_acquire))
      return "";

    if (applyDefaults)
    {
      for (int index = 0; index < kNumPlayerConditionParams; ++index)
      {
        const double normalized =
          index < playerParameterCount ? normalizedValues[static_cast<std::size_t>(index)] : 0.5;
        mPlayerConditionTargets[static_cast<std::size_t>(index)].store(normalized, std::memory_order_release);
        mPendingPlayerDefaults[static_cast<std::size_t>(index)].store(normalized, std::memory_order_release);
      }
      mPendingPlayerDefaultsRequest.store(requestToken, std::memory_order_release);
      mApplyPlayerDefaultsRequest.store(0U, std::memory_order_release);
    }

    // The render thread remains the sole owner of live-DSP adoption, but the
    // editor may already present the validated package and accept parameter
    // edits when a standalone audio device has not produced its first block.
    mStagedPlayerManifestForUI = manifest;
    mStagedPlayerManifestRequest = requestToken;
    mStagedPlayerManifestSelection = requestedAmpIndex;
    mStagedPlayerManifestEpoch = preparedEpoch;
    mStagedPlayerManifestUIChanged.store(true, std::memory_order_release);
    delete mPendingModel.exchange(temp.release(), std::memory_order_acq_rel);
  }
  catch (const std::exception& error)
  {
    std::cerr << "Failed to load player artifact" << std::endl;
    std::cerr << error.what() << std::endl;
    return error.what();
  }
  return "";
}

std::string NeuralAmpModeler::_StageModel(const WDL_String& modelPath, const unsigned int requestToken,
                                          const int requestedAmpIndex)
{
  const std::uint64_t preparedEpoch = mAudioConfigEpoch.load(std::memory_order_acquire);
  if ((preparedEpoch & 1U) != 0U)
    return "";
  const double sampleRate = mAudioSampleRate.load(std::memory_order_acquire);
  const int maxBlockSize = mAudioMaxBlockSize.load(std::memory_order_acquire);
  try
  {
    auto dspPath = std::filesystem::u8path(modelPath.Get());
    std::unique_ptr<nam::DSP> model = nam::get_dsp(dspPath);
    std::unique_ptr<ResamplingNAM> temp = std::make_unique<ResamplingNAM>(std::move(model), sampleRate);
    temp->SetPreparedPlayerMode(false);
    const int globalParams = temp->NumGlobalParams();
    if (globalParams < 0 || globalParams > 1)
      throw std::invalid_argument("DessAmp amp slots support fixed snapshots or one Gain condition");
    if (globalParams == 1)
    {
      const double defaultCondition = mTargetGain.load(std::memory_order_relaxed);
      temp->SetDefaultParams(&defaultCondition, 1);
    }
    temp->Reset(sampleRate, maxBlockSize);
    temp->SetPreparedEpoch(preparedEpoch);
    temp->SetPreparedRequest(requestToken, requestedAmpIndex);
    temp->SetPreparedPath(modelPath.Get());

    if (preparedEpoch != mAudioConfigEpoch.load(std::memory_order_acquire)
        || requestToken != mAmpLoadRequest.load(std::memory_order_acquire)
        || requestedAmpIndex != mAmpModelIdx.load(std::memory_order_acquire)
        || mPlayerModeTarget.load(std::memory_order_acquire))
      return "";

    delete mPendingModel.exchange(temp.release(), std::memory_order_acq_rel);
  }
  catch (const std::exception& e)
  {
    std::cerr << "Failed to read DSP module" << std::endl;
    std::cerr << e.what() << std::endl;
    return e.what();
  }
  return "";
}

dsp::wav::LoadReturnCode NeuralAmpModeler::_StageIR(const WDL_String& irPath, const unsigned int requestToken,
                                                    const bool forAmpB, const dsp::ImpulseResponse::IRData* decoded)
{
  const std::uint64_t preparedEpoch = mAudioConfigEpoch.load(std::memory_order_acquire);
  if ((preparedEpoch & 1U) != 0U)
    return dsp::wav::LoadReturnCode::SUCCESS;
  const double sampleRate = mAudioSampleRate.load(std::memory_order_acquire);
  const int maxBlockSize = mAudioMaxBlockSize.load(std::memory_order_acquire);
  dsp::wav::LoadReturnCode wavState = dsp::wav::LoadReturnCode::ERROR_OTHER;
  try
  {
#ifdef OS_IOS
    const auto irPathU8 = dessamp::cabinet::Resolve(irPath.Get(), mDessPresetRootDirectory.parent_path() / "Cabinets");
#else
    const auto irPathU8 = std::filesystem::u8path(irPath.Get());
#endif
    auto temp = decoded ? std::make_unique<CabinetResponse>(*decoded, sampleRate)
                        : std::make_unique<CabinetResponse>(irPathU8.string().c_str(), sampleRate);
    wavState = temp->GetWavState();
    if (wavState == dsp::wav::LoadReturnCode::SUCCESS)
    {
      temp->PrepareBuffers(kNumChannelsInternal, maxBlockSize);
      // Only a bundled cabinet gets the mic. A custom file can itself
      // contain an exported DessCab pose, including at the same filename.
      if (!forAmpB && dc::supports(sampleRate))
        for (const auto& ir : GetBundledIRChoices(GetBundleID()))
          if (std::filesystem::u8path(ir.second).lexically_normal() == irPathU8.lexically_normal())
          {
            temp->mic.prepare(sampleRate, dc::profileForFile(ir.second));
            temp->movable = true;
            break;
          }
      temp->SetPreparedEpoch(preparedEpoch);
      temp->SetPreparedRequestToken(requestToken);
      if (preparedEpoch != mAudioConfigEpoch.load(std::memory_order_acquire)
          || requestToken != mIRLoadRequest.load(std::memory_order_acquire))
        return dsp::wav::LoadReturnCode::SUCCESS;
      auto& pending = forAmpB ? mPendingIRB : mPendingIR;
      delete pending.exchange(temp.release(), std::memory_order_acq_rel);
    }
  }
  catch (const std::exception& e)
  {
    wavState = dsp::wav::LoadReturnCode::ERROR_OTHER;
    std::cerr << "Caught unhandled exception while attempting to load IR:" << std::endl;
    std::cerr << e.what() << std::endl;
  }

  return wavState;
}


void NeuralAmpModeler::_InitToneStack()
{
  // If you want to customize the tone stack, then put it here!
  mToneStack = std::make_unique<dsp::tone_stack::BasicNamToneStack>();
  mToneStackB = std::make_unique<dsp::tone_stack::BasicNamToneStack>();
}
void NeuralAmpModeler::_ProcessInput(iplug::sample** inputs, const size_t nFrames, const size_t nChansIn,
                                     const size_t nChansOut)
{
  mLimitDry = false;
  if (nChansOut != 1 || mInputArray.empty())
    return;

  // Every block starts from silence so zero-input configurations cannot reuse
  // samples from the previous callback.
  std::fill(mInputArray[0].begin(), mInputArray[0].begin() + nFrames, 0.0);
  if (nChansIn == 0 || inputs == nullptr)
    return;

  // The standalone opens only the selected instrument input. A host may
  // supply a stereo bus. Reduce it to the same mono feed the amp receives.
  double gain = mInputGain.load(std::memory_order_acquire);
#ifndef APP_API
  gain /= (float)nChansIn;
#endif
  // The head crossfade and input ramp overlap. Feed the delayed dry tap
  // at most the common trim, even for the last samples before bypass.
  // Leave the signal entering the pedals, gate and heads untouched.
  mLimitDry = _UsesCircuitReference();
  double common = mLimitDry ? DBToAmp(_SharedInputDB()) : 1.;
#ifndef APP_API
  common /= (float)nChansIn;
#endif
  // An interface adjustment and a manual knob change follow the same short ramp.
  // Initialize straight at the requested gain on the first block after reset.
  if (mRunningInputGain < 0.) mTargetInputGain = mRunningInputGain = gain;
  if (gain != mTargetInputGain)
  {
    mTargetInputGain = gain;
    mInputRamp = std::max(1, int(.005 * GetSampleRate()));
  }
  for (size_t s = 0; s < nFrames; ++s)
  {
    if (mInputRamp > 0)
    {
      mRunningInputGain += (gain - mRunningInputGain) / mInputRamp;
      if (--mInputRamp == 0) mRunningInputGain = gain;
    }
    if (mLimitDry)
      mDryScale[s] = mRunningInputGain > common ? common / mRunningInputGain : 1.;
    double v = mRunningInputGain * inputs[0][s];
    for (size_t c = 1; c < nChansIn; ++c) v += mRunningInputGain * inputs[c][s];
    mInputArray[0][s] = v;
  }
}

void NeuralAmpModeler::_ProcessOutput(iplug::sample** sideA, iplug::sample** sideB, iplug::sample** onset,
                                      iplug::sample** outputs, const size_t nFrames, const size_t nChansOut,
                                      const int stereoMode)
{
  if (!outputs || !nChansOut || !nFrames) return;
  if (!sideA || !sideA[0] || nFrames > mStereoLeft.size())
  {
    for (size_t c = 0; c < nChansOut; ++c)
      if (outputs[c]) std::fill_n(outputs[c], nFrames, 0.);
    return;
  }

  // The mono dry path can read directly from the cabinet. A chorus needs
  // separate L/R histories even when both sides use the same amp.
  auto* left = sideA[0];
  auto* right = sideA[0];
  if (stereoMode)
  {
    dessamp::stereo::Settings settings;
    settings.mode = static_cast<dessamp::stereo::Mode>(stereoMode);
    settings.delayMs = mStereoDelayTarget.load(std::memory_order_acquire);
    settings.humanize = mStereoHumanizeTarget.load(std::memory_order_acquire);
    settings.width = mStereoWidthTarget.load(std::memory_order_acquire);
    settings.mix = mStereoMixTarget.load(std::memory_order_acquire);
    mDoubler.Process(sideA[0], sideB == nullptr ? nullptr : sideB[0], onset == nullptr ? nullptr : onset[0],
                     mStereoLeft.data(), mStereoRight.data(), static_cast<int>(nFrames), settings, nChansOut >= 2);
    left = mStereoLeft.data();
    right = mStereoRight.data();
  }
  else
  {
    mDoubler.Bypass();
    if (mFX.PostActive())
    {
      left = mStereoLeft.data();
      right = mStereoRight.data();
      std::copy_n(sideA[0], nFrames, left);
      if (nChansOut > 1) std::copy_n(sideA[0], nFrames, right);
    }
  }

  // Output controls the entire rig, including repeats already in the buffer.
  // Limit device peaks once, after the wet/dry mix and final gain.
  if (mFX.PostActive()) mFX.Post(left, nChansOut > 1 ? right : nullptr, static_cast<int>(nFrames));
  const double gain = mOutputGain.load(std::memory_order_acquire);
  for (size_t c = 0; c < nChansOut; ++c)
  {
    if (!outputs[c]) continue;
    const auto* source = c % 2 == 0 ? left : right;
    for (size_t i = 0; i < nFrames; ++i)
    {
      const double scaled = gain * source[i];
      const double finite = std::isfinite(scaled) ? scaled : 0.;
#if defined(APP_API) || defined(OS_IOS)
      outputs[c][i] = std::clamp(finite, -1., 1.);
#else
      outputs[c][i] = finite;
#endif
    }
  }
}

void NeuralAmpModeler::_InitBoost()
{
  mBoostModel.store(nullptr, std::memory_order_release);
  _SetBoostNAMPath("");
}

std::string NeuralAmpModeler::_StageBoostModel(const WDL_String& modelPath, const unsigned int requestToken,
                                               const int requestedBoostIndex)
{
  const std::uint64_t preparedEpoch = mAudioConfigEpoch.load(std::memory_order_acquire);
  if ((preparedEpoch & 1U) != 0U)
    return "";
  const double sampleRate = mAudioSampleRate.load(std::memory_order_acquire);
  const int maxBlockSize = mAudioMaxBlockSize.load(std::memory_order_acquire);
  try
  {
    auto dspPath = std::filesystem::u8path(modelPath.Get());
    std::unique_ptr<nam::DSP> model = nam::get_dsp(dspPath);
    const int controls = model->NumGlobalParams();
    if (controls != 0 && (requestedBoostIndex != kVerdantDriveIndex || controls != 1))
      return "Unsupported drive control layout";
    std::unique_ptr<ResamplingNAM> temp = std::make_unique<ResamplingNAM>(std::move(model), sampleRate);
    temp->Reset(sampleRate, maxBlockSize);
    temp->SetPreparedEpoch(preparedEpoch);
    temp->SetPreparedRequest(requestToken, requestedBoostIndex);
    temp->SetPreparedPath(modelPath.Get());
    if (preparedEpoch != mAudioConfigEpoch.load(std::memory_order_acquire)
        || requestToken != mBoostLoadRequest.load(std::memory_order_acquire)
        || requestedBoostIndex != mBoostModelIdx.load(std::memory_order_acquire)
        || !mBoostActiveTarget.load(std::memory_order_acquire))
      return "";
    delete mPendingBoostModel.exchange(temp.release(), std::memory_order_acq_rel);
  }
  catch (const std::exception& e)
  {
    return e.what();
  }
  return "";
}

std::string NeuralAmpModeler::_LoadBoostModel(const std::string& modelName, const unsigned int requestToken,
                                              const int requestedBoostIndex)
{
  WDL_String resourcePath;
  PlayerResourcePath(resourcePath, GetBundleID());

  if (resourcePath.GetLength() == 0)
    return "Failed to get resource path";

  WDL_String path;
  path.Set(resourcePath.Get());
  path.Append("/models/DessDrive/");
  path.Append(modelName.c_str());
  path.Append(".nam");

  return _StageBoostModel(path, requestToken, requestedBoostIndex);
}

// Bundled drive file stems (Drives/<stem>.nam), not user-facing names.
std::string NeuralAmpModeler::_GetBoostModelName(int index)
{
  switch (index)
  {
    case 0: return "OD808";
    case 1: return "SD1";
    case 2: return "TS9";
    case 3: return "aesahaettr";
    default: return "OD808";
  }
}


// ---------------------------------------------------------------------------
// Dual Amp: side B uses the same loader rules as side A. Everything here runs
// on the main/loader side; the render thread only adopts prepared objects.

WDL_String NeuralAmpModeler::_GetAmpBManifestPathSnapshot() const
{
  std::lock_guard<std::mutex> lock(mPathMutex);
  return mAmpBManifestPath;
}

void NeuralAmpModeler::_SetAmpBManifestPathAndRequest(const char* path, const bool applyManifestDefaults)
{
  std::lock_guard<std::mutex> lock(mPathMutex);
  mAmpBManifestPath.Set(path == nullptr ? "" : path);
  const unsigned int request = mAmpBLoadRequest.fetch_add(1, std::memory_order_acq_rel) + 1U;
  mApplyAmpBDefaultsRequest.store(applyManifestDefaults ? request : 0U, std::memory_order_release);
}

std::string NeuralAmpModeler::_StageAmpBManifest(const WDL_String& manifestPath, const unsigned int requestToken)
{
  const std::uint64_t preparedEpoch = mAudioConfigEpoch.load(std::memory_order_acquire);
  if ((preparedEpoch & 1U) != 0U)
    return "";
  const double sampleRate = mAudioSampleRate.load(std::memory_order_acquire);
  const int maxBlockSize = mAudioMaxBlockSize.load(std::memory_order_acquire);
  try
  {
    const auto path = std::filesystem::u8path(manifestPath.Get());
    auto manifest = std::make_shared<nam::player::Manifest>(nam::player::LoadManifest(path, kNumPlayerConditionParams));
    if (const auto* defaults = _BundledFactoryDefaults(path))
      for (std::size_t index = 0; index < manifest->controls.size(); ++index)
        manifest->controls[index].default_value = manifest->controls[index].ModelValueFromNormalized(
          defaults->at(kFirstPlayerConditionParam + index) / 100.0);
    std::unique_ptr<nam::DSP> model = nam::player::LoadPlayerDSP(*manifest);

    const bool applyDefaults = requestToken == mApplyAmpBDefaultsRequest.load(std::memory_order_acquire);
    const int parameterCount = manifest->PlayerParameterCount();
    std::vector<double> modelParameters(static_cast<std::size_t>(parameterCount), 0.5);
    std::array<double, kNumPlayerConditionParams> normalizedValues{};
    for (int index = 0; index < parameterCount; ++index)
    {
      const auto& control = manifest->controls[static_cast<std::size_t>(index)];
      const double normalized =
        applyDefaults ? control.NormalizedDefault()
                      : mAmpBConditionTargets[static_cast<std::size_t>(index)].load(std::memory_order_acquire);
      normalizedValues[static_cast<std::size_t>(index)] = normalized;
      modelParameters[static_cast<std::size_t>(index)] = control.ModelValueFromNormalized(normalized);
    }
    model->SetDefaultParams(
      modelParameters.empty() ? nullptr : modelParameters.data(), static_cast<int>(modelParameters.size()));

    auto temp = std::make_unique<ResamplingNAM>(std::move(model), sampleRate);
    temp->SetPlayerManifest(manifest);
    temp->SetPreparedPlayerMode(true);
    temp->Reset(sampleRate, maxBlockSize);
    temp->SetPreparedEpoch(preparedEpoch);
    temp->SetPreparedRequest(requestToken, -1);
    temp->SetPreparedPath(manifest->manifest_path.u8string().c_str());

    if (preparedEpoch != mAudioConfigEpoch.load(std::memory_order_acquire)
        || requestToken != mAmpBLoadRequest.load(std::memory_order_acquire) || !_DualAmpActive())
      return "";

    if (applyDefaults)
    {
      for (int index = 0; index < kNumPlayerConditionParams; ++index)
      {
        const double normalized = index < parameterCount ? normalizedValues[static_cast<std::size_t>(index)] : 0.5;
        mAmpBConditionTargets[static_cast<std::size_t>(index)].store(normalized, std::memory_order_release);
        mPendingAmpBDefaults[static_cast<std::size_t>(index)].store(normalized, std::memory_order_release);
      }
      mPendingAmpBDefaultsRequest.store(requestToken, std::memory_order_release);
      mApplyAmpBDefaultsRequest.store(0U, std::memory_order_release);
    }
    delete mPendingModelB.exchange(temp.release(), std::memory_order_acq_rel);
    // Amp B runs through its own instance of the current cabinet.
    const unsigned int irRequest = mIRLoadRequest.load(std::memory_order_acquire);
    if (mIRActiveTarget.load(std::memory_order_acquire)
        && irRequest == mHandledIRLoadRequest.load(std::memory_order_acquire))
      _StageIR(_GetIRPathSnapshot(), irRequest, true);
  }
  catch (const std::exception& error)
  {
    std::cerr << "Failed to load Amp B" << std::endl;
    std::cerr << error.what() << std::endl;
    return error.what();
  }
  return "";
}
