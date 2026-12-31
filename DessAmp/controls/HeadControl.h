#pragma once

#include "Theme.h"

class DessAmpHeadControl : public IControl, public IBitmapBase
{
public:
  using ShellStyle = dessamp::player::HeadShellIdentity;
  using ShellBank = std::array<IBitmap, static_cast<size_t>(ShellStyle::Count)>;

  DessAmpHeadControl(const IRECT& bounds, ShellBank shells, const IBitmap& badge)
  : IControl(bounds), IBitmapBase(shells.front()), mShells(std::move(shells)), mBadge(badge)
  {
    mIgnoreMouse = true;
  }

  void SetShellStyle(const char* style)
  {
    const auto nextStyle = dessamp::player::ResolveHeadShellIdentity(style ? style : "", false, {});
    if (mShellStyle == nextStyle) return;
    mShellStyle = nextStyle;
    ApplyShell();
    SetDirty(false);
  }

  void SetMorphPresentation(
    const bool enabled, const double value, const char* fromLabel = "GER", const char* toLabel = "BRIT",
    const IColor leftColor = DessAmpUI::AccentHot, const IColor rightColor = DessAmpUI::MorphBrit)
  {
    const double nextValue = std::clamp(value, 0.0, 1.0);
    const std::string nextFrom = fromLabel == nullptr ? "GER" : fromLabel;
    const std::string nextTo = toLabel == nullptr ? "BRIT" : toLabel;
    if (mMorphEnabled == enabled && std::abs(mMorphValue - nextValue) < 1.0e-9 && mMorphFrom == nextFrom
        && mMorphTo == nextTo && mMorphLeftColor == leftColor && mMorphRightColor == rightColor)
      return;
    mMorphEnabled = enabled;
    mMorphValue = nextValue;
    mMorphFrom = nextFrom;
    mMorphTo = nextTo;
    mMorphLeftColor = leftColor;
    mMorphRightColor = rightColor;
    SetDirty(false);
  }

  void SetMorphValue(const double value)
  {
    const double nextValue = std::clamp(value, 0.0, 1.0);
    if (!mMorphEnabled || std::abs(mMorphValue - nextValue) < 1.0e-9)
      return;
    mMorphValue = nextValue;
    SetDirty(false);
  }

  void SetSubtitle(const char* subtitle)
  {
    const std::string next = subtitle == nullptr ? "" : subtitle;
    if (mSubtitle == next)
      return;
    mSubtitle = next;
    SetDirty(false);
  }

  std::function<void()> mOpenTones;

  void SetCapture(const std::string& title, const std::string& name, const std::string& creator)
  {
    if (mCaptureTitle == title && mCaptureName == name && mCreator == creator) return;
    mCaptureTitle = title; mCaptureName = name; mCreator = creator;
    mIgnoreMouse = title.empty();
    SetTooltip(title.empty() ? "" : "Change the capture or browse TONE3000");
    SetDirty(false);
  }

  IRECT CapturePlate() const
  {
    const auto& r = mRECT;
    const bool compact = r.W() < 580.f;
    const float width = r.W() * (compact ? 0.79f : 0.60f);
    const float h = std::min(r.H()*0.76f, std::max(compact ? 76.f : 90.f, r.H()*0.28f));
    return IRECT(r.MW()-width/2, r.T+r.H()*0.40f-h/2, r.MW()+width/2, r.T+r.H()*0.40f+h/2);
  }

  bool IsHit(float x, float y) const override { return !mCaptureTitle.empty() && CapturePlate().Contains(x,y); }
  void OnMouseDown(float, float, const IMouseMod&) override { if (mOpenTones) mOpenTones(); }

