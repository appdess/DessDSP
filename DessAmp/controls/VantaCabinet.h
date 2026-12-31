#pragma once

#include <Accelerate/Accelerate.h>
#include "VantaControls.h"
#include "../CabinetFolder.h"

namespace vanta_ui
{
inline constexpr int kMotion = 1240;
inline const IColor kGold = DessAmpUI::Amber;
inline const IColor kLine{255, 62, 62, 65};

// An editor-owned response preview. Never touches the player's convolution,
// microphone memory or buffers. The graph is relative to the stock IR peak.
class Response final
{
  static constexpr int bits = 13, bins = 1 << (bits - 1), points = 281;
  using Trace = std::array<float, points>;
  FFTSetup mPlan = vDSP_create_fftsetup(bits, kFFTRadix2);
  std::array<float, bins> mReal{}, mImag{};
  std::vector<float> mSamples;
  std::string mPath;
  dc::Microphone mPreview;
  dc::Values mPose = dc::home;
  Trace mHome{}, mCurrent{};
  float mReference = 0.f;

  double mFileRate = 48000.;
  bool mStock = false;
  static float position(float hz) { return std::log(hz / 20.f) / std::log(1000.f); }
  void trace(Trace& output, const dc::Values& pose)
  {
    mPreview.prepare(48000., mStock ? dc::profileForFile(mPath) : 0);
    mPreview.aim(pose);
    for (size_t i = 0; i < 2 * bins; ++i)
    {
      const auto x = i < mSamples.size() ? mSamples[i] : 0.f;
      mPreview.advance();
      (i % 2 ? mImag : mReal)[i / 2] = mStock ? mPreview.tick(0, x) : x;
    }
    DSPSplitComplex z{mReal.data(), mImag.data()};
    vDSP_fft_zrip(mPlan, &z, 1, bits, FFT_FORWARD);
    mImag[0] = 0.f; // Packed Nyquist value is not the imaginary component at DC.
    for (int i = 0; i < points; ++i)
    {
      const float hz = 20.f * std::pow(1000.f, float(i) / float(points - 1));
      const float bin = std::min(float(bins-2),hz * (2 * bins / float(mFileRate)));
      const int k = int(bin);
      const float a = std::hypot(mReal[k], mImag[k]);
      const float b = std::hypot(mReal[k+1], mImag[k+1]);
      output[i] = 20.f * std::log10(std::max(.000001f, .5f * (a + (b - a) * (bin - k))));
    }
  }

public:
  Response() = default;
  Response(const Response&) = delete;
  Response& operator=(const Response&) = delete;
  ~Response() { if (mPlan) vDSP_destroy_fftsetup(mPlan); }
  void draw(IGraphics& g, const std::string& path, const dc::Values& pose, bool stock,
            const dessamp::cabinet::Cuts::Settings& cuts, double rate)
  {
    if (path != mPath || stock != mStock)
    {
      mPath = path;
      mStock = stock;
      mSamples.clear();
      mHome.fill(0);
      mReference = 0;
      if (path.empty() || !mPlan || dsp::wav::LoadWithMaxDataBytes(path.c_str(), mSamples, mFileRate, 2097152)
            != dsp::wav::LoadReturnCode::SUCCESS || mFileRate < 8000. || (stock && mFileRate != 48000.))
        mSamples.clear();
      if (!mSamples.empty())
      {
        trace(mHome, dc::home);
        mReference = *std::max_element(mHome.begin(), mHome.end());
      }
      mCurrent = mHome;
      mPose = dc::home;
    }
    if (pose != mPose)
    {
      mPose = pose;
      if (!stock || pose == dc::home || mSamples.empty()) mCurrent = mHome;
      else trace(mCurrent, pose);
    }
    Trace filtered = mCurrent;
    if (cuts.low || cuts.high)
      for (int i = 0; i < points; ++i)
      {
        const double hz = 20. * std::pow(1000., double(i) / (points-1));
        filtered[i] += float(dessamp::cabinet::Cuts::responseDB(rate, hz, cuts));
      }
    const IRECT plot(983, 313, 1229, 449);
    auto px = [&](float f) { return plot.L + position(f) * plot.W(); };
    auto py = [&](float db) { return plot.T + std::clamp((8.f - db) / 56.f, 0.f, 1.f) * plot.H(); };
    g.DrawText(label(14, kWhite), mSamples.empty() ? "FILTER RESPONSE" : "CAB RESPONSE", box(1094, 271, 275, 23));
    for (const int db : {0, -20, -40})
    {
      char tick[8]; std::snprintf(tick, sizeof(tick), "%d", db);
      g.DrawLine(kLine, plot.L, py(db), plot.R, py(db));
      g.DrawText(Text(12, kMuted, EAlign::Far), tick, box(plot.L - 26, py(db), 32, 18));
    }
    const char* names[] = {"50", "100", "500", "1k", "5k", "10k"};
    int index = 0;
    for (float f : {50.f, 100.f, 500.f, 1000.f, 5000.f, 10000.f})
    {
      g.DrawLine(kLine.WithOpacity(.5f), px(f), plot.T, px(f), plot.B);
      g.DrawText(Text(12, kMuted), names[index++], box(px(f), plot.B + 14, 30, 18));
    }
    auto curve = [&](const Trace& data, IColor c, float width) {
      g.PathMoveTo(plot.L, py(data[0] - mReference));
      for (int i = 1; i < points; ++i)
        g.PathLineTo(plot.L + i * plot.W() / (points - 1), py(data[i] - mReference));
      g.PathStroke(c, width);
    };
    curve(mHome, kMuted, 1.15f);
    curve(filtered, kGold, 1.8f);
    g.FillRect(kMuted, box(1026, 497, 20, 1.5f));
    g.DrawText(label(12, kMuted), "IR", box(1054, 497, 32, 16));
    g.FillRect(kGold, box(1110, 497, 20, 1.8f));
    g.DrawText(label(12, kWhite), "OUTPUT", box(1155, 497, 58, 16));
  }
};

class Cabinet final : public DessAmpCabSelectorControl
{
public:
  using DessAmpCabSelectorControl::DessAmpCabSelectorControl;
  // Upper-left dust cap and useful cone radius, in the 1280 x 800 design space.
  struct Speaker { float x, y, radius; };
  Speaker speaker() const
  {
    if (mName == "Sheffield Mix") return {541, 358, 78};
    if (mName == "BASALT") return {530, 348, 89};
    if (mName == "Grove 412") return {539, 349, 88};
    return {525, 342, 88};
  }
  void setRate(double rate)
  {
    mRate = rate;
    syncMic();
  }
  void OnMsgFromDelegate(int tag, int size, const void* data) override
  {
    DessAmpCabSelectorControl::OnMsgFromDelegate(tag, size, data);
    if (tag == kMsgTagLoadedIR && data && size > 0)
    {
      std::string path(static_cast<const char*>(data), size);
      while (!path.empty() && !path.back()) path.pop_back();
      const auto loaded = std::filesystem::u8path(path).lexically_normal();
      const bool changed = loaded != mCurrent;
      mCurrent = loaded;
      if (mSelected < 0)
      {
        mFolder.FollowFile(mCurrent);
        if (changed) revealFile(true);
      }
      else mFolder.Sync({});
      mNotice.clear();
    }
    if (tag == kMsgTagLoadFailed) mCurrent.clear();
    syncMic();
  }
  bool Navigate(int direction)
  {
    if (mSelected < 0 && !mCurrent.empty())
    {
      if (!mFolder.Step(direction, [this](const auto& file) { return Load(file.u8string().c_str(), Source::Folder); }))
        mNotice = "No other playable mono WAVs";
      revealFile();
      SetDirty(false);
      return true;
    }
    const int n = int(mChoices.size());
    if (!n) return false;
    const int slot = mSelected < 0 ? (direction < 0 ? n - 1 : 0) : (mSelected + direction + n) % n;
    return Load(mChoices[slot].second.c_str(), Source::BuiltIn);
  }
  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    const int i = target(x, y);
    if (i == kScroll)
    {
      const auto handle = thumb();
      mGrab = y >= handle.T && y <= handle.B ? y-handle.T : handle.H()*.5f;
      scrollTo(y);
    }
    else if (i == kPower) SetDirty(true);
    else if (i == kLoad) ChooseFile();
    else if (i == kFolder) chooseFolder();
    else if (i == kPrev || i == kNext) Navigate(i == kPrev ? -1 : 1);
    else if (i >= kFile)
    {
      const auto path = mFolder.At(i - kFile);
      if (path == mCurrent && GetDelegate()->GetParam(kIRToggle)->Bool()) mNotice.clear();
      else if (Load(path.u8string().c_str(), Source::Folder))
      {
        mFolder.Sync(path);
        revealFile();
      }
      else mNotice = "This WAV could not be opened";
      SetDirty(false);
    }
    else if (i >= 0) Load(mChoices[i].second.c_str(), Source::BuiltIn);
  }
  void OnMouseWheel(float x, float y, const IMouseMod&, float delta) override
  {
    if (!scrollable() || !listArea().Contains(x, y)) return;
    mView.Scroll(fileCount(), delta);
    mHover = target(x, y);
    SetDirty(false);
  }
  void OnMouseDrag(float, float y, float, float, const IMouseMod&) override
  {
    if (mGrab >= 0.f && scrollable()) scrollTo(y);
  }
  void OnMouseUp(float, float, const IMouseMod&) override { mGrab = -1.f; }
  void OnTouchCancelled(float, float, const IMouseMod&) override { mGrab = -1.f; }
  bool OnKeyDown(float x, float y, const IKeyPress& key) override
  {
    if (mSelected >= 0 || !fileCount() || !listArea().Contains(x, y) || key.C || key.A || key.S)
      return false;
    if (key.VK == kVK_UP || key.VK == kVK_DOWN) return Navigate(key.VK == kVK_UP ? -1 : 1);
    return false;
  }
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    const auto i = target(x, y);
    if (i == kPrev || i == kNext || i == kScroll || i >= kFile) OnMouseDown(x, y, mod);
  }
  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    const int i = target(x, y);
    if (mHover != i) { mHover = i; SetDirty(false); }
    GetUI()->SetMouseCursor(i == kNone ? ECursor::ARROW : ECursor::HAND);
    IControl::OnMouseOver(x, y, mod);
  }
  void OnMouseOut() override
  {
    mHover = kNone;
    DessAmpCabSelectorControl::OnMouseOut();
  }
  void Draw(IGraphics& g) override
  {
    const bool active = GetDelegate()->GetParam(kIRToggle)->Bool();
    const bool stock = mSelected >= 0;
    glow(g, 640, 422, 437, IColor(255, 96, 95, 98), .34f);
    g.FillEllipse(COLOR_BLACK.WithOpacity(.42f), box(640, 698, 521, 31));
    DrawShell(g, stock ? mChoices[mSelected].first : "", box(640, 454, 510, 510),
              active && stock ? nullptr : &BLEND_25);
    if (!active || !stock)
    {
      g.DrawText(label(17, kWhite), !active ? "BYPASSED" : "CUSTOM IR", box(640, 426, 240, 32));
      DrawFittedLabel(g, label(21, kWhite), mName, box(640, 462, 410, 38));
    }

    g.DrawText(label(14, kWhite), "CABINET", box(166, 271, 110, 22));
    const auto sw = box(220, 271, 23, 12);
    const auto ink = active || mHover == kPower ? kWhite : kMuted;
    g.FillRoundRect(active ? kWhite : COLOR_BLACK, sw, 6);
    g.DrawRoundRect(ink, sw, 6);
    g.FillCircle(active ? IColor(255, 27, 27, 28) : ink, sw.MW() + (active ? 5 : -5), sw.MH(), 4.2f);
    g.FillRoundRect(IColor(255, 51, 51, 53), box(186, 326, 274, 47), 6);
    DrawFittedLabel(g, label(16, kWhite), mName.empty() ? mStatus : mName, box(186, 326, 182, 38));
    for (int sign : {-1, 1})
    {
      const auto c = mHover == (sign < 0 ? kPrev : kNext) ? kWhite : kMuted;
      const float x = 186 + sign * 114.f;
      g.DrawLine(c, x - 3*sign, 320, x + 3*sign, 326, nullptr, 1.6f);
      g.DrawLine(c, x + 3*sign, 326, x - 3*sign, 332, nullptr, 1.6f);
    }
    g.DrawText(label(13, mHover == kLoad ? kWhite : kMuted), "LOAD IR", loadButton());
    g.DrawLine(kLine, 186, 372, 186, 390);
    g.DrawText(label(13, mHover == kFolder ? kWhite : kMuted), "FOLDER", folderButton());
    g.DrawLine(kLine, 50, 421, 322, 421);
    if (!mNotice.empty())
      g.DrawText(Text(13, kMuted), mNotice.c_str(), box(186, 447, 275, 20));
    else if (mStatus == "Loading IR")
      g.DrawText(Text(13, kMuted), mStatus.c_str(), box(186, 450, 220, 20));
    else if (!stock && mFolder.Position())
    {
      const auto count = scrollable()
        ? std::to_string(firstFile()+1) + " - " + std::to_string(lastFile()) + "  /  " + std::to_string(fileCount())
        : std::to_string(mFolder.Position()) + " / " + std::to_string(fileCount());
      g.DrawText(label(13, kMuted), count.c_str(), box(186, 450, 220, 20));
    }
    if (active)
    {
      auto pose = dc::home;
      if (stock && dc::supports(mRate))
      {
        pose[dc::Radius] = float(GetDelegate()->GetParam(kMicRadius)->Value());
        pose[dc::Distance] = float(GetDelegate()->GetParam(kMicDistance)->Value());
      }
      const auto get = [this](int param) { return GetDelegate()->GetParam(param)->Value(); };
      const dessamp::cabinet::Cuts::Settings cuts{get(kCabLowOn)!=0.,get(kCabHighOn)!=0.,get(kCabLow),get(kCabHigh)};
      mResponse.draw(g, stock ? mChoices[mSelected].second : mCurrent.u8string(), pose, stock,
                     cuts, mRate >= 8000. ? mRate : 48000.);
      g.DrawLine(kLine, 959, 521, 1231, 521);
    }
    if (!stock && mFolder.Count())
    {
      if (scrollable())
      {
        g.FillRoundRect(kLine, track(), 2.5f);
        g.FillRoundRect(mGrab >= 0.f || mHover == kScroll ? kWhite : kMuted, thumb(), 2.5f);
      }
      for (int i = firstFile(); i < lastFile(); ++i)
      {
        const auto row = fileRow(i);
        const bool current = i + 1 == int(mFolder.Position());
        if (current || mHover == kFile + i)
          g.FillRoundRect(IColor(255, current ? 52 : 37, current ? 52 : 37, current ? 54 : 39), row, 5);
        if (current) g.FillRoundRect(kGold, box(row.L+3.f, row.MH(), 2.5f, 20.f), 1.2f);
        DrawFittedLabel(g, Text(15, current || mHover == kFile+i ? kWhite : kMuted, EAlign::Near),
                        mFolder.At(i).filename().u8string(), row.GetHPadded(-12.f).GetVPadded(-8.f));
      }
    }
    else if (!stock || !active || !dc::supports(mRate))
    {
      const char* reason = !active ? "Cabinet, mic and filters bypassed"
        : !stock ? "Select a built-in cab to move the mic" : "Mic available at 32 to 192 kHz";
      g.DrawText(Text(15, kMuted), reason, box(186, 530, 276, 54));
    }
    for (int i = 0; i < int(mChoices.size()); ++i)
    {
      const auto slot = card(i);
      const float x = slot.MW(), y = 742;
      const bool chosen = mSelected == i;
      const auto line = chosen || mHover == i ? kWhite : kMuted;
      const auto cone = chosen ? COLOR_BLACK : line;
      const auto frame = box(x, y, 37, 37);
      if (chosen) g.FillRoundRect(kWhite, frame, 2.5f);
      g.DrawRoundRect(line, frame, 2.5f, nullptr, 1.6f);
      for (float dx : {-8.f, 8.f})
        for (float dy : {-8.f, 8.f})
        {
          g.DrawCircle(cone, x + dx, y + dy, 5.8f, nullptr, 1.35f);
          g.FillCircle(cone, x + dx, y + dy, 1.65f);
        }
      g.DrawText(label(12.5f, line), mChoices[i].first.c_str(), box(x, 779, slot.W(), 18));
    }
  }

