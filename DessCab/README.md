# DessCab 0.3

Three original 4×12 cabinet responses and a movable microphone. DessAmp uses the [same WAVs and two portable headers](INTEGRATION.md). Its fourth cabinet, Sheffield Mix, is Alexander’s recording and belongs to DessAmp.

| Cabinet | Listen for |
| --- | --- |
| Three 412 | A big bottom end with clear pick attack on palm mutes |
| BASALT | A tighter low end and a strong upper midrange |
| Grove 412 | Warmer mids and a softer edge on chords |

Select a cabinet with the arrows or menu, or press 1 through 3 in the editor. Drag the mic right toward the rim and up to pull it back. Double-click the stage or use **Reset mic** to hear the unmodified WAV at 35% and 5.1 cm. The dashed trace shows this reference. The solid line follows the mic. The **Save IR** command in the private player includes the position and distance, leaving out output trim and bypass.

This pre-release bank replaces the eight-cab research set. Use a new output directory. Old listening renders and comparison files stay separate. Each WAV contains 4,096 mono samples at 48 kHz in 24-bit PCM. The WAV and the plug-in’s integer coefficients come from one calculation.

## How the sound is made

1. [drivers.py](tools/drivers.py) describes cone motion, resonances, breakup and path lengths. Fixed seeds make the small differences between sources repeatable.
2. [radiation.py](tools/radiation.py) combines radiation zones with the first cabinet returns. [synthesize.py](tools/synthesize.py) scales and quantizes each result once. The generator needs NumPy. It loads no recorded responses.
3. [Convolution.h](src/Convolution.h) uses a direct 128-sample FIR head and a partitioned vDSP tail. Kernels are resampled at initialization. The cabinets share the guitar’s history. Changing direction during a fade starts from the current mix. The engine reports zero additional samples of latency.
4. [Microphone.h](src/Microphone.h) changes directivity, proximity, cone resonances and four reflected paths. The first arrival remains aligned. Motion interpolates over 22 ms. The compensation depends on position and cabinet. A change in the spectrum can still change the loudness of a particular riff.
5. [Engine.h](src/Engine.h) owns switching and bypass. Bypass fades for 5 ms, then passes the dry signal exactly.

The distances describe a virtual setup. The controls let you audition a different balance at a single speaker. They cannot reconstruct a different physical microphone or undo a blend already recorded into an IR.

## Make the WAVs

Run from the DessCab folder with an empty directory outside the source tree. No plug-in SDK or private audio is needed for synthesis.

```sh
export SCRATCH="$(mktemp -d)"
export DC_PYTHON="$(command -v python3)"
export PYTHONDONTWRITEBYTECODE=1 OPENBLAS_NUM_THREADS=1
export VECLIB_MAXIMUM_THREADS=1 OMP_NUM_THREADS=1
export DESSCAB_BANK="$SCRATCH/IRs"
"$DC_PYTHON" tools/synthesize.py --wav "$DESSCAB_BANK" --header "$SCRATCH/Design.h"
clang++ -O2 -std=c++17 -Isrc -I"$SCRATCH" tests/Bank.cpp -o "$SCRATCH/bank"
"$SCRATCH/bank" "$SCRATCH/bank.f32"
```

The bank test checks all 297 static positions, exact home response, channel separation, finite output, headroom and the motion path at seven sample rates from 32 to 192 kHz.

## Test the Mac hosts

Use an Apple silicon Mac, macOS 13 or later, a current Xcode toolchain with C++23, CMake 3.24 or newer and the Python environment above. The portable headers are C++17. Set `AUSDK` to a separate checkout of [AudioUnitSDK 1.4.0](https://github.com/apple/AudioUnitSDK/tree/AudioUnitSDK-1.4.0). Optionally set `VSTSDK` to the [VST3 SDK 3.8](https://github.com/steinbergmedia/vst3sdk/tree/v3.8.0_build_66) with its base, pluginterfaces and public.sdk submodules. Leave it unset for AU only. Each test bundle carries the relevant SDK license. These commands create local test bundles outside the installation paths. They do not request a developer identity or install plug-ins.

```sh
export BUILD_DIR="$SCRATCH/build" QA="$SCRATCH/validation" OUT="$SCRATCH"
export STAGE="$BUILD_DIR/stage"
bash tools/configure.sh
cmake --build "$BUILD_DIR" --parallel 1
```

For the optional listening app and offline tests, provide `HEAD_AUDIO`, your own 48 kHz mono **amp output before the cabinet**, with guitar playing from 3.34 to 8.74 seconds and room for the filters. Leave at least 6 dB of peak headroom. The optional `ALT_HEAD_F32` is an additional raw float32 mono take of the same length and rate. These checks use SciPy, SoundFile and FFmpeg. The private app embeds a short excerpt of your recording. Keep that app outside version control and distribution.

```sh
cmake --build "$BUILD_DIR" --target art --parallel 1
"$DC_PYTHON" tools/pack_player.py "$BUILD_DIR/listenhost" "$HEAD_AUDIO" "$STAGE"
bash tools/verify.sh
```

The hosts open the staged binaries directly. The tests compare the complete convolution with an independent FFT, host recall and rejection, rate conversion, routing, editor gestures, display curves, bypass, tails and two cycles of each of the nine listening loops. For an optional validation run set `VALIDATOR` to the SDK validator executable. Use `bash tools/sanitize.sh` for realtime sanitizer checks with a compatible LLVM clang++.

The motion report compares 30 positions per cabinet with the reference position. It reports peak changes and RMS variation across the grid for each take. Review any peak beyond 0.5 dB for the first take or 1 dB for the second. `DESSCAB_LEGACY_LEVEL_TEST=1` makes these original peak targets mandatory. The general guitar checks require RMS changes below those limits, a peak change below 2 dB at any pose and at least 3 dB of sample headroom. The original targets were set on a particular riff. Always report excursions when testing other material.

The AU uses `aufx / Dc4x / DsDy`. The VST3 and AU share the same engine. The listening host opens an output device only when you press Play. Do not mix the 0.2 and 0.3 bundles in one installation.
