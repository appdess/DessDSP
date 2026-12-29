# DessDSP

**DessAmp is a guitar amp for Mac.** I wanted to play my two favorite heads on headphones after my kids went to sleep. I built one from recordings of my Fireball and the other by modeling a tube circuit.

![DessAmp running Vanta Lead, with the three Vanta channels and Fire along the bottom](docs/screenshots/vanta-lead.webp)

**Mac beta in testing** · Apple silicon · Standalone · Audio Unit · VST3

I’m Alexander Dess. I play guitar, and I built DessAmp with OpenAI Codex as an experiment. The Mac version will be free. [Open an issue](https://github.com/appdess/DessDSP/issues/new) if something breaks or you have an idea. [Releases](https://github.com/appdess/DessDSP/releases) will carry verified builds when they are ready.

## Plug in

Select your interface in Preferences. Click **Match** beside Input and play your loudest chords for five seconds. DessAmp sets a fixed input trim. If the interface clips, lower its gain and try again.

## Two ways to build an amp

**Vanta** has Clean, Crunch and Lead channels. The circuit model calculates how the tube stages, tone controls and power section react as you play. Try increasing Volume on the head and backing off Output at the top. Listen for what changes in the attack at roughly the same loudness.

**Fire** uses a neural network trained on my ENGL Fireball. It takes the guitar signal and five knob positions. Start with Tight and Focus at zero to hear the original model.

![Fire, with gain, bass, mid, treble, presence, tight and focus](docs/screenshots/fire.webp)

## DessCab

Sheffield Mix is my own impulse response. My ENGL 4×12 has two Sheffield speakers and two UK-made Vintage 30s. The mix combines both speaker types.

The other eight cabinets are synthetic IRs we designed from scratch. Three 412 and BASALT were the first two I picked by ear. Arc, Grove, Crown, Vault, Ember and Rift round out the bank.

Start at 23% and 1 cm. Move the mic toward the rim, pull it back, or switch the low cut and high cut on separately. You can also load your own WAV files and step through a folder with the arrows.

![BASALT with mic placement, cabinet response and both filters active](docs/screenshots/basalt.webp)

## Pedals and MIDI

| Before the amp | After the cab |
| --- | --- |
| [![Pitch, Sweep, Wah, Comp and Overdrive](docs/screenshots/pre-fx.webp)](docs/screenshots/pre-fx.webp) | [![EQ, Chorus, Delay and Reverb](docs/screenshots/post-fx.webp)](docs/screenshots/post-fx.webp) |
| Pitch, Sweep, Wah, Comp, Overdrive | EQ, Chorus, Delay, Reverb |

Press any footswitch to switch that pedal in or out. Hold **Sweep** and watch the bar rise, then release to bring the pitch back. Shift stays in the top strip. Open **MIDI**, pick a control, choose **Learn** and move your controller.

<details>
<summary>Show the MIDI assignments</summary>

![MIDI Learn for the overdrive footswitch](docs/screenshots/midi.webp)

</details>

## Double Take

The original stays in time. **Delay** sets how late the copy plays. **Humanize** varies the copy’s timing and level as you pick, with a slow drift between notes. **Width** moves the two takes from the center to opposite sides. **Mix** runs from the original alone to the copy alone, with both at equal levels halfway.

## Get involved

[Contribution guide](CONTRIBUTING.md) · [Codex instructions](AGENTS.md) · [Issues](https://github.com/appdess/DessDSP/issues) · [Credits](CREDITS.md)

This repository starts with the project overview and issue tracker. Source and downloads are still in preparation. Please keep private recordings and paid sound libraries out of public issues.
