// Included in DessAmpFXPanel. The map belongs to the player, not the editor.
dessamp::midi::Map& mMappings;
unsigned mMappingRevision = 0;
int mTarget = dessamp::midi::Index(dessamp::fx::Pitch);
int mProposed = -1, mConflict = -1, mCalibrate = -1;
bool mResetMap = false;

int MappedCC(int id) const
{
  return mMappings.effective(id,[this](int p){return mValues[p];});
}
std::string CCText(int id) const
{
  const auto cc=MappedCC(id);
  return cc<0 ? "Unassigned" : "CC "+std::to_string(cc);
}
void StoreMap(const dessamp::midi::State& state)
{
  mMappings.restore(state);
  mLearn(false);
  SetDirty(false);
}
void Assign(int cc, bool replace=false)
{
  namespace m=dessamp::midi;
  if (cc < -1 || cc>=120) return;
  auto state=mMappings.save();
  mProposed=-1;
  mConflict=-1;
  mWaiting=mResetMap=false;
  if (cc>=0) for (int i=0; i<m::N; ++i)
  {
    if (i==mTarget || mMappings.cc(i,[this](int p){return mValues[p];})!=cc) continue;
    if (!replace)
    {
      mProposed=cc;
      mConflict=i;
      SetDirty(false);
      return;
    }
    state[i+1]=m::Off;
  }
  const int param=dessamp::fx::Assignment(m::targets[mTarget].id);
  if (param>=0 && cc>=0) ChangeValue(param,cc);
  const int value=cc<0 ? m::Off : param>=0 || m::DefaultCC(mTarget)==cc ? m::Inherit : cc;
  state[mTarget+1]=(state[mTarget+1]&m::Toggle) | value;
  StoreMap(state);
}
void SelectTarget(int i)
{
  CancelLearn();
  mTarget=i;
  SetDirty(false);
}
void OpenMidiFor(int page)
{
  const int id=Start(page);
  const int i=dessamp::midi::Index(id);
  if (i>=0 && dessamp::midi::targets[i].page!=dessamp::midi::targets[mTarget].page) SelectTarget(i);
}
IRECT MidiArea() const { return Inner().GetReducedFromTop(84).GetReducedFromBottom(64); }
IRECT MidiBanks() const { return MidiArea().GetFromLeft(158); }
IRECT Targets() const { return MidiArea().GetReducedFromLeft(178).GetFromLeft(222); }
IRECT MidiSide() const { return MidiArea().GetReducedFromLeft(424); }
IRECT MidiRow(int row) const { return Targets().GetFromTop(32).GetTranslated(0,32*row); }
IRECT EditBar(float y, float h=44) const { return MidiSide().GetFromTop(h).GetTranslated(0,y).GetHPadded(-18); }
IRECT MidiChannel() const { return Inner().GetFromBottom(58).GetFromLeft(258); }
IRECT PortButton() const { return Inner().GetFromBottom(54).GetReducedFromLeft(270).GetReducedFromRight(190); }
IRECT ResetMap() const { return Inner().GetFromBottom(54).GetFromRight(166); }
IRECT CalSlider(int i) const { return EditBar(341,77).SubRectVertical(2,i); }
void Calibrate(float x)
{
  if (mCalibrate<0) return;
  const auto area=CalSlider(mCalibrate).GetHPadded(-76);
  const int id=mCalibrate ? dessamp::fx::Toe : dessamp::fx::Heel;
  const auto& spec=dessamp::fx::controls[id];
  ChangeValue(id,spec.low+(spec.high-spec.low)*(x-area.L)/area.W());
}
void MidiClick(float x,float y)
{
  namespace m=dessamp::midi;
  using namespace dessamp::fx;
  const auto& t=m::targets[mTarget];
  int row=0;
  for (int i=0; i<m::N; ++i)
  {
    if (MidiBanks().SubRectVertical(m::Banks,m::targets[i].page).Contains(x,y)) { SelectTarget(i);return; }
    if (m::targets[i].page==t.page && MidiRow(row++).Contains(x,y)) { SelectTarget(i);return; }
  }
  if (ResetMap().Contains(x,y))
  {
    const bool reset=mResetMap;
    CancelLearn();
    if (reset)
    {
      for (int i=PitchCC; i<=Invert; ++i) ChangeValue(i,controls[i].initial);
      StoreMap(m::Factory());
    }
    else mResetMap=true;
    SetDirty(false);
    return;
  }
  mResetMap=false;
#if defined(APP_API)
  if (mConnect && !mResetMap && PortButton().Contains(x,y)) { SelectInput(PortButton()); return; }
#endif
  if (MidiChannel().Contains(x,y))
  {
    CancelLearn();
    auto state=mMappings.save();
    state[0]=(state[0]+(x<MidiChannel().MW()?16:1))%17;
    StoreMap(state);
  }
  else if (EditBar(46,68).Contains(x,y))
  {
    const int cc=mProposed>=0 ? mProposed : MappedCC(t.id);
    CancelLearn();
    const int step=x<EditBar(46).MW()?-1:1;
    Assign(cc<0 ? (step<0?119:0) : (cc+120+step)%120);
  }
  else if (EditBar(125).Contains(x,y))
  {
    const bool left=x<EditBar(125).MW();
    if (mConflict>=0)
    {
      if (left) Assign(mProposed,true);
      else CancelLearn();
    }
    else if (left)
    {
      mWaiting=!mWaiting;
      mLearn(mWaiting);
    }
    else { CancelLearn(); Assign(-1); }
  }
  else if (m::Switch(mTarget) && EditBar(220).Contains(x,y))
  {
    CancelLearn();
    auto state=mMappings.save();
    const bool toggle=x>=EditBar(220).MW();
    state[mTarget+1]=(state[mTarget+1]&~m::Toggle) | (toggle ? m::Toggle : 0);
    StoreMap(state);
  }
  else if ((t.id==Volume || t.id==VolumeOn) && EditBar(268).Contains(x,y))
    ChangeValue(VolumeOn,!mValues[VolumeOn]);
  else if (EditBar(303,35).GetFromRight(122).Contains(x,y))
    ChangeValue(Invert,!mValues[Invert]);
  else for (int i=0; i<2; ++i) if (CalSlider(i).Contains(x,y))
  {
    mCalibrate=i;
    Calibrate(x);
    break;
  }
  SetDirty(false);
}
void DrawMidi(IGraphics& g)
{
  namespace m=dessamp::midi;
  using namespace DessAmpUI;
  using namespace dessamp::fx;
  const auto& t=m::targets[mTarget];
  const auto ink=Color(MidiPage);
  const auto header=[&](IRECT area,const char* text) {
    g.DrawText(Text(12,TextSecondary,EAlign::Near),text,area.GetFromTop(32).GetTranslated(10,-34));
  };
  auto rule=[&](float y) { g.DrawLine(Hairline,Inner().L,y,Inner().R,y); };
  rule(Inner().T+46);
  rule(Inner().B-58);
  header(MidiBanks(),"SECTION");
  header(Targets(),"CONTROL");
  header(MidiSide(),"ASSIGNMENT");
  for (int i=0; i<m::Banks; ++i)
  {
    const auto r=MidiBanks().SubRectVertical(m::Banks,i).GetVPadded(-1);
    const bool selected=i==t.page;
    if (selected) g.FillRoundRect(SurfaceRaised,r,5);
    g.DrawText(Text(15,selected ? TextPrimary : TextSecondary,EAlign::Near),m::bankNames[i],r.GetHPadded(-10));
  }
  int row=0;
  for (int i=0; i<m::N; ++i) if (m::targets[i].page==t.page)
  {
    const auto r=MidiRow(row++).GetVPadded(-1);
    const bool selected=i==mTarget;
    if (selected) g.FillRoundRect(ink.WithOpacity(.13f),r,5);
    const int c=MappedCC(m::targets[i].id);
    const auto cc=c<0 ? "·" : "CC "+std::to_string(c);
    g.DrawText(Text(14,selected ? ink : TextPrimary,EAlign::Near),m::targets[i].label,r.GetHPadded(-10));
    g.DrawText(Text(13,selected ? ink : TextSecondary,EAlign::Far),cc.c_str(),r.GetHPadded(-10));
  }
  g.FillRoundRect(Surface,MidiSide(),10);
  const int number=mProposed>=0 ? mProposed : MappedCC(t.id);
  const auto text=std::string(m::bankNames[t.page])+"   /   "+t.label;
  g.DrawText(Text(16,TextPrimary),text.c_str(),EditBar(6));
  const auto slider=EditBar(46,68);
  const auto value=number<0 ? "Unassigned" : "CC "+std::to_string(number);
  g.DrawText(Text(number<0 ? 23 : 38,mConflict>=0?MorphBrit:ink),value.c_str(),slider);
  DrawOption(g,slider.GetFromLeft(54),"-",false);
  DrawOption(g,slider.GetFromRight(54),"+",false);
  auto key=[&](int y,int n,const char* label,bool on) { DrawOption(g,EditBar(y).SubRectHorizontal(2,n),label,on); };
  key(125,0,mWaiting?"Cancel learn":mConflict>=0?"Reassign":"Learn",mWaiting || mConflict>=0);
  key(125,1,mConflict>=0?"Keep existing":"Clear",false);
  char status[120]{};
  if (mConflict>=0)
  {
    const auto& used=m::targets[mConflict];
    std::snprintf(status,sizeof(status),"In use by %s / %s",m::bankNames[used.page],used.label);
  }
  else if (mWaiting) std::snprintf(status,sizeof(status),"Move the controller or press the switch.");
  else if (t.id==Wah && mValues[SharedPedal]) std::snprintf(status,sizeof(status),"Shared mode follows the Pitch expression pedal.");
  else if (t.id==BendInput) std::snprintf(status,sizeof(status),"Hold to sweep. Release to return.");
  else if (t.id>=m::SlotA && t.id<=m::Tuner) std::snprintf(status,sizeof(status),"Use a momentary footswitch with press and release.");
  else if (m::Switch(mTarget))
    std::snprintf(status,sizeof(status),"%s",mMappings.toggle(mTarget) ? "Each press changes the switch once." : "Off below 64. On at 64 or above.");
  else std::snprintf(status,sizeof(status),"Use + or - to set a CC manually.");
  g.DrawText(Text(14,mConflict>=0?MorphBrit:TextSecondary),status,EditBar(169,40));
  if (m::Switch(mTarget))
  {
    key(220,0,"Follow value",!mMappings.toggle(mTarget));
    key(220,1,"Toggle on press",mMappings.toggle(mTarget));
  }
  if (t.id==Volume || t.id==VolumeOn)
    DrawOption(g,EditBar(268),mValues[VolumeOn]?"Swell on":"Swell off",mValues[VolumeOn]);
  g.DrawText(Text(12,TextSecondary,EAlign::Near),"EXPRESSION TRAVEL",EditBar(303,35));
  DrawOption(g,EditBar(303,35).GetFromRight(122),"Invert",mValues[Invert]);
  for (int i=0; i<2; ++i)
  {
    const auto r=CalSlider(i);
    const auto line=r.GetCentredInside(r.W()-152,3);
    const int value=int(mValues[i?Toe:Heel]);
    const double end=line.L+line.W()*(value-(i?64:0))/63.;
    g.DrawText(Text(13,TextPrimary,EAlign::Near),i?"Toe":"Heel",r);
    g.DrawText(Text(13,TextPrimary,EAlign::Far),std::to_string(value).c_str(),r);
    g.FillRoundRect(Hairline,line,1.5);
    g.FillRoundRect(ink,IRECT(line.L,line.T,end,line.B),1.5);
    g.FillCircle(ink,end,line.MH(),5);
  }
  const int c=mMappings.channel();
  const auto channel=c ? "Channel "+std::to_string(c) : "All channels";
  const auto input=MidiChannel().GetVPadded(-7);
  g.DrawText(Text(14,TextPrimary),channel.c_str(),input);
  DrawOption(g,input.GetFromLeft(48),"-",false);
  DrawOption(g,input.GetFromRight(48),"+",false);
#if defined(APP_API)
  if (mConnect && !mResetMap)
  {
    const auto port=PortButton().GetPadded(-6);
    g.FillRoundRect(SurfaceRaised,port,7);
    const auto title=mConnected<0 ? "Input unavailable. Choose a port." : "MIDI input   /   "+mCurrentPort();
    DrawFittedLabel(g,Text(14,TextPrimary),title,port.GetHPadded(-12));
  }
  else
#endif
  g.DrawText(Text(13,TextSecondary),mResetMap ? "Press again to restore every MIDI assignment." : "MIDI settings stay with your rig.",
             Inner().GetFromBottom(58).GetReducedFromLeft(261).GetReducedFromRight(169));
  DrawOption(g,ResetMap().GetVPadded(-5),mResetMap?"Confirm reset":"Reset MIDI",mResetMap);
}
