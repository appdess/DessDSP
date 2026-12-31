#include "../Pedalboard.h"
#include "../LivePedals.h"

#include <cassert>
#include <cstdlib>
#include <iostream>
#include <new>
#include <set>

using namespace dessamp::fx;
static bool renderThread = false;
void* operator new(std::size_t n)
{
  assert(!renderThread);
  if (auto* ptr = std::malloc(n)) return ptr;
  throw std::bad_alloc();
}
void operator delete(void* ptr) noexcept { std::free(ptr); }
void operator delete(void* ptr, std::size_t) noexcept { std::free(ptr); }

static std::vector<double> Render(double sr, const Settings& values, std::vector<double> x, int block = 64)
{
  Board board;
  board.Prepare(sr);
  renderThread = true;
  for (int i = 0; i < int(x.size()); i += block)
  {
    board.Begin(values);
    const auto n = std::min(int(x.size()) - i, block);
    board.Pre(x.data()+i, n);
    board.Post<double>(x.data()+i, nullptr, n);
  }
  renderThread = false;
  return x;
}

static std::vector<double> Tone(int rate, double hz)
{
  std::vector<double> x(rate);
  for (int i = 0; i < rate; ++i) x[i] = .15 * std::sin(i * 6.283185307179586 * hz / rate);
  return x;
}

static double Level(const std::vector<double>& x, int sr, double hz)
{
  double u = 0, v = 0;
  for (int i = sr/4; i < int(x.size()); ++i)
  {
    const double phase = i * 6.283185307179586 * hz / sr;
    u += x[i] * std::cos(phase);
    v += x[i] * std::sin(phase);
  }
  return std::hypot(u,v) * 2 / (x.size() - sr/4);
}

static void TestExpressionRouting(int sr, const std::vector<double>& x)
{
  auto s = Defaults();
  assert(s[HeelBypass] && !s[SharedPedal] && !s[Pitch] && !s[Wah]);
  const auto setCC = [&](int number, int data) {
    const int i = MidiIndex(number);
    assert(i >= 0);
    s[i] = MidiValue(i, data);
  };
  setCC(21, 127);
  setCC(23, 127);
  assert(Render(sr, s, x) == x);
  setCC(4, 1);
  setCC(11, 1);
  assert(Render(sr, s, x) == x);
  setCC(4, 2);
  setCC(11, 2);
  assert(ResolvePedals(s).pitchSemitones > 0 && ResolvePedals(s).wahActive);
  setCC(11, 83);
  setCC(15, 127);
  setCC(4, 0);
  assert(Render(sr, s, x) == x);
  setCC(20, 53);
  auto d = Defaults();
  d[Tune] = -2;
  assert(Render(sr, s, x) == Render(sr, d, x));
  setCC(20, 64);
  setCC(4, 127);
  auto reference = Defaults();
  reference[WahOn] = 1;
  reference[Wah] = 100;
  assert(Render(sr, s, x) == Render(sr, reference, x));
  setCC(23, 0);
  assert(Level(Render(sr, s, x), sr, 220) > .13);
  setCC(21, 0);
  assert(Render(sr, s, x) == x);
  setCC(23, 127);
  setCC(15, 0);
  assert(ResolvePedals(s).wahPosition == MidiValue(Wah, 83));

  // Exercise an actual moving pedal and let the short bypass ramp finish.
  for (int which : {Pitch, Wah})
  {
    Board b;
    b.Prepare(sr);
    s = Defaults();
    s[which == Pitch ? PitchOn : WahOn] = 1;
    auto y = x;
    const int start = sr / 4, stop = 2 * start;
    renderThread = true;
    b.Begin(s); b.Pre(y.data(), start);
    s[which] = 100;
    b.Begin(s); b.Pre(y.data()+start, start);
    s[which] = 0;
    b.Begin(s); b.Pre(y.data()+stop, sr-stop);
    renderThread = false;
    assert(std::equal(y.begin(), y.begin()+start, x.begin()));
    assert(!std::equal(y.begin()+start, y.begin()+stop, x.begin()+start));
    const int dry = stop + sr/12;
    assert(std::equal(y.begin()+dry, y.end(), x.begin()+dry));
  }
}

