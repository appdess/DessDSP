# DessAmp for Mac

My two favorite amps are my ENGL Fireball and my EVH 5150III Stealth. Lugging both to gigs kept me strong. ;)

These days I prefer a quieter option. The kids are asleep by the time I get to play, so I put those two heavy, brutal amps in one plug-in. That’s **DessAmp**.

**[Download DessAmp 0.2.5 for Mac](https://github.com/appdess/DessDSP/releases/download/v0.2.5/DessAmp-0.2.5-mac-arm64.pkg)** · [Release notes](https://github.com/appdess/DessDSP/releases/tag/v0.2.5) · [Build from source](BUILDING.md) · Free beta · Apple silicon · macOS 12 or later

![DessAmp running Vanta Lead, with Clean, Crunch, Lead and Fire along the bottom](docs/screenshots/vanta-lead.webp)

I’m Alexander Dess. I built DessAmp with OpenAI Codex. [See the amps in action](https://agipilled.blog/dsp/#tour) or [hear the same riffs through both amps and four cabinets](https://agipilled.blog/dsp/story#listen).

## Two ways to model an amp

For Fire I had recordings of the amp. For Vanta I had a circuit to work from. I wanted to find out what each approach could tell me about the amps I’d been carrying to gigs.

[Read the full build story on AGIpilled](https://agipilled.blog/dsp/story#story) for the recording setup, the listening examples and two interactive experiments. You can blend Fire’s weights or change a capacitor in Vanta and see how it affects the low end.

### Fire · Black-box modeling

Black-box modeling learns the relationship between what goes into an amp and what comes out. I played the same 190-second test signal through my Fireball at 52 settings, returned the output through a load box and recorded it with my audio interface. That kept the cabinet and mic separate.

![Fire training diagram. The same input goes through a real amp and a network. The trainer uses the difference between the two outputs to adjust the network.](docs/diagrams/fire.svg)

A single capture is a snapshot of the amp with the knobs in one position. I mostly play the lead channel on my Fireball, so I kept both volumes and the switches fixed. The five knobs I use are **Gain, Bass, Middle, Treble and Presence**.

With Codex, I adapted the A2 Full WaveNet from [Neural Amp Modeler (NAM)](https://github.com/sdatkinson/neural-amp-modeler). We gave the network the recent history of the guitar signal and the five knob positions. This is called **conditioning**. One model can then predict what comes out of the amp even between the settings I recorded.

At 48 kHz the network can use the current sample and the preceding 6,346 samples. That gives it about 132 milliseconds of playing history without waiting for any future notes.

I used 46 settings for training, one to choose between four training runs and five for the final test. The mean **error-to-signal ratio (ESR)** was **0.0220**. After subtracting the prediction from the recording, the remaining energy averaged 2.20% of the recorded signal energy. The worst setting measured 3.05%. The test used new knob positions with the same input recording.

![Fire, with its five captured controls and the extra Tight and Focus knobs](docs/screenshots/fire.webp)

**Tight and Focus aren’t on my Fireball.** I wanted to see how far we could shape the amp in software. We fine-tuned three variations and blended their weights with the original. At zero on both knobs you get the model I measured. With both at 5, each of the 10,304 adjustable weights is the average of its four versions. Only one network processes the guitar.

### Vanta · White-box modeling

White-box modeling starts with the components and how they connect. Each incoming sample changes the circuit voltages. The charge left on the capacitors affects how the next sample travels through the amp.

![Vanta circuit diagram. A tube drives a coupling capacitor and a power stage. A feedback path returns part of the output to the power stage input.](docs/diagrams/vanta.svg)

My Stealth was the inspiration for Vanta. Codex helped me write a C++ circuit model with separate **Clean, Crunch and Lead** paths feeding a shared power amp. On Crunch, a 4.7 nF capacitor lets high frequencies bypass part of the Gain control. Turning that knob changes the frequency balance as well as the drive.

At a 48 kHz session rate the model solves for voltages and currents around the 12AX7 stages four times per sample. **Presence** and **Resonance** change the power amp’s feedback. **Volume** on the head drives that stage. **Output** sets the final level.

The transformer and power supply are approximations. I haven’t measured a full match to my own Stealth. The ESR figures above apply to Fire.

## The cabinet I call my zombie 4×12

I recorded my angled ENGL 4×12 with two Sheffields and two UK-made Vintage 30s. **Sheffield Mix** combines both speaker types. It’s the default cabinet.

I made the other three impulse responses in **DessCab**. **Three 412**, **BASALT** and **Grove 412** each have their own speaker resonances, cone response and cabinet reflections.

![BASALT with the microphone, response graph and both filters active](docs/screenshots/basalt.webp)

Drag the mic across the speaker or change its distance. Low Cut and High Cut work independently. For your own WAVs, open a folder and use the arrow keys to switch files.

## Playing DessAmp

Quit your DAW and open the signed, notarized Mac installer. It includes the standalone app, Audio Unit and VST3. Click **Customize** to choose formats. If 0.2.3 appeared damaged or incomplete, install 0.2.5 over it. If you also installed a separate copy in your home folder, move it out of the Applications or plug-in folder first so your host sees a single copy.

Open **DessAmp** in Applications or insert the plug-in on a guitar track. Logic Pro uses the Audio Unit. The standalone app needs microphone access to hear the guitar input on your interface.

Choose your audio interface and mono guitar input in **Preferences**. Set the instrument input to Hi-Z and turn the hardware gain to minimum. **Input** starts at 0 dB and stays where you put it when switching between Vanta and Fire.

If your interface manual gives a maximum instrument input level in dBu, click the gear icon, enter it under **Input headroom** and click **Apply**. Otherwise leave +16 dBu. [How input gain works](docs/input-calibration.md)

![The gear menu with one instrument input headroom setting for Vanta and Fire](docs/screenshots/interface.webp)

The tuner has a **Mute** switch for silent tuning.

| Before the amp | After the cabinet |
| --- | --- |
| [![Pitch, Sweep, Wah, Comp and Overdrive](docs/screenshots/pre-fx.webp)](docs/screenshots/pre-fx.webp) | [![EQ, Chorus, Delay and Reverb](docs/screenshots/post-fx.webp)](docs/screenshots/post-fx.webp) |
| Pitch, Sweep, Wah, Comp, Overdrive | EQ, Chorus, Delay, Reverb |

**Vanta Blue Boost** puts an overdrive in front of Crunch. You can move the pitch pedal on screen or assign it to an expression pedal with **MIDI Learn**.

<details>
<summary>MIDI Learn and Double Take</summary>

Select a control, choose **Learn** and move the switch or pedal on your controller.

![MIDI Learn for the overdrive footswitch](docs/screenshots/midi.webp)

**Double Take** keeps the original in time. **Delay** sets how late the copy plays. **Humanize** varies the copy’s timing and level at each pick attack and adds a slow drift between notes. **Width** pans the takes apart. **Mix** balances them, with equal levels at halfway.

</details>

## In the source tree

- [DessAmp](DessAmp) contains the editor, preset handling, pedals and Mac targets.
- [Vanta](NeuralAmpModelerCore/NAM/vanta/Preamp.h) models the preamp circuit. [Power.h](NeuralAmpModelerCore/NAM/vanta/Power.h) models the power stage and its feedback.
- [Fire](NeuralAmpModelerCore/NAM/vanta/Fire.h) runs the conditioned neural amp. [HeadBank.h](NeuralAmpModelerCore/NAM/vanta/HeadBank.h) handles switching between the four voices.
- [DessCab](DessCab/README.md) contains the three cabinet designs and the moving mic. You can generate all three in a local build.

The [build guide](BUILDING.md) explains how to generate the three virtual cabinets and import the factory sounds from the signed release. The Fire weights and my Sheffield Mix recording are packaged separately from the source. The first-party code is available under the [MIT license](LICENSE). See the [artwork terms](ARTWORK.md) and [component notices](THIRD_PARTY_NOTICES.md).

## Where I’m taking it

I’m working toward using DessAmp in my live rig. Next up for me is getting it onto iPad and iPhone. Stay tuned.

[Open an issue](https://github.com/appdess/DessDSP/issues/new) for feedback, bugs or an idea for the next build. If something sounds off, tell me which interface, amp and cabinet you used.

[Contributing](CONTRIBUTING.md) · [Working with Codex](AGENTS.md) · [Credits and licenses](CREDITS.md)
