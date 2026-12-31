#include "../CabinetCuts.h"
#include "../MidiMap.h"

#include <cassert>
#include <complex>
#include <iostream>
#include <set>

using dessamp::cabinet::Cuts;
namespace fx = dessamp::fx;
namespace m = dessamp::midi;
constexpr double tau=6.283185307179586;

static void routing()
{
  m::Map map;
  auto s=fx::Defaults();
  const auto read=[&](int i) {return s[i];};
  const auto routed=[&](int cc) {
    const auto i=map.route(cc,read);
    return i<0 ? -1 : m::targets[i].id;
  };
  std::set<int> ids,numbers;
  for (int i=0; i<m::N; ++i)
  {
    auto t=m::targets[i];
    assert(m::Index(t.id)==i && ids.insert(t.id).second);
    const int cc=map.cc(i,read);
    if (cc>=0) assert(numbers.insert(cc).second && routed(cc)==t.id);
    // Every assignment can be moved to an uncommon CC, cleared, then reset.
    auto state=map.save();
    state[i+1]=119;
    map.restore(state);
    assert(routed(119)==t.id);
    if (cc>=0) assert(routed(cc)==-1);
    state[i+1]=m::Off;
    map.restore(state);
    assert(map.effective(t.id,read)==-1 && routed(119)==-1);
    map.restore(m::Factory());
  }
  for (int i=0; i<fx::Mounted; ++i)
    if (i<fx::PitchCC || i>fx::Invert) assert(ids.count(i));
  for (int cc=120; cc<=127; ++cc) assert(routed(cc)==-1);
  assert(!m::Switch(m::Index(fx::DriveGain)) && m::Switch(m::Index(fx::DriveOn)));
  assert(routed(70)==fx::DriveOn && routed(82)==fx::BendInput);
  s[fx::PitchCC]=70;assert(routed(70)==fx::Pitch);
  s[fx::PitchCC]=82;assert(routed(82)==fx::Pitch);
  s[fx::PitchCC]=29;assert(routed(29)==fx::DelayOn);
  s[fx::PitchCC]=4;
  auto state=map.save();
  state[0]=16;
  state[m::Index(fx::DriveOn)+1]=1|m::Toggle;
  map.restore(state);
  assert(routed(70)<0 && routed(1)==fx::DriveOn && map.toggle(m::Index(fx::DriveOn)));
  assert(!map.listens(0) && map.listens(15));
  state[0]=17;assert(!m::Valid(state));map.restore(state);assert(map.channel()==16);
  state[0]=16;
  state[m::Index(m::LowHz)+1]=m::Toggle|4;
  assert(!m::Valid(state));
  state[m::Index(m::LowHz)+1]=127;assert(!m::Valid(state));
  m::Edges keys;
  assert(keys.rising(6,127));assert(!keys.rising(6,127));
  assert(!keys.rising(6,63));assert(keys.rising(6,64));
  std::cout << m::N << " destinations, " << numbers.size()
            << " default CCs, collision, channel, clear, toggle and malformed mapping tests passed.\n";
}

static void filter(int rate)
{
  double worst=0.;
  for (const Cuts::Settings p : {
       Cuts::Settings{true,false,80,9000}, Cuts::Settings{false,true,80,9000},
       Cuts::Settings{true,true,20,20000}, Cuts::Settings{true,true,500,2000},
       Cuts::Settings{true,true,127,7550}})
  {
    std::vector<double> impulse(rate/2);
    impulse[0]=1.;
    Cuts f;
    f.process(impulse.data(),int(impulse.size()),rate,p);
    for (double hz : {20.,39.,80.,127.,250.,500.,1000.,2000.,4500.,7550.,9000.,12000.,18000.,20000.})
    {
      if (hz>rate*.475) continue;
      const auto step=std::polar(1.,-tau*hz/rate);
      std::complex<double> sum=0.;
      for (auto i=impulse.rbegin(); i!=impulse.rend(); ++i) sum=*i+sum*step;
      const double db=20.*std::log10(std::abs(sum));
      assert(std::isfinite(db));
      worst=std::max(worst,std::abs(Cuts::responseDB(rate,hz,p)-db));
      if ((hz==80. && p.low && !p.high) || (hz==9000. && p.high && !p.low))
        assert(std::abs(db+3.01029995664)<.00001);
    }
  }
  assert(worst<.00001);
  Cuts f;
  std::vector<float> raw(rate);
  for (int j=0; j<rate; ++j) raw[j]=float(.21*std::sin(tau*200*j/rate));
  auto x=raw;
  f.process(x.data(),int(x.size()),rate,{});
  assert(x==raw);
  for (int i=0; i<rate; i+=19)
  {
    Cuts::Settings p{bool(i&2),bool(i&1),i&8?500.:20.,i&4?2000.:20000.};
    f.process(x.data()+i,std::min(19,rate-i),rate,p);
  }
  for (auto y : x) assert(std::isfinite(y) && std::abs(y)<1.f);
  x=raw;
  f.process(x.data(),rate,rate,{});
  assert(std::equal(raw.begin()+rate/4,raw.end(),x.begin()+rate/4));
  std::cout << rate << " Hz. Largest graph vs impulse error " << worst << " dB. Bypass exact.\n";
}

static void pedal(int rate)
{
  const auto level=[&](double hz,double tight,double tone,double drive,double volume,bool on) {
    fx::Board b;b.Prepare(rate);
    auto s=fx::Defaults();
    s[fx::DriveOn]=on;s[fx::DriveTight]=tight;s[fx::DriveTone]=tone;
    s[fx::DriveGain]=drive;s[fx::DriveLevel]=volume;
    std::vector<double> x(rate/8);
    for (int i=0; i<int(x.size()); ++i) x[i]=.056*std::sin(tau*i*hz/rate);
    auto y=x;
    b.Begin(s);b.Pre(y.data(),int(y.size()));
    if (!on) assert(x==y);
    double e=0.;
    for (int i=rate/20; i<int(y.size()); ++i)
    {
      assert(std::isfinite(y[i]) && std::abs(y[i])<1.6);
      e+=y[i]*y[i];
    }
    return std::sqrt(e/y.size());
  };
  auto tight=level(100,1,5,1,6.5,true);
  auto full=level(100,0,5,1,6.5,true);
  auto treble=level(4000,1,10,1,6.5,true);
  auto dark=level(4000,1,0,1,6.5,true);
  assert(full>1.3*tight && treble>1.35*dark);
  assert(level(500,1,5,10,6.5,true)>level(500,1,5,0,6.5,true)*1.5);
  assert(level(500,1,5,10,0,true)<1.e-10);
  assert(level(500,1,5,10,10,false)>0);
  std::cout << "Tight at 100 Hz " << 20.*std::log10(tight/full) << " dB. Tone at 4 kHz "
            << 20.*std::log10(treble/dark) << " dB.\n";
}

int main()
{
  routing();
  for (int rate : {32000,44100,48000,88200,96000,176400,192000})
  {
    filter(rate);
    pedal(rate);
  }
}
