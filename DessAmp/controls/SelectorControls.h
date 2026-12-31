#pragma once

#include "Theme.h"

class DessAmpModelSelectorControl : public IControl
{
public:
  using PresetPathAction = std::function<void(const char*)>;
  using PresetSaveAction = std::function<void(const char*, bool)>;
  using PresetNavigationAction = std::function<void(int)>;
  DessAmpModelSelectorControl(const IRECT& bounds, PresetPathAction loadPreset, PresetSaveAction savePreset,
                             PresetNavigationAction navigatePreset, std::function<void(int)> saveScene)
  : IControl(bounds), mLoadPreset(std::move(loadPreset)), mSavePreset(std::move(savePreset)),
    mNavigatePreset(std::move(navigatePreset)), mSaveScene(std::move(saveScene)) { SetTextEntryLength(60); }
  void SetQuick(bool quick) { mQuick = quick; }
  void ChoosePreset()
  {
    if (!IsReady() || mPresetDirectory.empty()) return;
    mBank.Clear();
    mBank.SetRootTitle((mName + " presets").c_str());
    mBankFiles = dessamp::preset::Enumerate(mPresetDirectory);
    mBankScope = mPresetDirectory;
    mBankHasDefault = mHasDefault;
    const bool internal = mLiveProgram < 0 && mPresetPath.empty();
    mBankWithSounds = mQuick && mBankHasDefault;
    // Match the circular order of the preset arrows, including the reset entry
    // between the last factory sound and the first user file.
    if (mBankWithSounds)
      for (const auto& sound : dessamp::factory::bank)
        mBank.AddItem(sound.label, -1, internal && mPresetLabel == sound.label ? IPopupMenu::Item::kChecked : 0);
    if (mBankHasDefault)
      mBank.AddItem(mQuick ? "Reset amp and cab, keep FX" : "Model Default", -1,
                    internal && mPresetLabel == "Model Default" ? IPopupMenu::Item::kChecked : 0);
    if (mBankWithSounds && !mBankFiles.empty()) mBank.AddSeparator();
    for (const auto& file : mBankFiles)
      mBank.AddItem(dessamp::preset::Label(file).c_str(), -1, mLiveProgram < 0 && file == mPresetPath ? IPopupMenu::Item::kChecked : 0);
    if (!mBankHasDefault && mBankFiles.empty())
      mBank.AddItem("No saved presets yet", -1, IPopupMenu::Item::kDisabled);
    GetUI()->CreatePopupMenu(*this, mBank, mQuick ? QuickPicker() : PresetFieldHitBounds(), kNoValIdx);
  }
  void OnPopupMenuSelection(IPopupMenu* menu, int) override
  {
    if (!menu || !mLoadPreset || mBankScope != mPresetDirectory) return;
    int i = menu->GetChosenItemIdx();
    if (i < 0) return;
    if (mBankWithSounds)
    {
      if (i < static_cast<int>(dessamp::factory::bank.size()))
      {
        mLoadPreset(dessamp::factory::bank[i].key);
        return;
      }
      i -= static_cast<int>(dessamp::factory::bank.size());
    }
    if (mBankHasDefault && i-- == 0) { mLoadPreset(""); return; }
    if (mBankWithSounds && !mBankFiles.empty()) --i;
    if (i >= 0 && i < static_cast<int>(mBankFiles.size()))
      mLoadPreset(mBankFiles[i].u8string().c_str());
  }
  void ImportPreset()
  {
    WDL_String fileName;
    WDL_String path(mPresetDirectory.c_str());
    std::weak_ptr<bool> alive = mAlive;
    GetUI()->PromptForFile(
      fileName, path, EFileAction::Open, "desspreset",
      [this, alive](const WDL_String& selected, const WDL_String&) {
        if (alive.expired())
          return;
        if (selected.GetLength() && mLoadPreset)
          mLoadPreset(selected.Get());
      });
  }

