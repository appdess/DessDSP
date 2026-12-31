#pragma once

#include "Theme.h"

class DessAmpKnobControl : public IVKnobControl, public IBitmapBase
{
public:
  DessAmpKnobControl(const IRECT& bounds, int paramIdx, const char* label, const IBitmap& bitmap, float diameter = 76.f)
  : IVKnobControl(
      bounds, paramIdx, label, DEFAULT_STYLE.WithShowLabel(false).WithShowValue(false).WithDrawFrame(false), true)
  , IBitmapBase(bitmap)
  , mDisplayLabel(label == nullptr ? "" : label)
  , mDiameter(diameter)
  {
    SetGearing(2.0);
    mMinimum = 0.0;
    mMaximum = 10.0;
    mDefaultNormalized = 0.5;
  }

  void OnRescale() override { mBitmap = GetUI()->GetScaledBitmap(mBitmap); }

  bool IsHit(float x, float y) const override { return mRECT.Contains(x, y); }

  IRECT GetKnobDragBounds() override { return IRECT(mRECT.L, mRECT.T, mRECT.R, mRECT.T + 120.f); }

  void SetPresentation(const char* label, double minimum, double maximum, double defaultValue, const char* unit,
                       double dialMinimumNormalized = 0.0, double dialMaximumNormalized = 1.0)
  {
    mDisplayLabel = label == nullptr ? "" : label;
    mMinimum = minimum;
    mMaximum = maximum;
    mUnit = unit == nullptr ? "" : unit;
    if (std::isfinite(minimum) && std::isfinite(maximum) && maximum > minimum)
      mDefaultNormalized = std::clamp((defaultValue - minimum) / (maximum - minimum), 0.0, 1.0);
    else
      mDefaultNormalized = 0.5;
    mDialMinimumNormalized = std::clamp(dialMinimumNormalized, 0.0, 1.0);
    mDialMaximumNormalized = std::clamp(dialMaximumNormalized, mDialMinimumNormalized, 1.0);
    mPlaceholder = false;
    mLeftEndpoint.clear();
    mRightEndpoint.clear();
    mLeftEndpointColor = DessAmpUI::AccentHot;
    mRightEndpointColor = DessAmpUI::MorphBrit;
    SetDirty(false);
  }

  void SetEndpointLabels(const char* left, const char* right,
                         const IColor leftColor = DessAmpUI::AccentHot,
                         const IColor rightColor = DessAmpUI::MorphBrit)
  {
    mLeftEndpoint = left == nullptr ? "" : left;
    mRightEndpoint = right == nullptr ? "" : right;
    mLeftEndpointColor = leftColor;
    mRightEndpointColor = rightColor;
    SetDirty(false);
  }

  void SetPlaceholderPresentation(const char* label, double minimum, double maximum, double defaultValue,
                                  const char* unit)
  {
    SetPresentation(label, minimum, maximum, defaultValue, unit);
    mPlaceholder = true;
    SetDirty(false);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (IsDisabled())
      return;
    if (ValueBounds().Contains(x, y))
    {
      PromptUserInput(ValueBounds());
      return;
    }
    SetValue(mDefaultNormalized);
    SetDirty(true);
  }

  bool OnKeyDown(float x, float y, const IKeyPress& key) override
  {
    if (IsDisabled())
      return false;

    if (key.VK == kVK_RETURN || key.VK == (kVK_RETURN | 0x8000))
    {
      PromptUserInput(ValueBounds());
      return true;
    }

    double next = GetValue();
    const double step = key.S ? 0.001 : 0.01;
    switch (key.VK)
    {
      case kVK_LEFT:
      case kVK_DOWN: next -= step; break;
      case kVK_RIGHT:
      case kVK_UP: next += step; break;
      case kVK_HOME: next = 0.0; break;
      case kVK_END: next = 1.0; break;
      default: return false;
    }
    SetValue(std::clamp(next, 0.0, 1.0));
    SetDirty(true);
    return true;
  }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const float opacity = IsDisabled() ? 0.42f : 1.f;
    const IBlend localBlend(EBlend::Default, opacity);
    const auto knobRect = KnobBounds();
    const float diameter = knobRect.W();
    const float cx = knobRect.MW();
    const float cy = knobRect.MH();
    const float radius = diameter * 0.5f + 4.f;
    const double visualValue = mPlaceholder ? mDefaultNormalized : GetValue();
    const double dialValue = mDialMinimumNormalized + visualValue * (mDialMaximumNormalized - mDialMinimumNormalized);
    const float activeStart = mAngle1 + static_cast<float>(mDialMinimumNormalized) * (mAngle2 - mAngle1);
    const float angle = mAngle1 + static_cast<float>(dialValue) * (mAngle2 - mAngle1);

