// Performance scenes change the current head in place. No file load, graph
// rebuild, output trim change or preset confirmation on a footswitch press.
NeuralAmpModeler::LiveSound NeuralAmpModeler::_CurrentSound() const
{
  LiveSound sound{};
  for (int i = 0; i < kNumPlayerConditionParams; ++i)
    sound.values[i] = GetParam(kFirstPlayerConditionParam+i)->Value();
  for (int i = 0; i < dessamp::fx::PitchCC; ++i)
    sound.values[kNumPlayerConditionParams+i] = GetParam(kFirstFXParam+i)->Value();
  for (int i = dessamp::fx::BendOn; i <= dessamp::fx::BendReturn; ++i)
    sound.bend[i-dessamp::fx::BendOn] = GetParam(kFirstFXParam+i)->Value();
  for (int i = dessamp::fx::DriveOn; i < dessamp::fx::Count; ++i)
    sound.board[i-dessamp::fx::DriveOn] = GetParam(FXParam(i))->Value();
  if (mVantaSelected.load(std::memory_order_acquire))
  {
    auto& amp = sound.amp.emplace();
    sound.fire = _FireSettings();
    auto& cab = sound.cab.emplace();
    for (int i=0; i<int(cab.size()); ++i)
      cab[i] = GetParam(i<2 ? kMicRadius+i : kCabLowOn+i-2)->Value();
    for (int i = kVantaChannel; i < kMicRadius; ++i) amp[i - kVantaChannel] = GetParam(i)->Value();
  }
  return sound;
}

void NeuralAmpModeler::_ResetScenes()
{
  mLive = {};
  mBend.Clear();
  mSceneReadFailed = false;
  mLiveSounds.clear();
  mSceneFile.clear();
  if (mRigSettingsFile.empty() || mDessPresetDirectory.empty()) return;
  mSceneFile = mDessPresetDirectory / "live-scenes.json";
  std::error_code ec;
  if (!std::filesystem::exists(mSceneFile,ec) && !ec) return;
  try
  {
    if (!std::filesystem::is_regular_file(mSceneFile) || std::filesystem::file_size(mSceneFile)>262144)
      throw std::runtime_error("Invalid live bank");
    std::ifstream input(mSceneFile);
    const auto document = nlohmann::json::parse(input);
    if (document.at("version") != 1 || !document.at("slots").is_array())
      throw std::runtime_error("Unsupported live bank");
    for (const auto& entry : document.at("slots"))
    {
      const int pc = entry.at("program").get<int>();
      const auto& data = entry.at("values");
      LiveSound sound;
      if (pc < 0 || pc >= 128 || mLiveSounds.count(pc) || !data.is_array() || data.size() != sound.values.size())
        throw std::runtime_error("Invalid live slot");
      data.get_to(sound.values);
      if (entry.contains("vanta"))
      {
        const auto& data = entry.at("vanta");
        auto& amp = sound.amp.emplace();
        if (!data.is_array() || data.size() != amp.size()) throw std::runtime_error("Invalid Vanta scene");
        data.get_to(amp);
      }
      if (entry.contains("fire"))
      {
        const auto& data = entry.at("fire");
        auto& fire = sound.fire.emplace();
        if (!data.is_array() || data.size() != fire.size()) throw std::runtime_error("Invalid DessFire scene");
        data.get_to(fire);
      }
      if (entry.contains("cabinet"))
      {
        const auto& data = entry.at("cabinet");
        auto& cab = sound.cab.emplace();
        if (!data.is_array() || data.size()!=cab.size()) throw std::runtime_error("Invalid cabinet controls");
        data.get_to(cab);
      }
      if (entry.contains("bend"))
      {
        const auto& bend = entry.at("bend");
        if (!bend.is_array() || bend.size() != sound.bend.size()) throw std::runtime_error("Invalid bend settings");
        bend.get_to(sound.bend);
      }
      if (entry.contains("board"))
      {
        const auto& board = entry.at("board");
        if (!board.is_array() || board.size() != sound.board.size()) throw std::runtime_error("Invalid board settings");
        board.get_to(sound.board);
      }
      mLiveSounds[pc] = sound;
    }
  }
  // Never replace a bank with only the slots we happened to understand.
  catch (const std::exception&) { mLiveSounds.clear(); mSceneReadFailed = mLive.writeError = true; }
  _RefreshScenes();
}