  void SavePreset()
  {
    if (mLiveProgram >= 0)
    {
      mSaveScene(mLiveProgram);
      return;
    }
    if (!mPresetPath.empty())
    {
      if (mSavePreset)
        mSavePreset(mPresetPath.c_str(), false);
      return;
    }

    SavePresetAs();
  }

  void SavePresetAs()
  {
    if (!IsReady() || mPresetDirectory.empty()) return;
    mNamingScope = mPresetDirectory;
    // Returning an empty field lets the user type a name without first
    // deleting a suggested filename. Cancel never writes a file.
    GetUI()->CreateTextEntry(*this, DessAmpUI::Text(15.f), mQuick ? QuickPicker() : PresetFieldHitBounds(),
                             "", kNoValIdx);
  }
  void OnTextEntryCompletion(const char* text, int) override
  {
    if (mNamingScope != mPresetDirectory || !mSavePreset || !text) return;
    mSavePreset(text, true);
  }
  void SetPresetState(const char* label, const char* path, const char* directory, bool hasDefault,
                      const bool modified, int liveProgram)
  {
    mLiveProgram = liveProgram;
    mPresetLabel = (label == nullptr || label[0] == '\0') ? "Model Default" : label;
    if (mLiveProgram >= 0)
    {
      char name[24];
      std::snprintf(name, sizeof(name), "Live %02d %c", mLiveProgram / 4 + 1, 'A' + mLiveProgram % 4);
      mPresetLabel = name;
    }
    mPresetPath = path == nullptr ? "" : path;
    mPresetDirectory = directory == nullptr ? "" : directory;
    mHasDefault = hasDefault;
    mPresetModified = modified;
    SetDirty(false);
  }

  void SetReady(const char* name, int controls, const char* runtime)
  {
    mState = State::Ready;
    mName = (name == nullptr || name[0] == '\0') ? "Conditioned amplifier" : name;
    std::ostringstream summary;
    summary << controls << (controls == 1 ? " control" : " controls");
    if (runtime != nullptr && runtime[0] != '\0')
      summary << "  \xC2\xB7  " << runtime;
    mSummary = summary.str();
    SetDirty(false);
  }

  void SetLoading()
  {
    mState = State::Loading;
    mName = "Loading amplifier";
    mSummary.clear();
    SetDirty(false);
  }

  void SetEmpty()
  {
    mState = State::Empty;
    mName = "No amplifier loaded";
    mSummary.clear();
    SetDirty(false);
  }

  void SetError()
  {
    mState = State::Error;
    mName = "This amplifier could not be loaded.";
    mSummary = "Check the amplifier package.";
    SetDirty(false);
  }

  void SetMissing()
  {
    mState = State::Missing;
    mName = "Amplifier file not found";
    mSummary = "Restore the original package to its saved location.";
    SetDirty(false);
  }

  bool IsReady() const { return mState == State::Ready; }

