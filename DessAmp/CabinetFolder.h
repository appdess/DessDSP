#pragma once

#include <algorithm>
#include <filesystem>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dessamp::cabinet
{
// A viewport can move independently of the IR in the audio path. Fractional
// wheel deltas are common on Mac trackpads. Keep them between callbacks.
class FolderView
{
public:
  static constexpr int rows = 5;
  int First(int count) const { return std::clamp(mFirst, 0, Limit(count)); }
  int Last(int count) const { return std::min(count, First(count) + rows); }
  int Limit(int count) const { return std::max(0, count - rows); }
  void Reveal(int count, int position, bool center = false)
  {
    const auto index = std::clamp(position - 1, 0, std::max(0, count - 1));
    if (center) mFirst = index - rows / 2;
    else if (index < First(count)) mFirst = index;
    else if (index >= Last(count)) mFirst = index - rows + 1;
    mFirst = First(count);
    mRemainder = 0.f;
  }
  void Scroll(int count, float delta)
  {
    if (!std::isfinite(delta) || !delta || !Limit(count)) return;
    if (delta * mRemainder < 0.f) mRemainder = 0.f;
    mRemainder += std::clamp(delta, -12.f, 12.f);
    const int steps = int(mRemainder);
    mFirst = std::clamp(First(count) - steps, 0, Limit(count));
    mRemainder -= steps;
    if ((!mFirst && delta > 0) || (mFirst == Limit(count) && delta < 0)) mRemainder = 0.f;
  }
  void GoTo(int count, double fraction)
  {
    if (!std::isfinite(fraction)) return;
    mFirst = int(std::lround(Limit(count)*std::clamp(fraction, 0., 1.)));
    mRemainder = 0.f;
  }
private:
  int mFirst = 0;
  float mRemainder = 0.f;
};

// The editor owns the directory snapshot. Only the selected WAV goes to the player.
class Folder
{
  using Path = std::filesystem::path;

public:
  const Path& Directory() const { return mDirectory; }
  size_t Count() const { return mFiles.size(); }
  const Path& At(size_t i) const { return mFiles.at(i); }
  size_t Position() const { return mIndex < Count() ? mIndex + 1 : 0; }
  bool CanStep() const { return Count() > (Position() ? 1U : 0U); }

  // Keep the folder available when comparing a file with a factory cabinet.
  void Sync(const Path& file)
  {
    if (mIndex < Count() && mFiles[mIndex] == file) return;
    mIndex = std::find(mFiles.begin(), mFiles.end(), file) - mFiles.begin();
  }

  // A file picker may grant access only to the file, especially on sandboxed Macs.
  // In that case the user can explicitly grant folder access with FOLDER.
  void FollowFile(const Path& file)
  {
    if (file.parent_path() != mDirectory)
      Scan(file.parent_path());
    Sync(file);
  }

  template <class Load>
  bool Open(const Path& directory, const Path& current, Load load)
  {
    Folder next;
    next.Scan(directory);
    next.Sync(current);
    if (!next.Position() && !next.Step(1, load))
      return false;
    *this = std::move(next);
    return true;
  }

  // Validate lazily, so opening a large library never decodes every IR. Remove
  // missing or rejected files from this snapshot and never retry in a loop.
  template <class Load>
  bool Step(int direction, Load load)
  {
    while (CanStep())
    {
      const auto i = direction < 0 ? (mIndex ? mIndex - 1 : Count() - 1)
                                   : (mIndex + 1 < Count() ? mIndex + 1 : 0);
      std::error_code ec;
      if (std::filesystem::is_regular_file(std::filesystem::symlink_status(mFiles[i], ec)) && load(mFiles[i]))
      {
        mIndex = i;
        return true;
      }
      mFiles.erase(mFiles.begin() + i);
      if (i < mIndex) --mIndex;
    }
    return false;
  }

private:
  static char Lower(char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; }

  // Compare numbered takes (2 before 10) without converting unbounded runs to integers.
  static bool Before(std::string_view a, std::string_view b)
  {
    const auto originalA = a, originalB = b;
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    while (!a.empty() && !b.empty())
    {
      if (digit(a.front()) && digit(b.front()))
      {
        const auto number = [digit](std::string_view& s) {
          size_t n = 0;
          while (n < s.size() && digit(s[n])) ++n;
          auto value = s.substr(0, n);
          s.remove_prefix(n);
          while (value.size() > 1 && value.front() == '0') value.remove_prefix(1);
          return value;
        };
        const auto x = number(a), y = number(b);
        if (x.size() != y.size()) return x.size() < y.size();
        if (x != y) return x < y;
      }
      else
      {
        const auto x = Lower(a.front()), y = Lower(b.front());
        if (x != y) return static_cast<unsigned char>(x) < static_cast<unsigned char>(y);
        a.remove_prefix(1);
        b.remove_prefix(1);
      }
    }
    return a.size() == b.size() ? originalA < originalB : a.empty();
  }

  void Scan(const Path& directory)
  {
    namespace fs = std::filesystem;
    mFiles.clear();
    mDirectory = directory.lexically_normal();
    if (!mDirectory.has_filename()) mDirectory = mDirectory.parent_path();
    std::error_code ec;
    for (fs::directory_iterator it(mDirectory, ec), end; !ec && it != end; it.increment(ec))
    {
      const auto& file = it->path();
      auto ext = file.extension().u8string();
      std::transform(ext.begin(), ext.end(), ext.begin(), Lower);
      if (ext != ".wav" || file.filename().native().front() == '.') continue;
      std::error_code statusError;
      if (fs::is_regular_file(it->symlink_status(statusError))) mFiles.push_back(file);
    }
    if (ec) mFiles.clear();
    std::sort(mFiles.begin(), mFiles.end(), [](const Path& a, const Path& b) {
      return Before(a.filename().u8string(), b.filename().u8string());
    });
    mIndex = Count();
  }

  Path mDirectory;
  std::vector<Path> mFiles;
  size_t mIndex = 0;
};
} // namespace dessamp::cabinet