void NeuralAmpModeler::_RefreshScenes()
{
  mLive.stored = 0;
  for (int i=0; i<4; ++i)
    if (mLiveSounds.count(mLive.bank*4+i)) mLive.stored |= 1<<i;
}

// SAVE uses the absolute program that is sounding. Only Store + letter
// chooses a destination from the bank currently being browsed.
bool NeuralAmpModeler::_StoreLiveScene(int pc)
{
  if (mSceneReadFailed || pc < 0 || pc >= 4 * dessamp::live::BankCount) return false;
  auto sounds = mLiveSounds;
  sounds[pc] = _CurrentSound();
  if (!mSceneFile.empty())
  {
    try
    {
      nlohmann::json slots = nlohmann::json::array();
      for (const auto& [program,sound] : sounds)
      {
        nlohmann::json slot{{"program",program},{"values",sound.values}};
        if (sound.amp) slot["vanta"] = *sound.amp;
        if (sound.fire) slot["fire"] = *sound.fire;
        if (sound.cab) slot["cabinet"] = *sound.cab;
        if (sound.bend != dessamp::fx::DefaultBend()) slot["bend"] = sound.bend;
        if (sound.board != dessamp::fx::DefaultBoard()) slot["board"] = sound.board;
        slots.push_back(std::move(slot));
      }
      std::filesystem::create_directories(mSceneFile.parent_path());
      auto tmp = mSceneFile;
      tmp += ".tmp";
      std::ofstream out(tmp);
      out << nlohmann::json{{"version",1},{"slots",slots}}.dump();
      out.close();
      if (!out) { mLive.writeError=true; return false; }
      std::filesystem::rename(tmp,mSceneFile);
    }
    catch (const std::exception&) { mLive.writeError=true; return false; }
  }
  mLive.writeError = false;
  mLiveSounds.swap(sounds);
  mLive.selected = pc;
  _RefreshScenes();
  if (!mSceneFile.empty())
  {
    mDessPresetModified = false;
    _UpdateDessPresetUI();
  }
  return true;
}

