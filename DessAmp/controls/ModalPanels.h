#pragma once

#include "Theme.h"
#include "../InterfaceInput.h"

class DessAmpIconButtonControl : public IControl
{
public:
  enum class Icon
  {
    Settings,
    Close,
    Tune
  };

  DessAmpIconButtonControl(const IRECT& bounds, Icon icon, IActionFunction action)
  : IControl(bounds, action)
  , mIcon(icon)
  {
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override { SetDirty(true); }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    if (mMouseIsOver)
      g.FillRoundRect(COLOR_WHITE.WithOpacity(0.055f), mRECT, 6.f);
    const float cx = mRECT.MW(), cy = mRECT.MH();
    if (mIcon == Icon::Tune)
    {
      g.DrawText(Text(12.f, TextPrimary), "TUNE", mRECT);
      return;
    }
    if (mIcon == Icon::Close)
    {
      g.DrawLine(TextSecondary, cx - 7.f, cy - 7.f, cx + 7.f, cy + 7.f, nullptr, 2.f);
      g.DrawLine(TextSecondary, cx + 7.f, cy - 7.f, cx - 7.f, cy + 7.f, nullptr, 2.f);
      return;
    }
    g.DrawCircle(TextSecondary, cx, cy, 7.f, nullptr, 1.8f);
    g.DrawCircle(TextSecondary, cx, cy, 2.5f, nullptr, 1.8f);
    for (int i = 0; i < 8; ++i)
      g.DrawRadialLine(TextSecondary, cx, cy, static_cast<float>(i) * 45.f, 8.5f, 12.f, nullptr, 1.8f);
  }

private:
  Icon mIcon;
};

// One modal surface for editor actions. Labels are explicit on every platform.
class DessAmpChoicePanel : public IControl
{
public:
  explicit DessAmpChoicePanel(const IRECT& bounds) : IControl(bounds) {}
  using Action = std::function<void(int)>;
  void Present(std::string title, std::string message, std::array<std::string, 3> buttons, Action action)
  {
    mFeedback = false;
    mTitle = std::move(title); mMessage = std::move(message);
    mButtons = std::move(buttons); mAction = std::move(action);
    Hide(false); SetDirty(false);
  }
  void PresentFeedback(const char* version, const char* address, Action action)
  {
    Present(version, address, {"COPY EMAIL", "PUBLIC ISSUES", "WRITE EMAIL"}, std::move(action));
    mFeedback = true;
  }
  void Dismiss() { mAction = {}; mFeedback = false; Hide(true); }
  void Choose(int index) { auto action = mAction; if (action) action(index); }
  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    if (mFeedback)
    {
      if (!Panel().Contains(x, y) || Close().Contains(x, y)) { Choose(0); return; }
      if (Credits().Contains(x, y)) { Choose(4); return; }
    }
    for (int i = 0; i < 3; ++i)
      if (Button(i).Contains(x,y)) { Choose(mFeedback ? i+1 : i); return; }
  }
  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    g.FillRect(COLOR_BLACK.WithOpacity(0.79f), mRECT);
    const auto panel = Panel();
    g.FillRoundRect(SurfaceRaised, panel, 10.f); g.DrawRoundRect(Hairline, panel, 10.f);
    if (mFeedback)
    {
      g.DrawText(Text(20.f), "About DessAmp  /  Feedback", panel.GetFromTop(65.f));
      g.DrawText(Text(14.f), mMessage.c_str(), panel.GetFromTop(85.f).GetFromBottom(30.f));
      g.DrawText(Text(12.f, TextSecondary), "Email opens a draft. GitHub issues are public.",
                 panel.GetFromTop(112.f).GetFromBottom(24.f));
      g.DrawLine(Hairline, panel.L+18.f, panel.B-49.f, panel.R-18.f, panel.B-49.f);
      g.DrawText(Text(12.f, TextSecondary, EAlign::Near), mTitle.c_str(),
                 panel.GetHPadded(-20.f).GetFromBottom(47.f).GetFromTop(25.f));
      g.DrawText(Text(12.f, TextSecondary, EAlign::Near), "Developed by Alexander Dess with OpenAI Codex",
                 panel.GetHPadded(-20.f).GetFromBottom(29.f).GetFromTop(22.f));
      g.DrawText(Text(12.f, TextPrimary), "CREDITS", Credits());
      const float x = Close().MW(), y = Close().MH();
      g.DrawLine(TextSecondary, x-5, y-5, x+5, y+5, nullptr, 1.4f);
      g.DrawLine(TextSecondary, x-5, y+5, x+5, y-5, nullptr, 1.4f);
    }
    else
    {
      g.DrawText(Text(20.f), mTitle.c_str(), panel.GetHPadded(-8.f).GetFromTop(54.f));
      g.DrawText(Text(13.f, TextSecondary), mMessage.c_str(), panel.GetFromTop(84.f).GetFromBottom(30.f));
    }
    for (int i = 0; i < 3; ++i)
    {
      const auto rect = Button(i);
      const auto ink = mFeedback ? Amber : Accent;
      g.FillRoundRect(i == 2 ? ink.WithOpacity(0.14f) : Surface,rect,4.f);
      g.DrawRoundRect(i == 2 ? ink : Hairline,rect,4.f);
      g.DrawText(Text(12.f, mFeedback && i == 2 ? Amber : TextPrimary), mButtons[i].c_str(), rect);
    }
  }
