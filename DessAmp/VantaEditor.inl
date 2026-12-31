// The indicator, silk-screen, controls and pots remain live at every scale.
// The stock preset picker, IR loader, effects, tuner and settings are shared.
void NeuralAmpModeler::_AttachVantaEditor(IGraphics* g)
{
  using namespace vanta_ui;
  const SurfaceControl::Faces heads{g->LoadBitmap(VANTA_GREEN_FN), g->LoadBitmap(VANTA_BLUE_FN),
                                    g->LoadBitmap(VANTA_HEAD_FN), g->LoadBitmap(VANTA_FIRE_FN)};
  const auto cap = g->LoadBitmap(VANTA_DIAL_FN);
  g->AttachControl(new SurfaceControl(g->GetBounds(), heads), kSurface);
  g->AttachControl(new Pages([this,g](DessAmpPage page) {
    if (auto* board = g->GetControlWithTag(kCtrlTagFXPanel)) board->Hide(true);
    _SetPlayerPage(page);
  }), kTabs);
  g->AttachControl(new ChannelSwitch(mVanta.hasFire(), [this](IControl& control, int ch) {
    // Switching untouched factory sounds is navigation. Any edits already
    // made by the player still need the normal unsaved-preset prompt.
    const bool pristine = !mDessPresetModified;
    const bool followed = _FollowFactoryPedals(ch);
    control.SetValueFromUserInput(GetParam(kVantaChannel)->ToNormalized(ch));
    if (followed && pristine)
    {
      mDessPresetLabel = dessamp::factory::ForChannel(ch, mFactoryBlueBoost).label;
      mDessPresetModified = false;
      _UpdateDessPresetUI();
    }
  }), kChannel);
  for (int ch = 0; ch < 4; ++ch)
  {
    for (int i = 0; i < nam::vanta::Count; ++i)
    {
      const int slot = nam::vanta::Count * ch + i;
      const int param = ch == 3 ? kFirstFireKnob + i : kFirstVantaKnob + slot;
      auto* knob = new Knob(box(center(i), 555, 127, 140), param, ch == 3 ? kFireLegends[i] : kLegends[i], cap, ch);
      g->AttachControl(knob, kParameter + slot);
      knob->SetTooltip(ch == 3 ? (i == 5 ? "Shorten the low end. Zero keeps the original response."
        : i == 6 ? "Clear the mids. Set Tight and Focus to zero for the original Fire capture."
        : i == 0 ? "Captured Gain runs from 2 to 8. Double-click the number to type a value."
        : i == 4 ? "Captured Presence runs from 1 to 7. Double-click the number to type a value."
        : "Captured positions 4 to 9. Shift for fine control between detents.")
        : i == nam::vanta::Volume ? "Channel volume before the power valves"
        : i == nam::vanta::Presence ? "High-frequency feedback"
        : i == nam::vanta::Resonance ? "Low-frequency feedback"
        : "Drag to adjust. Shift for fine control. Double-click the value to type or the dial to reset.");
      knob->Hide(ch != GetParam(kVantaChannel)->Int());
    }
  }

  g->AttachControl(new Meter(IRECT(36, 58, 46, 190)), kCtrlTagInputMeter);
  g->AttachControl(new Trim(cap, 107, kInputLevel, "INPUT", "dB"), kCtrlTagPlayerInputKnob)
    ->SetTooltip("Adjust the guitar level before the pedals and amp.");
  g->AttachControl(new Trim(cap, 251, kNoiseGateThreshold, "GATE", "dB", kNoiseGateActive), kCtrlTagPlayerGateKnob)
    ->SetTooltip("Noise gate threshold");
  g->AttachControl(new Switch(271, kNoiseGateActive), kCtrlTagPlayerGateToggle)->SetTooltip("Enable or bypass the gate");
  g->AttachControl(new Trim(cap, 377, kFirstFXParam + int(dessamp::fx::Tune), "SHIFT", "st"), kShift)
    ->SetTooltip("Shift every string by up to one octave");
  g->AttachControl(new Trim(cap, 1020, kStereoDelay, "", "ms", kStereoMode), kDoubleTime)
    ->SetTooltip("Delay of the second take in stereo");
  g->AttachControl(new DoubleTakeButton);
  g->AttachControl(new Switch(1074, kStereoMode), kDouble)->SetTooltip("Enable or bypass Double Take");
  g->AttachControl(new Trim(cap, 1173, kOutputLevel, "OUTPUT", "dB"), kCtrlTagPlayerOutputKnob)
    ->SetTooltip("Output trim after the cabinet and FX");
  g->AttachControl(new Meter(IRECT(1234, 58, 1244, 190)), kCtrlTagOutputMeter);

  g->AttachControl(new Effects([this, g](IControl*) {
    if (auto* panel = g->GetControlWithTag(kCtrlTagFXPanel))
    {
      panel->As<DessAmpFXPanel>()->Update(_FXSettings());
      panel->Hide(!panel->IsHidden());
    }
  }), kCtrlTagFXButton)->SetTooltip("Pre and post effects, MIDI Learn and live scenes");
  g->AttachControl(new vanta_ui::Tuner([this](IControl*) { _ShowTuner(true); }), kCtrlTagTunerButton)
    ->SetTooltip("Chromatic tuner");
  g->AttachControl(new FeedbackButton([this](IControl*) { _ShowFeedback(); }))
    ->SetTooltip("About DessAmp, feedback and credits");
  g->AttachControl(new DessAmpIconButtonControl(box(1229, 30, 48, 42), DessAmpIconButtonControl::Icon::Settings,
    [g](IControl*) { g->GetControlWithTag(kCtrlTagSettingsBox)->Hide(false); }),
    kCtrlTagPlayerSettingsButton)->SetTooltip("Set interface gain and check audio settings");
  g->AttachControl(new PowerSwitch(g->LoadBitmap(VANTA_SWITCH_FN)), kCtrlTagPlayerPowerButton)
    ->SetTooltip("Enable or bypass the amplifier. The cabinet stays independent.");
}