void NeuralAmpModeler::_LiveAction(int action)
{
  using namespace dessamp;
  if (action == live::Tuner)
  {
    if (auto* ui = GetUI())
      if (auto* panel = ui->GetControlWithTag(kCtrlTagTunerPanel)) _ShowTuner(panel->IsHidden());
    return;
  }
  if (action == live::Previous || action == live::Next)
  {
    mLive.bank = (mLive.bank + (action==live::Next ? 1 : live::BankCount-1)) % live::BankCount;
    _RefreshScenes();
    return;
  }
  if (action >= live::Store && action < live::Store+4)
  {
    _StoreLiveScene(mLive.bank*4 + action-live::Store);
    return;
  }
  const bool restore = action == live::Return;
  if (restore && !mLive.canReturn) return;
  if (!restore && (action < 0 || action > 127)) return;
  // A repeated program has no release. Use one excursion on an armed
  // slot, preserving its unsaved edits. Touch and MIDI share this path.
  if (!restore && action == mLive.selected && GetParam(FXParam(fx::BendOn))->Bool())
  {
    mBend.tap.store(true);
    return;
  }
  mBend.Clear();
  if (!mLive.canReturn)
  {
    mBeforeLive = _CurrentSound();
    mBeforeLiveModified = mDessPresetModified;
    mLive.canReturn = true;
  }
  auto sound = mBeforeLive;
  if (restore) mLive.canReturn = false;
  else
  {
    mLive.bank = action/4;
    _RefreshScenes();
    const auto found = mLiveSounds.find(action);
    if (found != mLiveSounds.end()) sound = found->second;
    else
    {
      // Only a gain identified by the manifest may be used for a starter
      // scene. Never repurpose a switch, morph axis or unrelated first knob.
      const int slot = action%4;
      if (sound.amp)
      {
        constexpr int voices[] = {nam::vanta::Green, nam::vanta::Blue, nam::vanta::Green, nam::vanta::Red};
        (*sound.amp)[0] = voices[slot];
      }
      if (mLiveGain >= 0 && mLiveGain < kNumPlayerConditionParams)
        sound.values[mLiveGain] = slot==0 ? 15 : slot==1 ? 66 : slot==2 ? 28 : 78;
      sound.bend = fx::DefaultBend();
      auto* pedal = sound.values.data()+kNumPlayerConditionParams;
      pedal[fx::ChorusOn] = slot==2;
      pedal[fx::DelayOn] = slot==3;
      pedal[fx::VerbOn] = slot==2 || slot==3;
      pedal[fx::Plate] = slot==3;
      pedal[fx::CompOn] = slot==0;
      if (slot==3) { pedal[fx::DelayMix]=21; pedal[fx::Feedback]=28; }
    }
  }
  mLive.selected = restore ? -1 : action;
  mApplyingScene = true;
  if (sound.amp && mVantaSelected.load(std::memory_order_acquire))
  {
    // Recall the controls before switching to the new voice.
    if (sound.cab)
      for (int j=0; j<int(sound.cab->size()); ++j)
      {
        const int id = j<2 ? kMicRadius+j : kCabLowOn+j-2;
        auto* p = GetParam(id);
        const auto value=std::clamp((*sound.cab)[j],p->GetMin(),p->GetMax());
        if (std::abs(p->Value()-value)>1.e-7) _SetParameterValueFromMainThread(id,p->ToNormalized(value));
      }
    if (sound.fire)
      for (int j = 0; j < nam::vanta::Count; ++j)
      {
        auto* p = GetParam(kFirstFireKnob+j);
        const auto value = std::clamp((*sound.fire)[j], p->GetMin(), p->GetMax());
        if (std::abs(p->Value()-value) > 1.e-7) _SetParameterValueFromMainThread(kFirstFireKnob+j, p->ToNormalized(value));
      }
    for (int i = kMicRadius - 1; i >= kVantaChannel; --i)
    {
      auto* p = GetParam(i);
      const auto value = std::clamp((*sound.amp)[i - kVantaChannel], p->GetMin(), p->GetMax());
      if (std::abs(p->Value() - value) > 1.e-7) _SetParameterValueFromMainThread(i, p->ToNormalized(value));
    }
  }
  for (int i=0; i<int(sound.values.size()); ++i)
  {
    const int effect = i-kNumPlayerConditionParams;
    if (effect==fx::SharedPedal || effect==fx::HeelBypass || effect==fx::Pitch ||
        effect==fx::Wah || effect==fx::Volume) continue;
    const int param = effect<0 ? kFirstPlayerConditionParam+i : kFirstFXParam+effect;
    auto* p = GetParam(param);
    const double value = std::clamp(sound.values[i],p->GetMin(),p->GetMax());
    if (std::abs(p->Value()-value)>1.e-7) _SetParameterValueFromMainThread(param,p->ToNormalized(value));
  }
  for (int i=fx::BendOn; i<=fx::BendReturn; ++i)
  {
    const int param = kFirstFXParam+i;
    auto* p = GetParam(param);
    const double value = fx::Constrain(i,sound.bend[i-fx::BendOn]);
    if (std::abs(p->Value()-value)>1.e-7) _SetParameterValueFromMainThread(param,p->ToNormalized(value));
  }
  for (int i=fx::DriveOn; i<fx::Count; ++i)
  {
    auto* p = GetParam(FXParam(i));
    const double value = fx::Constrain(i,sound.board[i-fx::DriveOn]);
    if (std::abs(p->Value()-value)>1.e-7) _SetParameterValueFromMainThread(FXParam(i),p->ToNormalized(value));
  }
  mApplyingScene = false;
  if (!mSceneFile.empty())
  {
    mDessPresetModified = restore && mBeforeLiveModified;
    _UpdateDessPresetUI();
  }
}

void NeuralAmpModeler::_PollFootswitch()
{
  using namespace dessamp;
  const auto now = live::FootInput::Now();
  if (mFoot.TakeTuner(now)) _LiveAction(live::Tuner);
  const int change = mFoot.direction.exchange(0) % live::BankCount;
  if (change)
  {
    mLive.bank = (mLive.bank+change+live::BankCount)%live::BankCount;
    _RefreshScenes();
  }
  const int pc = mFoot.TakeProgram(mLive.bank);
  if (pc>=0 && pc<128)
  {
    const double gap = now-mLastProgramAt;
    const bool duplicate = mLive.last==pc && gap < .12;
    const bool doubleD = mLive.last==pc && pc%4==3 && !duplicate && gap<.65;
    mLive.last = pc;
    if (!duplicate) mLastProgramAt = now;
    if (!duplicate)
    {
      auto* ui = GetUI();
      auto* tuner = ui ? ui->GetControlWithTag(kCtrlTagTunerPanel) : nullptr;
      if (tuner && !tuner->IsHidden()) _ShowTuner(false);
      else if (doubleD) _ShowTuner(true);
      else _LiveAction(pc);
    }
  }
}
