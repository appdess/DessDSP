#pragma once

#include "Theme.h"

// Header button that opens the STEREO panel. Lit while Double or Dual is on.
class DessAmpStereoButtonControl : public IControl
{
public:
  DessAmpStereoButtonControl(const IRECT& bounds, IActionFunction action) : IControl(bounds, action)
  {
    SetTooltip("Stereo: Double or Dual Amp");
  }
  void SetMode(const int mode)
  {
    if (mode != mMode)
    {
      mMode = mode;
      SetDirty(false);
    }
  }
  void OnMouseDown(float, float, const IMouseMod&) override { SetDirty(true); }
  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    if (mMouseIsOver)
      g.FillRoundRect(COLOR_WHITE.WithOpacity(0.055f), mRECT, 6.f);
    const bool on = mMode != 0;
    const IColor color = on ? AccentHot : TextSecondary;
    const bool compact = mRECT.W() < 60.f;
    const float iconCX = compact ? mRECT.MW() : mRECT.L + 16.f;
    const float cy = mRECT.MH();
    // Two overlapping voices: left solid, right outlined.
    g.DrawCircle(color, iconCX - 4.f, cy, 6.f, nullptr, 1.6f);
    if (on)
      g.FillCircle(color.WithOpacity(0.85f), iconCX - 4.f, cy, 3.f);
    g.DrawCircle(color.WithOpacity(on ? 1.f : 0.75f), iconCX + 4.f, cy, 6.f, nullptr, 1.6f);
    if (!compact)
    {
      const char* label = mMode == 2 ? "DUAL" : mMode == 1 ? "DOUBLE" : "STEREO";
      g.DrawText(Text(12.f, on ? TextPrimary : TextSecondary, EAlign::Near),
                 label, IRECT(mRECT.L + 30.f, mRECT.T, mRECT.R, mRECT.B));
    }
  }

private:
  int mMode = 0;
};

// Modal STEREO panel. Knobs are separate, ordinary parameter-bound controls
// placed by KnobBounds(); this control draws the surface, the mode selector,
// the L/R picture and the Amp B row, and closes on DONE or an outside tap.
class DessAmpStereoPanel : public IControl
{
public:
  using ModeAction = std::function<void(int)>;
  using VoidAction = std::function<void()>;

  DessAmpStereoPanel(const IRECT& bounds, ModeAction setMode, VoidAction close, VoidAction editAmpB)
  : IControl(bounds), mSetMode(std::move(setMode)), mClose(std::move(close)), mEditAmpB(std::move(editAmpB))
  {
  }

  void SetBalance(const double width, const double mix)
  {
    if (mWidth == width && mMix == mix) return;
    mWidth = width;
    mMix = mix;
    if (!IsHidden()) SetDirty(false);
  }

  void SetState(const int mode, const std::string& ampA, const std::string& ampB)
  {
    mMode = mode;
    mAmpA = ampA;
    mAmpB = ampB;
    SetDirty(false);
  }

  IRECT Panel() const
  {
    return mRECT.GetCentredInside(std::min(560.f, mRECT.W() - 24.f), std::min(338.f, mRECT.H() - 20.f));
  }
  IRECT KnobBounds(const int index) const
  {
    const auto row = KnobRow();
    return row.SubRectHorizontal(4, index).GetCentredInside(std::min(110.f, row.W() / 4.f - 4.f), row.H());
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    const auto panel = Panel();
    if (!panel.Contains(x, y) || Close().Contains(x, y))
    {
      if (mClose) mClose();
      return;
    }
    const auto modes = ModeRow();
    if (modes.Contains(x, y))
    {
      const int mode = std::clamp(static_cast<int>(3.f * (x - modes.L) / modes.W()), 0, 2);
      if (mSetMode) mSetMode(mode);
      return;
    }
    if (mMode == 2 && EditB().Contains(x, y) && mEditAmpB)
      mEditAmpB();
  }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const auto panel = Panel();
    const auto inner = panel.GetHPadded(-20.f);
    g.FillRect(COLOR_BLACK.WithOpacity(0.78f), mRECT);
    g.FillRoundRect(SurfaceRaised, panel, 12.f);
    g.DrawRoundRect(Hairline, panel, 12.f);
    g.DrawText(Text(16.f, TextPrimary, EAlign::Near), "STEREO", inner.GetFromTop(48.f));
    g.DrawText(Text(12.f, TextSecondary), "DONE", Close());