  void OnMsgFromDelegate(int msgTag, int dataSize, const void* pData) override
  {
    if (msgTag == kMsgTagLoadedPlayerManifest && pData != nullptr && dataSize > 0)
    {
      std::string path(static_cast<const char*>(pData), static_cast<std::size_t>(dataSize));
      while (!path.empty() && path.back() == '\0')
        path.pop_back();
      mPath = path;
      if (!mPath.empty())
        SetTooltip(mPath.c_str());
    }
    else if (msgTag == kMsgTagLoadFailed)
    {
      SetError();
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (mQuick)
    {
      if (QuickSave().Contains(x,y)) SavePreset();
      else if (QuickNew().Contains(x,y)) SavePresetAs();
      else if (QuickPrevious().Contains(x,y) && mNavigatePreset) mNavigatePreset(-1);
      else if (QuickNext().Contains(x,y) && mNavigatePreset) mNavigatePreset(1);
      else if (QuickPicker().Contains(x,y)) ChoosePreset();
      return;
    }
    if (PresetPreviousBounds().Contains(x, y))
    {
      if (mNavigatePreset) mNavigatePreset(-1);
    }
    else if (PresetFieldHitBounds().Contains(x, y))
      ChoosePreset();
    else if (PresetNextBounds().Contains(x, y))
    {
      if (mNavigatePreset) mNavigatePreset(1);
    }
    else if (PresetSaveHitBounds().Contains(x, y))
      mod.S ? SavePresetAs() : SavePreset();
    else if (PresetSaveAsHitBounds().Contains(x, y))
      SavePresetAs();
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    if (mQuick)
    {
      SetTooltip(QuickSave().Contains(x,y) ? "Save" : QuickNew().Contains(x,y) ? "Save as a new preset"
        : QuickNext().Contains(x,y) ? "Next preset" : QuickPrevious().Contains(x,y) ? "Previous preset" : "Choose preset");
      GetUI()->SetMouseCursor(ECursor::HAND);
      IControl::OnMouseOver(x, y, mod);
      return;
    }
    const bool interactive = PresetPreviousBounds().Contains(x, y) || PresetFieldHitBounds().Contains(x, y)
                             || PresetNextBounds().Contains(x, y) || PresetSaveHitBounds().Contains(x, y)
                             || PresetSaveAsHitBounds().Contains(x, y);
    if (PresetPreviousBounds().Contains(x, y))
      SetTooltip("Previous Preset");
    else if (PresetFieldHitBounds().Contains(x, y))
      SetTooltip(mPresetModified ? "Preset has unsaved changes." : "Choose Preset");
    else if (PresetNextBounds().Contains(x, y))
      SetTooltip("Next Preset");
    else if (PresetSaveHitBounds().Contains(x, y))
      SetTooltip(!mod.S && mLiveProgram >= 0 ? "Save Current Live Slot"
                 : mod.S || mPresetPath.empty() ? "Save As New Preset\xE2\x80\xA6" : "Save Current Preset");
    else if (PresetSaveAsHitBounds().Contains(x, y))
      SetTooltip("Save As New Preset\xE2\x80\xA6");
    GetUI()->SetMouseCursor(interactive ? ECursor::HAND : ECursor::ARROW);
    IControl::OnMouseOver(x, y, mod);
  }

  void OnMouseOut() override
  {
    SetTooltip(mPath.empty() ? "Factory amplifier" : mPath.c_str());
    GetUI()->SetMouseCursor();
    IControl::OnMouseOut();
  }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    if (!IsReady())
    {
      // Presets are scoped to a loaded amplifier. Don't advertise inactive
      // save/navigation buttons or the previous amplifier's preset name.
      const auto status = mQuick || mSummary.empty() ? mRECT : AmplifierRow();
      DrawFittedLabel(g, Text(14.f, TextPrimary), mName, status);
      if (!mQuick && !mSummary.empty())
        DrawFittedLabel(g, Text(12.f, TextSecondary), mSummary, PresetRow());
      return;
    }
    if (mQuick)
    {
      const auto field = QuickPicker();
      const auto ink = IColor(255, 215, 215, 216);
      for (int direction : {-1, 1})
      {
        const auto arrow = direction < 0 ? QuickPrevious() : QuickNext();
        const float x = arrow.MW(), y = arrow.MH(), d = float(direction);
        g.DrawLine(ink, x-7*d, y, x+7*d, y, nullptr, 1.4f);
        for (float end : {-5.f, 5.f}) g.DrawLine(ink, x+7*d, y, x+2*d, y+end, nullptr, 1.4f);
      }
      const auto section = QuickPrevious();
      g.DrawLine(Hairline, section.R, section.T+5, section.R, section.B-5);
      g.DrawText(Text(13, mPresetModified ? TextPrimary : TextSecondary, EAlign::Center, "Roboto-Semibold"),
                 "SAVE", QuickSave());
      g.DrawText(Text(13, ink, EAlign::Center, "Roboto-Semibold"), "SAVE AS...", QuickNew());
      g.FillRoundRect(IColor(255, 54, 54, 55), field, 8.f);
      const bool ampDefault = mLiveProgram < 0 && mPresetPath.empty() && mPresetLabel == "Model Default";
      const auto& voice = dessamp::factory::ForChannel(GetDelegate()->GetParam(kVantaChannel)->Int(), false);
      const auto title = ampDefault ? std::string(voice.label) : mPresetLabel;
      const bool showState = mPresetModified || ampDefault;
      DrawFittedLabel(g, Text(16, ink, EAlign::Near, "Roboto-Semibold"), title,
                      field.GetReducedFromLeft(18.f).GetReducedFromRight(showState ? 114.f : 48.f));
      if (showState)
        g.DrawText(Text(12.f, mPresetModified ? Amber : TextSecondary, EAlign::Far),
                   mPresetModified ? "EDITED" : "DEFAULT", field.GetFromRight(113.f).GetReducedFromRight(47.f));
      const float x = field.R - 23.f, y = field.MH();
      g.DrawLine(TextSecondary, x-5, y-2, x, y+3, nullptr, 1.3f);
      g.DrawLine(TextSecondary, x, y+3, x+5, y-2, nullptr, 1.3f);
      return;
    }
    const auto row1 = AmplifierRow();
    const auto row2 = PresetRow();
    const bool compact = IsCompact();
    const bool phoneCompact = IsPhoneCompact();
    const float labelWidth = phoneCompact ? 0.f : compact ? 72.f : 96.f;
    const float stateX = row1.L + labelWidth + 5.f;
    const float contentX = stateX + 14.f;
    const float nameLeft = phoneCompact ? row1.L + 4.f : contentX;
    const float nameRight = row1.R - 8.f;
    if (!phoneCompact)
      g.DrawText(
        Text(12.f, TextSecondary, EAlign::Near), "AMPLIFIER", IRECT(row1.L, row1.T, row1.L + labelWidth, row1.B));
    const IColor stateColor = mState == State::Ready
                                ? Accent
                                : (mState == State::Error || mState == State::Missing) ? Destructive : Disabled;
    if (!phoneCompact)
      g.FillCircle(stateColor, stateX, row1.MH(), 4.f);
    if (compact)
      DrawFittedLabel(g, Text(phoneCompact ? 13.f : 12.f, TextPrimary, EAlign::Near), mName,
                IRECT(nameLeft, row1.T, nameRight, row1.B));
    else
    {
      DrawFittedLabel(g, Text(14.f, TextPrimary, EAlign::Near), mName, IRECT(nameLeft, row1.T, nameRight, row1.B - 8.f));
      DrawFittedLabel(g, Text(12.f, TextSecondary, EAlign::Near), mSummary, IRECT(nameLeft, row1.T + 20.f, nameRight, row1.B));
    }

    g.DrawLine(Hairline, row2.L, row2.T, row2.R, row2.T, nullptr, 1.f);
    if (!phoneCompact)
      g.DrawText(Text(12.f, TextSecondary, EAlign::Near), "PRESET",
                 IRECT(row2.L, row2.T, row2.L + (compact ? 52.f : 96.f), row2.B));
    g.DrawText(Text(18.f, TextPrimary), "‹", PresetPreviousBounds());
    const auto presetField = PresetFieldVisualBounds();
    g.FillRoundRect(Window.WithOpacity(0.72f), presetField, 4.f);
    g.DrawRoundRect(Hairline, presetField, 4.f, nullptr, 1.f);
    auto presetTextBounds = presetField.GetHPadded(phoneCompact ? -8.f : -12.f);
    if (mPresetModified)
      presetTextBounds.R -= 16.f;
    DrawFittedLabel(g, Text(14.f, TextSecondary, EAlign::Near), mPresetLabel, presetTextBounds);
    if (mPresetModified)
      g.FillCircle(AccentHot, presetField.R - 10.f, presetField.MH(), 3.5f);
    g.DrawText(Text(18.f, TextPrimary), "›", PresetNextBounds());
    const auto saveBounds = PresetSaveVisualBounds();
    const auto saveAsBounds = PresetSaveAsVisualBounds();
    g.FillRoundRect(Window.WithOpacity(0.72f), saveBounds, 4.f);
    g.DrawRoundRect(TextSecondary.WithOpacity(0.62f), saveBounds, 4.f, nullptr, 1.f);
    g.FillRoundRect(Window.WithOpacity(0.72f), saveAsBounds, 4.f);
    g.DrawRoundRect(TextSecondary.WithOpacity(0.62f), saveAsBounds, 4.f, nullptr, 1.f);
    g.DrawText(Text(phoneCompact ? 10.f : 11.f, TextPrimary), "SAVE", saveBounds);
    g.DrawText(Text(phoneCompact ? 9.f : 11.f, TextPrimary), "NEW", saveAsBounds);
  }

private:
  enum class State
  {
    Empty,
    Loading,
    Ready,
    Error,
    Missing
  };

