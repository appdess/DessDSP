#pragma once

#include <cmath>
#include <cstdio>
#include "../NeuralAmpModelerCore/NAM/vanta/Fire.h"

namespace dessamp::fire_dial
{
// Use the full 0..10 face for each control. The clock-position captures
// are shown on a 7 o'clock to 5 o'clock scale. Keep host automation intact.
using Range = nam::vanta::FireRange;
constexpr int low(const Range& r) { return r.low - (r.clock ? 7 : 0); }
constexpr int high(const Range& r) { return r.high - (r.clock ? 7 : 0); }
inline double display(const Range& r, double normalized)
{
  return low(r) + std::clamp(normalized, 0., 1.) * (high(r) - low(r));
}
inline void format(const Range& range, double value, char* dest, size_t size)
{
  std::snprintf(dest, size, "%.2f", display(range, value * .1));
}

// Parse numbers in the units printed on the head. Reject malformed or
// out-of-range entries so an invalid string cannot unexpectedly drive the amp.
inline bool parse(const nam::vanta::FireRange& range, const char* text, double& value)
{
  if (!text) return false;
  auto digit = [](char c) { return c >= '0' && c <= '9'; };
  while (*text == ' ' || *text == '\t') ++text;
  if (!digit(*text)) return false;
  int whole = *text++ - '0';
  if (digit(*text)) whole = 10 * whole + *text++ - '0';
  double position = whole;
  if (*text == '.' || *text == ',')
  {
    ++text;
    if (!digit(*text)) return false;
    for (double unit = .1; digit(*text); unit *= .1)
      position += (*text++ - '0') * unit;
  }
  while (*text == ' ' || *text == '\t') ++text;
  if (*text) return false;
  if (position < low(range) || position > high(range)) return false;
  value = 10. * (position - low(range)) / (high(range) - low(range));
  return true;
}
} // namespace dessamp::fire_dial