    g.DrawArc(Hairline.WithOpacity(opacity), cx, cy, radius, mAngle1, mAngle2, nullptr, 2.f);
    const bool morph = !mLeftEndpoint.empty() || !mRightEndpoint.empty();
    if (morph && !IsDisabled())
    {
      // The pointer follows the blend position. Each half identifies its
      // endpoint, including when the knob is at either extreme.
      const float mid = (mAngle1 + mAngle2) * 0.5f;
      g.DrawArc(mLeftEndpointColor.WithOpacity(1.f - 0.65f * visualValue), cx, cy, radius, mAngle1, mid - 3.f, nullptr, 2.5f);
      g.DrawArc(mRightEndpointColor.WithOpacity(0.35f + 0.65f * visualValue), cx, cy, radius, mid + 3.f, mAngle2, nullptr, 2.5f);
      g.DrawRadialLine(TextPrimary, cx, cy, mid, radius - 2.f, radius + 2.f, nullptr, 1.5f);
    }
    else if (!IsDisabled())
      g.DrawArc((mMouseDown ? AccentHot : Accent).WithOpacity(opacity), cx, cy, radius, activeStart, angle, nullptr,
                mMouseDown ? 3.f : 2.f);
    g.DrawFittedBitmap(mBitmap, knobRect, &localBlend);
    if (mMouseIsOver && !IsDisabled())
      g.FillEllipse(COLOR_WHITE.WithOpacity(0.055f), knobRect.GetPadded(-5.f));
    const IColor pointer = morph ? TextPrimary : AccentHot;
    g.DrawRadialLine((IsDisabled() ? Disabled : pointer).WithOpacity(opacity), cx, cy, angle, diameter * 0.12f,
                     diameter * 0.34f, nullptr, std::max(2.f, diameter * 0.035f));
    g.FillCircle((IsDisabled() ? Disabled : pointer).WithOpacity(opacity), cx, cy, std::max(1.5f, diameter * 0.025f));

    const auto labelBounds = IRECT(mRECT.L - 4.f, knobRect.T - 26.f, mRECT.R + 4.f, knobRect.T);
    // Keep the readout visually attached to its control. The prior baseline
    // left an unnecessary gap below the one-knob REDLINE layout.
    const auto valueBounds = ValueBounds();
    DrawFittedLabel(g, Text(13.f, IsDisabled() ? Disabled : TextPrimary, EAlign::Center, "Roboto-Semibold"),
              mDisplayLabel, labelBounds);
    if (morph)
    {
      const auto endpoints = IRECT(mRECT.L - 2.f, valueBounds.T, mRECT.R + 2.f, valueBounds.B);
      const bool compactLabels = std::max(mLeftEndpoint.size(), mRightEndpoint.size()) >= 5U;
      const float sideWidth = std::max(0.f, (endpoints.W() - 40.f) * 0.5f);
      const auto left = IRECT(endpoints.L, endpoints.T, endpoints.L + sideWidth, endpoints.B);
      const auto center = IRECT(endpoints.L + sideWidth, endpoints.T, endpoints.R - sideWidth, endpoints.B);
      const auto right = IRECT(endpoints.R - sideWidth, endpoints.T, endpoints.R, endpoints.B);
      const float sideFont = compactLabels ? (sideWidth < 36.f ? 9.5f : 10.5f) : 12.f;
      DrawFittedLabel(g, Text(sideFont, mLeftEndpointColor, EAlign::Near, "Roboto-Semibold"), mLeftEndpoint, left);
      g.DrawText(Text(compactLabels ? 11.5f : 12.f, TextSecondary), DisplayValue().c_str(), center);
      DrawFittedLabel(g, Text(sideFont, mRightEndpointColor, EAlign::Far, "Roboto-Semibold"), mRightEndpoint, right);
    }
    else
      g.DrawText(Text(14.f, IsDisabled() ? Disabled : TextSecondary), DisplayValue().c_str(), valueBounds);
  }