private:
  bool mFeedback = false;
  IRECT Panel() const
  {
    return mRECT.GetCentredInside(std::min(mFeedback ? 472.f : 418.f, mRECT.W()-16.f), mFeedback ? 240.f : 160.f);
  }
  IRECT Close() const { return Panel().GetFromTop(44.f).GetFromRight(44.f); }
  IRECT Credits() const { return Panel().GetFromBottom(48.f).GetFromRight(90.f); }
  IRECT Button(int i) const
  {
    return Panel().GetHPadded(mFeedback ? -16.f : -8.f).GetReducedFromBottom(mFeedback ? 68.f : 14.f)
           .GetFromBottom(46.f)
           .SubRectHorizontal(3,i).GetHPadded(-2.f);
  }
  std::string mTitle, mMessage;
  std::array<std::string,3> mButtons;
  Action mAction;
};

class DessAmpTunerPanel : public IControl
{
public:
  DessAmpTunerPanel(const IRECT& bounds, dessamp::GuitarTuner& tuner, IActionFunction close)
  : IControl(bounds, close), mMonitor(tuner) {}
  void Update(dessamp::GuitarTuner& tuner)
  {
    dessamp::GuitarTuner::Reading reading;
    const auto now = std::chrono::steady_clock::now();
    if (tuner.Read(reading))
    {
      mReading = reading;
      mLast = now;
      SetDirty(false);
    }
    else if (mReading.note >= 0 && now - mLast > std::chrono::milliseconds(400))
      Clear();
  }
  void Clear() { mReading = {}; SetDirty(false); }
  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    if (Mute().Contains(x, y))
    {
      mMonitor.SetMute(!mMonitor.MuteSelected());
      SetDirty(false);
      return;
    }
    if (!Panel().Contains(x, y) || Close().Contains(x, y)) SetDirty(true);
  }
  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const auto panel = Panel(), inner = panel.GetHPadded(-20.f);
    g.FillRect(COLOR_BLACK.WithOpacity(0.78f), mRECT);
    g.FillRoundRect(SurfaceRaised, panel, 12.f);
    g.DrawRoundRect(Hairline, panel, 12.f);
    g.DrawText(Text(16.f, TextPrimary, EAlign::Near), "TUNER", inner.GetFromTop(48.f));
    g.DrawText(Text(12.f, TextSecondary), "DONE", Close());
    const bool valid = mReading.note >= 0;
    const IColor signal = valid && std::abs(mReading.cents) <= 3 ? IColor(255, 110, 219, 167) : TextPrimary;
    const auto noteRow = IRECT(inner.L, panel.T + 46.f, inner.R, panel.T + panel.H() * 0.49f);
    std::string note;
    if (valid)
    {
      static const char* names[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
      note = std::string(names[mReading.note % 12]) + std::to_string(mReading.note / 12 - 1);
    }
    g.DrawText(Text(valid ? 54.f : 21.f, signal), valid ? note.c_str() : "Play one string", noteRow);
    const float cy = panel.T + panel.H()*0.59f;
    const float half = inner.W()*0.43f, cx = inner.MW();
    g.DrawLine(Hairline, cx-half, cy, cx+half, cy, nullptr, 2.f);
    for (int i = -5; i <= 5; ++i)
    {
      const float x = cx + i*half/5.f, h = i == 0 ? 10.f : 4.f;
      g.DrawLine(i == 0 ? Metal : Hairline, x, cy-h, x, cy+h);
    }
    if (valid) g.FillCircle(signal, cx + half * std::clamp(float(mReading.cents / 50), -1.f, 1.f), cy, 5.f);
    char value[64]{};
    if (valid)
    {
      const long cents = std::lround(mReading.cents);
      if (cents == 0) std::snprintf(value, sizeof(value), "In tune   0 cents");
      else std::snprintf(value, sizeof(value), "%s   %+ld %s",
        std::abs(mReading.cents) <= 3 ? "In tune" : cents < 0 ? "Flat" : "Sharp",
        cents, std::abs(cents) == 1 ? "cent" : "cents");
    }
    g.DrawText(Text(15.f, signal), value, IRECT(inner.L, cy+10.f, inner.R, cy+40.f));
    const bool muted = mMonitor.MuteSelected();
    const auto accent = IColor(255, 242, 182, 104);
    const auto area = Mute();
    g.DrawText(Text(12.f, TextSecondary, EAlign::Near), "CLEAN INPUT    /    A4 = 440 Hz",
               inner.GetFromBottom(54.f).GetFromLeft(219.f));
    g.FillRoundRect(muted ? accent.WithOpacity(.12f) : SurfaceRaised, area, 5.f);
    g.DrawRoundRect(muted ? accent : Hairline, area, 5.f);
    g.DrawText(Text(12.f, muted ? accent : TextPrimary), muted ? "MUTED" : "MUTE", area.GetFromLeft(70.f));
    const auto sw = area.GetFromRight(48.f).GetCentredInside(32.f, 16.f);
    g.FillRoundRect(muted ? accent : Hairline, sw, 8.f);
    g.FillCircle(muted ? SurfaceRaised : TextPrimary, muted ? sw.R - 8.f : sw.L + 8.f, sw.MH(), 5.5f);
  }
