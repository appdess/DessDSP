#pragma once

#include <algorithm>
#include <cmath>

namespace dessamp {
struct InterfaceInput
{
  // One shared Input position. An interface with a lower full-scale level
  // records the same guitar louder, so reduce the trim by the difference.
  static constexpr double ReferenceDBU = 16.;
  // The chosen Fire voicing is independent of the interface reference.
  static constexpr double FireDriveDB = 6.;
  static constexpr double MinimumDBU = ReferenceDBU - 20.;
  static constexpr double MaximumDBU = ReferenceDBU + 20.;
  static bool Trim(double headroomDBU, double& trimDB) noexcept
  {
    if (!std::isfinite(headroomDBU) || headroomDBU < MinimumDBU || headroomDBU > MaximumDBU)
      return false;
    trimDB = std::round((headroomDBU - ReferenceDBU) * 10.) / 10.;
    return true;
  }

  static bool ParseDB(const char* text, double minimum, double maximum, double& value)
  {
    if (!text) return false;
    auto digit = [](char c) { return c >= '0' && c <= '9'; };
    while (*text == ' ' || *text == '\t') ++text;
    const bool negative = *text == '-';
    if (negative || *text == '+') ++text;
    double number = 0.;
    const bool whole = digit(*text);
    while (digit(*text))
    {
      number = 10. * number + (*text++ - '0');
      if (number > std::max(std::abs(minimum), std::abs(maximum))) return false;
    }
    if (*text == '.' || *text == ',')
    {
      if (!digit(*++text)) return false;
      for (double unit = .1; digit(*text); unit *= .1) number += (*text++ - '0') * unit;
    }
    else if (!whole) return false;
    while (*text == ' ' || *text == '\t') ++text;
    if (*text) return false;
    if (negative) number = -number;
    if (number < minimum || number > maximum) return false;
    value = std::round(number * 10.) / 10.;
    return true;
  }
};
} // namespace dessamp
