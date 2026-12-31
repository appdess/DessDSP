#pragma once

#include <chrono>
#include "Theme.h"
#include "../SweepMeter.h"
#include "../MidiMap.h"
#include "../LivePedals.h"

class DessAmpFXButton : public IControl
{
public:
  DessAmpFXButton(const IRECT& r, IActionFunction open) : IControl(r, open)
  {
    SetTooltip("Pedalboard, tone, reverb and MIDI");
  }
  bool IsActive() const { return mActive; }
  void Update(const dessamp::fx::Settings& v)
  {
    using namespace dessamp::fx;
    const auto pedals = ResolvePedals(v);
    const bool active = v[Tune] || v[BendOn] || pedals.pitchSemitones || pedals.wahActive || v[ChorusOn] || v[DelayOn]
                     || v[DriveOn] || v[CompOn] || v[EQOn] || v[VerbOn] || (v[VolumeOn] && v[Volume] < 100);
    if (active != mActive) { mActive = active; SetDirty(false); }
  }
  void OnMouseDown(float, float, const IMouseMod&) override { SetDirty(true); }
  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    const auto box = mRECT.GetCentredInside(34, 26);
    g.FillRoundRect(mActive ? Accent : SurfaceRaised, box, 6);
    g.DrawRoundRect(mActive ? AccentHot : Hairline, box, 6);
    g.DrawText(Text(14, TextPrimary, EAlign::Center, "Roboto-Semibold"), "FX", box);
  }
private:
  bool mActive = false;
};

class DessAmpFXPanel : public IControl
{
public:
  using Change = std::function<void(int, double)>;
  using Learn = std::function<void(bool)>;
  DessAmpFXPanel(const IRECT& r, dessamp::fx::BendSwitch& bend, Change change, Learn learn, dessamp::midi::Map& mappings, std::function<void(int)> live)
    : IControl(r), mMappings(mappings), mBend(bend), mChange(std::move(change)), mLearn(std::move(learn)), mAction(std::move(live))
  {
    mDblAsSingleClick = true;
  }
  virtual void Update(const dessamp::fx::Settings& v, double hostTempo = 0)
  {
    const bool down = mBend.touch.load() || mBend.midi.load();
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const int travel = mMeter.Update(v, mBend, down, std::chrono::duration<double,std::milli>(now).count());
    const auto revision=mMappings.version();
    if (revision==mMappingRevision && v == mValues && mHostTempo == hostTempo && travel == mTravel && down == mBendDown) return;
    mMappingRevision=revision;
    mTravel = travel;
    mBendDown = down;
    mHostTempo = hostTempo;
    mValues = v;
    if (!IsHidden()) SetDirty(false);
  }

#if defined(APP_API)
  void SetMidiInputs(std::function<std::vector<std::string>()> ports,std::function<std::string()> current,
                     std::function<bool(const std::string&)> choose)
  {
    mPorts=std::move(ports);
    mCurrentPort=std::move(current);
    mConnect=std::move(choose);
  }
  void SelectInput(const IRECT& anchor)
  {
    CancelLearn();
    mPortNames=mPorts();
    mPortMenu.Clear();
    mPortMenu.SetRootTitle("MIDI input");
    if (mPortNames.empty()) { mConnected=-1; SetDirty(false); return; }
    const auto current=mCurrentPort();
    for (const auto& name : mPortNames)
      mPortMenu.AddItem(name.c_str(),-1,current==name ? IPopupMenu::Item::kChecked : 0);
    GetUI()->CreatePopupMenu(*this,mPortMenu,anchor,kNoValIdx);
  }
  void OnPopupMenuSelection(IPopupMenu* menu,int) override
  {
    const int index=menu ? menu->GetChosenItemIdx() : -1;
    if (index<0 || index>=int(mPortNames.size())) return;
    mConnected=mConnect(mPortNames[index]) ? 1 : -1;
    SetDirty(false);
  }
#endif
  void SetLive(const dessamp::live::Display& state, bool local)
  {
    if (mLive == state && local == mLocal) return;
    if (mLive.bank != state.bank) mStore = false;
    mLive = state;
    mLocal = local;
    if (mPage == LivePage && !IsHidden()) SetDirty(false);
  }