  void ShowCaptureMenu(const std::vector<std::string>& labels, int checked, const IRECT& anchor,
                       bool sideB, std::function<void(int)> selection)
  {
    mCaptureMenu.Clear();
    mCaptureMenu.SetRootTitle(sideB ? "Amp B captures" : "Amp A captures");
    for (size_t i = 0; i < labels.size(); ++i)
      mCaptureMenu.AddItem(labels[i].c_str(), -1, static_cast<int>(i) == checked ? IPopupMenu::Item::kChecked : 0);
    mChooseCapture = std::move(selection);
    GetUI()->CreatePopupMenu(*this, mCaptureMenu, anchor, kNoValIdx);
  }

  void OnPopupMenuSelection(IPopupMenu* menu, int) override
  {
    auto action = std::move(mChooseCapture);
    if (action && menu && menu->GetChosenItemIdx() >= 0) action(menu->GetChosenItemIdx());
  }

  void OnRescale() override
  {
    for (auto& shell : mShells) shell = GetUI()->GetScaledBitmap(shell);
    mBadge = GetUI()->GetScaledBitmap(mBadge);
    ApplyShell();
  }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const IRECT& art = mRECT;
    g.FillRoundRect(COLOR_BLACK.WithOpacity(0.48f), art.GetTranslated(0.f, 6.f), 18.f);
    g.DrawFittedBitmap(mBitmap, art);
    const float morph = static_cast<float>(std::clamp(mMorphValue, 0.0, 1.0));

    if (mMorphEnabled)
    {
      // The shell bitmap already contains a finished grille. Paint the light
      // spill, then lay the same shell back over it so the metal, valve edges,
      // and shadows remain in the foreground. This reads as illumination from
      // behind the grille instead of a coloured film over the amplifier.
      // Use the normalized knob position directly. The equal linear slopes
      // make every drag increment visibly change both banks instead of
      // lingering near an endpoint and then appearing to switch at once.
      // A low idle floor keeps the opposite bank physically present.
      const float germanStrength = 0.12f + 0.88f * (1.f - morph);
      const float britishStrength = 0.12f + 0.88f * morph;
      const float glowY = art.T + art.H() * 0.405f;
      const float bankRadius = art.H() * 0.145f;
      const auto drawTubeBank = [&g, glowY, bankRadius](const float centerX, const IColor& color,
                                                        const float strength) {
        // A soft bank spill plus two tighter vertical sources follows the two
        // photographed glass valves on each side of the Forge shell.
        g.PathEllipse(centerX, glowY, bankRadius * 1.10f, bankRadius * 0.72f);
        g.PathFill(IPattern::CreateRadialGradient(
          centerX, glowY, bankRadius,
          {{color.WithOpacity(strength * 0.50f), 0.f}, {color.WithOpacity(strength * 0.22f), 0.48f},
           {COLOR_TRANSPARENT, 1.f}}));
        for (const float offset : {-0.75f, 0.75f})
        {
          const float tubeX = centerX + offset * bankRadius;
          g.PathEllipse(tubeX, glowY, bankRadius * 0.30f, bankRadius * 0.58f);
          g.PathFill(IPattern::CreateRadialGradient(
            tubeX, glowY, bankRadius * 0.42f,
            {{COLOR_WHITE.WithOpacity(strength * 0.18f), 0.f}, {color.WithOpacity(strength * 0.96f), 0.32f},
             {color.WithOpacity(strength * 0.30f), 0.66f}, {COLOR_TRANSPARENT, 1.f}}));
        }
      };
      drawTubeBank(art.L + art.W() * 0.255f, mMorphLeftColor, germanStrength);
      drawTubeBank(art.L + art.W() * 0.745f, mMorphRightColor, britishStrength);

      // Re-establish the photographed grille as the front plane. Keeping a
      // little of the light layer visible gives the black apertures depth
      // without tinting the leather, badge, or control panel.
      const IBlend foregroundBlend(EBlend::Default, 0.54f);
      g.DrawFittedBitmap(mBitmap, art, &foregroundBlend);
    }