  IRECT AmplifierRow() const { return IRECT(mRECT.L, mRECT.T, mRECT.R, mRECT.T + mRECT.H() * 0.5f); }
  IRECT PresetRow() const { return IRECT(mRECT.L, mRECT.T + mRECT.H() * 0.5f, mRECT.R, mRECT.B); }
  bool IsCompact() const { return mRECT.W() < 500.f; }
  bool IsPhoneCompact() const { return mRECT.W() < 375.f && mRECT.H() <= 125.f; }
  IRECT PresetPreviousBounds() const
  {
    const auto row = PresetRow();
    return IsPhoneCompact() ? IRECT(row.L, row.T, row.L + 44.f, row.B)
           : IsCompact() ? IRECT(row.L + 50.f, row.T, row.L + 94.f, row.B)
                       : IRECT(row.L + 94.f, row.T, row.L + 138.f, row.B);
  }
  IRECT PresetFieldHitBounds() const
  {
    const auto row = PresetRow();
    return IsPhoneCompact() ? IRECT(row.L + 46.f, row.T, row.R - 150.f, row.B)
           : IsCompact() ? IRECT(row.L + 96.f, row.T, row.R - 142.f, row.B)
                       : IRECT(row.L + 144.f, row.T, row.R - 190.f, row.B);
  }
  IRECT PresetFieldVisualBounds() const { return PresetFieldHitBounds().GetVPadded(-6.f); }
  IRECT PresetNextBounds() const
  {
    const auto row = PresetRow();
    const auto field = PresetFieldHitBounds();
    return IRECT(field.R + 2.f, row.T, field.R + 46.f, row.B);
  }
  IRECT PresetSaveAreaBounds() const
  {
    const auto row = PresetRow();
    // Keep both actions independently tappable. The 100-point phone area
    // yields 54- and 44-point hit widths after the two-point separator.
    return IRECT(row.R - (IsPhoneCompact() ? 100.f : IsCompact() ? 92.f : 142.f), row.T, row.R, row.B);
  }
  IRECT PresetSaveHitBounds() const
  {
    const auto area = PresetSaveAreaBounds();
    const float split = area.L + area.W() * (IsPhoneCompact() ? 0.55f : 0.5f);
    return IRECT(area.L, area.T, split - 1.f, area.B);
  }
  IRECT PresetSaveAsHitBounds() const
  {
    const auto area = PresetSaveAreaBounds();
    const float split = area.L + area.W() * (IsPhoneCompact() ? 0.55f : 0.5f);
    return IRECT(split + 1.f, area.T, area.R, area.B);
  }
  IRECT PresetSaveVisualBounds() const { return PresetSaveHitBounds().GetVPadded(-6.f); }
  IRECT PresetSaveAsVisualBounds() const { return PresetSaveAsHitBounds().GetVPadded(-6.f); }

