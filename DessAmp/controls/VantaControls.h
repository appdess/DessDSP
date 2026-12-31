#pragma once

#include <chrono>
#include "Theme.h"
#include "VantaNameplate.h"
#include "../FireDial.h"

// All artwork is passive. Positions and hit targets share the 1280x800 design space.
namespace vanta_ui
{
using namespace DessAmpUI;
inline const IColor kWhite{255, 240, 240, 240}, kMuted{255, 159, 159, 162};
inline const IColor kLamp[] = {{255, 66, 236, 155}, {255, 69, 163, 255}, {255, 255, 65, 53}, {255, 255, 157, 44}};
inline constexpr const char* kLegends[] = {"GAIN", "LOW", "MID", "HIGH", "VOLUME", "PRESENCE", "RESONANCE"};
inline constexpr const char* kFireLegends[] = {"GAIN", "BASS", "MID", "TREBLE", "PRESENCE", "TIGHT", "FOCUS"};
inline constexpr const char* kVoices[] = {"CLEAN", "CRUNCH", "LEAD", "FIRE"};
inline constexpr int kSurface = 1200, kChannel = 1201, kTabs = 1202, kParameter = 1210;
inline constexpr int kShift = 1250, kDouble = 1251, kDoubleTime = 1252;
inline constexpr int kTakePanel = 1253;
inline const IRECT kFace(0, 194, 1280, 800);
inline const IRECT kPreset(467, 64, 907, 157), kCabinet(0, 195, 1280, 800);
inline constexpr float kPanelY = 558.f, kHeaderY = 124.f;
inline float center(int index) { return 211.f + 139.f * index; }
inline IRECT box(float x, float y, float w, float h)
{
  return IRECT(x - w * .5f, y - h * .5f, x + w * .5f, y + h * .5f);
}
inline IText label(float size, IColor color, EAlign align = EAlign::Center)
{
  return Text(size, color, align, "Roboto-Semibold");
}
inline void glow(IGraphics& g, float x, float y, float r, IColor tint, float opacity)
{
  g.PathCircle(x, y, r);
  g.PathFill(IPattern::CreateRadialGradient(x, y, r, {
    {tint.WithOpacity(opacity), 0.f}, {tint.WithOpacity(opacity * .50f), .46f}, {tint.WithOpacity(0.f), 1.f}}));
}
inline void lamp(IGraphics& g, float x, float y, float r, IColor color, bool on)
{
  g.FillCircle(IColor(255, 67, 67, 71), x, y + .5f, r + 2.5f);
  g.FillCircle(COLOR_BLACK, x, y, r + 2.f);
  g.FillCircle(on ? color : IColor(255, 52, 52, 55), x, y, r);
  if (on)
  {
    glow(g, x, y, 4.f * r, color, .50f);
    g.FillCircle(COLOR_WHITE.WithOpacity(.76f), x - .12f * r, y - .18f * r, .54f * r);
  }
  g.FillCircle(COLOR_WHITE.WithOpacity(.34f), x - .26f * r, y - .43f * r, .25f * r);
}
inline void hand(IControl& control) { control.GetUI()->SetMouseCursor(ECursor::HAND); }

// The same head silhouettes appear in the signal chain and the channel picker.
inline void headIcon(IGraphics& g, float x, float y, int ch, bool selected, float scale = 1.f)
{
  g.PathTransformSave();
  g.PathTransformTranslate(x, y);
  g.PathTransformScale(scale, scale);
  const auto face = selected ? kWhite : IColor(245, 12, 12, 13);
  const auto ink = selected ? IColor(255, 16, 16, 17) : kWhite;
  const auto frame = box(0, 0, 56, 29);
  if (ch == 3)
  {
    // Repeat the cut steel corners of Fire at selector size.
    g.PathMoveTo(-22, -14.5f);
    g.PathLineTo(22, -14.5f);
    g.PathLineTo(28, -8.5f);
    g.PathLineTo(28, 8.5f);
    g.PathLineTo(22, 14.5f);
    g.PathLineTo(-22, 14.5f);
    g.PathLineTo(-28, 8.5f);
    g.PathLineTo(-28, -8.5f);
    g.PathClose();
    g.PathFill(face, IFillOptions(true));
    g.PathStroke(kWhite, 2.f);
  }
  else
  {
    g.FillRoundRect(face, frame, 2.f);
    g.DrawRoundRect(kWhite, frame, 2.f, nullptr, 2.f);
  }
  g.DrawLine(ink, -27, 4, 27, 4, nullptr, 1.5f);
  for (int i = -3; i <= 3; ++i) g.FillCircle(ink, 6.f * i, 9.2f, 1.6f);
  if (ch == 0)
  {
    for (int i = -3; i <= 3; ++i)
    {
      g.DrawLine(ink, i * 6.f - 6, 1, i * 6.f + 6, -11);
      g.DrawLine(ink, i * 6.f - 6, -11, i * 6.f + 6, 1);
    }
  }
  else if (ch == 1)
    for (float dy : {-10.f, -5.f, 0.f}) g.DrawLine(ink, -23, dy, 23, dy, nullptr, 1.7f);
  else if (ch == 2)
  {
    for (int row = -1; row <= 1; ++row)
      for (int i = -3; i <= 3; ++i)
        if (row == 0 || i != 3)
          g.FillCircle(ink, float(7 * i) + (row ? 3.5f : 0.f), -5.f + row * 5.f, 2.f);
  }
  else
  {
    for (float dy : {-10.f, -5.f, 0.f}) g.DrawLine(ink, -23, dy, 23, dy, nullptr, 1.4f);
    for (int i = -2; i <= 2; ++i) g.DrawLine(ink, 9*i, -12, 9*i, 2, nullptr, 1.4f);
  }
  g.PathTransformRestore();
}

class SurfaceControl final : public IControl
{
public:
  using Faces = std::array<IBitmap, 4>;
  SurfaceControl(const IRECT& r, const Faces& faces)
    : IControl(r), mFaces(faces) { SetIgnoreMouse(true); }
  void OnRescale() override
  {
    for (auto& f : mFaces) f = GetUI()->GetScaledBitmap(f);
  }
  void configure(int channel, bool amp, bool on)
  {
    if (mChannel == channel && mAmp == amp && mOn == on) return;
    mChannel = channel;
    mAmp = amp;
    mOn = on;
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    const auto tint = kLamp[mChannel];
    g.FillRect(IColor(255, 21, 21, 22), mRECT);
    if (mAmp)
    {
      const auto top = IRECT(0, 140, 1280, kFace.T + 1);
      g.PathRect(top);
      g.PathFill(IPattern::CreateLinearGradient(top, EDirection::Vertical, {
        {IColor(0, 0, 0, 0), 0.f}, {COLOR_BLACK, 1.f}}));
      // Vanta changes grille with the channel. Fire has its own complete chassis.
      const bool fire = mChannel == 3;
      g.DrawFittedBitmap(mFaces[fire ? 3 : 2], kFace);
      if (mChannel < 2)
      {
        g.PathClipRegion(kFace.GetFromTop(285.f));
        g.DrawFittedBitmap(mFaces[mChannel], kFace);
        g.PathClipRegion();
      }
      const IRECT mesh = fire ? IRECT(63, 266, 1217, 471) : IRECT(45, 261, 1235, 477);
      if (!mOn) g.FillRoundRect(COLOR_BLACK.WithOpacity(.82f), mesh, fire ? 17.f : 7.f);
      else if (mChannel != 0)
      {
        for (float x : {173.f, 295.f, 980.f, 1106.f})
        {
          glow(g, x, 381, 103, tint, .12f);
          glow(g, x, 411, 44, IColor(255, 255, 141, 54), .14f);
        }
      }
      nameplate::draw(g, fire, mOn ? tint : kMuted);
      g.DrawText(label(13, kWhite), "INPUT", box(98, 498, 64, 19));
      lamp(g, 1117, kPanelY - 5, 6.5f, tint, mOn);
      const IRECT low(0, 665, 1280, 800);
      g.PathRect(low);
      g.PathFill(IPattern::CreateLinearGradient(low, EDirection::Vertical, {
        {IColor(0, 0, 0, 0), 0.f}, {IColor(175, 0, 0, 0), .73f}, {IColor(203, 0, 0, 0), 1.f}}));
    }
    for (const float x : {177.f, 1103.f}) g.DrawLine(IColor(255, 52, 52, 54), x, 65, x, 180);
    // Match the two reflection planes of the chrome wordmark at header scale.
    const auto wordmark = [&](IColor color,float y) {
      const auto face = Text(16, color, EAlign::Near, "Michroma-Regular");
      for (float dx : {0.f, .75f}) g.DrawText(face, "DESSAMP", IRECT(36+dx,16+y,133+dx,46+y));
    };
    wordmark(COLOR_BLACK,1.3f);
    wordmark(IColor(255,177,181,187),0.f);
    g.PathClipRegion(IRECT(34,17,134,31));
    wordmark(IColor(255,245,245,244),0.f);
    g.PathClipRegion();
    const IRECT beta = box(154, 31, 43, 19);
    const IColor bronze(255, 247, 182, 108);
    g.DrawRoundRect(bronze.WithOpacity(.5f), beta, 4.f);
    g.DrawText(label(10.5f, bronze), "0.2.5", beta);
  }
private:
  Faces mFaces;
  int mChannel = 2;
  bool mAmp = true, mOn = true;
};

class Rotary : public IKnobControlBase
{
public:
  Rotary(const IRECT& r, int param, const char* title, double gearing)
    : IKnobControlBase(r, param, EDirection::Vertical, gearing), mTitle(title)
  {
    mHideCursorOnDrag = false;
    DisablePrompt(false);
    mText = label(14, kWhite);
  }
  void OnMouseDblClick(float x, float y, const IMouseMod&) override
  {
    if (IsDisabled()) return;
    if (valueBounds().Contains(x, y)) PromptUserInput(valueBounds());
    else SetValueToDefault();
  }
  bool OnKeyDown(float x, float y, const IKeyPress& key) override
  {
    if (key.VK == kVK_RETURN || key.VK == (kVK_RETURN | 0x8000))
    {
      PromptUserInput(valueBounds());
      return true;
    }
    return IKnobControlBase::OnKeyDown(x, y, key);
  }
protected:
  virtual IRECT valueBounds() const = 0;
  const char* mTitle;
};

inline void inlay(IGraphics& g, float x, float y, float angle, float radius, IColor c, bool active)
{
  const float a = radius * .22f, b = radius * .76f;
  g.DrawRadialLine(COLOR_BLACK.WithOpacity(.76f), x, y, angle, a-1.f, b+1.f, nullptr, 3.6f);
  if (active)
  {
    g.DrawRadialLine(c.WithOpacity(.12f), x, y, angle, a-1.6f, b+1.6f, nullptr, 7.f);
    g.DrawRadialLine(c.WithOpacity(.3f), x, y, angle, a-.7f, b+.7f, nullptr, 4.f);
    g.DrawRadialLine(c, x, y, angle, a, b, nullptr, 2.3f);
    g.DrawRadialLine(COLOR_WHITE.WithOpacity(.55f), x, y, angle, a+.55f, b-.6f, nullptr, .7f);
  }
  else g.DrawRadialLine(c.WithOpacity(.33f), x, y, angle, a, b, nullptr, 1.8f);
}

class Knob final : public Rotary
{
public:
  Knob(const IRECT& r, int param, const char* title, const IBitmap& face, int voice)
    : Rotary(r, param, title, param == kFirstVantaKnob ? 3.5 : 2.), mFace(face), mVoice(voice) {}
  void OnRescale() override { mFace = GetUI()->GetScaledBitmap(mFace); }
  void Draw(IGraphics& g) override
  {
    const auto value = GetValue();
    const float x = mRECT.MW(), y = kPanelY;
    constexpr float r = 30.f;
    const int index = GetParamIdx() - kFirstFireKnob;
    const auto* scale = mVoice == nam::vanta::kFire && index >= 0 && index < int(nam::vanta::kFireRanges.size())
      ? &nam::vanta::kFireRanges[index] : nullptr;
    const int low = scale ? dessamp::fire_dial::low(*scale) : 0;
    const int high = scale ? dessamp::fire_dial::high(*scale) : 10;
    constexpr int divisions = 20;
    constexpr auto angleAt = [](float dial) { return -141.f + 28.2f * dial; };
    const float angle = angleAt(float(scale ? dessamp::fire_dial::display(*scale, value) : 10. * value));
    const bool hover = mMouseIsOver || mMouseDown;
    const auto ink = IColor(255, 236, 234, 224);
    const auto accent = kLamp[mVoice];
    glow(g, x + 3.f, y + 6.f, 44.f, COLOR_BLACK, .82f);
    g.FillCircle(COLOR_BLACK.WithOpacity(.52f), x + 1.7f, y + 4.f, r + 1.f);
    g.FillCircle(COLOR_BLACK, x, y, r + 1.f);
    if (scale)
      g.DrawArc(accent.WithOpacity(.76f), x, y, 33.f, angleAt(low), angleAt(high), nullptr, 1.4f);
    for (int i = 0; i <= divisions; ++i)
    {
      const float theta = angleAt(i * .5f) * .0174532925f;
      const auto color = i < 2 * low || i > 2 * high ? ink.WithOpacity(.36f) : ink;
      if (i % 2) g.FillCircle(color, x + 37.f * std::sin(theta), y - 37.f * std::cos(theta), 1.12f);
      else
      {
        char digit[4]{};
        std::snprintf(digit, sizeof(digit), "%d", i / 2);
        g.DrawText(label(10.5f, color), digit, box(x + 41.f * std::sin(theta), y - 41.f * std::cos(theta), 17, 15));
      }
    }
    g.DrawFittedBitmap(mFace, box(x, y, 2.f * r, 2.f * r));
    if (hover) g.FillCircle(COLOR_WHITE.WithOpacity(.07f), x, y, r);
    // The light remains fixed while the inlaid white pointer rotates.
    const bool on = GetDelegate()->GetParam(kNAMActive)->Bool();
    inlay(g, x, y, angle, r, accent, on);
    if (!on) g.FillCircle(COLOR_BLACK.WithOpacity(.27f), x, y, r);
    g.DrawText(label(14.f, ink), mTitle, box(x, 498, 118, 20));
    if (hover)
    {
      g.FillRoundRect(COLOR_BLACK.WithOpacity(.89f), valueBounds(), 3.f);
      g.DrawRoundRect(accent.WithOpacity(.48f), valueBounds(), 3.f);
    }
    char number[24]{};
    if (scale) dessamp::fire_dial::format(*scale, GetParam()->FromNormalized(value), number, sizeof(number));
    else std::snprintf(number, sizeof(number), "%.2f", GetParam()->FromNormalized(value));
    g.DrawText(label(13, hover ? kWhite : kMuted), number, valueBounds());
  }
private:
  IRECT valueBounds() const override { return box(mRECT.MW(), 611, 57, 21); }
  IBitmap mFace;
  int mVoice;
};

class Trim final : public Rotary
{
public:
  Trim(const IBitmap& face, float x, int param, const char* title, const char* unit, int enable = -1, float y = kHeaderY)
    : Rotary(box(x, y, 112, 124), param, title, 2.), mFace(face), mUnit(unit), mEnable(enable) {}
  void OnRescale() override { mFace = GetUI()->GetScaledBitmap(mFace); }
  void Draw(IGraphics& g) override
  {
    const bool on = mEnable < 0 || GetDelegate()->GetParam(mEnable)->Int() == 1;
    const bool hover = mMouseIsOver || mMouseDown;
    const auto ink = on || hover ? kWhite : IColor(255, 107, 107, 109);
    const float x = mRECT.MW(), y = mRECT.MH();
    const float angle = 286.f * float(GetValue()) - 143.f;
    const float zero = GetParam()->GetMin() < 0. && GetParam()->GetMax() > 0.
      ? 286.f * float(GetParam()->ToNormalized(0.)) - 143.f : -143.f;
    if (*mTitle)
    {
      const float offset = mEnable>=0 ? 14.f : 0.f;
      g.DrawText(label(13.5f, kWhite), mTitle, box(x-offset, y-50, 105, 21));
    }
    glow(g, x+2, y+5, 41, COLOR_BLACK, .93f);
    g.DrawArc(IColor(255, 47, 47, 50), x, y, 35, -143, 143, nullptr, 2.9f);
    if (std::abs(angle - zero) > .3f)
      g.DrawArc(ink, x, y, 35, std::min(zero, angle), std::max(zero, angle), nullptr, 3.1f);
    g.DrawFittedBitmap(mFace, box(x, y, 64, 64));
    if (!on) g.FillCircle(COLOR_BLACK.WithOpacity(.37f), x, y, 32);
    if (hover) g.FillCircle(COLOR_WHITE.WithOpacity(.08f), x, y, 32);
    inlay(g, x, y, angle, 32, kLamp[3], on);
    const double v = GetParam()->FromNormalized(GetValue());
    char number[24]{};
    if (GetParamIdx() == kCabHigh)
      std::snprintf(number, sizeof(number), "%.2f kHz", v * .001);
    else if (GetParamIdx() == kInputLevel)
      std::snprintf(number, sizeof(number), v >= .05 ? "%+.1f %s" : "%.1f %s", std::abs(v) < .05 ? 0. : v, mUnit);
    else std::snprintf(number, sizeof(number), GetParamIdx() == kFirstFXParam || GetParamIdx() == kCabLow ? "%.0f %s"
      : GetParamIdx() == kMicDistance ? "%.2f %s" : "%.1f %s", v, mUnit);
    g.DrawText(label(14, ink), number, valueBounds());
  }
private:
  IRECT valueBounds() const override { return box(mRECT.MW(), mRECT.MH() + 47, 92, 23); }
  IBitmap mFace;
  const char* mUnit;
  int mEnable;
};

class Switch final : public IControl
{
public:
  Switch(float x, int param, float y = 74) : IControl(box(x, y, 34, 24), param) { mDblAsSingleClick = true; }
  void OnMouseDown(float, float, const IMouseMod&) override
  {
    SetValueFromUserInput(GetParam()->ToNormalized(GetParam()->Int() == 1 ? 0. : 1.));
  }
  void Draw(IGraphics& g) override
  {
    const bool on = GetParam()->Int() == 1;
    const auto rect = mRECT.GetCentredInside(22, 11.5f);
    const auto c = on || mMouseIsOver ? kWhite : kMuted;
    g.FillRoundRect(on ? kWhite : IColor(255, 21, 21, 22), rect, 6.f);
    g.DrawRoundRect(c, rect, 6.f);
    g.FillCircle(on ? IColor(255, 24, 24, 25) : c, rect.MW() + (on ? 5 : -5), rect.MH(), 4.2f);
  }
};

inline void showDouble(IGraphics* g, bool visible)
{
  g->ForControlInGroup("DOUBLE_TAKE", [visible](IControl* control) { control->Hide(!visible); });
  g->SetAllControlsDirty();
}

class FeedbackButton final : public IControl
{
public:
  explicit FeedbackButton(IActionFunction open)
  : IControl(box(1149, 30, 106, 38), std::move(open)) {}
  void OnMouseDown(float, float, const IMouseMod&) override { SetDirty(true); }
  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    IControl::OnMouseOver(x, y, mod);
    hand(*this);
  }
  void Draw(IGraphics& g) override
  {
    const auto ink = mMouseIsOver ? kWhite : IColor(255, 186, 186, 190);
    const float x = mRECT.L + 17.f, y = mRECT.MH() - 6.f;
    if (mMouseIsOver) g.FillRoundRect(kWhite.WithOpacity(.07f), mRECT.GetVPadded(-4.f), 6.f);
    g.DrawRoundRect(ink, IRECT(x, y, x + 14, y + 10), 2.f);
    for (int i = 0; i < 3; ++i) g.FillCircle(ink, x + 4 + 3*i, y + 5, .82f);
    g.DrawLine(ink, x+3, y+10, x+3, y+13);
    g.DrawLine(ink, x+3, y+13, x+7, y+10);
    g.DrawText(label(11.5f, ink, EAlign::Near), "FEEDBACK", mRECT.GetFromRight(68));
  }
};