private:
  IRECT KnobBounds() const
  {
    const float diameter = std::max(1.f, std::min({mDiameter, mRECT.W() - 8.f, mRECT.H() - 38.f}));
    return IRECT(0.f, 0.f, diameter, diameter)
      .GetTranslated(mRECT.MW() - diameter * 0.5f, mRECT.T + 18.f);
  }

  IRECT ValueBounds() const
  {
    const auto knobRect = KnobBounds();
    return IRECT(mRECT.L - 4.f, knobRect.B - 8.f, mRECT.R + 4.f, knobRect.B + 18.f);
  }

  std::string DisplayValue() const
  {
    const double normalized = std::clamp(mPlaceholder ? mDefaultNormalized : GetValue(), 0.0, 1.0);
    const double value = mMinimum + normalized * (mMaximum - mMinimum);
    std::ostringstream stream;
    const double span = std::abs(mMaximum - mMinimum);
    const bool morphReadout = mUnit == "%" && (!mLeftEndpoint.empty() || !mRightEndpoint.empty());
    const bool useInteger = !morphReadout && (mUnit == "%" || span >= 100.0);
    stream << std::fixed << std::setprecision(useInteger ? 0 : 1) << value;
    if (!mUnit.empty())
      stream << (mUnit == "%" ? "" : " ") << mUnit;
    return stream.str();
  }

  std::string mDisplayLabel;
  std::string mUnit;
  double mMinimum = 0.0;
  double mMaximum = 1.0;
  double mDefaultNormalized = 0.5;
  double mDialMinimumNormalized = 0.0;
  double mDialMaximumNormalized = 1.0;
  float mDiameter = 76.f;
  bool mPlaceholder = false;
  std::string mLeftEndpoint;
  std::string mRightEndpoint;
  IColor mLeftEndpointColor = DessAmpUI::AccentHot;
  IColor mRightEndpointColor = DessAmpUI::MorphBrit;
};

class DessAmpMeterControl : public IVPeakAvgMeterControl<>
{
public:
  explicit DessAmpMeterControl(const IRECT& bounds)
  : IVPeakAvgMeterControl<>(bounds, "", DEFAULT_STYLE.WithShowValue(false).WithDrawFrame(false).WithWidgetFrac(0.9),
                            EDirection::Vertical, {}, 0, -70.f, -0.01f, {})
  {
    SetPeakSize(1.f);
  }

  void DrawBackground(IGraphics& g, const IRECT& r) override
  {
    g.FillRoundRect(DessAmpUI::Window, r, 2.f);
    g.DrawRoundRect(DessAmpUI::Hairline, r, 2.f, nullptr, 1.f);
  }

  void DrawTrackHandle(IGraphics& g, const IRECT& r, int chIdx, bool aboveBaseValue) override
  {
    if (r.H() > 1.f)
      g.FillRect(DessAmpUI::Accent.WithOpacity(0.82f), r);
  }

  void DrawPeak(IGraphics& g, const IRECT& r, int chIdx, bool aboveBaseValue) override
  {
    g.FillRect(DessAmpUI::Destructive, r);
  }
};

class DessAmpToggleControl : public IVToggleControl
{
public:
  DessAmpToggleControl(const IRECT& bounds, int paramIdx, const char* label, bool large = false)
  : IVToggleControl(bounds, paramIdx, "", DEFAULT_STYLE, "OFF", "ON")
  , mLabel(label == nullptr ? "" : label)
  , mLarge(large)
  {
  }

  void SetPresentation(const char* label, const bool defaultOn)
  {
    mLabel = label == nullptr ? "" : label;
    mDefaultValue = defaultOn ? 1.0 : 0.0;
    SetDirty(false);
  }

  bool IsHit(float x, float y) const override { return mRECT.Contains(x, y); }