private:
  IRECT Panel() const {return mRECT.GetCentredInside(std::min(400.f, mRECT.W()-24.f), std::min(250.f, mRECT.H()-20.f));}
  IRECT Close() const { return Panel().GetFromTop(48.f).GetFromRight(62.f); }
  IRECT Mute() const { return Panel().GetHPadded(-20.f).GetFromBottom(54.f).GetFromRight(118.f).GetVPadded(-8.f); }
  dessamp::GuitarTuner& mMonitor;
  dessamp::GuitarTuner::Reading mReading;
  std::chrono::steady_clock::time_point mLast{};
};

class DessAmpSettingsPanelControl : public IControl
{
  using Input = dessamp::InterfaceInput;

public:
  DessAmpSettingsPanelControl(const IRECT& bounds, std::function<void(double)> apply,
                              std::function<void()> undo, std::function<void()> feedback)
  : IControl(bounds), mApply(std::move(apply)), mUndo(std::move(undo)),
    mFeedback(std::move(feedback)) { mDblAsSingleClick = true; }

  void Hide(bool hide) override
  {
    if (!hide && IsHidden()) LoadSettings(GetDelegate()->GetParam(kInstrumentHeadroom)->Value());
    IControl::Hide(hide);
  }

  void SetAudioStatus(double rate, int blockFrames, int latencyFrames)
  {
    if (rate == mHostRate && blockFrames == mHostBlock && latencyFrames == mPluginLatency) return;
    mHostRate = rate;
    mHostBlock = blockFrames;
    mPluginLatency = latencyFrames;
    SetDirty(false);
  }