    if (!mCaptureTitle.empty())
    {
      const auto plate = CapturePlate();
      g.FillRoundRect(SurfaceRaised, plate, 7.f);
      g.DrawRoundRect(mMouseIsOver ? AccentHot : Metal, plate, 7.f);
      const auto inner = plate.GetHPadded(-12.f).GetReducedFromRight(18.f);
      const float size = std::clamp(plate.H()*0.21f, 13.f, 23.f);
      const auto byline = mCreator.empty() ? std::string("TONE3000") : "TONE3000  /  " + mCreator;
      DrawCaptureLine(g, byline, inner.GetFromTop(plate.H()*0.29f), size*0.76f, TextSecondary);
      DrawCaptureLine(g, mCaptureTitle, inner.GetFromTop(plate.H()*0.68f).GetFromBottom(plate.H()*0.39f), size, TextPrimary);
      DrawCaptureLine(g, mCaptureName, inner.GetFromBottom(plate.H()*0.32f), size*0.82f, TextSecondary);
      const float x = plate.R-15.f, y = plate.MH();
      g.DrawLine(AccentHot,x-4.f,y-2.f,x,y+2.f,nullptr,1.8f);
      g.DrawLine(AccentHot,x,y+2.f,x+4.f,y-2.f,nullptr,1.8f);
      return;
    }

    if (mShellStyle != ShellStyle::Generic)
    {
      // Dedicated product shells place their identity on the authored centre
      // metalwork, without adding a second bolted overlay.  REDLINE keeps its
      // subtitle on the solid dark centre while the side grille and valve
      // banks remain visible.
      const float badgeWidth = art.W() * 0.225f;
      const float badgeHeight = badgeWidth / 3.48f;
      const float badgeLeft = art.MW() - badgeWidth * 0.5f;
      const bool phoneSurface = art.H() < 600.f && art.W() / std::max(1.f, art.H()) > 1.75f;
      // Keep the badge and subtitle inside the grille on shallow heads.
      const float badgeTopFraction = phoneSurface ? 0.41f : 0.315f;
      const float badgeLift = phoneSurface ? std::min(badgeHeight, art.H() * 0.075f) : badgeHeight;
      const float badgeTop = art.T + art.H() * badgeTopFraction - badgeLift;
      const auto badgeBounds = IRECT(
        badgeLeft, badgeTop, badgeLeft + badgeWidth, badgeTop + badgeHeight);
      const IBlend badgeBlend(EBlend::Default, 0.94f);
      g.DrawFittedBitmap(mBadge, badgeBounds, &badgeBlend);

      if (!mSubtitle.empty())
      {
        const IColor titleAccent =
          mShellStyle == ShellStyle::Forge && mMorphEnabled
            ? IColor::LinearInterpolateBetween(mMorphLeftColor, mMorphRightColor, morph)
            : AccentHot;
        const auto nameBounds = IRECT(
          art.L + art.W() * 0.365f, badgeBounds.B + art.H() * 0.004f,
          art.R - art.W() * 0.365f, badgeBounds.B + art.H() * 0.078f);
        if (mShellStyle == ShellStyle::Fifty && mSubtitle == "FIFTY")
        {
          DrawFiftyBadge(g, nameBounds, art.W());
        }
        else if (dessamp::player::HasGainFaceplate(mShellStyle))
        {
          const bool brushed = mShellStyle == ShellStyle::Revolt;
          const auto plate = nameBounds.GetCentredInside(art.W() * 0.15f, nameBounds.H());
          g.FillRoundRect(brushed ? IColor(255, 198, 181, 154) : IColor(252, 21, 31, 38), plate, 3.f);
          g.DrawRoundRect(brushed ? IColor(255, 67, 59, 49) : IColor(255, 98, 138, 157), plate, 3.f);
          g.DrawText(Text(std::max(17.f, art.H() * 0.050f),
                          brushed ? IColor(255, 26, 24, 22) : IColor(255, 213, 232, 239),
                          EAlign::Center, brushed ? "Roboto-Semibold" : "Michroma-Regular"), mSubtitle.c_str(), plate);
        }
        else
        {
          g.DrawText(Text(std::max(16.f, art.H() * 0.041f), titleAccent.WithOpacity(0.86f),
                          EAlign::Center, "Michroma-Regular"), mSubtitle.c_str(), nameBounds);
        }
      }
      return;
    }

