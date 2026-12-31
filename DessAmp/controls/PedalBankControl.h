#pragma once

#include "Theme.h"

class DessAmpPedalBank : public IControl
{
public:
  DessAmpPedalBank(const IRECT& bounds, std::array<IBitmap, 4> shells, bool available)
  : IControl(bounds, {kBoostModel, kBoostActive}), mShells(std::move(shells)), mAvailable(available)
  { SetTooltip(available ? "Select a drive. Click the active drive to bypass." : "Drive bank unavailable"); }

  IRECT LevelBounds(int index) const
  {
    const auto face = Face(index);
    if (index == kVerdantDriveIndex)
      return KnobRow(face).SubRectHorizontal(2, 0);
    const float halfWidth = std::min(44.f, face.W() * 0.35f);
    return IRECT(face.MW()-halfWidth, face.T+face.H()*0.08f, face.MW()+halfWidth, face.T+face.H()*0.42f);
  }
  IRECT ToneBounds() const { return KnobRow(Face(kVerdantDriveIndex)).SubRectHorizontal(2, 1); }

  void SetHasTone(bool hasTone)
  {
    mHasTone = hasTone;
    SetDirty(false);
  }

  void SetDirty(bool triggerAction = true, int valIdx = kNoValIdx) override
  {
    IControl::SetDirty(triggerAction, valIdx);
    if (!GetUI()) return;
    for (int i = 0; i < 4; ++i)
      if (auto* level = GetUI()->GetControlWithTag(kCtrlTagPlayerDriveKnob + i))
        level->SetDisabled(!mAvailable);
    if (auto* tone = GetUI()->GetControlWithTag(kCtrlTagVerdantTone))
      tone->SetDisabled(!mHasTone || !mAvailable);
  }
  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    if (!mAvailable) return;
    int index = 0;
    while (index < 4 && !Face(index).Contains(x, y)) ++index;
    if (index == 4) return;
    const bool wasOn = index == std::lround(3 * GetValue(0)) && GetValue(1) >= 0.5;
    SetValueFromUserInput(index / 3.0, 0);
    SetValueFromUserInput(wasOn ? 0.0 : 1.0, 1);
  }
  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const char* names[] = {"OXIDE 08", "AMBER 01", "VERDANT 09", "NOCTURNE"};
    for (int i = 0; i < 4; ++i)
    {
      const auto face = Face(i);
      g.DrawFittedBitmap(mShells[i], face);
      const bool on = mAvailable && i == std::lround(3 * GetValue(0)) && GetValue(1) >= 0.5;
      g.DrawText(Text(16.f, i == 1 || i == 2 ? Window : TextPrimary), names[i], face);
      const float cx = face.MW(), cy = face.T + face.H() * 0.74f;
      const float r = std::min(16.f, face.W() * 0.09f);
      g.FillCircle(on ? AccentHot : Disabled, cx, cy - 1.65f * r, r * 0.26f);
      g.FillCircle(Window, cx, cy, r + 2.f);
      g.FillCircle(Metal, cx, cy, r);
      g.DrawCircle(TextSecondary, cx, cy, r * 0.8f);
    }
    if (!mAvailable)
      g.DrawText(Text(14.f, TextSecondary), "Drive bank unavailable", mRECT.GetFromTop(26.f));
  }
  void OnRescale() override { for (auto& shell : mShells) shell = GetUI()->GetScaledBitmap(shell); }
private:
  static IRECT KnobRow(const IRECT& face)
  {
    const float halfWidth = face.W() * 0.36f;
    return IRECT(face.MW() - halfWidth, face.T + face.H() * 0.08f,
                 face.MW() + halfWidth, face.T + face.H() * 0.42f);
  }
  bool mHasTone = false;
  IRECT Face(int index) const
  {
    const auto cell = mRECT.W() < 600.f && mRECT.H() > mRECT.W()
                        ? mRECT.SubRectVertical(2, index / 2).SubRectHorizontal(2, index % 2)
                        : mRECT.SubRectHorizontal(4, index);
    const float height = std::min(cell.H() * 0.90f, cell.W() * 1.35f);
    const float width = height * 0.62f;
    return IRECT(cell.MW()-width/2, cell.MH()-height/2, cell.MW()+width/2, cell.MH()+height/2);
  }
  std::array<IBitmap, 4> mShells;
  bool mAvailable;
};