  void SetInputState(bool builtIn, bool canUndo, double saved)
  {
    if (mBuiltIn == builtIn && mCanUndo == canUndo && std::abs(saved-mSaved) < .001) return;
    if (mBuiltIn != builtIn || std::abs(saved-mSaved) >= .001) LoadSettings(saved);
    mBuiltIn = builtIn;
    mCanUndo = canUndo;
    SetDirty(false);
  }

  void Close() { Hide(true); }

  bool OnKeyDown(float, float, const IKeyPress& key) override
  {
    if (key.VK != kVK_ESCAPE) return false;
    Close();
    return true;
  }

  void OnTextEntryCompletion(const char* text, int) override
  {
    if (!mEditing || IsHidden()) return;
    mInvalid = !Input::ParseDB(text, Input::MinimumDBU, Input::MaximumDBU, mDraft);
    mEditing = false;
    SetDirty(false);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (CloseBounds().Contains(x, y) || !PanelBounds().Contains(x, y)) { Close(); return; }
    if (Feedback().Contains(x, y)) { Close(); mFeedback(); return; }
    if (!mBuiltIn) return;
    if (Reset().Contains(x, y))
    {
      mApply(Input::ReferenceDBU);
      LoadSettings(Input::ReferenceDBU);
      return;
    }
    if (mCanUndo && Undo().Contains(x, y)) { mUndo(); return; }
    if (Action().Contains(x, y))
    {
      if (!mInvalid && Changed()) mApply(mDraft);
      else if (!mInvalid) Close();
      return;
    }
    if (!Field().Contains(x, y)) return;
    if (Entry().Contains(x, y))
    {
      mEditing = true;
      char value[24]{};
      std::snprintf(value, sizeof(value), "%.1f", mDraft);
      GetUI()->CreateTextEntry(*this, DessAmpUI::Text(17.f), Entry(), value, kNoValIdx);
    }
    else
    {
      const double delta = (x < Field().MW() ? -1. : 1.) * (mod.S ? .1 : 1.);
      mDraft = std::clamp(std::round((mDraft+delta)*10.)/10., Input::MinimumDBU, Input::MaximumDBU);
      mInvalid = false;
      SetDirty(false);
    }
  }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const auto panel = PanelBounds(), close = CloseBounds();
    g.FillRect(COLOR_BLACK.WithOpacity(.68f), mRECT);
    g.FillRoundRect(SurfaceRaised, panel, 12.f);
    g.DrawRoundRect(Hairline, panel, 12.f);
    g.DrawText(Text(18.f, TextPrimary, EAlign::Near), "INTERFACE GAIN", Row(18,30));
    g.DrawLine(TextSecondary, close.MW()-6, close.MH()-6, close.MW()+6, close.MH()+6, nullptr, 1.8f);
    g.DrawLine(TextSecondary, close.MW()+6, close.MH()-6, close.MW()-6, close.MH()+6, nullptr, 1.8f);
    if (mBuiltIn)
    {
      DrawFittedLabel(g, Text(15.f, TextPrimary, EAlign::Near),
                      "Set the gain on your interface to minimum.", Row(58,22));
      DrawFittedLabel(g, Text(15.f, TextSecondary, EAlign::Near),
                      "Enter the maximum instrument input level (Hi-Z) from the manual.", Row(81,22));
      DrawFittedLabel(g, Text(16.f, TextPrimary, EAlign::Near),
                      "Input headroom", Row(120,44).GetReducedFromRight(Field().W()+12.f));
      const auto field = Field();
      g.FillRoundRect(Surface, field, 6.f);
      g.DrawRoundRect(mInvalid ? Amber : Hairline, field, 6.f);
      for (int side=0; side<2; ++side)
      {
        const auto key = side ? field.GetFromRight(43.f) : field.GetFromLeft(43.f);
        const auto x=key.MW(), y=key.MH();
        g.DrawLine(Amber,x-5,y,x+5,y,nullptr,1.5f);
        if (side) g.DrawLine(Amber,x,y-5,x,y+5,nullptr,1.5f);
        const float divider = side ? key.L : key.R;
        g.DrawLine(Hairline,divider,y-11,divider,y+11);
      }
      char text[32]{};
      std::snprintf(text,sizeof(text),"%+.1f dBu",mDraft);
      DrawFittedLabel(g,Text(18.f),text,Entry());
      if (mInvalid)
        DrawFittedLabel(g,Text(13.f,Amber,EAlign::Far),"Enter a value from -4 to +36 dBu.",Row(166,22));
      Button(g, Reset(), "RESET");
      if (mCanUndo) Button(g, Undo(), "UNDO");
      Button(g, Action(), Changed() || mInvalid ? "APPLY" : "DONE", !mInvalid);
    }
    else
      DrawFittedLabel(g, Text(15.f, TextSecondary, EAlign::Near),
                      "Interface gain is available for the built-in amps.", Row(81,24));
    const auto line = Row(244,1);
    g.DrawLine(Hairline, line.L, line.T, line.R, line.T);
    if (mHostRate > 0.)
    {
      std::ostringstream audio;
      audio << std::fixed << std::setprecision(1) << mHostRate / 1000. << " kHz     /     " << mHostBlock
            << " frames     /     " << std::setprecision(2) << 1000. * mPluginLatency / mHostRate << " ms plug-in latency";
      DrawFittedLabel(g, Text(13.f, TextSecondary, EAlign::Near), audio.str(), Row(255,30).GetReducedFromRight(110));
    }
    Button(g, Feedback(), "FEEDBACK");
  }

