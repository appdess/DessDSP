# DessAmp for Mac

The original plug-in notice and terms are in the root LICENSE. The Mac app, Audio Unit and VST3 bundles include the following notices under THIRD_PARTY_LICENSES. The accompanying manifest identifies the source paths and SHA-256 digests.

| Component | License | Source license file |
| --- | --- | --- |
| NeuralAmpModelerPlugin source lineage | MIT | Root `LICENSE`, preserving Steven Atkinson's upstream 2022 copyright notice |
| NeuralAmpModelerCore | MIT | `NeuralAmpModelerCore/LICENSE` |
| AudioDSPTools | MIT | `AudioDSPTools/LICENSE` |
| iPlug2 and Cockos WDL portions | zlib-style / component notices | `iPlug2/LICENSE.txt` |
| Eigen | MPL-2.0 plus listed BSD/Apache/Minpack portions | `NeuralAmpModelerCore/Dependencies/eigen/COPYING.*` |
| VST3 SDK | MIT | `iPlug2/Dependencies/IPlug/VST3_SDK/LICENSE.txt` |
| REAPER SDK headers retained with iPlug2 (not linked into current DessAmp targets) | zlib-style | `iPlug2/Dependencies/IPlug/REAPER_SDK/LICENSE` |
| NanoVG | zlib | `iPlug2/Dependencies/IGraphics/NanoVG/LICENSE.txt` |
| NanoSVG | zlib | `iPlug2/Dependencies/IGraphics/NanoSVG/LICENSE.txt` |
| MetalNanoVG | MIT | `iPlug2/Dependencies/IGraphics/MetalNanoVG/LICENSE` |
| Yoga | MIT | `iPlug2/Dependencies/IGraphics/yoga/LICENSE` |
| nlohmann/json | MIT | `licenses/nlohmann-json-MIT.txt` |
| RtAudio | MIT-style | `iPlug2/Dependencies/IPlug/RTAudio/doc/doxygen/license.txt` |
| RtMidi | MIT-style | `licenses/RtMidi-MIT.txt` |
| stb_textedit | MIT (selected from dual-license terms) | `licenses/stb-MIT.txt` |
| CHOC warning-control headers retained in source | ISC | `licenses/CHOC-ISC.txt` |
| SST Basic Blocks Lanczos resampler adaptation | file-specific MIT/BSD alternative to GPL-3.0-or-later | `licenses/SST-LanczosResampler-dual.txt` and the full notice in `AudioDSPTools/dsp/ResamplingContainer/Dependencies/LanczosResampler.h` |
| Roboto Regular | Apache-2.0 | Font data copyright Google 2012. `licenses/Roboto-Regular-Apache-2.0.txt` |
| Roboto SemiBold static instance | SIL Open Font License 1.1 | Copyright 2011 The Roboto Project Authors. `DessAmp/resources/fonts/OFL-Roboto.txt` |
| Michroma Regular | SIL Open Font License 1.1 | Copyright 2011 The Michroma Project Authors. `licenses/Michroma-OFL-1.1.txt` |

## Source and media

The complete corresponding Eigen headers, local modifications if any and MPL-2.0 terms must remain available to recipients of the executable. Verify the source availability statement and delivery path for the exact distributed version.

The MIT code license does not convey rights to the amp weights, impulse responses, sounds, photos, graphics, fonts, icons, trade names or marks. Font licenses are included above. DessAmp is an independent project. The respective owners retain all third-party marks.

Original DessAmp artwork is covered separately in [ARTWORK.md](ARTWORK.md). The [Mac releases](https://github.com/appdess/DessDSP/releases) include the matching Eigen source archive. The training tools, recordings and checkpoints are separate from this source tree.