static void TestToneAndSpace(int sr, const std::vector<double>& x)
{
  const auto energy = [](const std::vector<double>& v, int start, int end) {
    double sum = 0;
    for (int i = start; i < end; ++i) sum += v[i]*v[i];
    return std::sqrt(sum / (end-start));
  };
  auto s = Defaults();
  s[VolumeOn] = 1;
  assert(Render(sr,s,x) == x);
  s[Volume] = 0;
  assert(Render(sr,s,x) == std::vector<double>(sr));
  s[Volume] = 50;
  assert(std::abs(Level(Render(sr,s,x),sr,110)-.075)<1.e-5);

  s = Defaults();
  s[CompOn] = 1; s[Amount] = s[Blend] = 100;
  const auto soft = Render(sr,s,x);
  assert(Level(soft,sr,110)<.05);
  s[Blend] = 0;
  assert(Render(sr,s,x) == x);
  s = Defaults(); s[EQOn] = 1; s[LowCut] = 200; s[HighCut] = 3000;
  for (int f : {50, 9000}) assert(Level(Render(sr,s,Tone(sr,f)),sr,f)<.025);
  s[MidFreq] = 1000;
  s[MidGain] = 6;
  const auto mid = Tone(sr,1000);
  assert(Level(Render(sr,s,mid),sr,1000)>.28);
  s[MidGain] = -6;
  assert(Level(Render(sr,s,mid),sr,1000)<.08);

  std::vector<double> impulse(sr*3);
  impulse[0] = 1;
  s = Defaults(); s[VerbOn] = 1; s[VerbMix] = 100; s[PreDelay] = 50;
  const auto room = Render(sr,s,impulse);
  assert(energy(room,0,sr/20) == 0);
  assert(energy(room,sr/20,sr/4)>.0005);
  assert(energy(room,sr/4,sr/2)>20*energy(room,sr*2,sr*3));
  assert(Render(sr,s,impulse,257) == room);
  s[Plate] = 1;
  assert(Render(sr,s,impulse) != room);
  Board board;
  board.Prepare(sr);
  board.Begin(s);
  auto l=impulse, r=impulse;
  board.Post(l.data(),r.data(),sr);
  assert(l != r);
  s = Defaults(); s[ChorusOn] = 1; s[Width] = 0;
  board.Reset(); board.Begin(s);
  l = r = x;
  board.Post(l.data(),r.data(),sr);
  assert(l == r);
  s[ThickChorus] = 1;
  assert(Render(sr,s,x) != l);

  s = Defaults(); s[DelayOn] = 1; s[Division] = 2; s[DelayMix] = 100;
  assert(DelayTime(s) == 375 && DelayTime(s,90) == 375);
  s[HostSync] = 1;
  assert(DelayTime(s,90) == 500 && DelayTime(s) == 375);
  board.Reset(); board.Begin(s,90);
  auto ping = impulse;
  board.Post<double>(ping.data(),nullptr,sr);
  assert(ping[sr/2]==1);
  // Switching off should allow the previous impulse through exactly once
  // with trails, and must never feed a fresh note into the echo.
  for (int trails : {0,1})
  {
    s[Trails]=trails; s[DelayOn]=1; s[Feedback]=0;
    board.Reset(); board.Begin(s,90);
    ping=impulse;
    board.Post<double>(ping.data(),nullptr,sr/4);
    s[DelayOn]=0; board.Begin(s,90);
    ping[sr/3] = 1;
    board.Post<double>(ping.data()+sr/4,nullptr,sr*2);
    assert(ping[sr/2] == trails);
    assert(ping[sr/3+sr/2] == 0);
    assert(!board.PostActive());
  }
  // A single repeat and the dry transient have constant combined energy. The
  // repeat inherits the same wet level whether the switch stays on or trails.
  s=Defaults(); s[DelayOn]=1; s[Time]=200; s[Feedback]=0; s[DelayMix]=25;
  const auto echo=Render(sr,s,impulse);
  assert(std::abs(echo[0]*echo[0]+echo[sr/5]*echo[sr/5]-1.)<1.e-10);
  s[Trails]=1;
  board.Reset(); board.Begin(s);
  ping=impulse;
  board.Post<double>(ping.data(),nullptr,sr/10);
  s[DelayOn]=0; board.Begin(s);
  board.Post<double>(ping.data()+sr/10,nullptr,sr);
  assert(std::abs(ping[sr/5]-echo[sr/5])<1.e-10);

  // A new delay time changes which echo is heard, never the pitch of the buffer.
  auto stepTest = [&](int block) {
    auto signal = Tone(sr,880);
    signal.resize(2*sr);
    std::copy_n(signal.begin(),sr,signal.begin()+sr);
    s=Defaults(); s[DelayOn]=1; s[Time]=400; s[Feedback]=0; s[DelayMix]=100;
    board.Reset(); board.Begin(s);
    board.Post<double>(signal.data(),nullptr,sr);
    s[Time]=237;
    renderThread=true;
    for (int offset=sr; offset<2*sr; offset+=block)
    {
      board.Begin(s);
      board.Post<double>(signal.data()+offset,nullptr,std::min(block,2*sr-offset));
    }
    renderThread=false;
    double initial=0, settled=0;
    for (int j=sr;j<2*sr;++j)
    {
      double& peak=j<sr+sr/10 ? initial : settled;
      peak=std::max(peak,std::abs(signal[j]-signal[j-1]));
    }
    assert(settled>0 && initial<1.05*settled);
    return signal;
  };
  assert(stepTest(23)==stepTest(257));

  for(double mix : {0.,.18,.3,.5,.75,1.})
  {
    const double d=EqualPower(1.,0.,mix), w=EqualPower(0.,1.,mix);
    assert(std::abs(d*d+w*w-1.)<1e-12);
  }
  ToneEQ response;
  response.Configure(sr,75,1200,7.5,7500);
  response.Clear();
  for (double hz : {45., 350., 1200., 7000.})
  {
    double measured=0, input=0;
    for(int j=0;j<sr;++j)
    {
      const double a=std::sin(6.283185307179586*hz*j/sr);
      const double b=response.Tick(0,a);
      if(j>=sr/2){ measured+=b*b; input+=a*a; }
    }
    assert(std::abs(response.Magnitude(sr,hz)-std::sqrt(measured/input))<1.e-6);
  }
  std::cout << sr << " Hz: volume, compression, EQ, room, plate, width, host sync and trails passed\n";
}