  void OnMouseDown(float, float, const IMouseMod&) override
  {
    if (IsDisabled())
      return;
    // A manifest switch shares a 0..100 host slot with continuous knobs.
    // IVSwitchControl infers 101 positions from that range and steps by 1%.
    mMouseDown = true;
    SetValue(GetValue() > 0.5 ? 0.0 : 1.0);
    SetDirty(true);
  }

  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    if (IsDisabled())
      return;
    SetValue(mDefaultValue);
    SetDirty(true);
  }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const bool on = GetValue() > 0.5;
    const float opacity = IsDisabled() ? 0.42f : 1.f;
    const auto labelBounds = mLarge ? mRECT.GetFromTop(32.f) : mRECT.GetFromTop(20.f);
    const float labelSize = mLarge ? 14.f : (mRECT.W() < 70.f ? 11.f : 12.f);
    DrawFittedLabel(g, Text(labelSize, IsDisabled() ? Disabled : TextPrimary), mLabel, labelBounds);
    const float trackW = mLarge ? 76.f : 42.f;
    const float trackH = mLarge ? 28.f : 20.f;
    const auto track = IRECT(0.f, 0.f, trackW, trackH)
                         .GetTranslated(mRECT.MW() - trackW * 0.5f, mRECT.B - trackH - (mLarge ? 18.f : 8.f));
    g.FillRoundRect((on ? Accent.WithOpacity(0.35f) : Window).WithOpacity(opacity), track, trackH * 0.5f);
    g.DrawRoundRect((on ? Accent : Hairline).WithOpacity(opacity), track, trackH * 0.5f, nullptr, 1.f);
    const float thumbRadius = trackH * 0.5f - 3.f;
    const float thumbX = on ? track.R - trackH * 0.5f : track.L + trackH * 0.5f;
    g.FillCircle((on ? AccentHot : Disabled).WithOpacity(opacity), thumbX, track.MH(), thumbRadius);
    if (on)
      g.FillCircle(Accent.WithOpacity(0.16f * opacity), thumbX, track.MH(), thumbRadius + 7.f);
    if (mLarge)
      g.DrawText(Text(12.f, on ? TextPrimary : TextSecondary), on ? "ON" : "BYPASS",
                 IRECT(mRECT.L, track.B + 2.f, mRECT.R, mRECT.B));
  }

private:
  std::string mLabel;
  bool mLarge = false;
  double mDefaultValue = 0.0;
};

// Selects between separately hash-verified packages that belong to one
// product family. This is deliberately not another host parameter: the exact
// selected package path is already serialized in plugin state, and changing
// voice must travel through the normal off-audio-thread package loader.
class DessAmpVariantSelectorControl : public IControl
{
public:
  using VariantAction = std::function<void(const std::string&)>;

  DessAmpVariantSelectorControl(const IRECT& bounds, VariantAction action)
  : IControl(bounds)
  , mAction(std::move(action))
  {
    SetTooltip("Choose a verified product voice.");
  }

  void SetVariants(dessamp::player::VoicePair voices, const std::string& selected, bool enabled,
                   const char* title = nullptr)
  {
    mVoices = voices;
    mSelectedVariant = selected;
    mTitle = (title != nullptr && title[0] != '\0')
               ? title
               : (std::string_view(voices.left) == "us" ? "VOICE" : "CHANNEL");
    SetDisabled(!enabled);
    SetTooltip(title != nullptr && title[0] != '\0'
                 ? "Switch this amp channel without resetting your dials"
                 : (std::string_view(voices.left) == "us" ? "Choose an amplifier voice" : "Recall this channel's Gain"));
    SetDirty(false);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (IsDisabled())
      return;
    const std::string requested = x < mRECT.MW() ? mVoices.left : mVoices.right;
    if (requested == mSelectedVariant || !mAction)
      return;
    SetDisabled(true);
    SetDirty(false);
    mAction(requested);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    GetUI()->SetMouseCursor(IsDisabled() ? ECursor::ARROW : ECursor::HAND);
    IControl::OnMouseOver(x, y, mod);
  }