class DoubleTakeButton final : public IControl
{
public:
  DoubleTakeButton() : IControl(box(1003, 74, 106, 25))
  {
    SetTooltip("Double Take settings. Adjust the second take, stereo width and balance.");
  }
  void OnMouseDown(float, float, const IMouseMod&) override { showDouble(GetUI(), true); }
  void Draw(IGraphics& g) override
  {
    g.DrawText(label(13.5f, mMouseIsOver ? COLOR_WHITE : kWhite), "DOUBLE TAKE", mRECT.GetReducedFromRight(14));
    const float x = mRECT.R - 8, y = mRECT.MH();
    for (float dx : {-4.f, 4.f}) g.DrawLine(kMuted, x + dx, y - 2, x, y + 2, nullptr, 1.6f);
  }
};

class TakePanel final : public IControl
{
public:
  explicit TakePanel(const IRECT& r) : IControl(r) {}
  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    if (!panel().Contains(x, y) || done().Contains(x, y)) showDouble(GetUI(), false);
  }
  void Draw(IGraphics& g) override
  {
    g.FillRect(COLOR_BLACK.WithOpacity(.67f), mRECT);
    g.FillRoundRect(IColor(255, 24, 24, 25), panel(), 14.f);
    g.DrawRoundRect(IColor(255, 67, 67, 70), panel(), 14.f);
    g.DrawText(label(16, kWhite, EAlign::Near), "DOUBLE TAKE", box(461, 299, 146, 28));
    g.DrawText(label(14, kWhite), "DONE", done());
    g.DrawLine(Hairline, 390, 326, 890, 326);
    g.DrawText(Text(13.5f, kMuted), "Your original stays in time. A second copy creates the stereo effect.",
               box(640, 346, 508, 24));
    g.DrawLine(Hairline, 390, 491, 890, 491);
    const char* names[] = {"Delay", "Humanize", "Width", "Mix"};
    const char* help[] = {
      "Sets how many milliseconds later the copy plays.",
      "Varies the copy’s timing and level as you pick.",
      "Moves the two takes from the center to opposite sides.",
      "0% original only, 50% both equally, 100% copy only."
    };
    for (int i=0; i<4; ++i)
    {
      const float y = 516.f + 26.f*i;
      g.DrawText(label(13.5f, kWhite, EAlign::Near), names[i], box(433,y,86,24));
      g.DrawText(Text(13.5f, IColor(255,201,201,203), EAlign::Near), help[i], box(683,y,414,24));
    }
  }
