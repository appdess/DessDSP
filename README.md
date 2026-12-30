# DessAmp for Mac

My two favorite amps are my ENGL Fireball and my EVH 5150III Stealth. Lugging both to gigs kept me strong. ;)

These days I prefer a quieter option. The kids are asleep by the time I get to play, so I put those two heavy, brutal amps in one plug-in. That’s **DessAmp**.

**[Download DessAmp 0.2.3 for Mac](https://github.com/appdess/DessDSP/releases/tag/v0.2.3)** · Beta · Apple silicon · macOS 12 or later · Standalone, Audio Unit and VST3

![DessAmp running Vanta Lead, with Clean, Crunch, Lead and Fire along the bottom](docs/screenshots/vanta-lead.webp)

I’m Alexander Dess. DessDSP is where I work on guitar software with OpenAI Codex. DessAmp is free on Mac.

[Installation and release notes](https://github.com/appdess/DessDSP/releases) · [Feedback and ideas](https://github.com/appdess/DessDSP/issues)

## Two ways to model an amp

**Black-box modeling** learns how an amp changes a signal from recordings of what goes in and what comes out. **White-box modeling** starts with the circuit and calculates how its components interact as you play. I used the first for Fire and the second for Vanta.

### Fire · My Fireball at 52 settings

A single capture is a snapshot of the amp with the knobs in one position. I mostly play the lead channel on my Fireball, so I kept both volumes and the switches fixed. The five knobs I use are **Gain, Bass, Middle, Treble and Presence**.

With Codex, I adapted the A2 Full WaveNet from [Neural Amp Modeler (NAM)](https://github.com/sdatkinson/neural-amp-modeler). We gave the network the recent history of the guitar signal and the five knob positions. This is called **conditioning**. One model can then predict what comes out of the amp even between the settings I recorded.

I used 46 settings for training, one to choose between four training runs and five for the final test. The mean **error-to-signal ratio (ESR)** was **0.0220**. After subtracting the prediction from the recording, the remaining energy averaged 2.20% of the recorded signal energy. The worst setting measured 3.05%. The test used new knob positions with the same input recording.

![Fire, with its five captured controls and the extra Tight and Focus knobs](docs/screenshots/fire.webp)

**Tight and Focus aren’t on my Fireball.** I wanted to see how far we could shape the amp in software. We fine-tuned three variations and blended their weights with the original. At zero on both knobs you get the model I measured. With both at 5, each of the 10,304 adjustable weights is the average of its four versions. Only one network processes the guitar.

### Vanta · A three-channel tube circuit

My Stealth was the inspiration for Vanta. Codex helped me write a C++ circuit model with separate **Clean, Crunch and Lead** paths feeding a shared power amp. On Crunch, a 4.7 nF capacitor lets high frequencies bypass part of the Gain control. Turning that knob changes the frequency balance as well as the drive.

For each step the model solves for voltages and currents around the 12AX7 stages and keeps track of the charge on the capacitors. At a 48 kHz session rate it does that four times per sample. **Presence** and **Resonance** change the power amp’s feedback. **Volume** on the head drives that stage. **Output** sets the final level.

The transformer and power supply are approximations. I haven’t measured a full match to my own Stealth. The ESR figures above apply to Fire.

## The cabinet I call my zombie 4×12

I recorded my angled ENGL 4×12 with two Sheffields and two UK-made Vintage 30s. **Sheffield Mix** combines both speaker types. It’s the default cabinet.

I made the other three impulse responses in **DessCab**. **Three 412**, **BASALT** and **Grove 412** each have their own speaker resonances, cone response and cabinet reflections.

![BASALT with the microphone, response graph and both filters active](docs/screenshots/basalt.webp)

Drag the mic across the speaker or change its distance. Low Cut and High Cut work independently. For your own WAVs, open a folder and use the arrow keys to switch files.

## Playing DessAmp

Choose your interface and guitar input in **Preferences**. Click **Match** beside Input and play your loudest chords for five seconds. DessAmp sets a fixed trim. If the interface clips, turn down its gain first. The tuner has a **Mute** switch.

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

## Where I’m taking it

I’m working toward using DessAmp in my live rig. Next up for me is getting it onto iPad and iPhone. Stay tuned.

[Open an issue](https://github.com/appdess/DessDSP/issues/new) for feedback, bugs or an idea for the next build. If something sounds off, tell me which interface, amp and cabinet you used.

[Contributing](CONTRIBUTING.md) · [Working with Codex](AGENTS.md) · [Credits and licenses](CREDITS.md)
