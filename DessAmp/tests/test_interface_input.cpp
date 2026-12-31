#include "../InterfaceInput.h"
#include <cassert>
#include <initializer_list>
#include <iostream>
#include <limits>

int main()
{
  using Input = dessamp::InterfaceInput;
  static_assert(Input::ReferenceDBU == 16. && Input::FireDriveDB == 6.);
  double trim = 99.;
  for (int step = -200; step <= 200; ++step)
  {
    const double level = 16. + step / 10.;
    assert(Input::Trim(level, trim) && trim == step / 10.);
    assert(Input::Trim(level, trim) && trim == step / 10.);
  }
  for (double invalid : {-4.1, 36.1, std::numeric_limits<double>::quiet_NaN(),
                         std::numeric_limits<double>::infinity()})
    assert(!Input::Trim(invalid, trim) && trim == 20.);
  auto parse = [&](const char* text) {
    return Input::ParseDB(text, Input::MinimumDBU, Input::MaximumDBU, trim);
  };
  assert(parse(" +16.0 ") && trim == 16.);
  assert(parse("14,5") && trim == 14.5);
  assert(parse("-.5") && trim == -.5);
  assert(parse("-4") && trim == -4.);
  assert(parse("36") && trim == 36.);
  assert(!parse(nullptr));
  for (auto invalid : {"", " ", "+", ".", "++12", "-4.1", "36.01", "1.2.3",
                       "1 5", "16 dB", "inf", "nan", "1e2", "0.", "14,5.1"})
    assert(!parse(invalid) && trim == 36.);
  std::cout << "Instrument headroom, 401 steps, boundaries, repeat entry and decimal separators passed.\n";
}