  PresetPathAction mLoadPreset;
  IRECT QuickNew() const { return mRECT.GetFromTop(30.f).GetFromRight(82.f); }
  IRECT QuickSave() const { return QuickNew().GetTranslated(-73.f, 0).GetHPadded(-11.f); }
  IRECT QuickPrevious() const { return mRECT.GetFromTop(30.f).GetFromLeft(35.f); }
  IRECT QuickNext() const { return QuickPrevious().GetTranslated(35.f, 0); }
  IRECT QuickPicker() const { return mRECT.GetFromBottom(50.f); }
  IPopupMenu mBank;
  std::vector<std::filesystem::path> mBankFiles;
  std::string mBankScope, mNamingScope;
  bool mQuick = false, mHasDefault = false, mBankHasDefault = false, mBankWithSounds = false;
  PresetSaveAction mSavePreset;
  PresetNavigationAction mNavigatePreset;
  std::function<void(int)> mSaveScene;
  int mLiveProgram = -1;
  State mState = State::Empty;
  std::string mName{"No amplifier loaded"};
  std::string mSummary;
  std::string mPath;
  std::string mPresetLabel{"Model Default"};
  std::string mPresetPath;
  std::string mPresetDirectory;
  bool mPresetModified = false;
  std::shared_ptr<bool> mAlive = std::make_shared<bool>(true);
};