    // Mode selector.
    const auto modes = ModeRow();
    g.FillRoundRect(Surface, modes, modes.H() * 0.5f);
    const char* names[] = {"OFF", "DOUBLE", "DUAL AMP"};
    for (int i = 0; i < 3; ++i)
    {
      const auto cell = modes.SubRectHorizontal(3, i);
      if (i == mMode)
        g.FillRoundRect(i == 0 ? Hairline : Accent, cell.GetPadded(-2.f), (modes.H() - 4.f) * 0.5f);
      g.DrawText(Text(12.f, i == mMode ? TextPrimary : TextSecondary), names[i], cell);
    }

    // Where the two sides sit, and what is on each.
    const auto stage = StageRow();
    g.FillRoundRect(Surface.WithOpacity(0.7f), stage, 6.f);
    g.DrawLine(Hairline, stage.MW(), stage.T + 6.f, stage.MW(), stage.B - 6.f);
    g.DrawText(Text(11.f, TextSecondary, EAlign::Near), "L", stage.GetHPadded(-8.f));
    g.DrawText(Text(11.f, TextSecondary, EAlign::Far), "R", stage.GetHPadded(-8.f));
    const float span = (stage.W() * 0.5f - 34.f) * static_cast<float>(std::clamp(mWidth, 0.0, 1.0));
    const bool active = mMode == 1 || (mMode == 2 && !mAmpB.empty());
    const float aOpacity = active ? static_cast<float>(std::min(1.0, 2.0 * (1.0 - mMix))) : 1.f;
    const float bOpacity = active ? static_cast<float>(std::min(1.0, 2.0 * mMix)) : 0.f;
    const auto dot = [&](const float cx, const IColor& color, const char* label, const float opacity) {
      if (opacity <= 0.01f) return;
      g.FillCircle(color.WithOpacity(0.25f + 0.75f * opacity), cx, stage.MH(), 9.f);
      g.DrawText(Text(10.f, COLOR_WHITE, EAlign::Center, "Roboto-Semibold"), label,
                 IRECT(cx - 9.f, stage.MH() - 9.f, cx + 9.f, stage.MH() + 9.f));
    };
    const IColor bColor = mMode == 2 ? IColor(255, 54, 120, 196) : Accent;
    if (active && span < 10.f && aOpacity > 0.01f && bOpacity > 0.01f)
    {
      const auto center = stage.GetCentredInside(54.f, 22.f);
      g.FillRoundRect(Hairline, center, 11.f);
      g.DrawText(Text(12.f), mMode == 2 ? "A + B" : "A + A'", center);
    }
    else
    {
      dot(stage.MW() - (active ? span : 0.f), Accent, "A", aOpacity);
      dot(stage.MW() + span, bColor, mMode == 2 ? "B" : "A'", bOpacity);
    }

    const auto help = IRECT(inner.L, panel.B - 94.f, inner.R, panel.B - 56.f);
    const auto hint = Text(12.f, TextSecondary, EAlign::Near);
    if (mMode == 0)
    {
      g.DrawText(hint, "Double adds a delayed copy of Amp A.", help.SubRectVertical(2, 0));
      g.DrawText(hint, "Dual Amp lets you play two amps at once.", help.SubRectVertical(2, 1));
    }
    else
    {
      g.DrawText(hint, "Humanize varies timing and level per note.", help.SubRectVertical(2, 0));
      g.DrawText(hint, "Width spreads the two sides apart.", help.SubRectVertical(2, 1));
    }