static void TestMapping()
{
  auto s = Defaults();
  auto read = [&](int i){ return s[i]; };
  assert(Route(80,read)==TapInput && Route(7,read)==Volume);
  assert(AvailableCC(PitchCC,1,s) && !AvailableCC(PitchCC,11,s));
  assert(!AvailableCC(PitchCC,120,s) && !AvailableCC(PitchCC,29,s));
  s[PitchCC]=1;
  assert(Route(1,read)==Pitch && Route(4,read)==-1 && AssignedCC(Pitch,s)==1);
  assert(CalibratedPosition(11,11,101,false)==0);
  assert(CalibratedPosition(56,11,101,true)==50);
  assert(CalibratedPosition(120,11,101,true)==0);
  assert(!MidiEditsPreset(Changes{1} << Volume,true));
  assert(MidiEditsPreset(Changes{1} << VerbMix,true));
  TapTempo t;
  assert(t.Tap(0)==0 && t.Tap(.5)==120 && t.Tap(.52)==0 && t.Tap(1.5)==60);
  assert(t.Tap(8)==0 && t.Tap(8.25)==240);
}

static void TestFoot()
{
  using namespace dessamp::live;
  FootInput f;
  for (int pc=0; pc<128; ++pc)
  {
    f.program.store(pc);
    assert(f.TakeProgram(0)==pc && f.TakeProgram(3)==-1);
  }
  for (int i=0; i<4; ++i)
  {
    assert(f.Control(85+i,127,1));
    assert(f.Control(85+i,0,1.1));
    assert(f.TakeProgram(3)==12+i);
  }
  assert(f.Control(88,127,5));
  assert(!f.TakeTuner(5.5) && f.TakeProgram(1)==-1);
  assert(f.TakeTuner(5.7) && !f.TakeTuner(6.5));
  f.Control(88,0,8);
  assert(!f.TakeTuner(8.01) && f.TakeProgram(1)==-1);
  f.Control(88,127,9); f.Control(88,0,10);
  assert(f.TakeTuner(10.02) && f.TakeProgram(1)==-1);
  f.Control(89,127,12); f.Control(89,127,12.1);
  assert(f.direction.exchange(0)==-1);
  f.Control(90,127,13);
  assert(f.direction.exchange(0)==1);
  assert(!AvailableCC(PitchCC,88,Defaults()));
  std::cout << "128 program slots, A-D switches, bank step, short D and held D passed\n";
}

