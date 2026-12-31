#pragma once

// The two printed stages have the same coordinates as tools/art/pedals.py.
// One set of host values drives the hardware controls, detail view, MIDI and live scenes.
#include "PedalboardControls.h"
#include "VantaControls.h"

namespace vanta_ui
{
class Pedalboard final : public DessAmpFXPanel
{
public:
  using Art = std::array<IBitmap, 4>;
  Pedalboard(const IRECT& r, Art art, dessamp::fx::BendSwitch& bend, Change change, Learn learn,
             dessamp::midi::Map& mappings, std::function<void(int)> live)
    : DessAmpFXPanel(r, bend, std::move(change), std::move(learn), mappings, std::move(live)), mArt(std::move(art))
  {
    mDblAsSingleClick = false;
  }
  void OnRescale() override
  {
    for (auto& f : mArt) f = GetUI()->GetScaledBitmap(f);
  }
  bool IsHit(float x, float y) const override { return mDetail || kFace.Contains(x,y); }
  void Hide(bool hide) override
  {
    if (hide)
    {
      ReleaseKnob();
      mDetail = mDblAsSingleClick = false;
      mHover = {};
      mPage = kOrder[mSlotIndex];
    }
    DessAmpFXPanel::Hide(hide);
    if (auto* ui = GetUI())
    {
      if (auto* p = ui->GetControlWithTag(kTabs)) p->SetDirty(false);
      if (auto* p = ui->GetControlWithTag(kCtrlTagFXButton)) p->SetDirty(false);
    }
  }
  void HandleKey(const IKeyPress& key)
  {
    if (key.VK == kVK_ESCAPE || key.utf8[0] == 27)
    {
      if (mDetail) CloseDetail();
      else Hide(true);
    }
    else if (!mDetail && mTouch < 0)
    {
      const int direction = int(key.VK == kVK_RIGHT) - int(key.VK == kVK_LEFT);
      if (direction)
      {
        Select(kChain[std::clamp(ChainIndex(mSlotIndex)+direction,0,kCount-1)]);
      }
      else if (key.VK == kVK_SPACE || key.VK == kVK_RETURN)
      {
        if (key.VK == kVK_RETURN) Detail(mPage);
        else Toggle(mPage);
      }
    }
  }
  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (mDetail)
    {
      if (!Panel().Contains(x, y) || Done().Contains(x, y)) CloseDetail();
      else DessAmpFXPanel::OnMouseDown(x,y,mod);
      return;
    }
    const auto hit = Hit(x,y);
    if (hit.type == None) return;
    ReleaseKnob();
    if (hit.slot >= 0) Select(hit.slot);
    mHover = hit;
    switch (hit.type)
    {
      case Jump:
        if (PitchPaused()) break;
        mRestoreBypass = !mValues[dessamp::fx::PitchOn];
        if (mRestoreBypass) ChangeValue(dessamp::fx::PitchOn,1);
        BeginTouch(dessamp::fx::Pitch);
        mRestore = mStart;
        SendTouch(100);
        break;
      case Foot:
        if (mSlotIndex==1 && PitchPaused()) break;
        BeginTouch(hit.id);
        MoveFoot(y);
        break;
      case Pot:
        if (!Synced(hit.id)) BeginTouch(hit.id);
        break;
      case Stomp: Toggle(mPage); break;
      case Moment:
        if (mPage == BendPage)
        {
          if (mValues[dessamp::fx::BendOn]) mBend.touch.store(true);
        }
        else TapDelay();
        break;
      case OptionKey: OptionChange(hit.id); break;
      case Fine: Detail(mPage); break;
      case Midi: OpenMidiFor(mPage); Detail(MidiPage); break;
      case Scenes: Detail(LivePage); break;
      case Return: Hide(true); break;
      default: break;
    }
    SetDirty(false);
  }
  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override
  {
    const auto target = Hit(x,y);
    if (!mDetail && (target.type == Pot || target.type == Foot))
    {
      ReleaseKnob();
      Select(target.slot);
      if (!Synced(target.id) && !(target.slot==1 && target.type==Foot && PitchPaused())) ChangeValue(target.id, dessamp::fx::controls[target.id].initial);
    }
    else OnMouseDown(x,y,mod);
  }
  void OnMouseDrag(float x, float y, float dx, float dy, const IMouseMod& mod) override
  {
    if (mDetail) { DessAmpFXPanel::OnMouseDrag(x,y,dx,dy,mod); return; }
    if (mTouch < 0 || Synced(mTouch) || mRestore >= 0) return;
    if (mTouch == dessamp::fx::Pitch || mTouch == dessamp::fx::Wah)
    {
      MoveFoot(y);
      return;
    }
    const auto& spec = dessamp::fx::controls[mTouch];
    mStart = std::clamp(mStart - dy * (spec.high-spec.low) / (mod.S ? 1350. : 170.), spec.low, spec.high);
    SendTouch(mStart);
  }
  void OnMouseWheel(float x, float y, const IMouseMod& mod, float delta) override
  {
    if (mDetail || !delta || mTouch >= 0) return;
    const auto hit = Hit(x,y);
    if ((hit.type != Pot && hit.type != Foot) || Synced(hit.id)) return;
    if (hit.type==Foot && hit.slot==1 && PitchPaused()) return;
    Select(hit.slot);
    const auto& c = dessamp::fx::controls[hit.id];
    const double step = mod.S ? c.step : std::max(c.step, .01 * (c.high-c.low));
    ChangeValue(hit.id,mValues[hit.id] + std::copysign(step,delta));
  }
  void OnMouseUp(float, float, const IMouseMod&) override { EndTouch(); ReleaseKnob(); }
  void OnTouchCancelled(float, float, const IMouseMod&) override { EndTouch(); ReleaseKnob(); }
  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    const auto hit = mDetail ? Target{} : Hit(x,y);
    if (mHover.type != hit.type || mHover.slot != hit.slot || mHover.id != hit.id)
    {
      mHover = hit;
      if (hit.type != None) hand(*this);
      else GetUI()->SetMouseCursor();
      SetDirty(false);
    }
    IControl::OnMouseOver(x,y,mod);
  }
  void OnMouseOut() override
  {
    mHover = {};
    GetUI()->SetMouseCursor();
    IControl::OnMouseOut();
    SetDirty(false);
  }
  void Draw(IGraphics& g) override
  {
    g.FillRect(IColor(255,12,12,13),kFace);
    g.DrawFittedBitmap(mArt[Bank()], IRECT(0,244,1280,704));
    DrawNavigation(g);
    for (int i = First(); i < End(); ++i) DrawUnit(g,i);
    DrawPath(g);
    if (mDetail) DessAmpFXPanel::Draw(g);
  }