class DessAmpCabSelectorControl : public IControl
{
public:
  using IRChoice = std::pair<std::string, std::string>;
  using Images = std::vector<std::pair<std::string, IBitmap>>;
  enum class Source { BuiltIn, FilePicker, Folder };
  using IRPathAction = std::function<bool(const char*, Source)>;

  DessAmpCabSelectorControl(const IRECT& bounds, std::vector<IRChoice> choices, Images images,
                            IRPathAction loadIR, IActionFunction toggle)
  : IControl(bounds, kNoParameter, std::move(toggle)), mChoices(std::move(choices)),
    mImages(std::move(images)), mLoadIR(std::move(loadIR))
  {
    SetTooltip("Select a cabinet or load a mono WAV");
  }

  void ChooseFile()
  {
    WDL_String fileName, path;
    std::weak_ptr<bool> alive = mAlive;
    GetUI()->PromptForFile(fileName, path, EFileAction::Open, "wav",
      [this, alive](const WDL_String& selected, const WDL_String&) {
        if (alive.expired())
          return;
        if (selected.GetLength())
          Load(selected.Get(), Source::FilePicker);
      });
  }

  void OnMsgFromDelegate(int msgTag, int size, const void* data) override
  {
    if (msgTag == kMsgTagLoadedIR && data && size > 0)
    {
      std::string path(static_cast<const char*>(data), static_cast<size_t>(size));
      while (!path.empty() && path.back() == '\0')
        path.pop_back();
      const auto selected = std::filesystem::u8path(path).lexically_normal();
      mSelected = -1;
      for (size_t i = 0; i < mChoices.size(); ++i)
        if (std::filesystem::u8path(mChoices[i].second).lexically_normal() == selected)
          mSelected = static_cast<int>(i);
      mName = mSelected < 0 ? selected.filename().string() : mChoices[mSelected].first;
      mStatus = "IR ready";
    }
    else if (msgTag == kMsgTagLoadFailed)
    {
      mSelected = -1;
      mName.clear();
      mStatus = "IR unavailable";
    }
    else
      return;
    SetDirty(false);
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    if (LoadBounds().Contains(x, y))
      ChooseFile();
    else if (ToggleBounds().Contains(x, y))
    {
      SetDirty(true);
    }
    else
    {
      const int choice = ChoiceAt(x, y);
      if (choice >= 0)
        Load(mChoices[choice].second.c_str(), Source::BuiltIn);
    }
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    const bool action = LoadBounds().Contains(x,y) || ToggleBounds().Contains(x,y) || ChoiceAt(x,y) >= 0;
    GetUI()->SetMouseCursor(action ? ECursor::HAND : ECursor::ARROW);
    IControl::OnMouseOver(x,y,mod);
  }

