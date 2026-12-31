# Setting the guitar input

Connect one guitar to your interface’s instrument input. Select **Instrument** or **Hi-Z**, turn the hardware gain to minimum and start with your monitors down. In the standalone app, press Command-comma and choose the matching socket under **Amp Input (Mono)**. In a DAW, select that mono input on the guitar track.

**Input** starts at **0 dB** and controls how hard you drive the pedals and amp. **Output** changes the listening level. If your interface clips, correct it at the hardware first. A software trim cannot recover the clipped notes.

## If you know your interface’s headroom

1. Find the maximum input level in dBu for the **instrument** input at minimum gain. The line and microphone specifications can differ. The recording meter reads dBFS and cannot give you this number.
2. Open the gear icon in DessAmp and enter the value under **Input headroom**. Click **Apply**. You can type a value with a decimal point or comma. Shift-click a step button for tenths.
3. **Undo** restores the last setting. **Reset** returns headroom to +16 dBu and leaves your Input knob alone. Closing the panel discards any unapplied edit.

If you can’t find that number, leave **+16 dBu** in place. You can still adjust Input by ear.

## What changes in the signal path

DessAmp uses +16 dBu as its reference. For a fixed guitar voltage, a lower full-scale rating produces a louder recording. DessAmp compensates by adding the difference between the entered rating and +16 dBu to the shared input level.

| Interface at minimum gain | Shared correction |
| --- | ---: |
| +12 dBu | −4 dB |
| +14 dBu | −2 dB |
| +16 dBu | 0 dB |
| +18 dBu | +2 dB |

All built-in amps share the manual Input setting and interface correction. Fire has an additional 6 dB of drive when its amp is on, chosen by listening to the recorded model. It reaches the same pedals, gate and amp as a manual boost. This voicing stays out of the input meter and the dry bypass path. Changing amps leaves the displayed knob in place.

Headroom is a relative adjustment. It assumes the guitar goes straight to the interface with no pad, added gain or upstream processing. It cannot infer pickup output or the original recording voltage from a performance.

The standalone remembers your rig. A plug-in instance saves its settings in the DAW project. Loading a named sound preset leaves the rig alone.