  void AcceptCC(int cc)
  {
    using namespace dessamp::fx;
    if (!mWaiting || mPage != MidiPage) return;
    Assign(cc);
    SetDirty(false);
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override
  {
    using namespace dessamp::fx;
    mDrag = -1;
    mBend.touch.store(false);
    if (!Panel().Contains(x, y) || Done().Contains(x, y)) { CancelLearn(); mStore = false; Hide(true); return; }
    for (int i = 0; i < 4; ++i)
      if (Group(i).Contains(x,y))
      {
        CancelLearn();
        mStore = false;
        mPage = i == 0 ? 1 : i == 1 ? 7 : i==2 ? MidiPage : LivePage;
        SetDirty(false);
        return;
      }
    if (mPage==MidiPage) { MidiClick(x,y); return; }
    if (mPage==LivePage)
    {
      using namespace dessamp::live;
#if defined(APP_API)
      if (HasFooter() && !mStore && !mLive.writeError && ConnectButton().Contains(x,y) && mConnect)
      {
        SelectInput(ConnectButton());
        SetDirty(false);
        return;
      }
#endif
      if (BankButton(0).Contains(x,y)) mAction(Previous);
      else if (BankButton(1).Contains(x,y)) mAction(Next);
      else if (LiveKey(0).Contains(x,y)) mStore = !mStore;
      else if (LiveKey(1).Contains(x,y)) mAction(Return);
      else if (LiveKey(2).Contains(x,y)) mAction(Tuner);
      else for (int i=0; i<4; ++i)
        if (Tile(i).Contains(x,y))
        {
          mAction(mStore ? Store+i : mLive.bank*4+i);
          mStore = false;
          break;
        }
      SetDirty(false);
      return;
    }
    for (int i = 0; i < Tabs(); ++i)
      if (Tab(i).Contains(x,y))
      {
        CancelLearn();
        mPage = TabPage(i);
        SetDirty(false);
        return;
      }

    if (Switch().Contains(x,y))
    {
      const auto i = Start();
      ChangeValue(i, mPage ? !mValues[i] : 0);
      return;
    }
    if (mPage == DrivePage && SwitchRow().Contains(x,y))
    {
      if (Option(0,2).Contains(x,y)) ChangeValue(DriveTight, 0);
      if (Option(1,2).Contains(x,y)) ChangeValue(DriveTight, 1);
      return;
    }
    if (mPage == BendPage && SwitchRow().Contains(x,y))
    {
      if (mValues[BendOn] && Option(0,2).Contains(x,y)) mBend.touch.store(true);
      if (mValues[BendOn] && Option(1,2).Contains(x,y)) mBend.uiTap.store(true);
      return;
    }
    if (IsExpressionPage())
    {
      if (Option(0,2).Contains(x,y)) { ChangeValue(HeelBypass, !mValues[HeelBypass]); return; }
      if (Option(1,2).Contains(x,y)) { ChangeValue(SharedPedal, !mValues[SharedPedal]); return; }
    }
    if (mPage == 3 && Option(0,2).Contains(x,y)) { ChangeValue(ThickChorus,!mValues[ThickChorus]); return; }
    if (mPage == 8)
    {
      for (int i = 0; i < 2; ++i)
        if (Option(i,2).Contains(x,y)) { ChangeValue(Plate,i); return; }
    }
    if (mPage == 4 && SwitchRow().Contains(x,y))
    {
      if (Option(0,DelayButtons()).Contains(x,y))
      {
        TapDelay();
      }
      else if (Option(1,DelayButtons()).Contains(x,y))
      {
        ChangeValue(Division,(int(mValues[Division])+1)%5);
        if (!mValues[Division]) ChangeValue(HostSync,0);
      }
      else if (Option(2,DelayButtons()).Contains(x,y)) ChangeValue(Trails,!mValues[Trails]);
      else if (DelayButtons()==4)
      {
        ChangeValue(HostSync,!mValues[HostSync]);
        if (!mValues[Division]) ChangeValue(Division,1);
      }
      return;
    }
    if (mPage==2 && Foot().Contains(x,y)) { ChangeValue(DeepWah,!mValues[DeepWah]); return; }
    if (mPage==4 && mValues[Division] && mValues[HostSync] && mHostTempo>0 && Row(0).Contains(x,y)) return;
    if (HasShortcuts())
      for (int i = 0; i < 5; ++i)
        if (Shortcut(i).Contains(x, y))
        {
          ChangeValue(ShortcutParam(), Shortcuts()[i]);
          return;
        }
    for (int j = 0; j < Rows(); ++j)
    {
      const auto row = Row(j);
      if (!row.Contains(x, y)) continue;
      const int i = RowParam(j);
      if (row.GetFromLeft(44).Contains(x,y)) ChangeValue(i, mValues[i] - controls[i].step);
      else if (row.GetFromRight(44).Contains(x,y)) ChangeValue(i, mValues[i] + controls[i].step);
      else { mDrag = j; Slide(x); }
      return;
    }
  }
  void OnMouseDrag(float x, float, float, float, const IMouseMod&) override
  {
    if (mPage==MidiPage) Calibrate(x);
    else if (mDrag >= 0) Slide(x);
  }
  void EndTouch() { mCalibrate = mDrag = -1; mBend.touch.store(false); }
  void OnMouseUp(float, float, const IMouseMod&) override { EndTouch(); }
  void OnTouchCancelled(float, float, const IMouseMod&) override { EndTouch(); }
  void Hide(bool hide) override
  {
    if (hide) { EndTouch(); CancelLearn(); }
    IControl::Hide(hide);
  }

  void Draw(IGraphics& g) override
  {
    using namespace DessAmpUI;
    using namespace dessamp::fx;
    const auto box = Panel();
    const bool narrow = box.W() < 410;
    g.FillRect(COLOR_BLACK.WithOpacity(.76f), mRECT);
    g.FillRoundRect(Window, box, 16);
    g.DrawRoundRect(Hairline, box, 16);
    const auto ink = Color(mPage);
    const char* groups[] = {"Pre FX", "Post FX", "MIDI", "Live"};
    for (int i = 0; i < 4; ++i)
    {
      const bool selected = i == (Pedals() ? 0 : mPage < MidiPage ? 1 : mPage==MidiPage ? 2 : 3);
      const auto area = Group(i).GetPadded(-3);
      if (selected) g.FillRoundRect(SurfaceRaised,area,8);
      g.DrawText(Text(narrow ? 13 : 15, selected ? TextPrimary : TextSecondary), groups[i],area);
    }
    g.DrawText(Text(14, TextPrimary), "Done", Done());
    if (mPage==LivePage) { DrawLive(g); return; }
    if (mPage==MidiPage) { DrawMidi(g); return; }
    constexpr const char* names[] = {dessamp::fx::controls[dessamp::fx::Tune].label,
      "Pitch","Wah","Chorus","Delay","Comp","","EQ","Reverb"};
    for (int i = 0; i < Tabs(); ++i)
    {
      const int page = TabPage(i);
      const auto cell = Tab(i).GetPadded(-2);
      const auto color = Color(page);
      const bool selected = page == mPage;
      if (selected) g.FillRoundRect(color.WithOpacity(.16f), cell, 7);
      const char* title = page == DrivePage ? "Overdrive" : page == BendPage ? "Sweep" : names[page];
      g.DrawText(Text(narrow ? 12 : 15, selected ? color : TextSecondary), title, cell.GetReducedFromBottom(5));
      if (Active(page)) g.FillRoundRect(color, cell.GetFromBottom(9).GetCentredInside(15, 3), 1.5);
      else if (mValues[Start(page)]) g.FillCircle(color, cell.MW(), cell.B-4, 2);
    }
    const bool enabled = mValues[Start()] != 0;
    const bool paused = mPage == 1 && enabled && !ResolvePedals(mValues).pitchSelected;
    const bool audible = Active(mPage);
    {
      const auto sw = Switch().GetVPadded(-6);
      g.FillRoundRect(audible ? ink : enabled ? ink.WithOpacity(.16f) : SurfaceRaised, sw, 16);
      const char* status = !mPage ? "RESET" : !enabled ? "OFF" : paused ? "PAUSED" : audible ? "ON" : "ARMED";
      g.DrawText(Text(12, audible ? Window : enabled ? ink : TextPrimary), status, sw);
    }
    const auto option = [&](int pos, int count, const char* text, bool selected) {
      DrawOption(g,Option(pos,count),text,selected);
    };
    if (mPage == DrivePage)
    {
      option(0,2,"Full",!mValues[DriveTight]);
      option(1,2,"Tight",mValues[DriveTight]);
    }
    else if (mPage == BendPage)
    {
      option(0,2,"Hold",mBendDown);
      option(1,2,"Tap",mTravel && !mBendDown);
      const auto bar = SwitchRow().GetReducedFromRight(Switch().W()+4).GetFromBottom(4);
      g.FillRoundRect(ink.WithOpacity(.23f),bar,2.f);
      if (mTravel) g.FillRoundRect(ink,bar.GetFromLeft(bar.W()*mTravel*.01f),2.f);
    }
    else if (IsExpressionPage())
    {
      option(0,2,narrow ? "Auto heel" : "Heel bypass",mValues[HeelBypass]);
      option(1,2,"Share pedal",mValues[SharedPedal]);
    }
    else if (mPage == 4)
    {
      const int n = DelayButtons();
      option(0,n,mFirstTap ? "Again" : "Tap",mFirstTap);
      option(1,n,divisions[int(mValues[Division])],mValues[Division]);
      option(2,n,"Trails",mValues[Trails]);
      if (n == 4) option(3,n,"Host",mValues[HostSync] && mValues[Division]);
    }
    else if (mPage == 3)
    {
      option(0,2,"Thick",mValues[ThickChorus]);
    }
    else if (mPage == 8)
    {
      option(0,2,"Room",!mValues[Plate]);
      option(1,2,"Plate",mValues[Plate]);
    }
    else
    {
      constexpr const char* hints[] = {"E to D    /    -2 st","","","","","Before drive","Before chorus","After cabinet"};
      const auto area = SwitchRow().GetReducedFromRight(Switch().W()+4);
      g.DrawText(Text(14, TextSecondary, EAlign::Near),hints[mPage],area);
    }
    for (int j = 0; j < Rows(); ++j)
    {
      const int i = RowParam(j);
      const auto& spec = controls[i];
      const auto row = Row(j);
      const auto track = Track(j);
      const auto top = IRECT(track.L, track.T-26, track.R, track.T-4);
      const bool synced = i == Tempo && mValues[HostSync] && mHostTempo>0;
      const double value = synced ? mHostTempo : mValues[i];
      char label[48], display[32];
      const int cc = MappedCC(i);
      if (i==Tempo) std::snprintf(label,sizeof(label),"%s  %.0f ms",synced ? "Host" : "Tap",DelayTime(mValues,mHostTempo));
      else if (cc >= 0 && !narrow) std::snprintf(label,sizeof(label),"%s   CC %d",spec.label,cc);
      else std::snprintf(label,sizeof(label),"%s",spec.label);
      std::snprintf(display, sizeof(display), spec.low < 0 ? (spec.step < 1 ? "%+.1f %s" : "%+.0f %s") : spec.step < 1 ? "%.1f %s" : "%.0f %s",
                    value, spec.unit);
      g.DrawText(Text(narrow ? 12 : 14, TextSecondary, EAlign::Near), label, top);
      g.DrawText(Text(14, TextPrimary, EAlign::Far), display, top);
      g.FillRoundRect(Hairline, track, 2);
      const float thumb = track.L + track.W()*std::clamp((value-spec.low)/(spec.high-spec.low),0.,1.);
      const float base = spec.low < 0 ? track.MW() : track.L;
      g.FillRoundRect(ink, IRECT(std::min(base, thumb), track.T, std::max(base, thumb), track.B), 2);
      g.FillCircle(ink, thumb, track.MH(), 7);
      for (int side : {0, 1})
      {
        const auto key = side ? row.GetFromRight(44) : row.GetFromLeft(44);
        g.FillRoundRect(SurfaceRaised, key.GetCentredInside(34, 34), 8);
        g.DrawText(Text(20), side ? "+" : "-", key);
      }
    }
    if (HasShortcuts())
      for (int j = 0; j < 5; ++j)
      {
        const int value = Shortcuts()[j];
        const bool selected = mValues[ShortcutParam()] == value;
        const auto cell = Shortcut(j).GetPadded(-2);
        g.FillRoundRect(selected ? ink.WithOpacity(.18f) : SurfaceRaised, cell, 7);
        char label[12];
        if (mPage == BendPage && value % 12 == 0)
          std::snprintf(label, sizeof(label), "%+d oct", value/12);
        else std::snprintf(label, sizeof(label), value ? "%+d" : "%d", value);
        g.DrawText(Text(15, selected ? ink : TextPrimary), label, cell);
      }
    if (mPage == 2) DrawOption(g,Foot(),"Low range",mValues[DeepWah]);
    else if (mPage == BendPage)
    {
      const std::string note = !enabled ? "Turn Sweep on to use Hold or Tap" :
        MappedCC(BendInput)<0 ? "Choose a Hold switch in MIDI" :
        "Hold "+CCText(BendInput)+" or press the selected live switch again";
      if (HasFooter()) g.DrawText(Text(narrow ? 12 : 13,TextSecondary),note.c_str(),Foot());
    }
    else if (mPage == DrivePage)
    {
      g.DrawText(Text(13,TextSecondary),"Tight rolls off more bass before clipping",Foot());
    }
    else if (HasFooter())
    {
      constexpr const char* foot[] = {"Shifts every string equally", "Toe reaches the chosen interval",
        "", "Stereo modulation after the cabinet", "Tap twice or choose a note value",
        "Blend retains pick attack", "Swell without cutting repeats", "Shape the sound after the cabinet",
        "Room for space, plate for sustain", "Choose a control, tap Learn, then move it"};
      const char* note = foot[mPage];
      char message[96];
      if (mPage == 4 && mValues[Division])
      {
        if (mValues[HostSync] && mHostTempo <= 0) note = "Waiting for host. Using manual tempo.";
        else note = mValues[Division]==2 ? "Dotted eighth" : mValues[Division]==4 ? "Eighth triplet"
                    : mValues[Division]==1 ? "Quarter note" : "Eighth note";
      }
      else if (mPage == 1 && mValues[SharedPedal])
      {
        std::snprintf(message,sizeof(message),"Wah switch   /   %s",CCText(WahOn).c_str());
        note = paused ? "Switch Wah off to resume Pitch." : message;
      }
      else if (mPage == 1 && enabled && !audible) note = "Move the pedal to engage.";
      g.DrawText(Text(narrow ? 12 : 13, TextSecondary), note, Foot());
    }
  }

protected:
  static constexpr int MidiPage = 9, LivePage = 10, BendPage = 11, DrivePage = 12;
#include "MidiEditor.inl"
  IRECT ConnectButton() const { return Inner().GetFromBottom(44).GetTranslated(0,-96).GetFromLeft(Inner().W()*.42f); }
  IRECT BankButton(int key) const
  {
    const auto bar = Inner().GetFromTop(48).GetTranslated(0,48);
    return key ? bar.GetFromRight(76) : bar.GetFromLeft(76);
  }
  IRECT LiveKey(int i) const
  {
    return Inner().GetFromBottom(48).GetTranslated(0,HasFooter() ? -48 : -4).SubRectHorizontal(3,i);
  }
  IRECT Tile(int i) const
  {
    return Inner().GetReducedFromTop(108).GetReducedFromBottom(HasFooter() ? 138 : 72).SubRectHorizontal(4,i);
  }
  void DrawLive(IGraphics& g)
  {
    using namespace DessAmpUI;
    using namespace dessamp::live;
    char text[96];
    const auto bar = Inner().GetFromTop(48).GetTranslated(0,48);
    std::snprintf(text,sizeof(text),"Bank %02d",mLive.bank+1);
    g.DrawText(Text(19,TextPrimary),text,bar.GetHPadded(-76));
    DrawOption(g,BankButton(0),"A+B  -",false);
    DrawOption(g,BankButton(1),"C+D  +",false);
    for (int i=0; i<4; ++i)
    {
      const auto slot = Tile(i).GetPadded(-3);
      const int pc = mLive.bank*4+i;
      const bool active = mLive.selected==pc;
      const auto ink = Color(10);
      g.FillRoundRect(active ? ink.WithOpacity(.2f) : SurfaceRaised,slot,10);
      g.DrawRoundRect(active || mStore ? ink : Hairline,slot,10);
      char letter[] = {char('A'+i),0};
      g.DrawText(Text(slot.H()>120 ? 32 : 20,active ? ink : TextPrimary),letter,slot.GetTranslated(0,-slot.H()*.25f));
      g.DrawText(Text(slot.W()<85 ? 13 : 16,TextPrimary),names[i],slot);
      std::snprintf(text,sizeof(text),mLive.stored & (1<<i) ? "PC %d *" : "PC %d",pc);
      g.DrawText(Text(12,active ? ink : TextSecondary),text,slot.GetTranslated(0,slot.H()*.25f));
    }
    if (HasFooter())
    {
      if (mLive.writeError) std::snprintf(text,sizeof(text),"Could not save this scene");
      else if (mStore) std::snprintf(text,sizeof(text),"Tap A-D to store the current sound");
      else if (mLive.last>=0) std::snprintf(text,sizeof(text),"Received PC %d   /   Bank %02d   /   %c",mLive.last,mLive.last/4+1,'A'+mLive.last%4);
      else std::snprintf(text,sizeof(text),"%s",mLocal ? "Switch banks, then press A-D" : "Scenes stay in this session");
      auto status = Inner().GetFromBottom(40).GetTranslated(0,-96);
#if defined(APP_API)
      if (mConnect && !mStore && !mLive.writeError)
      {
        DrawOption(g,ConnectButton(),"MIDI input...",mConnected==1);
        status= status.GetReducedFromLeft(ConnectButton().W()+2);
        if (mLive.last>=0) std::snprintf(text,sizeof(text),"PC %d   /   Bank %d %c",mLive.last,mLive.last/4+1,'A'+mLive.last%4);
        else std::snprintf(text,sizeof(text),mConnected<0 ? "Check MIDI input" : "Press A-D");
      }
#endif
      g.DrawText(Text(13,TextSecondary),text,status);
      const auto hint=MappedCC(dessamp::midi::SlotD)<0 ? std::string("D twice for tuner") :
        "D twice for tuner   /   Hold D with "+CCText(dessamp::midi::SlotD);
      g.DrawText(Text(12,TextSecondary),hint.c_str(),Foot());
    }
    DrawOption(g,LiveKey(0),mStore ? "Cancel" : "Store",mStore);
    DrawOption(g,LiveKey(1),"Return",mLive.canReturn);
    DrawOption(g,LiveKey(2),"Tuner",false);
  }
  inline static constexpr int starts[] = {
    dessamp::fx::Tune, dessamp::fx::PitchOn, dessamp::fx::WahOn, dessamp::fx::ChorusOn, dessamp::fx::DelayOn,
    dessamp::fx::CompOn, dessamp::fx::VolumeOn, dessamp::fx::EQOn, dessamp::fx::VerbOn, dessamp::fx::PitchCC
  };
  void CancelLearn()
  {
    if (mWaiting) mLearn(false);
    mStore = mWaiting = mResetMap = mFirstTap = false;
    mConflict=mProposed=mCalibrate=-1;
  }
  bool IsExpressionPage() const { return mPage == 1 || mPage == 2; }
  bool Active(int page) const
  {
    using namespace dessamp::fx;
    if (page == 1) return ResolvePedals(mValues).pitchSemitones != 0;
    if (page == 2) return ResolvePedals(mValues).wahActive;
    return page != MidiPage && mValues[Start(page)] != 0;
  }
  int Start(int page) const { return page == DrivePage ? int(dessamp::fx::DriveOn) : page == BendPage ? int(dessamp::fx::BendOn) : starts[page]; }
  int Start() const { return Start(mPage); }
  // Display order follows the signal path. Page numbers remain independent of it.
  inline static constexpr int kOrder[] = {DrivePage, 1, BendPage, 2, 5, 7, 3, 4, 8};
  inline static constexpr int kChain[] = {1, 2, 3, 4, 0, 5, 6, 7, 8};
  static constexpr int kCount = int(std::size(kOrder)), kSplit = 5;
  bool Pedals() const { return mPage <= 2 || mPage == DrivePage || mPage == BendPage || mPage == 5; }
  int TabPage(int i) const { return kOrder[kChain[(Pedals() ? 0 : kSplit)+i]]; }
  int Tabs() const { return Pedals() ? kSplit : kCount-kSplit; }
  int Rows() const { return Rows(mPage); }
  static int Rows(int page)
  {
    constexpr int counts[] = {1,2,2,4,4,4,1,4,4,2};
    return page == BendPage || page == DrivePage ? 3 : counts[page];
  }
  int RowParam(int j) const { return RowParam(mPage,j); }
  int RowParam(int page, int j) const
  {
    using namespace dessamp::fx;
    // Explicit editor order is independent of persistent host parameter IDs.
    const int rows[][4] = {
      {Tune}, {Pitch, Range}, {mValues[SharedPedal] ? Pitch : Wah, Resonance},
      {Rate,Depth,ChorusMix,Width}, {mValues[Division] ? Tempo : Time, Feedback, DelayMix, DelayCut},
      {Amount,Attack,Blend,Makeup}, {Volume}, {LowCut,MidFreq,MidGain,HighCut},
      {VerbMix,Decay,PreDelay,Damp}, {Heel,Toe}
    };
    if (page == DrivePage) return int(DriveGain) + j;
    constexpr int bend[] = {BendRange, BendRise, BendReturn};
    return page == BendPage ? bend[j] : rows[page][j];
  }
  static IColor Color(int i)
  {
    // A pedal, its path icon and its detail view share a color.
    const IColor colors[] = {
      DessAmpUI::Amber, {255,255,140,106}, {255,255,184,76}, {255,94,186,255},
      {255,90,248,213}, {255,174,237,147}, {255,120,209,214}, {255,146,192,255},
      {255,241,147,252}, {255,126,202,255}, {255,101,218,172}, {255,197,165,255},
      {255,255,167,84}
    };
    static_assert(std::size(colors) == DrivePage + 1);
    return colors[i];
  }
  void DrawOption(IGraphics& g, IRECT area, const char* label, bool selected) const
  {
    using namespace DessAmpUI;
    const auto ink = Color(mPage);
    const auto button = area.GetHPadded(-2).GetVPadded(-5);
    g.FillRoundRect(selected ? ink.WithOpacity(.16f) : SurfaceRaised,button,7);
    if (selected) g.DrawRoundRect(ink.WithOpacity(.5f),button,7);
    g.DrawText(Text(button.W()<98 ? 12 : 14, selected ? ink : TextSecondary), label,button);
  }
  void TapDelay()
  {
    using namespace dessamp::fx;
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const int bpm = mTap.Tap(std::chrono::duration<double>(now).count());
    mFirstTap = bpm == 0;
    if (bpm)
    {
      ChangeValue(HostSync,0);
      ChangeValue(Tempo,bpm);
      if (!mValues[Division]) ChangeValue(Division,1);
    }
    SetDirty(false);
  }
  int DelayButtons() const
  {
#if defined(APP_API)
    return 3;
#else
    return 4;
#endif
  }
  bool HasShortcuts() const { return (mPage < 2 && Panel().H() >= 278) || (mPage == BendPage && Panel().H() >= 322); }
  int ShortcutParam() const
  {
    using namespace dessamp::fx;
    return mPage == BendPage ? BendRange : mPage ? Range : Tune;
  }
  std::array<int,5> Shortcuts() const
  {
    return mPage ? std::array<int,5>{-24,-12,7,12,24} : std::array<int,5>{-12,-2,-1,0,12};
  }
  IRECT Panel() const
  {
    if (mPage==MidiPage) return mRECT.GetCentredInside(896.f,596.f);
    return mRECT.GetCentredInside(std::min(mRECT.W()-16, 580.f), std::min(mRECT.H()-12, 424.f));
  }
  IRECT Inner() const { return Panel().GetHPadded(Panel().W() < 410 ? -10 : -22); }
  IRECT Done() const { return Inner().GetFromTop(46).GetFromRight(54); }
  IRECT Group(int i) const { return Inner().GetFromTop(46).GetReducedFromRight(54).SubRectHorizontal(4,i); }
  IRECT Tab(int i) const { return Inner().GetFromTop(44).GetTranslated(0,46).SubRectHorizontal(Tabs(),i); }
  IRECT SwitchRow() const { return Inner().GetFromTop(44).GetTranslated(0,92); }
  IRECT Switch() const { return SwitchRow().GetFromRight(76); }
  IRECT Option(int i, int count) const
  {
    return SwitchRow().GetReducedFromRight(mPage == MidiPage ? 0 : Switch().W()+4).SubRectHorizontal(count,i);
  }
  bool HasFooter() const { return mPage==2 || Panel().H()>=365; }
  IRECT Foot() const { return Inner().GetFromBottom(46); }
  IRECT Body() const
  {
    return Inner().GetReducedFromTop(136).GetReducedFromBottom(HasFooter() ? 46 : 6);
  }
  IRECT Row(int i) const
  {
    const auto body = Body().GetReducedFromBottom(HasShortcuts() ? 46 : 0);
    return body.SubRectVertical(Rows(),i);
  }
  IRECT Track(int j) const { return Row(j).GetHPadded(-54).GetCentredInside(Row(j).W()-108, 4).GetTranslated(0,10); }
  IRECT Shortcut(int i) const { return Body().GetFromBottom(44).SubRectHorizontal(5,i); }
  void Slide(float x)
  {
    const int i = RowParam(mDrag);
    const auto& spec = dessamp::fx::controls[i];
    const auto track = Track(mDrag);
    ChangeValue(i, spec.low + (spec.high-spec.low)*(x-track.L)/track.W());
  }
  void ChangeValue(int i, double value)
  {
    const double v = dessamp::fx::Constrain(i, value);
    if (v != mValues[i]) { mChange(i, v); mValues[i] = v; SetDirty(false); }
  }
  dessamp::fx::BendSwitch& mBend;
  dessamp::fx::SweepMeter mMeter;
  int mTravel = 0;
  bool mBendDown = false;
  Change mChange;
  Learn mLearn;
  std::function<void(int)> mAction;
#if defined(APP_API)
  std::function<std::vector<std::string>()> mPorts;
  std::function<std::string()> mCurrentPort;
  std::function<bool(const std::string&)> mConnect;
  IPopupMenu mPortMenu;
  std::vector<std::string> mPortNames;
  int mConnected = 0;
#endif
  dessamp::live::Display mLive;
  bool mStore = false, mLocal = false;
  dessamp::fx::TapTempo mTap;
  double mHostTempo = 0;
  bool mWaiting = false, mFirstTap = false;
  int mPage = DrivePage, mDrag = -1;
  dessamp::fx::Settings mValues = dessamp::fx::Defaults();
};