  void OnMouseOut() override
  {
    GetUI()->SetMouseCursor();
    IControl::OnMouseOut();
  }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const float opacity = IsDisabled() ? 0.42f : 1.f;
    g.DrawText(Text(12.f, TextPrimary.WithOpacity(opacity)), mTitle.c_str(), mRECT.GetFromTop(22.f));
    const float trackWidth = std::min(126.f, mRECT.W() - 8.f);
    const float trackHeight = 32.f;
    const auto track = IRECT(0.f, 0.f, trackWidth, trackHeight)
                         .GetTranslated(mRECT.MW() - trackWidth * 0.5f, mRECT.T + 34.f);
    const auto left = track.GetFromLeft(track.W() * 0.5f);
    const auto right = track.GetFromRight(track.W() * 0.5f);
    g.FillRoundRect(Window.WithOpacity(opacity), track, 6.f);
    g.DrawRoundRect(Hairline.WithOpacity(opacity), track, 6.f, nullptr, 1.f);
    const bool rightSelected = mSelectedVariant == mVoices.right;
    const auto selected = rightSelected ? right : left;
    const IColor lamp = mSelectedVariant == "green" ? IColor(255, 94, 215, 132)
                        : mSelectedVariant == "blue" ? IColor(255, 110, 182, 255) : AccentHot;
    g.FillRoundRect(lamp.WithOpacity(0.26f * opacity), selected.GetPadded(-2.f), 4.f);
    g.DrawRoundRect(lamp.WithOpacity(0.85f * opacity), selected.GetPadded(-2.f), 4.f, nullptr, 1.f);
    g.DrawText(Text(12.f, rightSelected ? TextSecondary : TextPrimary), mVoices.leftLabel, left);
    g.DrawText(Text(12.f, rightSelected ? TextPrimary : TextSecondary), mVoices.rightLabel, right);
  }

private:
  VariantAction mAction;
  dessamp::player::VoicePair mVoices;
  std::string mSelectedVariant{"us"};
  std::string mTitle{"CHANNEL"};
};

class DessAmpPowerControl : public IVToggleControl
{
public:
  DessAmpPowerControl(const IRECT& bounds, int paramIdx)
  : IVToggleControl(bounds, paramIdx, "", DEFAULT_STYLE, "BYPASS", "ON")
  {
  }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const bool on = GetValue() > 0.5;
    const IColor color = on ? AccentHot : TextSecondary;
    if (mMouseIsOver)
      g.FillRoundRect(COLOR_WHITE.WithOpacity(0.055f), mRECT, 6.f);
    const float cx = mRECT.MW(), cy = mRECT.MH() + 1.f;
    g.DrawArc(color, cx, cy + 2.f, 11.f, 38.f, 322.f, nullptr, 2.2f);
    g.DrawLine(color, cx, cy - 13.f, cx, cy + 1.f, nullptr, 2.2f);
    if (on)
      g.FillCircle(Accent.WithOpacity(0.12f), cx, cy, 18.f);
  }
};

class DessAmpTabsControl : public IControl
{
public:
  DessAmpTabsControl(const IRECT& bounds, IActionFunction action, DessAmpPage page)
  : IControl(bounds, action), mPage(page) {}
  DessAmpPage Selected() const { return mPage; }
  void Configure(DessAmpPage page, bool rigTab, bool hasDrives)
  {
    mPage = page;
    mFirstPage = hasDrives ? kPrePage : kAmpPage;
    mTabCount = (rigTab ? 4 : 3) - mFirstPage;
    SetDirty(false);
  }
  void OnMouseDown(float x, float, const IMouseMod&) override
  {
    mPage = static_cast<DessAmpPage>(mFirstPage + std::clamp(static_cast<int>(mTabCount * (x - mRECT.L) / mRECT.W()), 0, mTabCount - 1));
    SetDirty(true);
  }
  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const char* names[] = {"PRE", "AMP", "CAB", "RIG"};
    for (int i = 0; i < mTabCount; ++i)
    {
      const auto tab = mRECT.SubRectHorizontal(mTabCount, i);
      const int page = i + mFirstPage;
      g.DrawText(Text(14.f, page == mPage ? TextPrimary : TextSecondary), names[page], tab);
      if (page == mPage)
        g.FillRect(Accent, IRECT(tab.L + 8.f, tab.B - 2.f, tab.R - 8.f, tab.B));
    }
  }