  void OnMouseOut() override { GetUI()->SetMouseCursor(); IControl::OnMouseOut(); }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const bool active = GetDelegate()->GetParam(kIRToggle)->Bool();
    const bool custom = mSelected < 0;
    const auto left = MainArea();
    const auto row = Actions();
    const auto title = left.GetFromTop(std::min(42.f, left.H() * 0.16f));
    const auto hero = IRECT(left.L, title.B, left.R, row.T - 6.f).GetPadded(-4.f);
    DrawFittedLabel(g, Text(19.f, TextPrimary), mName.empty() ? mStatus : mName, title);
    DrawShell(g, custom ? "" : mChoices[mSelected].first, hero, custom || !active ? &BLEND_25 : nullptr);
    if (custom)
      g.DrawText(Text(40.f, TextPrimary), "IR", hero);
    if (!mName.empty() && mStatus == "Loading IR")
      g.DrawText(Text(12.f, TextSecondary), mStatus.c_str(), hero.GetFromBottom(18.f));

    const auto shelf = Shelf();
    g.DrawText(Text(12.f, TextSecondary, EAlign::Near), "CABINETS", shelf.GetFromTop(18.f));
    for (size_t i = 0; i < mChoices.size(); ++i)
    {
      const bool selected = static_cast<int>(i) == mSelected;
      const auto card = Card(static_cast<int>(i));
      g.FillRoundRect(selected ? SurfaceRaised : Surface, card, 5.f);
      g.DrawRoundRect(selected ? Accent : Hairline, card, 5.f, nullptr, selected ? 2.f : 1.f);
      if (selected) g.FillCircle(Accent, card.R - 9.f, card.T + 9.f, 3.f);
      DrawShell(g, mChoices[i].first, card.GetReducedFromBottom(22.f).GetPadded(-5.f), nullptr);
      g.DrawText(Text(12.f, TextPrimary), mChoices[i].first.c_str(), card.GetFromBottom(22.f));
    }

    const auto load = LoadBounds(), toggle = ToggleBounds();
    g.FillRoundRect(SurfaceRaised, load, 4.f);
    g.DrawRoundRect(Hairline, load, 4.f, nullptr, 1.f);
    g.DrawText(Text(12.f, TextPrimary), "LOAD IR", load);
    g.FillRoundRect(active ? Accent.WithOpacity(0.24f) : Surface, toggle, 4.f);
    g.DrawRoundRect(active ? Accent : Hairline, toggle, 4.f, nullptr, 1.f);
    g.DrawText(Text(12.f, TextPrimary), active ? "CAB ON" : "CAB OFF", toggle);
  }

  void OnRescale() override
  {
    for (auto& image : mImages)
      image.second = GetUI()->GetScaledBitmap(image.second);
  }

