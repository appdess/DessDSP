# Native DSP

Follow the [repository guide](../AGENTS.md). `NAM/vanta` owns the two amplifiers. `Preamp.h` and `Power.h` implement the Vanta circuit. `Fire.h` owns the conditioned model and its voicing controls. The microphone headers forward to [DessCab](../DessCab/AGENTS.md).

Preserve block-size independence, sample-rate changes, reported latency, bypass and channel switching. Validate model shape and values before activation. Keep inference off the loading path and loading off the render thread.

Run the exact Audio Unit tests from [Building DessAmp](../BUILDING.md). For tone or timing changes, report the sample rate, block size, settings and a level-matched comparison. Separate host latency from measured processing time.
