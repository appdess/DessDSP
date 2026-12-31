#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

namespace dessamp::live
{
inline constexpr int BankCount = 32;
inline constexpr int Previous = 128, Next = 129, Tuner = 130, Return = 131, Store = 132;
inline constexpr const char* names[] = {"Clean","Rhythm","Chorus","Solo"};

// Program Change has no release bit. C+D and A+B on a Chocolate Plus
// change its hardware group, so the next absolute program is authoritative.
// Custom CC switches can supply a real down/up pair for a hold gesture.
struct FootInput
{
  std::atomic<int> program{-1}, direction{0};
  std::atomic<bool> toggle{false};
  std::atomic<double> pressed{-1};
  std::atomic<unsigned> down{0};
  static double Now()
  {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
  }
  bool Control(int cc, int value, double now)
  {
    if (cc < 85 || cc > 91) return false;
    const unsigned bit = 1U << (cc-85);
    if (value >= 64)
    {
      if (down.fetch_or(bit) & bit) return true;
      if (cc < 88) program.store(128 + cc-85);
      if (cc == 88) pressed.store(now);
      if (cc == 89 || cc == 90) direction.fetch_add(cc == 89 ? -1 : 1);
      if (cc == 91) toggle.store(true);
    }
    else if ((down.fetch_and(~bit) & bit) && cc==88)
    {
      const auto start = pressed.exchange(-1);
      if (start >= 0)
      {
        if (now-start >= .65) toggle.store(true);
        else program.store(131);
      }
    }
    return true;
  }
  bool TakeTuner(double now)
  {
    double start = pressed.load();
    if (start >= 0 && now-start >= .65 && pressed.compare_exchange_strong(start,-1)) return true;
    return toggle.exchange(false);
  }
  int TakeProgram(int bank)
  {
    const int code = program.exchange(-1);
    return code >= 128 ? bank*4 + code-128 : code;
  }
};

struct Display
{
  int bank = 0, selected = -1, stored = 0, last = -1;
  bool canReturn = false, writeError = false;
  bool operator==(const Display& b) const
  {
    return bank==b.bank && selected==b.selected && stored==b.stored && last==b.last &&
           canReturn==b.canReturn && writeError==b.writeError;
  }
};
}