private:
  static IRECT panel() { return box(640, 444, 564, 358); }
  static IRECT done() { return box(867, 299, 64, 42); }
};

class Meter final : public DessAmpMeterControl
{
public:
  using DessAmpMeterControl::DessAmpMeterControl;
  void DrawBackground(IGraphics& g, const IRECT& rect) override { g.FillRect(IColor(255, 47, 47, 48), rect); }
  void DrawTrackHandle(IGraphics& g, const IRECT& r, int, bool) override
  {
    if (r.H() > 1.f) g.FillRect(kWhite.WithOpacity(.85f), r);
  }
  void DrawPeak(IGraphics& g, const IRECT& r, int, bool) override
  {
    if (r.T < mRECT.B - 3.f) g.FillRect(r.T <= mRECT.T + 3 ? kLamp[2] : kWhite, r);
  }
};

class PowerSwitch final : public IControl
{
public:
  PowerSwitch(const IBitmap& toggle) : IControl(box(1165, 556, 85, 140), kNAMActive), mImage(toggle)
  {
    mDblAsSingleClick = true;
  }
  void OnRescale() override { mImage = GetUI()->GetScaledBitmap(mImage); }
  void OnMouseDown(float, float, const IMouseMod&) override { SetValueFromUserInput(GetValue() > .5 ? 0. : 1.); }
  void Draw(IGraphics& g) override
  {
    const bool on = GetValue() > .5;
    const float x = mRECT.MW();
    g.DrawText(label(13, kWhite), "POWER", box(x, 498, 76, 20));
    g.DrawText(label(12, on ? kWhite : kMuted), "ON", box(x, 519, 76, 20));
    g.DrawText(label(12, !on ? kWhite : kMuted), "OFF", box(x, 598, 76, 20));
    glow(g, x + 3, kPanelY + 5, 31, COLOR_BLACK, .9f);
    g.PathTransformSave();
    g.PathTransformTranslate(x, kPanelY);
    if (!on) g.PathTransformRotate(180.f);
    g.DrawFittedBitmap(mImage, box(0, -4.f, 48, 48));
    g.PathTransformRestore();
  }
private:
  IBitmap mImage;
};

