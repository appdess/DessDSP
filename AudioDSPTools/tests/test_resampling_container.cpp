#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>
#include <vector>

namespace iplug
{
inline constexpr double PI = 3.14159265358979323846;
}
#ifndef DEFAULT_BLOCK_SIZE
#define DEFAULT_BLOCK_SIZE 1024
#endif

#include "dsp/ResamplingContainer/ResamplingContainer.h"

namespace
{
void TestSmallBlocksAndRepeatedReset(double externalRate, double renderRate, int blockSize)
{
  dsp::ResamplingContainer<double, 1, 12> container(renderRate);
  container.Reset(externalRate, blockSize);

  std::vector<double> input(static_cast<std::size_t>(blockSize), 0.25);
  std::vector<double> output(static_cast<std::size_t>(blockSize), 0.0);
  double* inPtr = input.data();
  double* outPtr = output.data();

  auto passthrough = [](double** in, double** out, int frames) {
    for (int i = 0; i < frames; ++i)
      out[0][i] = in[0][i];
  };

  for (int block = 0; block < 16; ++block)
  {
    container.ProcessBlock(&inPtr, &outPtr, blockSize, passthrough);
    for (double sample : output)
      assert(std::isfinite(sample));
  }
  assert(container.GetUnderflowCount() == 0);
  assert(container.GetInvariantFailureCount() == 0);

  // Repeated Reset() with identical parameters must re-warm cleanly with zero underflow.
  container.Reset(externalRate, blockSize);
  for (int block = 0; block < 16; ++block)
  {
    container.ProcessBlock(&inPtr, &outPtr, blockSize, passthrough);
    for (double sample : output)
      assert(std::isfinite(sample));
  }
  assert(container.GetUnderflowCount() == 0);
  assert(container.GetInvariantFailureCount() == 0);
}
} // namespace

int main()
{
  // Exercise concurrent LanczosResampler static table initialization.
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t)
  {
    threads.emplace_back([] {
      dsp::ResamplingContainer<double, 1, 12> c(48000.0);
      c.Reset(96000.0, 16);
    });
  }
  for (auto& thread : threads)
    thread.join();

  // Exercise small block sizes (16, 32, 64) across common DAW sample rates.
  for (const double rate : {44100.0, 48000.0, 88200.0, 96000.0, 192000.0})
  {
    for (const int block : {16, 32, 64, 128})
      TestSmallBlocksAndRepeatedReset(rate, 48000.0, block);
  }

  std::cout << "ResamplingContainer small-block, repeated-reset, and concurrency checks passed\n";
  return 0;
}
