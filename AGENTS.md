# Working on DessDSP with Codex

Start with the [project overview](README.md) and [contribution guide](CONTRIBUTING.md). Alexander Dess and OpenAI Codex developed DessAmp together. Read [Building DessAmp](BUILDING.md) and the affected guide before changing code.

| Area | Guide |
| --- | --- |
| App, plug-ins, presets and pedals | [DessAmp](DessAmp/AGENTS.md) |
| Vanta circuit and Fire model | [Native DSP](NeuralAmpModelerCore/AGENTS.md) |
| Speaker design, microphone and convolution | [DessCab](DessCab/AGENTS.md) |
| Mac builds, exact hosts and reports | [Tools](tools/AGENTS.md) |

Use `main` as the development base. Start each experiment on a branch from the current `origin/main`. The Mac beta has a separate release tag. Keep the release tag and installer unchanged when working on source.

Keep the vendored code in `iPlug2` and `AudioDSPTools` narrow. Preserve all licenses. Keep control IDs, state layout and the technical host ID stable. Avoid file I/O, allocation and locks on the audio thread.

- For a bug report, record the DessAmp version, Mac, host, sample rate and the shortest steps that reproduce it. Keep observed behavior separate from suggestions.
- For a sound comparison, play the same guitar take through both settings, match levels and record the amp, cabinet, microphone and active pedals. Report what you heard separately from what you measured.
- For a screenshot, use the actual editor. Check the labels at normal size and remove identifying paths or preset names. Link to files that are in this repository.
- Respect the [credits](CREDITS.md). Keep private audio, credentials, signing files and unlicensed assets out of issues and commits.
- Keep changes small. Check links and images. Explain what you tested and what still needs a Mac or a musician to verify. Leave tagging, uploads and release changes to the maintainer.