class ChannelSwitch final : public IControl
{
public:
  using Choose = std::function<void(IControl&, int)>;
  ChannelSwitch(bool hasFire, Choose choose)
  : IControl(box(640, 752, 416, 86), kVantaChannel), mHasFire(hasFire), mChoose(std::move(choose))
  {
    mDblAsSingleClick = true;
    SetTooltip("Vanta Clean, Crunch, Lead and Fire. Each keeps its own seven settings.");
  }
  void OnMouseDown(float x, float, const IMouseMod&) override
  {
    if (mHasFire || index(x) != 3) select(index(x));
  }
  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    if (mHover != index(x)) { mHover = index(x); SetDirty(false); }
    hand(*this);
    IControl::OnMouseOver(x, y, mod);
  }
  void OnMouseOut() override
  {
    mHover = -1;
    GetUI()->SetMouseCursor();
    IControl::OnMouseOut();
  }
  bool OnKeyDown(float, float, const IKeyPress& key) override
  {
    if (key.VK != kVK_RIGHT && key.VK != kVK_LEFT) return false;
    select(std::clamp(GetParam()->Int() + (key.VK == kVK_RIGHT ? 1 : -1), 0, mHasFire ? 3 : 2));
    return true;
  }
  void Draw(IGraphics& g) override
  {
    for (int i = 0; i < 4; ++i)
    {
      const bool selected = int(GetValue() * 3. + .5) == i;
      const auto region = mRECT.SubRectHorizontal(4, i);
      const auto tint = kLamp[i];
      const float x = region.MW(), y = region.MH() - 11;
      if (selected || mHover == i) glow(g, x, y, 45, tint, selected ? .21f : .14f);
      headIcon(g, x, y, i, selected);
      g.DrawText(label(13, selected ? kWhite : kMuted), i == 3 && !mHasFire ? "UNAVAILABLE" : kVoices[i],
                 box(x, y + 31, region.W(), 19));
    }
  }