private:
  bool Changed() const { return std::abs(mDraft-mSaved) >= .001; }
  void LoadSettings(double saved)
  {
    mSaved = mDraft = std::round(saved*10.)/10.;
    mEditing = mInvalid = false;
    SetDirty(false);
  }
  IRECT PanelBounds() const
  {
    const float w = std::min(604.f, mRECT.W()-32.f);
    return IRECT(mRECT.MW()-w*.5f, mRECT.MH()-151.f, mRECT.MW()+w*.5f, mRECT.MH()+151.f);
  }
  IRECT Row(float y, float height) const
  {
    const auto p = PanelBounds().GetHPadded(mRECT.W() < 640.f ? -18.f : -28.f);
    return IRECT(p.L, p.T+y, p.R, p.T+y+height);
  }
  IRECT Field() const { return Row(120,44).GetFromRight(std::min(270.f, Row(120,44).W()*.58f)); }
  IRECT Entry() const { return Field().GetHPadded(-43.f); }
  IRECT Action() const { return Row(192,40).GetFromRight(138); }
  IRECT Reset() const { return Row(192,40).GetFromLeft(112); }
  IRECT Undo() const { return Row(192,40).GetReducedFromRight(150).GetFromRight(96); }
  IRECT Feedback() const { return Row(255,30).GetFromRight(90); }
  IRECT CloseBounds() const { return Row(14,38).GetFromRight(38); }
  void Button(IGraphics& g, const IRECT& bounds, const char* text, bool primary = false)
  {
    using namespace DessAmpUI;
    g.FillRoundRect(primary ? Amber : Surface, bounds, 5.f);
    if (!primary) g.DrawRoundRect(Hairline, bounds, 5.f);
    g.DrawText(Text(12.f, primary ? Window : TextPrimary), text, bounds);
  }
  std::function<void(double)> mApply;
  std::function<void()> mUndo, mFeedback;
  double mSaved = Input::ReferenceDBU, mDraft = Input::ReferenceDBU;
  bool mBuiltIn = true, mEditing = false, mInvalid = false, mCanUndo = false;
  double mHostRate = 0.;
  int mHostBlock = 0, mPluginLatency = 0;
};
