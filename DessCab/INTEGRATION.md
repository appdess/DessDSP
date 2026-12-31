# Using DessCab 0.3 in an IR player

Use [Parameters.h](src/Parameters.h) and [Microphone.h](src/Microphone.h) from the same revision. Both require C++17 and the standard library. The microphone supplies the change in response relative to the reference position. The host supplies the cabinet convolution.

## Bank

Build with `python3 tools/synthesize.py --wav "$EMPTY_FOLDER"`. Each WAV contains 4,096 mono PCM24 samples at 48 kHz and occupies 12,332 bytes. Verify all three before replacing a bank. The pre-release 0.2 collection and its old audition IDs are retired.

| Profile | File | SHA-256 |
| --- | --- | --- |
| 0 | Three 412.wav | `fd5e443956e113ae3f2d081936c0f135942637f3e943388667d3fbab2cf8a7bf` |
| 1 | BASALT.wav | `47474b8925d449eaee2065a72da4fd44c4ef510ee99cb65ecae1211b89a09196` |
| 2 | Grove 412.wav | `773eededae3e5a376ca96c7effcc47befef80b700c06876cdfb46455e1740507` |

The numbers are **mic profiles**. DessAmp orders its cabinet picker as Sheffield Mix, Three 412, BASALT and Grove 412. Sheffield Mix is a separate, owner-recorded cabinet using profile 0. The independent DessCab plug-in offers the three generated designs. Use filenames for the profile lookup and verify the source first. A custom file named `BASALT.wav` remains a custom IR. Keep the mic inactive for external files and when bypassing the cabinet.

## Signal path

Convolve once and apply the host’s bank gain once. Feed that result to the mic, followed by any cuts, stereo processing and ambience. The independent DessCab engine embeds a gain of `0.1020224868894761`. DessAmp already applies its own IR gain. Never multiply both into the same path.

```cpp
#include "Microphone.h"

// One instance per chain. Prepare outside the audio callback on load
// and sample-rate changes. Only pass trusted bank assets here.
dc::Microphone mic;
mic.prepare(sampleRate, dc::profileForFile(bundledPath));

// Once per processing slice, before the loop.
auto pose = dc::home;
pose[dc::Radius] = capToEdgePercent;  // 0 to 100
pose[dc::Distance] = distanceCm;      // 1 to 20
mic.aim(pose);
for (int i = 0; i < frames; ++i) {
    mic.advance();                    // once per frame, even in stereo
    for (int c = 0; c < channelCount; ++c)
        cabOutput[c][i] = mic.tick(c, cabOutput[c][i]); // c is 0 or 1
}
```

DessAmp processes one mono signal before stereo effects. The editor runs its own instance, `mPreview.prepare(48000., dc::profileForFile(mPath))`, for verified stock files. Each uses the same profile and pose. Leave output trim out of the transfer graph. The real-time filter uses the host sample rate.

## Position, state and tests

The reference position is **35% and 5.1 cm**. With the cut filters off it reproduces the convolved float samples exactly. This is the independent plug-in’s home setting. DessAmp starts closer at **23% and 1 cm** and its Reset Mic button restores that sound. A move interpolates over 22 ms. Changing the controls keeps the delay history warm. Call `reset()` only when flushing the chain.

Check all three files at the neutral pose, the two ends of the cone, and 1 to 20 cm. Test motion interrupted partway through a fade, exact return after settling, host state, bypass and channel isolation. [Bank.cpp](tests/Bank.cpp) covers 297 static positions and motion at seven sample rates. [Portable.cpp](tests/Portable.cpp) compares 90 positions and a continuously moving pass with the actual AU. [Build and verification](README.md) lists the commands.
