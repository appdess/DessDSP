#pragma once

#include "Theme.h"

namespace vanta_ui
{
namespace nameplate
{
// The same outlines as the silver plate study. Units are relative to the 50-unit cap height.
// Each counter needs an explicit winding for the Metal / NanoVG editor.
inline void word(IGraphics& g, bool fire, float y, const IPattern& material)
{
  constexpr float vantaWidth = 68 - 10 + 67 + 5 + 62 + 5 + 58 - 7 + 67;
  constexpr float fireWidth = 54 + 15 + 59 + 53 + 3 * 5;
  const float sy = fire ? .78f : .76f;
  const float sx = fire ? .85f : .82f;
  float pen = -.5f * (fire ? fireWidth : vantaWidth);
  auto x = [&](float u, float v) { return 640.f + sx * (pen + u) + (25.f - v) * sy * .1763f; };
  auto move = [&](float u, float v) { g.PathMoveTo(x(u, v), y + sy * v); };
  auto line = [&](float u, float v) { g.PathLineTo(x(u, v), y + sy * v); };
  auto curve = [&](float a, float b, float u, float v) {
    g.PathQuadraticBezierTo(x(a, b), y + sy * b, x(u, v), y + sy * v);
  };
  auto finish = [&](float width) {
    g.PathClose();
    g.PathSetWinding(false);
    pen += width + 5.f;
  };
  auto a = [&]() {
    move(0,50); line(24,0); line(43,0); line(67,50); line(50,50); line(46,41);
    line(21,41); line(17,50); g.PathClose();
    move(26,30); line(41,30); line(33.5f,13); g.PathClose(); g.PathSetWinding(true);
    pen += 72.f;
  };
  auto e = [&]() {
    move(0,0); line(53,0); line(46,12); line(14,12); line(14,19); line(46,19);
    line(40,30); line(14,30); line(14,38); line(53,38); line(46,50); line(0,50);
    finish(53);
  };
  auto r = [&]() {
    move(0,0); line(41,0); curve(57,0,57,16); curve(57,29,44,31); line(59,50);
    line(41,50); line(28,33); line(14,33); line(14,50); line(0,50);
    g.PathClose();
    move(14,12); line(14,22); line(36,22); curve(43,22,43,17); curve(43,12,36,12);
    g.PathClose();
    g.PathSetWinding(true);
    pen += 64.f;
  };
  g.PathClear();
  if (fire)
  {
    move(0,0); line(54,0); line(47,12); line(14,12); line(14,21); line(48,21);
    line(41,33); line(14,33); line(14,50); line(0,50); finish(54);
    move(0,0); line(15,0); line(15,50); line(0,50); finish(15);
    r();
    e();
  }
  else
  {
    move(0,0); line(17,0); line(34,36); line(51,0); line(68,0); line(44,50);
    line(24,50); finish(58);
    a();
    move(0,50); line(0,0); line(19,0); line(48,33); line(48,0); line(62,0);
    line(62,50); line(43,50); line(14,17); line(14,50); finish(62);
    move(0,0); line(58,0); line(51,13); line(35,13); line(35,50); line(20,50);
    line(20,13); line(0,13); finish(51);
    a();
  }
  g.PathFill(material, IFillOptions(false, EFillRule::Preserve));
}

inline void draw(IGraphics& g, bool fire, IColor accent)
{
  const float half = fire ? 144.f : 164.f;
  const IRECT face(640.f - half, 317.f, 640.f + half, 423.f);
  const float top = fire ? 334.f : 335.f;
  const float mid = fire ? 354.f : 355.f;
  const float bottom = 373.f;
  for (int i = 5; i > 0; --i)
    g.FillRoundRect(IColor(55, 0, 0, 0), face.GetPadded(float(i)).GetTranslated(0, 4.f), 6.f + i);
  g.PathRoundRect(face, 5.f);
  g.PathFill(IPattern::CreateLinearGradient(face.L, face.T, face.L + 17, face.B,
    {{IColor(255, 33, 33, 34), 0.f}, {IColor(255, 9, 9, 10), 1.f}}));
  g.DrawRoundRect(IColor(255, 88, 88, 89), face, 5.f, nullptr, 1.25f);
  g.DrawRoundRect(IColor(255, 10, 10, 10), face.GetPadded(-2.f), 3.f, nullptr, 2.f);
  // Distinct reflection planes keep the bevel crisp on backends with two gradient stops.
  word(g, fire, top + 5.f, COLOR_BLACK);
  word(g, fire, top + 3.f, IColor(255, 52, 52, 54));
  word(g, fire, top + 1.5f, IColor(255, 99, 99, 97));
  word(g, fire, top - .8f, COLOR_WHITE);
  word(g, fire, top, IPattern::CreateLinearGradient(640, mid, 641, bottom,
    {{IColor(255, 127, 128, 132), 0.f}, {IColor(255, 247, 246, 239), 1.f}}));
  g.PathClipRegion(IRECT(face.L, face.T, face.R, mid));
  word(g, fire, top, IPattern::CreateLinearGradient(640, top, 641, mid,
    {{IColor(255, 254, 254, 254), 0.f}, {IColor(255, 185, 188, 191), 1.f}}));
  g.PathClipRegion();
  g.DrawText(DessAmpUI::Text(13.f, IColor(255, 209, 209, 209), EAlign::Center, "Michroma-Regular"),
             "D E S S A M P", IRECT(565, 391, 715, 411));
  for (float x : {542.f, 738.f}) g.FillRect(accent, IRECT(x - 25.f, 400.f, x + 25.f, 402.f));
}
} // namespace nameplate
} // namespace vanta_ui