private:
  int index(float x) const { return std::clamp(int(4.f * (x - mRECT.L) / mRECT.W()), 0, 3); }
  void select(int next)
  {
    if (GetParam()->Int() == next) return;
    mChoose(*this, next);
  }
  const bool mHasFire;
  Choose mChoose;
  int mHover = -1;
};

inline bool effectsOpen(IGraphics& g)
{
  const auto* board = g.GetControlWithTag(kCtrlTagFXPanel);
  return board && !board->IsHidden();
}

class Pages final : public IControl
{
public:
  Pages(std::function<void(DessAmpPage)> page) : IControl(box(640, 31, 160, 56)), mSelect(std::move(page))
  { mDblAsSingleClick = true; }
  void configure(bool amp, bool cab)
  {
    if (mAmp == amp && mCab == cab) return;
    mAmp = amp; mCab = cab; SetDirty(false);
  }
  void OnMouseDown(float x, float, const IMouseMod&) override { mSelect(x < mRECT.MW() ? kAmpPage : kCabPage); }
  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    SetTooltip(x < mRECT.MW() ? "Amplifier" : "Cabinet and microphone");
    hand(*this);
    IControl::OnMouseOver(x, y, mod);
  }
  void OnMouseOut() override { GetUI()->SetMouseCursor(); IControl::OnMouseOut(); }
  void Draw(IGraphics& g) override
  {
    for (int i = 0; i <= 1; ++i)
    {
      const auto tab = mRECT.SubRectHorizontal(2, i);
      const bool selected = !effectsOpen(g) && i == int(!mAmp);
      const auto c = selected || mMouseIsOver ? kWhite : IColor(255, 195, 195, 195);
      const float x = tab.MW(), y = 28;
      if (selected) g.FillCircle(kWhite, x, 51, 2.4f);
      if (!i)
      {
        g.DrawRoundRect(c, box(x, y, 36, 20), 2.f, nullptr, 2.f);
        g.DrawLine(c, x - 7, y - 13, x + 7, y - 13, nullptr, 1.6f);
        g.DrawLine(c, x - 17, y + 1, x + 17, y + 1, nullptr, 1.5f);
        for (int j = -2; j <= 2; ++j) g.FillCircle(c, x + j * 5.3f, y + 5.2f, 1.2f);
      }
      else
      {
        g.DrawRoundRect(c, box(x, y, 27, 27), 2.f, nullptr, 2.f);
        for (float dx : {-6.f, 6.f})
          for (float dy : {-6.f, 6.f}) g.DrawCircle(c, x + dx, y + dy, 4.f, nullptr, 1.4f);
        if (!mCab) g.DrawLine(AccentHot, x - 15, y + 15, x + 15, y - 15, nullptr, 2.f);
      }
    }
  }
