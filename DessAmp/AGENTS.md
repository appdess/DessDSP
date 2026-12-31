# DessAmp player

Read the [repository guide](../AGENTS.md) and [build instructions](../BUILDING.md). The Mac standalone, AU and VST3 share the same signal path. The display name is DessAmp. Retain the technical bundle name `DessAmpVanta` and AU subtype `DV1S`.

- Keep factory sounds, host parameter IDs, labels, MIDI assignments and state readers in sync.
- Prepare an IR or model on a worker thread. Keep the current sound active if a replacement fails.
- Paint labels, pointer angles, highlights and hit areas in code. Keep the hardware shells passive.
- Exercise the affected controls in both editors, test preset recall and compare the same dry performance before and after a DSP change. Use the [tools guide](../tools/AGENTS.md).