void NeuralAmpModeler::_AttachVantaDoubleTake(IGraphics* g)
{
  using namespace vanta_ui;
  const auto cap = g->LoadBitmap(VANTA_DIAL_FN);
  g->AttachControl(new TakePanel(g->GetBounds()), kTakePanel, "DOUBLE_TAKE");
  g->AttachControl(new Switch(521, kStereoMode, 299), kNoTag, "DOUBLE_TAKE");
  const char* text[] = {"DELAY", "HUMANIZE", "WIDTH", "MIX"};
  const char* hints[] = {"Set the delay of the copy in milliseconds",
                         "Vary timing and level on pick attacks and add slow timing drift",
                         "0% centers both takes. 100% puts the original left and the copy right.",
                         "0% original only. 50% equal levels. 100% copy only."};
  for (int i = 0; i < 4; ++i)
  {
    auto* knob = new Trim(cap, 445 + 130.f * i, kStereoDelay + i, text[i], i ? "%" : "ms", -1, 415);
    g->AttachControl(knob, kNoTag, "DOUBLE_TAKE")->SetTooltip(hints[i]);
  }
  showDouble(g, false);
}

void NeuralAmpModeler::_AttachVantaMic(IGraphics* g)
{
  using namespace vanta_ui;
  const auto cap = g->LoadBitmap(VANTA_DIAL_FN);
  constexpr auto group = "VANTA_MIC";
  g->AttachControl(new MicStage(g->LoadBitmap(VANTA_MIC_FN)), kMotion, group);
  g->AttachControl(new Trim(cap, 116, kMicRadius, "POSITION", "%", -1, 531), kNoTag, group)
    ->SetTooltip("Position from the centre of the dust cap to the rim");
  g->AttachControl(new Trim(cap, 256, kMicDistance, "DISTANCE", "cm", -1, 531), kNoTag, group)
    ->SetTooltip("Distance from the grille");
  g->AttachControl(new MicReset, kNoTag, group);
  for (int i = 0; i < 2; ++i)
  {
    const int enable = i ? kCabHighOn : kCabLowOn;
    const float x = i ? 1164.f : 1024.f;
    g->AttachControl(new Trim(cap, x, i ? kCabHigh : kCabLow, i ? "HIGH CUT" : "LOW CUT", "Hz", enable, 606),
                     kNoTag, "CAB_CUTS")
      ->SetTooltip(i ? "Low-pass frequency in Hz, 12 dB per octave" : "High-pass frequency in Hz, 12 dB per octave");
    g->AttachControl(new Switch(x+38,enable,556),kNoTag,"CAB_CUTS")
      ->SetTooltip(i ? "Enable the high cut after the cabinet" : "Enable the low cut after the cabinet");
  }
  g->ForControlInGroup("CAB_CUTS", [](IControl* control) { control->Hide(true); });
  g->ForControlInGroup(group, [](IControl* control) { control->Hide(true); });
}

void NeuralAmpModeler::_UpdateVantaUI()
{
  using namespace vanta_ui;
  auto* g = GetUI();
  if (!g || !g->GetControlWithTag(kSurface)) return;
  const int channel = std::clamp(GetParam(kVantaChannel)->Int(), 0, 3);
  const bool amp = mPlayerPage != kCabPage;
  const bool on = GetParam(kNAMActive)->Bool();
  const bool cab = GetParam(kIRToggle)->Bool();
  g->GetControlWithTag(kSurface)->As<SurfaceControl>()->configure(channel, amp, on);
  g->GetControlWithTag(kTabs)->As<Pages>()->configure(amp, cab);
  g->GetControlWithTag(kCtrlTagPlayerPowerButton)->Hide(!amp);
  g->GetControlWithTag(kChannel)->Hide(!amp);
  for (int i = 0; i < 4 * nam::vanta::Count; ++i)
    if (auto* knob = g->GetControlWithTag(kParameter + i))
      knob->Hide(!amp || i / nam::vanta::Count != channel);
  if (auto* selector = g->GetControlWithTag(kCtrlTagPlayerManifest))
  {
    auto* presets = selector->As<DessAmpModelSelectorControl>();
    presets->SetQuick(true);
    presets->SetTargetAndDrawRECTs(kPreset);
    presets->SetReady(channel == 3 ? "Fire" : "Vanta", nam::vanta::Count, channel == 3 ? "Neural" : "Circuit");
    _UpdateDessPresetUI();
  }
  if (auto* cabinet = g->GetControlWithTag(kCtrlTagIRFileBrowser))
  {
    cabinet->SetTargetAndDrawRECTs(kCabinet);
    cabinet->Hide(amp);
    cabinet->As<Cabinet>()->setRate(GetSampleRate());
  }
  g->SetAllControlsDirty();
}
