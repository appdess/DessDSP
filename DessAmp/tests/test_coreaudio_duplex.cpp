// Exercise the real macOS IOProc conversion and scheduling, without opening a device.
#include "RtAudio.cpp"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace {
class TestDevice : public RtApiCore
{
public:
  TestDevice(unsigned frames, unsigned channel, bool split)
    : mono(frames), stereo(2 * frames), in(2 * frames), out(2 * frames)
  {
    clearStreamInfo();
    handle.id[OUTPUT] = 7;
    handle.id[INPUT] = split ? 8 : 7;
    handle.iStream[OUTPUT] = handle.iStream[INPUT] = 0;
    stream_.mode = DUPLEX;
    stream_.state = STREAM_RUNNING;
    stream_.apiHandle = &handle;
    stream_.callbackInfo.callback = reinterpret_cast<void*>(&render);
    stream_.callbackInfo.userData = this;
    stream_.sampleRate = 48000;
    stream_.bufferSize = frames;
    stream_.userFormat = RTAUDIO_FLOAT64;
    stream_.userInterleaved = false;
    stream_.nUserChannels[INPUT] = 1;
    stream_.nUserChannels[OUTPUT] = 2;
    stream_.userBuffer[INPUT] = reinterpret_cast<char*>(mono.data());
    stream_.userBuffer[OUTPUT] = reinterpret_cast<char*>(stereo.data());
    for (auto mode : {INPUT, OUTPUT}) {
      stream_.nDeviceChannels[mode] = 2;
      stream_.deviceFormat[mode] = RTAUDIO_FLOAT32;
      stream_.doConvertBuffer[mode] = true;
      setConvertInfo(mode, mode == INPUT ? channel : 0);
    }
    inputs.mNumberBuffers = outputs.mNumberBuffers = 1;
    const auto bytes = static_cast<UInt32>(in.size() * sizeof(float));
    inputs.mBuffers[0] = {2, bytes, in.data()};
    outputs.mBuffers[0] = {2, bytes, out.data()};
  }

  ~TestDevice() override { clearStreamInfo(); }

  bool check(unsigned channel)
  {
    const unsigned frames = stream_.bufferSize;
    const bool split = handle.id[INPUT] != handle.id[OUTPUT];
    bool ok = true;
    for (unsigned block = 0; block < 2; ++block) {
      std::fill(in.begin(), in.end(), 0.0f);
      std::fill(out.begin(), out.end(), -1.0f);
      in[2 * 4 + (1 - channel)] = 0.75f; // Reject the other physical input.
      if (block == 0)
        in[2 * 9 + channel] = 0.5f;
      if (split)
        callbackEvent(handle.id[INPUT], &inputs, nullptr);
      callbackEvent(handle.id[OUTPUT], split ? nullptr : &inputs, &outputs);
      if (calls != block + 1)
        return false;
      for (unsigned i = 0; i < frames; ++i) {
        const float expected = block == 0 && i == 9 ? 0.5f : 0.0f;
        if (out[2 * i] != expected || out[2 * i + 1] != expected) {
          std::fprintf(stderr, "%u frames, channel %u, split %d, block %u, sample %u: "
                       "expected %.2f, got %.2f/%.2f\n", frames, channel + 1, split, block,
                       i, expected, out[2 * i], out[2 * i + 1]);
          ok = false;
          break;
        }
      }
    }
    handle.drainCounter = 2;
    std::fill(out.begin(), out.end(), -1.0f);
    callbackEvent(handle.id[OUTPUT], nullptr, &outputs);
    return ok && calls == 2 && handle.drainCounter == 3 &&
           std::all_of(out.begin(), out.end(), [](float f) { return f == 0.0f; });
  }

private:
  static int render(void* output, void* input, unsigned n, double, RtAudioStreamStatus, void* data)
  {
    ++static_cast<TestDevice*>(data)->calls;
    auto* samples = static_cast<double*>(input);
    for (unsigned c = 0; c < 2; ++c)
      std::copy_n(samples, n, static_cast<double*>(output) + c * n);
    return 0;
  }

  CoreHandle handle;
  std::vector<double> mono, stereo;
  std::vector<float> in, out;
  AudioBufferList inputs{}, outputs{};
  unsigned calls = 0;
};
} // namespace

int main()
{
  bool ok = true;
  for (auto frames : {64u, 128u, 512u})
    for (auto channel : {0u, 1u})
      for (auto split : {false, true})
        ok &= TestDevice(frames, channel, split).check(channel);
  if (!ok)
    return 1;
  std::puts("CoreAudio passed: current block, mono selection, stereo output, split devices and drain");
  return 0;
}