    // Amp names (Dual) or the doubling note.
    const auto info = InfoRow();
    if (mMode == 2)
    {
      const auto name = Text(12.f, TextPrimary, EAlign::Near);
      DrawFittedLabel(g, name, "A   " + (mAmpA.empty() ? std::string("No amp") : mAmpA), info.SubRectVertical(2, 0));
      DrawFittedLabel(g, name, "B   " + (mAmpB.empty() ? std::string("No amp") : mAmpB), info.SubRectVertical(2, 1));
      const auto edit = EditB();
      g.FillRoundRect(Surface, edit, 6.f);
      g.DrawRoundRect(Hairline, edit, 6.f);
      g.DrawText(Text(12.f, TextPrimary), mAmpB.empty() ? "CHOOSE AMP B" : "EDIT AMP B", edit);
    }
    else
    {
      g.DrawText(Text(12.f, TextPrimary, EAlign::Near),
                 mMode == 1 ? "Delay affects only the copy."
                            : "Amp A plays on both sides.",
                 info);
    }

    if (mMode == 0)
      g.FillRoundRect(SurfaceRaised.WithOpacity(0.72f), KnobRow().GetVPadded(4.f), 8.f);
  }

private:
  IRECT Close() const { return Panel().GetFromTop(48.f).GetFromRight(62.f); }
  IRECT ModeRow() const
  {
    const auto panel = Panel();
    return IRECT(panel.L + 20.f, panel.T + 48.f, panel.R - 20.f, panel.T + 92.f);
  }
  IRECT StageRow() const
  {
    const auto panel = Panel();
    return IRECT(panel.L + 20.f, panel.T + 96.f, panel.R - 20.f, panel.T + 128.f);
  }
  IRECT KnobRow() const
  {
    const auto panel = Panel();
    return IRECT(panel.L + 12.f, panel.T + 136.f, panel.R - 12.f, panel.B - 98.f);
  }
  IRECT InfoRow() const
  {
    const auto panel = Panel();
    return IRECT(panel.L + 20.f, panel.B - 54.f, mMode == 2 ? panel.R - 140.f : panel.R - 20.f, panel.B - 10.f);
  }
  IRECT EditB() const
  {
    const auto panel = Panel();
    return IRECT(panel.R - 132.f, panel.B - 54.f, panel.R - 20.f, panel.B - 10.f);
  }

  ModeAction mSetMode;
  VoidAction mClose;
  VoidAction mEditAmpB;
  int mMode = 0;
  double mWidth = 1.0;
  double mMix = 0.5;
  std::string mAmpA;
  std::string mAmpB;
};

// "A · FIRE | B · REVOLT" pill shown on the head while Dual Amp is on. It only
// chooses which amp the AMP page edits; it never changes the sound.
class DessAmpAmpSideSwitch : public IControl
{
public:
  DessAmpAmpSideSwitch(const IRECT& bounds, std::function<void(int)> select)
  : IControl(bounds), mSelect(std::move(select))
  {
    SetTooltip("Choose which amp the AMP page edits");
  }
  void SetState(const int side, const std::string& ampA, const std::string& ampB)
  {
    mSide = side;
    mAmpA = ampA;
    mAmpB = ampB;
    SetDirty(false);
  }
  void OnMouseDown(float x, float, const IMouseMod&) override
  {
    const int side = x < mRECT.MW() ? 0 : 1;
    if (mSelect) mSelect(side);
  }
  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    DrawGlass(g, mRECT, mRECT.H() * 0.5f, true);
    for (int i = 0; i < 2; ++i)
    {
      const auto cell = mRECT.SubRectHorizontal(2, i);
      if (i == mSide)
        g.FillRoundRect(i == 0 ? Accent : IColor(255, 54, 120, 196), cell.GetPadded(-2.f), (mRECT.H() - 4.f) * 0.5f);
      const std::string& name = i == 0 ? mAmpA : mAmpB;
      const std::string label = std::string(i == 0 ? "A" : "B") + "  " + (name.empty() ? std::string("-") : name);
      DrawFittedLabel(g, Text(11.f, i == mSide ? TextPrimary : TextSecondary, EAlign::Center, "Roboto-Semibold"),
                label, cell.GetHPadded(-6.f));
    }
  }

private:
  std::function<void(int)> mSelect;
  int mSide = 0;
  std::string mAmpA;
  std::string mAmpB;
};
