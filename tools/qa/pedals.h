#pragma once

// Values are read back from each native host. Never inspect a UI projection as a substitute.
template <class Read>
void testPedals(NSWindow* w, Read read, NSString* format)
{
  const auto press = [w](int x,int y) { pointClick(w,x,y,.07); };
  const auto snap = [w,format](NSString* name) { shot(w,[format stringByAppendingString:name]); };
  const auto verify = [&](int id, double target) {
    double value = read(id);
    if (!std::isfinite(value) || std::abs(value-target)>.011)
    {
      std::cerr << "Pedal " << id << " got " << value << " expected " << target << std::endl;
      throw std::runtime_error("Effect control mismatch");
    }
  };
  const int toggles[] = {132,47,97,50,68,75,53,57,80};
  const int pots[][4] = {{133,134,135},{48,49},{98,99,100},{51,52},{69,70,71,72},
                         {76,77,78,79},{54,55,56,86},{58,59,60,67},{85,82,83,84}};
  const int n[] = {3,2,3,2,4,4,4,4,4};
  const double initialHead = read(101), initialGate = read(9), initialCab = read(13);
  for (int id : toggles) verify(id,0);
  press(520,28);
  snap(@"-pedals");
  const auto select = [&](int i) {
    press(i<5 ? 72+116*(i?i-1:4) : 760+144*(i-5),740);
  };
  int tested=0;
  for (int i=0;i<9;++i)
  {
    if (i==1)
    {
      press(126,595);verify(47,1);verify(48,0);verify(46,0);
      press(126,595);verify(47,0);
      event(w,NSEventTypeLeftMouseDown,126,540);settle(.1);verify(48,100);verify(47,1);
      event(w,NSEventTypeLeftMouseUp,126,540);settle(.1);verify(48,0);verify(47,0);
    }
    select(i);
    const int cx=i<5 ? 172+234*(i ? i-1 : 4) : 202+292*(i-5);
    const int space=i<5?44:54;
    const int sw=cx-(i==1 ? 46 : i==2||i==7 ? space : 0);
    for (int k : toggles) verify(k,0);
    press(sw,595);
    verify(toggles[i],1);
    if (i==0) snap(@"-drive-switch");
    if (i==1) {
      snap(@"-heel");
      constexpr int intervals[]={-24,24,-12,12,-2,7};
      for (int k=0;k<6;++k)
      {
        press(k%2 ? 148 : 104,449+26*(k/2));
        verify(49,intervals[k]);
      }
      press(148,475); verify(49,12);
      drag(w,217,585,-128);verify(48,50);
      event(w,NSEventTypeLeftMouseDown,126,540);settle(.1);verify(48,100);
      snap(@"-toe");
      event(w,NSEventTypeLeftMouseUp,126,540);settle(.1);verify(48,50);
      pointClick(w,217,420,.1,2);verify(48,0);
    }
    if (i==2) {
      event(w,NSEventTypeLeftMouseDown,cx+space,595);
      settle(.27);
      snap(@"-sweep-up");
      event(w,NSEventTypeLeftMouseUp,cx+space,595);
      settle(.31);
      snap(@"-sweep-down");
      verify(97,1);
    }
    press(sw,595);
    verify(toggles[i],0);
    for(int j=0;j<n[i];++j)
    {
      const int id=pots[i][j], k=n[i]==3?j+1:j;
      const int x=i==1 ? (j ? 126 : 217) : n[i]==1 || (n[i]==3 && !j) ? cx : cx+((k%2)?space:-space);
      const int y=i==1 ? (j ? 369 : 585) : n[i]==1?390:n[i]==2?(j?377:455):n[i]==3 && !j?348:348+96*(k/2);
      const double before=read(id);
      drag(w,x,y,id==86?35:-35);
      if (std::abs(read(id)-before)<.0001)
      {
        std::cerr << "Unchanged dial " << id << " at " << x << "," << y << std::endl;
        throw std::runtime_error("Pedal drag");
      }
      if (id==133) snap(@"-drive-drag");
      pointClick(w,x,y,.06,2);
      verify(id,before);
      ++tested;
    }
  }
  select(0);
  press(1064,502);verify(136,0);
  press(1152,502);verify(136,1);
  drag(w,1108,348,-34);
  const auto drive=read(133);
  press(1108,595);verify(132,1);
  // The retired editor button and legacy host parameter cannot hide pedals.
  press(371,219);verify(137,511);verify(132,1);verify(133,drive);
  press(1108,595);verify(132,0);
  pointClick(w,1108,348,.07,2);verify(133,1);
  drag(w,377,125,24);
  if (!(read(46)<0)) throw std::runtime_error("Shift header");
  const auto shift=read(46);
  press(1108,595);verify(132,1);
  press(874,595);verify(68,1);
  press(362,595);verify(97,1);
  press(640,595);verify(50,1);
  drag(w,596,455,-65);
  if (read(51)<1) throw std::runtime_error("Wah position");
  snap(@"-pre");
  press(126,595);verify(47,1);verify(46,shift);
  drag(w,217,585,-160);verify(48,62.5);verify(46,shift);
  snap(@"-pitch");
  press(204,219);
  press(88,219);verify(48,62.5);
  press(126,595);verify(47,0);verify(46,shift);
  pointClick(w,596,385,.06,2);pointClick(w,217,450,.06,2);
  pointClick(w,377,125,.06,2);verify(46,0);
  press(640,595);press(362,595);press(874,595);press(1108,595);
  press(204,219);
  press(371,219);verify(137,511);
  press(494,595);verify(53,1);
  press(732,595);verify(57,1);
  press(1078,595);verify(80,1);
  press(494,502);verify(88,1);
  press(1127,502);verify(81,1);
  press(840,595); settle(.32);press(840,595);
  verify(63,1);
  if (read(64)<40||read(64)>240) throw std::runtime_error("Tap tempo");
  press(786,502);verify(66,1);
  snap(@"-post");
  press(960,219);
  snap(@"-detail");
  press(880,211);
  press(1050,219);snap(@"-midi");
  // The retired level control remains available to hardware and existing sessions only.
  verify(73,0);verify(74,100);
  press(278,554);press(476,394);press(820,477);verify(73,1);verify(74,100);
  snap(@"-midi-swell");
  press(820,477);verify(73,0);verify(74,100);
  press(1000,505);verify(96,1);
  press(1000,505);verify(96,0);
  press(1034,126);
  press(1124,219);snap(@"-live");press(880,211);
  press(732,595);verify(57,0);
  press(494,595);press(1078,595);
  press(680,28);
  press(600,28);
  verify(101,initialHead);
  verify(9,initialGate);
  verify(13,initialCab);
  for (int id : toggles) verify(id,0);
  std::cout << "Pedalboard passed. 9 switches, " << tested
            << " controls and resets, all nine pedals, Hold, treadles, Shift, overdrive, tap tempo, alternate voices, modal pages and host routing." << std::endl;
}
