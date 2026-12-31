"""Exercise the standalone preferences and the stream request without opening hardware."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
APP = ROOT / "iPlug2/IPlug/APP"


class StandaloneInputTests(unittest.TestCase):
    def test_virtual_ports_use_the_public_name(self):
        host = (APP / "IPlugAPP_host.cpp").read_text()
        for direction in ("Input", "Output"):
            self.assertIn(f"virtualMidi{direction}Name += PLUG_NAME;", host)
        self.assertIn('Library/Application Support/%s/", getenv("HOME"), BUNDLE_NAME', host)

    @unittest.skipUnless(shutil.which("clang++"), "requires a C++ compiler")
    def test_short_callbacks_and_partial_vectors(self):
        host = (APP / "IPlugAPP_host.cpp").read_text()
        callback = host[host.index("void ApplyFades("):host.index("void IPlugAPPHost::MIDICallback")]
        harness = r'''
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>
#define APP_SIGNAL_VECTOR_SIZE 64
#define APP_N_VECTOR_WAIT 0
#define APP_MULT 1
using RtAudioStreamStatus = unsigned;
enum class ERoute { kInput, kOutput };
struct IPlugAPPHost {
  IPlugAPPHost* mIPlug = this;
  IPlugAPPHost* GetPlug() { return this; }
  int MaxNChannels(ERoute r) { return r == ERoute::kInput ? 1 : 2; }
  struct List {
    double* data[2]{};
    void Set(int i, double* p) { data[i] = p; }
    double** GetList() { return data; }
  } mInputBufPtrs, mOutputBufPtrs;
  unsigned mSamplesElapsed = 0, mVecWait = 1, remaining = 0;
  bool mAudioEnding = false, mAudioDone = false;
  static int AudioCallback(void*, void*, uint32_t, double, RtAudioStreamStatus, void*);
  void AppProcess(double** in, double** out, unsigned count) {
    assert(count > 0 && count <= APP_SIGNAL_VECTOR_SIZE && count <= remaining);
    remaining -= count;
    for (unsigned i = 0; i < count; ++i) {
      out[0][i] = in[0][i];
      out[1][i] = -in[0][i];
    }
  }
};
CALLBACK
int main() {
  IPlugAPPHost h;
  unsigned total = 0;
  for (unsigned n : {64, 32, 96, 128, 17, 1, 512, 64}) {
    std::vector<double> in(n), out(2*n);
    for (unsigned i = 0; i < n; ++i) in[i] = total+i+1;
    h.remaining = n;
    h.AudioCallback(out.data(), in.data(), n, 0, 0, &h);
    total += n;
    assert(h.remaining == 0 && h.mSamplesElapsed == total);
    for (unsigned i = 0; i < n; ++i)
      assert(out[i] == in[i] && out[n+i] == -in[i]);
  }
}
'''.replace("CALLBACK", callback)
        with tempfile.TemporaryDirectory() as tmp:
            executable = Path(tmp) / "blocks"
            subprocess.run(["clang++", "-std=c++17", "-x", "c++", "-", "-o", str(executable)],
                           input=harness, text=True, check=True)
            subprocess.run([executable], check=True)

    def test_desktop_dialog_has_one_amp_input(self):
        for name in ("main.rc", "main.rc_mac_dlg"):
            with self.subTest(name=name):
                dialog = (ROOT / "DessAmp/resources" / name).read_text()
                self.assertIn("Amp Input (Mono)", dialog)
                self.assertEqual(dialog.count("IDC_COMBO_AUDIO_IN_L,"), 1)
                self.assertNotIn("IDC_COMBO_AUDIO_IN_R,", dialog)

    @unittest.skipUnless(shutil.which("clang++"), "requires a C++ compiler")
    def test_mono_choice_reaches_rtaudio(self):
        # As in test_standalone_first_launch, compile the production branches.
        # Substitute the platform dialog and audio backend with recording fakes.
        dialog = (APP / "IPlugAPP_dialog.cpp").read_text()
        host = (APP / "IPlugAPP_host.cpp").read_text()
        menu = dialog.split("void IPlugAPPHost::PopulateAudioInputList", 1)[1].split(
            "void IPlugAPPHost::PopulateAudioOutputList", 1)[0]
        select = dialog.split("case IDC_COMBO_AUDIO_IN_L:", 1)[1].split(
            "case IDC_COMBO_AUDIO_IN_R:", 1)[0]
        stream = host.split("bool IPlugAPPHost::InitAudio", 1)[1].split(
            "bool IPlugAPPHost::InitMidi", 1)[0]
        harness = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
using HWND = int;
using LPARAM = intptr_t;
enum { IDC_COMBO_AUDIO_IN_L, IDC_COMBO_AUDIO_IN_R, CB_RESETCONTENT, CB_ADDSTRING,
       CB_SETCURSEL, CB_GETCURSEL, CBN_SELCHANGE, RTAUDIO_FLOAT64, RTAUDIO_NONINTERLEAVED };
#define HIWORD(w) CBN_SELCHANGE
#define DBGMSG(...)
#define APP_SIGNAL_VECTOR_SIZE 64
struct WDL_String {
  char text[20];
  void SetFormatted(int n, const char* fmt, unsigned v) { snprintf(text,n,fmt,v); }
  const char* Get() { return text; }
};
struct RtAudioError { void printMessage() {} };
struct RtAudio {
  struct DeviceInfo { bool probed = true; unsigned inputChannels = 2; } info;
  struct StreamOptions { unsigned flags; };
  struct StreamParameters { unsigned deviceId, nChannels, firstChannel; } input, output;
  unsigned starts = 0;
  DeviceInfo getDeviceInfo(unsigned id) { assert(id == 4); return info; }
  template<class... Args> void openStream(StreamParameters* o, StreamParameters* i, Args...) {
    output = *o; input = *i;
  }
  void startStream() { ++starts; }
  void closeStream() {}
};
enum class ERoute { kInput, kOutput };
struct Host {
  RtAudio dac, *mDAC = &dac;
  struct State { unsigned mAudioInChanL = 1, mAudioInChanR = 2; } mState, mActiveState;
  Host *mIPlug = this;
  Host* GetPlug() { return this; }
  int MaxNChannels(ERoute r) { return r == ERoute::kInput ? 1 : 2; }
  struct List { int count=0; void Empty(){count=0;} void Add(void*){++count;} } mInputBufPtrs, mOutputBufPtrs;
  struct { bool load(){return false;} } mExiting;
  unsigned mBufferSize, mSamplesElapsed, mVecWait, mSampleRate;
  bool mAudioEnding, mAudioDone;
  void CloseAudio() {}
  void SetBlockSize(int) {}
  void SetSampleRate(double) {}
  void OnReset() {}
  static void AudioCallback() {}
  int selected = -1;
  std::vector<std::string> items;
  int SendDlgItemMessage(HWND,int id,int msg,int index,LPARAM data) {
    assert(id == IDC_COMBO_AUDIO_IN_L);
    if(msg == CB_RESETCONTENT) items.clear();
    if(msg == CB_ADDSTRING) items.emplace_back((const char*)data);
    if(msg == CB_SETCURSEL) selected = index;
    return selected;
  }
  void populate MENU
  void choose(int index) {
    auto* _this = this; HWND hwndDlg=0; selected=index;
    switch(0) { case 0: SELECT }
  }
  bool init STREAM
};
int main() {
  Host h;
  for(unsigned n : {1u,2u,8u}) {
    h.dac.info.inputChannels = n;
    for(unsigned channel=1; channel<=n; ++channel) {
      h.populate(0,&h.dac.info);
      assert(h.items.size() == n && h.items[channel-1] == std::to_string(channel));
      h.choose(channel-1);
      assert(h.init(4,5,44100,512));
      assert(h.dac.input.deviceId == 4 && h.dac.input.nChannels == 1);
      assert(h.dac.input.firstChannel == channel-1 && h.mActiveState.mAudioInChanL == channel);
      assert(h.dac.output.firstChannel == 0 && h.dac.output.nChannels == 2);
      assert(h.mInputBufPtrs.count == 1 && h.mOutputBufPtrs.count == 2);
      h.populate(0,&h.dac.info);
      assert(h.selected == int(channel-1));
    }
  }
  h.dac.info.inputChannels=2;
  for(unsigned invalid : {0u,3u,UINT32_MAX}) {
    h.mState.mAudioInChanL = invalid;
    assert(!h.init(4,5,44100,512));
  }
  assert(h.dac.starts == 11);
}
'''.replace(" MENU\n", menu).replace(": SELECT }", ": " + select + " }").replace(" STREAM\n", stream)
        with tempfile.TemporaryDirectory() as tmp:
            executable = Path(tmp) / "route"
            subprocess.run(["clang++", "-std=c++17", "-x", "c++", "-", "-o", str(executable)],
                           input=harness, text=True, check=True)
            subprocess.run([executable], check=True)

    @unittest.skipUnless(shutil.which("clang++"), "requires a C++ compiler")
    def test_same_name_input_and_output_and_missing_speakers(self):
        # Compile the actual resolver, rate negotiation and output list. The fake
        # bounds menu inserts so the zero-output regression fails immediately.
        host = (APP / "IPlugAPP_host.cpp").read_text()
        routes = host[host.index("int IPlugAPPHost::GetAudioDeviceIdx("):
                      host.index("int IPlugAPPHost::GetMIDIPortNumber(")]
        dialog = (APP / "IPlugAPP_dialog.cpp").read_text()
        output = dialog[dialog.index("void IPlugAPPHost::PopulateAudioOutputList("):
                        dialog.index("// This has to get called after any change")]
        stub = r'''
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
using HWND = int;
using LPARAM = intptr_t;
enum { IDC_COMBO_AUDIO_OUT_L, IDC_COMBO_AUDIO_OUT_R, CB_RESETCONTENT, CB_ADDSTRING, CB_SETCURSEL };
enum class ERoute { kInput, kOutput };
struct WDL_String {
  char text[20];
  void SetFormatted(int n, const char* fmt, int v) { snprintf(text,n,fmt,v); }
  const char* Get() { return text; }
};
struct RtAudio {
  struct DeviceInfo {
    bool probed;
    unsigned inputChannels, outputChannels;
    std::vector<unsigned> sampleRates;
  };
};
struct IPlugAPPHost {
  std::vector<uint32_t> mAudioInputDevs{1,2}, mAudioOutputDevs{0,2};
  std::vector<std::string> mAudioIDDevNames{"Headset","Headset","Duplex"};
  int GetAudioDeviceIdx(ERoute,const char*) const;
  static std::vector<unsigned> SharedAudioRates(const RtAudio::DeviceInfo&,const RtAudio::DeviceInfo&);
  static unsigned ChooseAudioRate(const std::vector<unsigned>&,unsigned);
  void PopulateAudioOutputList(HWND,RtAudio::DeviceInfo*);
  struct { int mAudioOutChanL=1, mAudioOutChanR=2; } mState;
  int items[2] = {};
  void SendDlgItemMessage(HWND,int id,int msg,int,LPARAM) {
    if(msg==CB_RESETCONTENT) items[id]=0;
    if(msg==CB_ADDSTRING) { ++items[id]; assert(items[id]<=8); }
  }
};
ROUTES
OUTPUT
int main() {
  using R = ERoute;
  IPlugAPPHost h;
  assert(h.GetAudioDeviceIdx(R::kInput,"Headset")==1);
  assert(h.GetAudioDeviceIdx(R::kOutput,"Headset")==0);
  assert(h.GetAudioDeviceIdx(R::kOutput,"Duplex")==2 && h.GetAudioDeviceIdx(R::kInput,"Duplex")==2);
  h.mAudioOutputDevs={2,99};
  assert(h.GetAudioDeviceIdx(R::kOutput,"Headset")==-1);
  RtAudio::DeviceInfo mic{true,1,0,{16000}};
  RtAudio::DeviceInfo phones{true,0,2,{44100}};
  RtAudio::DeviceInfo guitar{true,2,2,{16000,32000,44100,44100,48000,96000}};
  assert(h.ChooseAudioRate(h.SharedAudioRates(mic,phones),48000)==0);
  assert(h.SharedAudioRates(guitar,phones)==std::vector<unsigned>{44100});
  assert(h.ChooseAudioRate(h.SharedAudioRates(guitar,phones),48000)==44100);
  assert(h.ChooseAudioRate(h.SharedAudioRates(guitar,guitar),96000)==96000);
  assert(h.ChooseAudioRate(h.SharedAudioRates(guitar,guitar),16000)==48000);
  h.PopulateAudioOutputList(0,&phones);
  assert(h.items[0]==1 && h.items[1]==2);
  h.PopulateAudioOutputList(0,&mic);
  assert(h.items[0]==0 && h.items[1]==0);
  for(unsigned n : {8u,1u,0u}) {
    phones.outputChannels=n;
    h.PopulateAudioOutputList(0,&phones);
    assert(h.items[1]==(n<2 ? 0 : n));
  }
  phones.outputChannels=2;
  phones.probed=false;
  assert(h.SharedAudioRates(guitar,phones).empty());
  h.PopulateAudioOutputList(0,&phones);
  assert(h.items[0]==0 && h.items[1]==0);
}
'''.replace("ROUTES", routes).replace("OUTPUT", output)
        with tempfile.TemporaryDirectory() as tmp:
            executable = Path(tmp) / "devices"
            subprocess.run(["clang++", "-std=c++17", "-x", "c++", "-", "-o", str(executable)],
                           input=stub, text=True, check=True)
            subprocess.run([executable], check=True, timeout=4)