private:
  // The host and scene IDs keep their original order. Only these nine display slots
  // follow the processing route. Pitch and Sweep share the header Shift stage.
  enum HitType { None, Module, Pot, Foot, Jump, Stomp, Moment, OptionKey, Fine, Midi, Scenes, Return };
  struct Target { HitType type = None; int slot = -1; int id = -1; };
  struct Dial
  {
    float x,y,r;
    IRECT Bounds() const { return box(x,y,2*r+19,2*r+35); }
  };
  static constexpr int kChorus = 6, kDelay = 7, kReverb = 8;
  inline static constexpr const char* kNames[] = {
    "OVERDRIVE", "PITCH", "SWEEP", "WAH", "COMP", "EQ", "CHORUS", "DELAY", "REVERB"
  };
  int Bank() const { return int(mSlotIndex >= kSplit); }
  int First() const { return Bank() ? kSplit : 0; }
  int End() const { return Bank() ? kCount : kSplit; }
  // Slot numbers predate Overdrive. The path always follows the signal order.
  static int ChainIndex(int slot) { return slot >= kSplit ? slot : slot == 0 ? 4 : slot - 1; }
  static int Column(int slot) { return slot < kSplit ? ChainIndex(slot) : slot - kSplit; }
  static float Center(int slot) { return slot < kSplit ? 172.f+234.f*Column(slot) : 202.f+292.f*Column(slot); }
  static float WidthOf(int slot) { return slot < kSplit ? 202.f : 246.f; }
  static float Spacing(int slot) { return slot < kSplit ? 44.f : 54.f; }
  static IRECT PathBox(int slot)
  {
    return slot < kSplit ? box(72+116.f*Column(slot),750,110,79) : box(760.f+144.f*Column(slot),750,140,79);
  }
  static IRECT BankBox(int index) { return box(88.f+116.f*index,219,114,42); }
  static IRECT Treadle(int slot)
  {
    return slot==1 ? box(Center(slot)+45,457,105,322) : box(Center(slot)-44,385,87,184);
  }
  static IRECT JumpBox() { return box(Center(1)-46,540,82,32); }
  static IRECT ActionBox(int index)
  {
    const float x[] = {960,1050,1124,1210};
    const float w[] = {96,76,70,94};
    return box(x[index],219,w[index],43);
  }
  static bool Twin(int slot) { return slot == 2 || slot == kDelay; }
  static float SwitchX(int slot) { return Center(slot) - (Twin(slot) ? Spacing(slot) : slot==1 ? 46 : 0); }
  static float LightX(int slot) { return Center(slot) - (Twin(slot) ? 0 : slot==1 ? 86 : slot<kSplit ? 66 : 74); }
  static constexpr float kSwitchY = 595.f;
  static Dial Position(int slot, int j)
  {
    const int n = Rows(kOrder[slot]);
    const float x = Center(slot), kSpacing = Spacing(slot);
    if (slot==1) return j==1 ? Dial{x-46,369,30} : Dial{x+45,385,40};
    if (n == 1) return {x,390,49};
    if (n == 2) return {x+(j ? kSpacing : -kSpacing),j ? 377.f : 385.f,j ? 36.f : 40.f};
    if (n == 3 && !j) return {x,348,28};
    const int k = n == 3 ? j+1 : j;
    return {x+((k%2) ? kSpacing : -kSpacing),348.f+96.f*(k/2),26};
  }
  static int Options(int slot)
  {
    constexpr int n[] = {2,6,2,3,0,0,1,3,2};
#if defined(APP_API)
    if (slot == kDelay) return 2;
#endif
    return n[slot];
  }
  static IRECT Key(int slot,int which)
  {
    if (slot==1) return box(Center(1)+(which%2 ? -24 : -68),449+26*(which/2),44,26);
    return box(Center(slot),slot==2 ? 499 : 502,slot==kChorus ? 97 : slot < kSplit ? 175 : 202,30).SubRectHorizontal(Options(slot),which);
  }
  bool Synced(int i) const
  {
    return i == dessamp::fx::Tempo && mValues[dessamp::fx::HostSync] && mHostTempo > 0;
  }
  Target Hit(float x,float y) const
  {
    for (int i = 0; i < 2; ++i)
      if (BankBox(i).Contains(x,y)) return {Module, mLastInBank[i]};
    constexpr HitType action[] = {Fine,Midi,Scenes,Return};
    for (int i = 0; i < 4; ++i)
      if (ActionBox(i).Contains(x,y)) return {action[i]};
    for (int i = 0; i < kCount; ++i)
      if (PathBox(i).Contains(x,y)) return {Module,i};
    for (int i = First(); i < End(); ++i)
    {
      const float c = Center(i);
      if (!box(c,472,WidthOf(i),365).Contains(x,y)) continue;
      const int page = kOrder[i];
      const bool foot = i==1 || i==3;
      if (foot && Treadle(i).Contains(x,y)) return {Foot,i,RowParam(page,0)};
      if (i==1 && JumpBox().Contains(x,y)) return {Jump,1,dessamp::fx::Pitch};
      for (int j = foot ? 1 : 0; j < Rows(page); ++j)
        if (Position(i,j).Bounds().Contains(x,y)) return {Pot,i,RowParam(page,j)};
      if (box(SwitchX(i),kSwitchY,70,68).Contains(x,y) ||
          box(LightX(i),kSwitchY,24,24).Contains(x,y)) return {Stomp,i};
      if (Twin(i) && box(c+Spacing(i),kSwitchY,70,68).Contains(x,y)) return {Moment,i};
      for (int n = 0; n < Options(i); ++n)
        if (Key(i,n).Contains(x,y)) return {OptionKey,i,n};
      return {Module,i};
    }
    return {};
  }
  void BeginTouch(int id)
  {
    mTouch = id;
    mStart = mValues[id];
    GetDelegate()->BeginInformHostOfParamChangeFromUI(FXParam(id));
  }
  void MoveFoot(float y)
  {
    SendTouch(mSlotIndex==1 ? 100.*(585.-y)/256. : 100.*(455.-y)/140.);
  }
  void SendTouch(double proposed)
  {
    const auto value = dessamp::fx::Constrain(mTouch,proposed);
    if (mValues[mTouch] == value) return;
    auto* host = GetDelegate();
    const int param = FXParam(mTouch);
    const double normalized = host->GetParam(param)->ToNormalized(value);
    host->SendParameterValueFromUI(param,normalized);
    if (mTouch == dessamp::fx::Tune) host->SendParameterValueFromDelegate(param,normalized,true);
    mValues[mTouch] = value;
    SetDirty(false);
  }
  void ReleaseKnob()
  {
    if (mTouch >= 0)
    {
      if (mRestore >= 0)
      {
        // Respect a pedal or automation lane that took over while the switch was down.
        if (GetDelegate()->GetParam(FXParam(mTouch))->Value() == 100.) SendTouch(mRestore);
        else mRestoreBypass = false;
        mRestore = -1;
        SetDirty(false);
      }
      const int index = mTouch;
      mTouch = -1;
      GetDelegate()->EndInformHostOfParamChangeFromUI(FXParam(index));
      if (mRestoreBypass)
      {
        mRestoreBypass = false;
        ChangeValue(dessamp::fx::PitchOn,0);
      }
    }
    EndTouch();
  }
  void Select(int slot)
  {
    mLastInBank[slot>=kSplit] = mSlotIndex = slot;
    mPage = kOrder[slot];
    SetDirty(false);
  }
  void Detail(int page)
  {
    ReleaseKnob();
    mDblAsSingleClick = mDetail = true;
    mPage = page;
    SetDirty(false);
  }
  void CloseDetail()
  {
    ReleaseKnob();
    CancelLearn();
    mDetail = mDblAsSingleClick = false;
    for (int i = 0; i < kCount; ++i)
      if (mPage == kOrder[i]) { Select(i); return; }
    Select(mSlotIndex);
  }
  void Toggle(int page)
  {
    const int id = Start(page);
    ChangeValue(id,!mValues[id]);
  }
  void OptionChange(int key)
  {
    using namespace dessamp::fx;
    auto toggle = [this](int i) { ChangeValue(i,!mValues[i]); };
    switch (mSlotIndex)
    {
      case 0: ChangeValue(DriveTight,key); break;
      case 1:
      {
        const int steps[] = {-24,24,-12,12,-2,7};
        ChangeValue(Range,steps[key]);
        break;
      }
      case 3: toggle(key == 0 ? HeelBypass : key == 1 ? SharedPedal : DeepWah); break;
      case 2:
        if (mValues[BendOn])
        {
          if (!key) mBend.touch.store(true);
          else mBend.uiTap.store(true);
        }
        break;
      case kChorus: toggle(ThickChorus); break;
      case kDelay:
        if (key == 0)
        {
          ChangeValue(Division,(int(mValues[Division])+1)%5);
          if (!mValues[Division]) ChangeValue(HostSync,0);
        }
        else if (key == 1) toggle(Trails);
        else { toggle(HostSync); if (!mValues[Division]) ChangeValue(Division,1); }
        break;
      case kReverb: ChangeValue(Plate,key); break;
      default: break;
    }
    SetDirty(false);
  }
  static IColor Tint(int slot)
  {
    return Color(kOrder[slot]);
  }
  void DrawNavigation(IGraphics& g) const
  {
    using namespace dessamp::fx;
    const auto ink = IColor(255,235,235,235);
    const auto gold = IColor(255,255,190,115);
    const auto border = COLOR_WHITE.WithOpacity(.12f);
    g.DrawLine(border,34,194,1246,194);
    for (int i = 0; i < 2; ++i)
    {
      const auto b = BankBox(i);
      if (i == Bank()) g.FillRect(gold,box(b.MW(),241,105,2));
      g.DrawText(label(13,i == Bank() ? ink : kMuted),i ? "POST FX" : "PRE FX",b);
    }
    const char* labels[] = {"DETAILS","MIDI","LIVE","DONE"};
    const HitType keys[] = {Fine,Midi,Scenes,Return};
    for (int i = 0; i < 4; ++i)
    {
      const auto b = ActionBox(i);
      if (i==3) g.DrawLine(border,b.L,210,b.L,228);
      g.DrawText(label(12.5f,mHover.type==keys[i] ? gold : i==3 ? ink : kMuted),labels[i],b);
    }
    const int id = mTouch>=0 ? mTouch : mHover.type==Pot ? mHover.id : -1;
    const int slot = mHover.slot >= 0 ? mHover.slot : mSlotIndex;
    char hint[125]{};
    if (slot==1 && mValues[SharedPedal] && mValues[WahOn])
      std::snprintf(hint,sizeof(hint),"Shared pedal    /    Bypass Wah to control Pitch");
    else if (slot==1 && (mHover.type==Foot || mTouch==Pitch || mHover.type==Jump))
      std::snprintf(hint,sizeof(hint),"Pitch   /   %+.1f st     ·     %s     ·     %s",
        ResolvePedals(mValues).pitchSemitones,CCText(Pitch).c_str(),
        mRestore>=0 ? "Release to return" : mHover.type==Jump ? "Hold to reach the toe" : "Drag from heel to toe");
    else if (slot==3 && (mHover.type==Foot || mTouch==RowParam(2,0)))
      std::snprintf(hint,sizeof(hint),"Wah   /   Drag from heel to toe     ·     %s",
        CCText(mValues[SharedPedal] ? Pitch : Wah).c_str());
    else if (id >= 0 && !Synced(id))
    {
      const int cc = MappedCC(id);
      if (cc >= 0) std::snprintf(hint,sizeof(hint),"%s    /    CC %d     ·     Shift for fine adjustment",controls[id].name,cc);
      else std::snprintf(hint,sizeof(hint),"%s     ·     Shift for fine adjustment",controls[id].name);
    }
    else if (mHover.type == Stomp)
      std::snprintf(hint,sizeof(hint),"%s   /   %s",kNames[slot],mValues[Start(kOrder[slot])] ? "Click to bypass" : "Click to enable");
    else if (slot==kDelay && mValues[Division])
      std::snprintf(hint,sizeof(hint),"Delay   /   %.0f ms    ·    %s", DelayTime(mValues,mHostTempo),
        !mValues[HostSync] ? "Manual tempo" : Synced(Tempo) ? "Host tempo" : "Using manual tempo until the host starts");
    else
    {
      constexpr const char* tips[] = {"Overdrive    /    Tight cuts lows before clipping",
        "Pitch    /    Drag the treadle or press Hold to bend", "Sweep    /    Enable, then hold the right switch",
        "Wah    /    Drag the treadle to sweep the filter", "Comp    /    Blend keeps the dry attack",
        "EQ    /    Shape the signal after the cabinet",
        "Chorus    /    Use stereo output to hear Width", "Delay    /    Tap the right switch twice to set tempo",
        "Reverb    /    Choose Room or Plate"};
      const bool paused = slot==1 && mValues[PitchOn] && !ResolvePedals(mValues).pitchSelected;
      const auto* msg = paused ? "Shared pedal    /    Bypass Wah to control Pitch" : tips[slot];
      if (mHover.type==OptionKey && slot==1) msg="Pitch    /    Set the interval at the toe in semitones";
      if (mHover.type==OptionKey && slot==3)
        msg = mHover.id==0 ? "Heel   /   Bypass Pitch and Wah at the bottom of their travel"
            : mHover.id==1 ? "Share   /   Use the Pitch controller for Wah when Wah is on"
            : "Low   /   Extend the sweep into the bass range";
      std::snprintf(hint,sizeof(hint),"%s",msg);
    }
    g.DrawText(Text(13.5f,IColor(255,185,185,189)),hint,box(678,219,442,39));
  }
  void DrawPot(IGraphics& g, int slot, int j, bool enabled) const
  {
    using namespace dessamp::fx;
    const int id = RowParam(kOrder[slot],j);
    const auto& spec = controls[id];
    const auto [x,y,r] = Position(slot,j);
    const bool highlight = (mHover.type==Pot && mHover.id==id && mHover.slot==slot) || (mTouch==id && slot==mSlotIndex);
    const auto tint = Tint(slot);
    const auto ink = enabled || highlight ? kWhite : IColor(255,202,202,204);
    const double value = Synced(id) ? mHostTempo : mValues[id];
    const auto angle = [&](double v) { return 282.f * float(std::clamp((v-spec.low)/(spec.high-spec.low),0.,1.)) - 141.f; };
    const float a = angle(value), start = angle(0);
    const char* title = slot==1 ? "" : Synced(id) ? "Host BPM" : slot==2 && j==1 ? "Rise" : spec.label;
    g.DrawText(label(12.5f,kWhite),title,box(x,y-r-15,91,16));
    glow(g,x+1,y+3,r*1.36f,COLOR_BLACK,.68f);
    g.DrawArc(COLOR_BLACK.WithOpacity(.61f),x,y,r+3.4f,-141,141,nullptr,3.8f);
    g.DrawArc(COLOR_WHITE.WithOpacity(.19f),x,y,r+3.4f,-141,141,nullptr,1.3f);
    if (std::abs(a-start)>.15f)
      g.DrawArc(ink.WithOpacity(enabled || highlight ? .96f : .52f),x,y,r+3.4f,
                std::min(a,start),std::max(a,start),nullptr,2.4f);
    g.DrawFittedBitmap(mArt[2],box(x,y,2*r,2*r));
    if (highlight) g.FillCircle(COLOR_WHITE.WithOpacity(.084f),x,y,r);
    else if (!enabled) g.FillCircle(COLOR_BLACK.WithOpacity(.17f),x,y,r);
    inlay(g,x,y,a,r,tint,enabled || highlight);
    char display[32]{};
    const char* fmt = spec.low < 0 ? (spec.step < 1 ? "%+.1f %s" : "%+.0f %s") :
                                      spec.step < 1 ? "%.1f %s" : "%.0f %s";
    if (id==HighCut || id==DelayCut || (id==MidFreq && value>=1000))
      std::snprintf(display,sizeof(display),id==MidFreq ? "%.2f kHz" : "%.1f kHz",value*.001);
    else std::snprintf(display,sizeof(display),fmt,value,spec.unit);
    const auto b = box(x,y+r+10,79,16);
    if (highlight) g.FillRoundRect(COLOR_BLACK.WithOpacity(.60f),b,4);
    g.DrawText(label(12.5f,highlight ? tint : ink),display,b);
  }
  void DrawOptionKey(IGraphics& g, int slot, int n) const
  {
    using namespace dessamp::fx;
    const char* choice = "";
    bool on = false;
    switch (slot)
    {
      case 0: choice = n ? "Tight" : "Full"; on = bool(mValues[DriveTight]) == bool(n); break;
      case 1:
      {
        const int steps[] = {-24,24,-12,12,-2,7};
        const char* intervals[] = {"−24","+24","−12","+12","−2","+7"};
        choice = intervals[n]; on = mValues[Range]==steps[n];
        break;
      }
      case 3:
        choice = n==0 ? "Heel" : n==1 ? "Share" : "Low";
        on = mValues[n==0 ? HeelBypass : n==1 ? SharedPedal : DeepWah]; break;
      case 2:
        choice = n ? "Tap" : "Hold"; on = n ? mTravel && !mBendDown : mBendDown; break;
      case kChorus: choice = "Thick"; on = mValues[ThickChorus]; break;
      case kDelay:
        choice = n==0 ? divisions[int(mValues[Division])] : n==1 ? "Trails" : "Host";
        on = mValues[n==0 ? Division : n==1 ? Trails : HostSync]; break;
      case kReverb: choice = n ? "Plate" : "Room"; on = bool(mValues[Plate]) == bool(n); break;
    }
    auto b = Key(slot,n).GetPadded(-2);
    if (slot==kChorus) b = b.GetCentredInside(92,23);
    const bool hover = mHover.type==OptionKey && mHover.slot==slot && mHover.id==n;
    const auto tint = Tint(slot);
    if (slot==1)
    {
      if (hover || on) g.FillRoundRect(COLOR_BLACK.WithOpacity(hover ? .36f : .23f),b,4);
      if (on)
      {
        const float u = b.MW()-15, v = b.MH();
        glow(g,u,v,10,tint,.85f);
        g.FillCircle(IColor(255,255,236,178),u,v,2.4f);
      }
      g.DrawText(label(12.8f,kWhite),choice,b.GetReducedFromLeft(7));
      return;
    }
    g.FillRoundRect(COLOR_BLACK.WithOpacity(.4f),b,4.f);
    g.DrawRoundRect((on ? tint : kWhite).WithOpacity(on ? .68f : hover ? .58f : .18f),b,4.f);
    if (on) g.FillRoundRect(tint.WithOpacity(.155f),b,4.f);
    g.DrawText(label(12.f,on ? tint : kWhite),choice,b);
  }
  bool PitchPaused() const
  {
    return mValues[dessamp::fx::SharedPedal] && mValues[dessamp::fx::WahOn];
  }
  void DrawFoot(IGraphics& g, int slot, bool enabled) const
  {
    using namespace dessamp::fx;
    const auto state = ResolvePedals(mValues);
    const bool pitch = slot == 1;
    const auto pct = pitch ? mValues[Pitch] : state.wahPosition;
    const bool blocked = pitch && PitchPaused();
    const float kSpacing = Spacing(slot);
    const float x = pitch ? Center(slot)+45 : Center(slot)-kSpacing;
    const float y = pitch ? 585.f-2.56f*float(pct) : 455.f-1.4f*float(pct);
    const bool hover = mHover.slot==slot && mHover.type==Foot;
    const auto wire = Tint(slot);
    const auto lamp = (enabled && !blocked) || hover ? wire : IColor(255,173,170,174);
    if (pitch)
    {
      // Only this region moves. The head, switch, dial and rail stay under the same light.
      const IBitmap& film=mArt[3];
      if (film.N()==11 && film.FW()>0 && film.FH()>0)
      {
        g.PathTransformSave();
        g.PathTransformTranslate(162,296);
        g.PathTransformScale(110.f/film.FW(),324.f/film.FH());
        g.DrawBitmap(film,IRECT(0,0,film.FW(),film.FH()),1+int(std::lround(pct*.1)));
        g.PathTransformRestore();
      }
    }
    if (hover) g.DrawRoundRect(lamp.WithOpacity(.74f),pitch ? box(x,457,90,293) : box(x,385,75,161),6);
    const int count = pitch ? 24 : 14;
    // Put the travel lights inside the rubber treadle. The interval bank and
    // chrome hinge to its left stay clear at every expression value.
    const float u = pitch ? x+29 : x+48;
    if (pitch)
    {
      const auto inset = box(u,457,12,271);
      g.FillRoundRect(IColor(255,15,14,16),inset,4);
      g.DrawRoundRect(kWhite.WithOpacity(.15f),inset,4);
    }
    for (int i=0; i<=count; ++i)
    {
      const float v=pitch ? 585.f-(256.f*i)/count : 455.f-10.f*i;
      g.FillRoundRect((v>=y-.01f ? lamp : pitch ? IColor(255,74,73,74) : COLOR_BLACK.WithOpacity(.53f)),box(u,v,i%(count/2) ? 5 : 8,3.f),1.2f);
    }
    if (!pitch)
    {
      g.FillRoundRect(COLOR_BLACK.WithOpacity(.9f),box(x,y,61,6),2);
      if (enabled && !blocked) glow(g,x,y,23,wire,.19f);
      g.FillRoundRect(lamp,box(x,y,56,2.4f),1.2f);
    }
    else
    {
      g.FillRoundRect(lamp,box(u,y,10,5),2.f);
      if (enabled) glow(g,u,y,9,wire,.36f);
    }
    char percent[32]{};
    if (pitch) std::snprintf(percent,sizeof(percent),"%.0f%%   %+.1f st",pct,state.pitchSemitones);
    else std::snprintf(percent,sizeof(percent),"%.1f %%",pct);
    g.DrawText(label(12.5f,hover ? lamp : kWhite),percent,box(x,pitch ? 620 : 475,108,16));
    if (pitch)
    {
      const auto b=JumpBox().GetPadded(-1);
      const bool held=mRestore>=0;
      g.FillRoundRect(held ? wire : COLOR_BLACK.WithOpacity(.46f),b,5);
      g.DrawRoundRect((mHover.type==Jump ? kWhite : wire).WithOpacity(blocked ? .15f : .7f),b,5);
      g.DrawText(label(12.3f,blocked ? kMuted : held ? COLOR_BLACK : kWhite),
                 blocked ? "SHARED" : held ? "RELEASE" : "HOLD",b);
    }
    else
    {
      const auto cc = CCText(mValues[SharedPedal] ? Pitch : Wah);
      g.DrawText(label(12.f,kWhite),cc.c_str(),box(Center(slot)+kSpacing,455,90,25));
    }
  }
  void DrawUnit(IGraphics& g,int slot) const
  {
    using namespace dessamp::fx;
    const float x = Center(slot), led = LightX(slot), kSpacing = Spacing(slot);
    const int page = kOrder[slot];
    const bool enabled = mValues[Start(page)] != 0;
    const bool sounding = Active(page);
    const auto tint = Tint(slot);
    const auto ink = IColor(255,236,234,228);
    if (slot == mSlotIndex)
    {
      const auto lip = box(x,472,WidthOf(slot)-2,362);
      g.DrawRoundRect(tint.WithOpacity(.48f),lip,10,nullptr,1.35f);
      g.FillRoundRect(tint,box(x,290,53,2),1);
    }
    const bool foot = slot==1 || slot==3;
    if (foot) DrawFoot(g,slot,enabled);
    for (int j=foot ? 1 : 0; j<Rows(page); ++j) DrawPot(g,slot,j,enabled);
    for (int n=0; n<Options(slot); ++n) DrawOptionKey(g,slot,n);
    if (slot==2)
    {
      // The unlit rail is always visible. Its bright marker follows both
      // directions of the envelope, including a short reversed Hold.
      const auto track = box(x,521,168,7);
      const auto line = box(x,521,162,3.8f);
      const float width = line.W() * (.01f*mTravel);
      g.FillRoundRect(IColor(255,20,17,28),track,3.5f);
      g.FillRoundRect(tint.WithOpacity(enabled ? .29f : .16f),line,1.9f);
      if (width > 0) g.FillRoundRect(tint,line.GetFromLeft(width),1.9f);
      if (enabled) glow(g,line.L+width,521,8,tint,.31f);
      g.FillCircle(enabled ? kWhite : IColor(255,149,140,159),line.L+width,521,2.65f);
    }
    if (slot==4 || slot==5)
    {
      // Static response at the selected settings, independent of the audio thread.
      const auto face = box(x,502,slot==4 ? 184 : 190,30);
      g.FillRoundRect(COLOR_BLACK.WithOpacity(.45f),face,5);
      g.DrawLine(ink.WithOpacity(.18f),x-90,502,x+90,502);
      dessamp::fx::Compressor comp;
      comp.Configure(48000,mValues[Amount],mValues[Attack],mValues[Makeup]);
      dessamp::fx::ToneEQ eq;
      eq.Configure(48000,mValues[LowCut],mValues[MidFreq],mValues[MidGain],mValues[HighCut]);
      for (int i=0; i<=90; ++i)
      {
        const double t = i/90.;
        double y;
        if (slot==5) y=502.-std::clamp(20.*std::log10(eq.Magnitude(48000.,20*std::pow(1000.,t))),-12.,12.);
        else
        {
          const double in = std::pow(10.,3.*(t-1.));
          const double gain = 1.+.01*mValues[Blend]*(comp.Gain(in)-1.);
          y=513.-22*std::clamp(t+std::log10(gain)/3.,0.,1.);
        }
        if (!i) g.PathMoveTo(x-90,y); else g.PathLineTo(x-90+2*i,y);
      }
      g.PathStroke(enabled ? tint : ink.WithOpacity(.66f),1.6f);
    }
    const auto b = slot==1 ? box(x-46,317,86,24) : box(x,539,177,30);
    g.DrawText(Text(slot==1 ? 15 : 19,ink,EAlign::Center,"Michroma-Regular"),kNames[slot],b);
    if (Twin(slot))
    {
      const auto* title = slot==2 ? "HOLD" : mFirstTap ? "AGAIN" : "TAP";
      g.DrawText(label(9.8f,ink),enabled ? "ON" : "OFF",box(x-kSpacing,559,71,12));
      g.DrawText(label(9.8f,ink),title,box(x+kSpacing,559,71,12));
    }
    else
    {
      const auto* text = enabled && !sounding ? "ARMED" : enabled ? "ON" : "OFF";
      g.DrawText(label(10.5f,ink),text,slot==1 ? box(x-46,636,78,15) : box(x+(slot<kSplit ? 66 : 74),kSwitchY,51,14));
    }
    // A parked expression pedal stays armed. Show its amber lens until it leaves the heel.
    if (enabled)
    {
      const auto color = sounding ? tint : kLamp[3];
      glow(g,led,kSwitchY,sounding ? 38 : 17,color,sounding ? .48f : .24f);
      g.FillCircle(color.WithOpacity(sounding ? 1.f : .68f),led,kSwitchY,5.4f);
      g.FillCircle(kWhite.WithOpacity(.76f),led-1,kSwitchY-1,2.4f);
    }
    if (mHover.slot==slot && (mHover.type==Stomp || mHover.type==Moment))
      g.DrawCircle(ink.WithOpacity(.7f),mHover.type==Stomp ? SwitchX(slot) : x+kSpacing,kSwitchY,30,nullptr,1.4f);
    if (slot==2 && mBendDown) g.FillCircle(COLOR_BLACK.WithOpacity(.21f),x+kSpacing,kSwitchY,19);
  }
  void DrawPath(IGraphics& g) const
  {
    g.FillRect(IColor(255,16,16,17),IRECT(0,704,1280,800));
    g.DrawLine(COLOR_WHITE.WithOpacity(.15f),0,704,1280,704);
    for (int i=0;i<kCount;++i)
    {
      const int page = kOrder[i];
      const bool enabled = mValues[Start(page)] != 0;
      const bool focus = i == mSlotIndex;
      const auto b = PathBox(i);
      const auto c = focus || mHover.slot==i ? kWhite : kMuted;
      const auto hue = Tint(i);
      const float x = b.MW(), y = b.MH()-10;
      const auto icon = box(x,y,25,36);
      const auto fill = hue.WithOpacity(enabled ? .88f : focus ? .24f : .055f);
      g.FillRoundRect(fill,icon,3);
      g.DrawRoundRect(focus || enabled ? hue : c,icon,3,nullptr,1.35f);
      const auto ink = enabled ? COLOR_BLACK : c;
      const int n = Rows(page);
      for (int j=0;j<n;++j)
      {
        const auto d = Position(i,j);
        const float u = x + (d.x-Center(i))*.12f;
        const float v = y + (d.y-463)*.094f;
        if (n==2 && j==0) g.FillRoundRect(ink,i==1 ? box(u,y,7,28) : box(u,y-5,6,14),1);
        else g.FillCircle(ink,u,v,n==1 ? 4.7f : 2.45f);
      }
      for (int j=0;j<(Twin(i)?2:1);++j)
        g.DrawCircle(ink,x+(Twin(i) ? (j ? 5.f : -5.f) : i==1 ? -6.f : 0),y+9.7f,2.9f,nullptr,1.15f);
      const int next = ChainIndex(i)+1;
      if (next!=kSplit && next<kCount)
        g.DrawLine(COLOR_WHITE.WithOpacity(.22f),x+23,y,PathBox(kChain[next]).MW()-23,y);
      if (focus) g.FillRoundRect(hue,box(x,711,44,2.3f),1.1f);
      g.DrawText(label(12.7f,focus ? kWhite : c),kNames[i],box(x,778,107,21));
    }
    g.DrawLine(COLOR_WHITE.WithOpacity(.22f),PathBox(0).MW()+23,740,610,740);
    g.DrawLine(COLOR_WHITE.WithOpacity(.22f),670,740,PathBox(kSplit).MW()-23,740);
    g.DrawText(label(11,kMuted),"AMP",box(640,732,53,18));
    g.DrawText(label(11,kMuted),"CAB",box(640,748,53,18));
  }
  Art mArt;
  bool mDetail = false, mRestoreBypass = false;
  double mRestore = -1;
  Target mHover;
  int mLastInBank[2] = {0,kDelay};
  int mSlotIndex = 0, mTouch = -1;
  double mStart = 0;
};
} // namespace vanta_ui
