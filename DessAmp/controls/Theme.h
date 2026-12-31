#pragma once

#include <optional>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cmath> // std::round
#include <filesystem>
#include <functional>
#include <iomanip>
#include <sstream> // std::stringstream
#include <string>
#include <array>
#include <utility>
#include <vector>
#include "IControls.h"
#include "DessAmpResponsiveLayout.h"
#include "DessPresetFile.h"
#include "PlayerShellIdentity.h"

using namespace iplug;
using namespace igraphics;

namespace DessAmpUI
{
inline const IColor Window{255, 9, 11, 13};
inline const IColor Surface{255, 25, 28, 32};
inline const IColor SurfaceRaised{255, 31, 34, 38};
inline const IColor Hairline{255, 52, 56, 61};
inline const IColor Amber{255, 247, 185, 108};
inline const IColor Success{255, 110, 219, 167};
inline const IColor Accent{255, 232, 48, 54};
inline const IColor AccentHot{255, 255, 44, 50};
inline const IColor MorphBrit{255, 255, 166, 52};
inline const IColor TextPrimary{255, 242, 241, 236};
inline const IColor TextSecondary{255, 169, 173, 178};
inline const IColor Disabled{255, 100, 105, 112};
inline const IColor Metal{255, 198, 200, 199};
inline const IColor Destructive{255, 211, 74, 74};

inline IText Text(float size, const IColor& color = TextPrimary, EAlign align = EAlign::Center,
                  const char* font = nullptr)
{
  const bool operationalLabel = std::abs(size - 12.f) < 0.01f || std::abs(size - 18.f) < 0.01f;
  return IText(size, color, font == nullptr ? (operationalLabel ? "Roboto-Semibold" : "Roboto-Regular") : font, align,
               EVAlign::Middle);
}

// Measure in host points. Searching by byte count keeps long imported names
// inexpensive, and backing up to a UTF-8 boundary keeps every prefix valid.
inline void DrawFittedLabel(IGraphics& g, const IText& style, const std::string& label, const IRECT& bounds)
{
  if (bounds.W() <= 0.f || label.empty()) return;
  const auto fits = [&](const std::string& value) {
    IRECT measured;
    g.MeasureText(style, value.c_str(), measured);
    return measured.W() <= bounds.W();
  };
  if (fits(label))
  {
    g.DrawText(style, label.c_str(), bounds);
    return;
  }
  const auto prefix = [&](std::size_t n) {
    while (n && (static_cast<unsigned char>(label[n]) & 0xC0) == 0x80) --n;
    return label.substr(0, n) + "…";
  };
  std::size_t lo = 0, hi = label.size();
  while (lo + 1 < hi)
  {
    const auto mid = lo + (hi - lo) / 2;
    if (fits(prefix(mid))) lo = mid;
    else hi = mid;
  }
  if (lo || fits("…")) g.DrawText(style, prefix(lo).c_str(), bounds);
}

inline void DrawGlass(IGraphics& g, const IRECT& r, const float radius, const bool strong = false)
{
  g.FillRoundRect(COLOR_BLACK.WithOpacity(strong ? 0.38f : 0.25f), r.GetTranslated(0.f, 5.f), radius);
  g.PathRoundRect(r, radius);
  g.PathFill(IPattern::CreateLinearGradient(
    r, EDirection::Vertical,
    {{IColor(strong ? 226 : 198, 38, 42, 48), 0.f}, {IColor(strong ? 214 : 180, 15, 18, 22), 1.f}}));
  g.DrawRoundRect(COLOR_WHITE.WithOpacity(0.20f), r, radius, nullptr, 1.f);
  g.DrawLine(COLOR_WHITE.WithOpacity(0.17f), r.L + radius, r.T + 1.f, r.R - radius, r.T + 1.f, nullptr, 1.f);
}
} // namespace DessAmpUI

// The complete product frame is vector-rendered. Generated imagery is limited
// to the physical amp shell and knob face so layout, state and accessibility
// never depend on baked text.
class DessAmpBackdropControl : public IControl
{
public:
  explicit DessAmpBackdropControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    g.FillRect(Window, mRECT);
    g.PathRect(mRECT);
    g.PathFill(IPattern::CreateLinearGradient(
      mRECT, EDirection::Vertical, {{IColor(255, 29, 32, 37), 0.f}, {IColor(255, 7, 9, 12), 1.f}}));
  }
};

class DessAmpGlassChromeControl : public IControl
{
public:
  explicit DessAmpGlassChromeControl(const IRECT& bounds)
  : IControl(bounds)
  {
    mIgnoreMouse = true;
  }

  void SetPage(DessAmpPage page) { mPage = page; SetDirty(false); }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const ResponsiveLayout layout(mRECT);
    if (!layout.phone)
    {
      DrawGlass(g, layout.header, 24.f, true);
      DrawGlass(g, layout.utility, 24.f, true);
      return;
    }
    g.DrawLine(Hairline, layout.header.L, layout.header.B, layout.header.R, layout.header.B);
    if (mPage == kRigPage)
    {
      g.FillRoundRect(Surface, layout.utility, 9.f);
      g.DrawText(Text(12.f, TextSecondary, EAlign::Near), "RIG LEVELS  /  SHARED BY ALL AMPS", layout.levels.GetFromTop(18.f));
      g.DrawLine(Hairline, layout.levels.L, layout.levels.B, layout.levels.R, layout.levels.B);
    }
    if (layout.portraitPhone && mPage == kAmpPage)
    {
      g.FillRoundRect(Surface, layout.controls, 9.f);
      const auto* side = g.GetControlWithTag(kCtrlTagAmpSideSwitch);
      if (!side || side->IsHidden())
        g.DrawText(Text(12.f, TextSecondary, EAlign::Near), "AMP CONTROLS",
                   layout.controls.GetHPadded(-14.f).GetFromTop(27.f));
    }
  }
private:
  DessAmpPage mPage = kAmpPage;
};

// Header treatment shared by standalone and plug-in editors. The grille keeps
// its own smaller DESS badge. This mark is decorative and never captures input.
class DessAmpWordmark : public IControl, public IBitmapBase
{
public:
  DessAmpWordmark(const IRECT& bounds, const IBitmap& mark) : IControl(bounds), IBitmapBase(mark)
  { mIgnoreMouse = true; }
  void OnRescale() override { mBitmap = GetUI()->GetScaledBitmap(mBitmap); }
  void Draw(IGraphics& g) override
  {
    if (!mBitmap.IsValid()) return;
    const float width = std::min({mRECT.W(), mRECT.H() * 0.60f * 480.f / 62.f, 208.f});
    const float height = width * 62.f / 480.f;
    g.DrawFittedBitmap(mBitmap, mRECT.GetFromLeft(width).GetCentredInside(width, height));
  }
};