    // Generic user-loaded heads retain the recessed neutral faceplate. The
    // dedicated DESS product shells use the direct-on-shell branch above.
    const float plateWidth = art.W() * 0.37f;
    const float plateHeight = art.H() * 0.28f;
    const auto plateBounds = IRECT(
      art.MW() - plateWidth * 0.5f, art.T + art.H() * 0.275f,
      art.MW() + plateWidth * 0.5f, art.T + art.H() * 0.275f + plateHeight);
    g.FillRoundRect(COLOR_BLACK.WithOpacity(0.72f), plateBounds.GetTranslated(0.f, 5.f), 8.f);
    g.PathRoundRect(plateBounds, 8.f);
    g.PathFill(IPattern::CreateLinearGradient(
      plateBounds, EDirection::Vertical,
      {{IColor(248, 45, 47, 49), 0.f}, {IColor(252, 13, 15, 17), 0.48f}, {IColor(255, 4, 5, 6), 1.f}}));
    g.DrawRoundRect(Metal.WithOpacity(0.58f), plateBounds, 8.f, nullptr, 1.4f);
    g.DrawRoundRect(COLOR_BLACK.WithOpacity(0.88f), plateBounds.GetPadded(-4.f), 6.f, nullptr, 1.f);
    g.DrawLine(COLOR_WHITE.WithOpacity(0.13f), plateBounds.L + 12.f, plateBounds.T + 2.f,
               plateBounds.R - 12.f, plateBounds.T + 2.f, nullptr, 1.f);
    for (int line = 0; line < 5; ++line)
    {
      const float y = plateBounds.T + 12.f + static_cast<float>(line) * (plateBounds.H() - 24.f) / 4.f;
      g.DrawLine(COLOR_WHITE.WithOpacity(line % 2 == 0 ? 0.025f : 0.014f), plateBounds.L + 10.f, y,
                 plateBounds.R - 10.f, y, nullptr, 1.f);
    }
    for (const auto& screw : {std::pair<float, float>{plateBounds.L + 11.f, plateBounds.T + 11.f},
                              std::pair<float, float>{plateBounds.R - 11.f, plateBounds.T + 11.f},
                              std::pair<float, float>{plateBounds.L + 11.f, plateBounds.B - 11.f},
                              std::pair<float, float>{plateBounds.R - 11.f, plateBounds.B - 11.f}})
    {
      g.FillCircle(IColor(255, 36, 38, 40), screw.first, screw.second, 3.6f);
      g.DrawCircle(Metal.WithOpacity(0.58f), screw.first, screw.second, 3.6f, nullptr, 1.f);
      g.FillCircle(COLOR_WHITE.WithOpacity(0.22f), screw.first - 0.8f, screw.second - 0.8f, 0.9f);
    }

    const float badgeWidth = plateBounds.W() * 0.72f;
    const float badgeHeight = badgeWidth / 3.48f;
    const float badgeLeft = plateBounds.MW() - (badgeWidth * 0.5f);
    const auto badgeBounds = IRECT(
      badgeLeft, plateBounds.T + plateBounds.H() * 0.075f, badgeLeft + badgeWidth,
      plateBounds.T + plateBounds.H() * 0.075f + badgeHeight);
    const IBlend badgeBlend(EBlend::Default, 0.96f);
    g.DrawFittedBitmap(mBadge, badgeBounds, &badgeBlend);
    if (!mSubtitle.empty())
    {
      const auto forgeBounds = IRECT(plateBounds.L + plateBounds.W() * 0.12f,
                                     plateBounds.T + plateBounds.H() * 0.64f,
                                     plateBounds.R - plateBounds.W() * 0.12f,
                                     plateBounds.B - plateBounds.H() * 0.055f);
      const float lineY = forgeBounds.MH();
      const IColor titleAccent =
        mMorphEnabled ? IColor::LinearInterpolateBetween(mMorphLeftColor, mMorphRightColor, morph) : AccentHot;
      g.DrawLine(Metal.WithOpacity(0.72f), forgeBounds.L, lineY, forgeBounds.L + forgeBounds.W() * 0.12f, lineY,
                 nullptr, 1.4f);
      g.DrawLine(Metal.WithOpacity(0.72f), forgeBounds.R - forgeBounds.W() * 0.12f, lineY, forgeBounds.R, lineY,
                 nullptr, 1.4f);
      g.DrawText(Text(std::max(28.f, art.H() * 0.07f), titleAccent, EAlign::Center, "Michroma-Regular"),
                 mSubtitle.c_str(), forgeBounds);
      g.DrawLine(titleAccent.WithOpacity(0.52f), plateBounds.L + plateBounds.W() * 0.22f, plateBounds.B - 2.f,
                 plateBounds.R - plateBounds.W() * 0.22f, plateBounds.B - 2.f, nullptr, 1.2f);
    }
  }