private:
  bool Stacked() const { return mRECT.W() < 600.f && mRECT.H() > mRECT.W(); }
  IRECT MainArea() const
  {
    return (Stacked() ? mRECT.GetFromTop(mRECT.H() * 0.56f) : mRECT.SubRectHorizontal(2, 0)).GetPadded(-8.f);
  }
  IRECT Actions() const
  {
    const auto left = MainArea();
    const float height = Stacked() ? 44.f : std::min(44.f, left.H() * 0.21f);
    return left.GetFromBottom(height).GetCentredInside(std::min(186.f, left.W()), height);
  }

  IRECT Shelf() const
  {
    if (Stacked()) return mRECT.GetReducedFromTop(mRECT.H() * 0.56f).GetPadded(-8.f);
    const auto side = mRECT.SubRectHorizontal(2, 1).GetPadded(-10.f);
    return side.GetCentredInside(side.W(), side.H() * (mChoices.size() > 4 ? .88f : .55f));
  }

  IRECT ToggleBounds() const { return Actions().SubRectHorizontal(2, 0).GetReducedFromRight(3.f); }
  IRECT LoadBounds() const { return Actions().SubRectHorizontal(2, 1).GetReducedFromLeft(3.f); }

  IRECT Card(int slot) const
  {
    const int count = static_cast<int>(mChoices.size());
    const int columns = std::min(Stacked() ? 2 : count == 6 ? 3 : 4, count);
    const auto area = Shelf().GetReducedFromTop(20.f);
    return area.SubRectVertical((count+columns-1)/columns,slot/columns)
               .SubRectHorizontal(columns,slot%columns).GetPadded(-2.f);
  }
  int ChoiceAt(float x,float y) const
  {
    for (size_t i = 0; i < mChoices.size(); ++i)
      if (Card(static_cast<int>(i)).Contains(x,y))
        return static_cast<int>(i);
    return -1;
  }
protected:
  void DrawShell(IGraphics& g, const std::string& name, const IRECT& bounds, const IBlend* blend) const
  {
    const auto found = std::find_if(mImages.begin(),mImages.end(),[&](const auto& image) {return image.first == name;});
    const auto& bitmap = (found == mImages.end() ? mImages.front() : *found).second;
    if (!bitmap.IsValid() || bounds.W() <= 0.f || bounds.H() <= 0.f)
      return;
    const float scale = std::min(bounds.W()/bitmap.W(), bounds.H()/bitmap.H());
    g.DrawFittedBitmap(bitmap,bounds.GetCentredInside(bitmap.W()*scale, bitmap.H()*scale),blend);
  }
  virtual bool Load(const char* path, Source source)
  {
    if (!mLoadIR(path, source)) return false;
    mStatus = "Loading IR";
    SetDirty(false);
    return true;
  }

  std::vector<IRChoice> mChoices;
  Images mImages;
  IRPathAction mLoadIR;
  std::string mName;
  std::string mStatus{"Select a cabinet"};
  int mSelected = -1;
  std::shared_ptr<bool> mAlive = std::make_shared<bool>(true);
};

class DessAmpEmptyStateControl : public IControl
{
public:
  DessAmpEmptyStateControl(const IRECT& bounds, IActionFunction load) : IControl(bounds, load)
  { SetTooltip("Choose an amplifier"); }
  void SetSide(bool sideB) { mSideB = sideB; }
  bool IsHit(float x, float y) const override { return Button().Contains(x, y); }
  void OnMouseDown(float, float, const IMouseMod&) override { SetDirty(true); }
  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const auto button = Button();
    g.FillRoundRect(mMouseIsOver ? Accent : IColor(255, 190, 33, 42), button, 8.f);
    g.DrawRoundRect(AccentHot, button, 8.f);
    g.DrawText(Text(15.f, COLOR_WHITE, EAlign::Center, "Roboto-Semibold"),
               mSideB ? "+   LOAD AMP B" : "+   LOAD AMP", button);
    if (mRECT.H() >= 88.f)
    {
#if defined(OS_MAC) || defined(OS_IOS)
      const char* hint = "Open a .dess file or browse TONE3000";
#else
      const char* hint = "Open a .dess amplifier file";
#endif
      g.DrawText(Text(13.f, TextPrimary), hint, IRECT(mRECT.L, button.B + 6.f, mRECT.R, button.B + 28.f));
    }
  }
private:
  IRECT Button() const
  {
    return mRECT.GetCentredInside(std::min(184.f, mRECT.W()), 46.f)
      .GetTranslated(0.f, mRECT.H() >= 88.f ? -14.f : 0.f);
  }
  bool mSideB = false;
};