private:
  enum { kScroll = -7, kNone, kPower, kLoad, kPrev, kNext, kFolder, kFile = 100 };
  dessamp::cabinet::Folder mFolder;
  dessamp::cabinet::FolderView mView;
  float mGrab = -1.f;
  std::filesystem::path mCurrent;
  std::string mNotice;
  int mHover = kNone;
  double mRate = 48000.;
  Response mResponse;
  static IRECT loadButton() { return box(123, 381, 123, 42); }
  static IRECT folderButton() { return box(249, 381, 123, 42); }
  int fileCount() const { return int(mFolder.Count()); }
  int firstFile() const { return mView.First(fileCount()); }
  int lastFile() const { return mView.Last(fileCount()); }
  void revealFile(bool center = false) { mView.Reveal(fileCount(), int(mFolder.Position()), center); }
  bool scrollable() const { return mSelected < 0 && mView.Limit(fileCount()) > 0; }
  static IRECT listArea() { return {43.f, 430.f, 330.f, 688.f}; }
  static IRECT track() { return box(317, 571, 5, 212); }
  IRECT thumb() const
  {
    const auto bar = track();
    const float h = std::max(23.f, bar.H() * mView.rows / std::max(1, fileCount()));
    const float top = bar.T + (bar.H()-h) * firstFile() / std::max(1, mView.Limit(fileCount()));
    return box(bar.MW(), top + .5f*h, bar.W(), h);
  }
  void scrollTo(float y)
  {
    const auto bar = track();
    mView.GoTo(fileCount(), (y - mGrab - bar.T) / (bar.H() - thumb().H()));
    SetDirty(false);
  }
  IRECT fileRow(int i) const
  {
    const auto trim = scrollable() ? 18.f : 0.f;
    return box(186 - trim*.5f, 485 + (i - firstFile()) * 43.f, 274-trim, 41);
  }
  bool Load(const char* path, Source source) override
  {
    if (!DessAmpCabSelectorControl::Load(path, source)) return false;
    // Update the cursor now. Fast consecutive presses can arrive between
    // two host idle callbacks, before the next IR has been published.
    mCurrent = std::filesystem::u8path(path).lexically_normal();
    mSelected = -1;
    for (size_t i = 0; i < mChoices.size(); ++i)
      if (std::filesystem::u8path(mChoices[i].second).lexically_normal() == mCurrent) mSelected = int(i);
    if (mSelected < 0 && source == Source::FilePicker)
    {
      mFolder.FollowFile(mCurrent);
      revealFile(true);
    }
    mName = mSelected < 0 ? mCurrent.filename().u8string() : mChoices[mSelected].first;
    mNotice.clear();
    syncMic();
    return true;
  }
  void chooseFolder()
  {
    WDL_String path(mFolder.Directory().u8string().c_str());
    std::weak_ptr<bool> alive = mAlive;
    GetUI()->PromptForDirectory(path, [this, alive](const WDL_String&, const WDL_String& selected) {
      if (alive.expired() || !selected.GetLength()) return;
      const bool valid = mFolder.Open(std::filesystem::u8path(selected.Get()), mCurrent,
        [this](const auto& file) { return Load(file.u8string().c_str(), Source::Folder); });
      if (valid) revealFile(true);
      mNotice = valid ? "" : "No playable mono WAVs in this folder";
      SetDirty(false);
    });
  }
  IRECT card(int i) const
  {
    const float step = std::min(116.f, 1176.f / std::max(1.f, float(mChoices.size())));
    return box(640 + (i - .5f * (float(mChoices.size()) - 1)) * step, 752, step, 82);
  }
  int target(float x, float y) const
  {
    if (box(186, 271, 133, 40).Contains(x,y)) return kPower;
    if (box(73, 326, 48, 47).Contains(x,y)) return kPrev;
    if (box(299, 326, 48, 47).Contains(x,y)) return kNext;
    if (loadButton().Contains(x, y)) return kLoad;
    if (folderButton().Contains(x, y)) return kFolder;
    if (scrollable() && box(317, 571, 22, 222).Contains(x, y)) return kScroll;
    if (mSelected < 0)
      for (int i = firstFile(); i < lastFile(); ++i)
        if (fileRow(i).Contains(x,y)) return kFile + i;
    for (int i = 0; i < int(mChoices.size()); ++i) if (card(i).Contains(x,y)) return i;
    return kNone;
  }
  void syncMic()
  {
    const bool show = !IsHidden() && mSelected >= 0 && dc::supports(mRate)
                      && GetDelegate()->GetParam(kIRToggle)->Bool();
    GetUI()->ForControlInGroup("VANTA_MIC", [show](IControl* c) { c->Hide(!show); });
    const bool cuts = !IsHidden() && GetDelegate()->GetParam(kIRToggle)->Bool();
    GetUI()->ForControlInGroup("CAB_CUTS", [cuts](IControl* c) { c->Hide(!cuts); });
  }
};