private:
  bool mAmp = true, mCab = true;
  std::function<void(DessAmpPage)> mSelect;
};

class Effects final : public DessAmpFXButton
{
public:
  Effects(IActionFunction open) : DessAmpFXButton(box(520, 31, 74, 56), std::move(open)) {}
  void Draw(IGraphics& g) override
  {
    const bool open = effectsOpen(g);
    const auto c = open || mMouseIsOver ? kWhite : IColor(255, 195, 195, 195);
    const float x = mRECT.MW();
    g.DrawRoundRect(c, box(x, 28, 21, 30), 3.f, nullptr, 2.f);
    g.DrawLine(c, x - 9, 30, x + 9, 30, nullptr, 1.5f);
    for (float dx : {-5.f, 0.f, 5.f}) g.FillCircle(c, x + dx, 20, 1.6f);
    g.DrawCircle(c, x, 36, 2.3f, nullptr, 1.6f);
    if (IsActive()) g.FillCircle(kLamp[0], x, 36, 1.65f);
    if (open) g.FillCircle(kWhite, x, 51, 2.4f);
  }
};

class Tuner final : public IControl
{
public:
  Tuner(IActionFunction open) : IControl(box(760, 31, 74, 56), std::move(open)) {}
  void OnMouseDown(float, float, const IMouseMod&) override { SetDirty(true); }
  void Draw(IGraphics& g) override
  {
    const auto c = mMouseIsOver ? kWhite : IColor(255, 195, 195, 195);
    const float x = mRECT.MW();
    g.DrawArc(c, x, 39, 23, -45, 45, nullptr, 2.f);
    for (float a : {-45.f, -22.5f, 0.f, 22.5f, 45.f}) g.DrawRadialLine(c, x, 39, a, 17, 22, nullptr, 1.6f);
    g.DrawRadialLine(c, x, 39, 12.f, 0, 16, nullptr, 2.f);
    g.FillCircle(c, x, 39, 2.7f);
  }
};
} // namespace vanta_ui