int main()
{
  TestFoot();
  TestMapping();
  std::set<int> numbers;
  for (int i = 0; i < Count; ++i)
  {
    if (controls[i].cc < 0) continue;
    assert(numbers.insert(controls[i].cc).second);
    assert(MidiIndex(controls[i].cc) == i);
    assert(MidiValue(i, 0) == controls[i].low && MidiValue(i, 127) == controls[i].high);
  }
  assert(MidiIndex(119) == -1 && MidiValue(Tune, 64) == 0 && MidiValue(Tune, 53) == -2);
  assert(MidiValue(PitchOn, 63) == 0 && MidiValue(PitchOn, 64) == 1);
  const unsigned travel = (1U << Wah) | (1U << Pitch);
  assert(!MidiEditsPreset(travel, false));
  assert(!MidiEditsPreset(travel | (1U << WahOn), true));
  assert(MidiEditsPreset(travel | (1U << WahOn), false));
  assert(MidiEditsPreset(travel | (1U << SharedPedal), true));
  assert(MidiEditsPreset(travel | (1U << Range), true));

  for (int sr : {44100, 48000, 96000})
  {
    auto x = Tone(sr, 110);
    TestExpressionRouting(sr, x);
    TestToneAndSpace(sr,x);
    auto s = Defaults();
    assert(Render(sr, s, x) == x);
    for (int i = -12; i <= 12; ++i)
    {
      s[Tune] = i;
      const auto y = Render(sr, s, x);
      const double f = 110 * std::exp2(i / 12.);
      assert(Level(y, sr, f) > .13);
      if (i) assert(Level(y, sr, 110) < .02);
    }
    s = Defaults();
    s[PitchOn] = 1;
    s[Range] = 24;
    for (double position : {0, 25, 50, 75, 100})
    {
      s[Pitch] = position;
      assert(Level(Render(sr,s,x), sr, 110*std::exp2(position*.02)) > .13);
    }
    s[Tune] = -2;
    assert(Level(Render(sr, s, x), sr, 110*std::exp2(22./12)) > .13);
    s = Defaults();
    s[WahOn] = 1;
    s[HeelBypass] = 0; // Classic fixed wah, including the darkest position.
    auto bass = Tone(sr,330), treble = Tone(sr,2300);
    s[Wah] = 0;
    const auto bottom = Render(sr,s,bass), dull = Render(sr,s,treble);
    s[Wah] = 100;
    assert(Level(bottom,sr,330) > 3*Level(Render(sr,s,bass),sr,330));
    assert(Level(Render(sr,s,treble),sr,2300) > 3*Level(dull,sr,2300));

    s = Defaults();
    s[DelayOn] = 1; s[Time] = 200; s[DelayMix] = 100; s[Feedback] = 50;
    std::vector<double> impulse(sr);
    impulse[0] = 1;
    const auto echoes = Render(sr,s,impulse);
    assert(echoes[sr/5] == 1 && echoes[2*sr/5] > .1 && echoes[3*sr/5] < echoes[2*sr/5]);
    assert(std::all_of(echoes.begin(), echoes.begin()+sr/5, [](double v){return v == 0;}));
    s[ChorusOn] = 1; s[WahOn] = 1; s[Tune] = -2;
    s[PitchOn] = 1; s[Pitch] = 79;
    assert(Render(sr, s, x, 1) == Render(sr, s, x, 257));
    Board board;
    board.Prepare(sr);
    s = Defaults(); s[ChorusOn] = 1;
    board.Begin(s);
    auto l = x, r = x;
    board.Post(l.data(),r.data(),sr);
    assert(l != x && l != r && r != x);
    // Stress all bypass edges, simultaneous pitch extremes and max repeats.
    s[Feedback] = 85; s[DelayMix] = 100;
    for (int j = 0; j < 8000; ++j)
    {
      s[WahOn] = s[ChorusOn] = s[DelayOn] = s[PitchOn] = (j/233)%2;
      s[EQOn] = s[VerbOn] = s[CompOn] = (j/197)%2;
      s[DeepWah] = s[ThickChorus] = s[Plate] = (j/173)%2;
      s[Wah] = s[Pitch] = j%101;
      s[Tune] = j%25-12;
      s[Range] = j%2 ? 24 : -24;
      s[Time] = j%2 ? 1200 : 30;
      board.Begin(s);
      std::copy_n(x.data()+j%1000, 64, l.data());
      board.Pre(l.data(),64);
      std::copy_n(l.data(),64,r.data());
      board.Post(l.data(),r.data(),64);
      for (int k = 0; k < 64; ++k)
        assert(std::abs(l[k]) < 8 && std::abs(r[k]) < 8);
    }
    board.Reset();
    board.Begin(Defaults());
    assert(Render(sr,Defaults(),x) == x);
    std::cout << sr << " Hz: tune, pitch, wah, chorus, delay, shared expression and heel bypass passed\n";
  }
}