class MicReset final : public IControl
{
public:
  MicReset() : IControl(box(186, 636, 158, 40), {kMicRadius, kMicDistance})
  {
    mDblAsSingleClick = true;
    SetTooltip("Reset the mic to 23% and 1 cm");
  }
  void OnMouseDown(float, float, const IMouseMod&) override { SetValueToDefault(); }
  void Draw(IGraphics& g) override
  {
    g.DrawRoundRect(mMouseIsOver ? kWhite : kLine, mRECT, 5.f);
    g.DrawText(label(13, mMouseIsOver ? kWhite : kMuted), "RESET MIC", mRECT);
  }
};

class MicStage final : public IControl
{
public:
  MicStage(const IBitmap& image) : IControl(IRECT(365, 195, 930, 709), {kMicRadius, kMicDistance}), mImage(image)
  {
    SetTooltip("Drag right to the rim, up for distance. Double-click to reset to 23% and 1 cm.");
  }
  void OnRescale() override { mImage = GetUI()->GetScaledBitmap(mImage); }
  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    mX = x;
    mY = y;
    mRadius = GetValue(0);
    mDistance = GetValue(1);
    mDragging = true;
    SetDirty(false);
  }
  void OnMouseUp(float, float, const IMouseMod&) override { mDragging = false; SetDirty(false); }
  void OnMouseDblClick(float, float, const IMouseMod&) override { SetValueToDefault(); }
  void OnMouseDrag(float x, float y, float, float, const IMouseMod& mod) override
  {
    const double speed = mod.S ? .15 : 1.;
    mRadius = std::clamp(mRadius + speed * (x - mX) / speaker().radius, 0., 1.);
    mDistance = std::clamp(mDistance + speed * (mY - y) / 106., 0., 1.);
    mX = x;
    mY = y;
    SetValue(mRadius, 0);
    SetValue(mDistance, 1);
    SetDirty(true);
  }
  bool OnKeyDown(float, float, const IKeyPress& key) override
  {
    const int dx = (key.VK == kVK_RIGHT) - (key.VK == kVK_LEFT);
    const int dy = (key.VK == kVK_UP) - (key.VK == kVK_DOWN);
    if (!dx && !dy) return false;
    SetValueFromUserInput(std::clamp(GetValue(0) + dx * (key.S ? .001 : .01), 0., 1.), 0);
    SetValueFromUserInput(std::clamp(GetValue(1) + dy * (key.S ? .01 : .1) / 19., 0., 1.), 1);
    return true;
  }
  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    hand(*this);
    IControl::OnMouseOver(x, y, mod);
  }
  void OnMouseOut() override { GetUI()->SetMouseCursor(); IControl::OnMouseOut(); }
  void Draw(IGraphics& g) override
  {
    const float d = float(GetValue(1)), r = float(GetValue(0));
    const auto cone = speaker();
    const float mx = cone.x + cone.radius * r, my = cone.y;
    // End-on view. The acoustic axis stays on the cone as the rear barrel
    // moves towards the viewer. Distance changes perspective and shadow.
    const float size = 126.f + 46.f * d;
    const float x = mx - .5f * size, y = my - .066f * size;
    const float radius = .147f * size;
    glow(g, mx + 4 + 17*d, my + 6 + 22*d, radius * (1.55f + d), COLOR_BLACK, .85f - .42f*d);
    if (mMouseIsOver || mDragging)
    {
      g.DrawCircle(kGold.WithOpacity(.52f), cone.x, cone.y, cone.radius);
      g.DrawLine(kGold.WithOpacity(.6f), cone.x, cone.y, cone.x + cone.radius, cone.y);
      g.DrawArc(kGold, mx, my, radius + 3.f, -76.f, 76.f, nullptr, 1.5f);
      // A separate depth gauge avoids implying vertical speaker movement.
      const float gx = cone.x - cone.radius - 18;
      g.DrawLine(kMuted, gx, my - 53, gx, my + 53);
      for (int i = 0; i <= 10; ++i)
        g.DrawLine(kMuted, gx - (i%5 ? 2 : 5), my + 53 - i*10.6f, gx, my + 53 - i*10.6f);
      g.FillCircle(kGold, gx, my + 53 - 106*d, 4.f);
    }
    const float cable = .069f * size;
    const float anchor = mx;
    for (int i = -6; i <= 6; ++i)
    {
      const float t = float(i) / 6, offset = t * cable * .49f;
      const int v = int(10 + 13*(1-t*t) + 32*std::exp(-11*(t+.4f)*(t+.4f)));
      g.PathMoveTo(anchor + offset, y + size - 3);
      g.PathCubicBezierTo(anchor + offset, y + size + 72, anchor + 3 + offset, 635, anchor + 11 + offset, 709);
      g.PathStroke(IColor(255, v, v, v+1), 1.72f);
    }
    g.DrawFittedBitmap(mImage, IRECT(x, y, x + size, y + size));
    const IRECT base(365, 682, 930, 709);
    g.PathRect(base);
    g.PathFill(IPattern::CreateLinearGradient(base, EDirection::Vertical,
      {{IColor(0, 21, 21, 22), 0.f}, {IColor(255, 21, 21, 22), 1.f}}));
  }
private:
  Cabinet::Speaker speaker() const
  {
    return GetUI()->GetControlWithTag(kCtrlTagIRFileBrowser)->As<Cabinet>()->speaker();
  }
  IBitmap mImage;
  float mX = 0.f, mY = 0.f;
  double mRadius = 0., mDistance = 0.;
  bool mDragging = false;
};
} // namespace vanta_ui