private:
  int mFirstPage = kPrePage;
  int mTabCount = 3;
  DessAmpPage mPage;
};

class DessAmpFactoryStrip : public IControl
{
public:
  DessAmpFactoryStrip(const IRECT& bounds, const std::vector<std::string>& names,
                      std::function<void(int)> select)
  : IControl(bounds), mNames(names), mSelect(std::move(select)) {}
  void Select(int index) { if (index != mCurrent) { mCurrent = index; SetDirty(false); } }
  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    const int count = static_cast<int>(mNames.size());
    for (int i = 0; i < count; ++i)
      if (mRECT.SubRectHorizontal(count, i).Contains(x, y)) { mSelect(i); return; }
  }
  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const bool large = mRECT.H() >= 50.f;
    const int count = static_cast<int>(mNames.size());
    for (int i = 0; i < count; ++i)
    {
      const auto cell = mRECT.SubRectHorizontal(count, i);
      const auto button = cell.GetPadded(-3.f);
      if (i == mCurrent || large)
        g.FillRoundRect(i == mCurrent ? SurfaceRaised : Surface.WithOpacity(0.64f), button, large ? 7.f : 4.f);
      g.DrawText(Text(large ? 15.f : 13.f, i == mCurrent ? TextPrimary : TextSecondary,
                      EAlign::Center, large ? "Roboto-Semibold" : "Roboto-Regular"), mNames[i].c_str(), cell);
      if (i == mCurrent)
        g.FillRect(Accent, IRECT(cell.L + 8.f, cell.B - 3.f, cell.R - 8.f, cell.B - 1.f));
    }
  }
private:
  std::vector<std::string> mNames;
  std::function<void(int)> mSelect;
  int mCurrent = -1;
};


class DessAmpReservedToggleControl : public IControl
{
public:
  DessAmpReservedToggleControl(const IRECT& bounds, const char* label, bool channel = false)
  : IControl(bounds)
  , mLabel(label == nullptr ? "" : label)
  , mChannel(channel)
  {
    SetTooltip("Not available in this model.");
  }

  void SetUnavailable()
  {
    mHasFixedState = false;
    mFixedOn = false;
    SetTooltip("Not available in this model.");
    SetDirty(false);
  }

  void SetFixedState(const char* label, const bool on)
  {
    mLabel = label == nullptr ? "" : label;
    mHasFixedState = true;
    mFixedOn = on;
    SetTooltip((mLabel + (on ? ": fixed ON for this amplifier." : ": fixed OFF for this amplifier.")).c_str());
    SetDirty(false);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    GetUI()->SetMouseCursor(ECursor::ARROW);
    IControl::OnMouseOver(x, y, mod);
  }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const float opacity = mHasFixedState ? 0.62f : 0.42f;
    g.DrawText(Text(12.f, mFixedOn ? AccentHot : Disabled), mLabel.c_str(), mRECT.GetFromTop(20.f));
    const auto bezel = IRECT(0.f, 0.f, 26.f, 36.f).GetTranslated(mRECT.MW() - 13.f, mRECT.T + 27.f);
    g.FillRoundRect(COLOR_BLACK.WithOpacity(0.5f), bezel, 6.f);
    g.DrawRoundRect(Metal.WithOpacity(opacity), bezel, 6.f, nullptr, 1.f);
    const float leverX = mRECT.MW();
    const float leverDirection = mFixedOn ? 5.f : -5.f;
    g.DrawLine(Metal.WithOpacity(opacity), leverX, bezel.T + 9.f,
               leverX + (mChannel ? -leverDirection : leverDirection), bezel.B - 8.f, nullptr, 4.f);
    if (mFixedOn)
      g.FillCircle(Accent.WithOpacity(0.18f), mRECT.MW(), mRECT.B - 5.f, 8.f);
    g.FillCircle((mFixedOn ? AccentHot : Disabled).WithOpacity(opacity), mRECT.MW(), mRECT.B - 5.f, 3.f);
  }

private:
  std::string mLabel;
  bool mChannel = false;
  bool mHasFixedState = false;
  bool mFixedOn = false;
};