private:
  static void DrawCaptureLine(IGraphics& g, const std::string& label, const IRECT& bounds, float size, IColor color)
  {
    DessAmpUI::DrawFittedLabel(g, DessAmpUI::Text(size, color, EAlign::Near, "Roboto-Semibold"), label, bounds);
  }
  std::string mCaptureTitle, mCaptureName, mCreator;
  IPopupMenu mCaptureMenu;
  std::function<void(int)> mChooseCapture;
  // Original block lettering on an enamel badge. The five glyphs share a
  // baseline and an optical centre with the DESS mark on the grille above.
  static void DrawFiftyBadge(IGraphics& g, const IRECT& bounds, float headWidth)
  {
    const auto plate = bounds.GetCentredInside(headWidth * 0.174f, bounds.H());
    g.FillRoundRect(IColor(255, 31, 27, 25), plate, 2.f);
    g.DrawRoundRect(IColor(255, 170, 150, 120), plate, 2.f, nullptr, 1.3f);
    const float u = std::min(plate.W() / 35.f, plate.H() / 9.f);
    const float x = plate.MW() - 15.25f * u;
    const float y = plate.MH() - 3.5f * u;
    const IColor ivory(255, 242, 226, 194);
    auto bar = [&](float left, float top, float right, float bottom) {
      g.FillRect(ivory, IRECT(x + left*u, y + top*u, x + right*u, y + bottom*u));
    };
    for (float left : {0.f, 12.f})
    {
      bar(left, 0, left + 2, 7);
      bar(left, 0, left + 5.6f, 1.6f);
      bar(left, 2.9f, left + 4.6f, 4.4f);
    }
    bar(6.5f, 0, 11, 1.5f);
    bar(7.8f, 0, 9.7f, 7);
    bar(6.5f, 5.5f, 11, 7);
    bar(18.4f, 0, 24, 1.6f);
    bar(20.2f, 0, 22.2f, 7);
    g.PathMoveTo(x+24.8f*u, y);
    for (const auto& point : std::array<std::pair<float,float>,8>{{
           {26.8f,0}, {27.6f,2.4f}, {28.5f,0}, {30.5f,0},
           {28.6f,4.3f}, {28.6f,7}, {26.6f,7}, {26.6f,4.3f}}})
      g.PathLineTo(x + point.first*u, y + point.second*u);
    g.PathClose();
    g.PathFill(ivory);
  }

  void ApplyShell()
  {
    mBitmap = mShells[static_cast<size_t>(mShellStyle)];
  }

  ShellBank mShells;
  IBitmap mBadge;
  ShellStyle mShellStyle = ShellStyle::Generic;
  bool mMorphEnabled = false;
  double mMorphValue = 0.5;
  std::string mMorphFrom{"GER"};
  std::string mMorphTo{"BRIT"};
  IColor mMorphLeftColor = DessAmpUI::AccentHot;
  IColor mMorphRightColor = DessAmpUI::MorphBrit;
  std::string mSubtitle;
};

