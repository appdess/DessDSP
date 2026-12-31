# Build DessAmp for Apple silicon

Use a Mac with full Xcode, the command line tools and Python 3.11 or newer. This tree includes the C++ dependencies. The release targets arm64 and macOS 12 or later. Open Xcode once to finish installing the developer tools.

The local iPlug2 changes in `iPlug/APP` handle mono guitar input, separate input and output devices with matching names, sample-rate selection and device changes in Preferences. Run `python3 -B -m unittest discover -s DessAmp/tests -p test_standalone_input.py` and `bash DessAmp/tests/run_coreaudio_duplex_tests.sh` to check these paths without hardware.

## Get the source

Use `main` for current development. For a specific release, use the source revision linked in its release notes. The original `v0.2.5` tag predates the source upload.

```sh
git clone https://github.com/appdess/DessDSP.git
cd DessDSP
```

## Start with the cabinets

You can generate the three synthetic cabinets and test the convolution engine without installing DessAmp. The test uses NumPy and Apple’s audio frameworks. Run the commands from the repository root in the same terminal.

```sh
WORK="$(mktemp -d "$HOME/DessAmp-build.XXXXXXXX")"
python3 -m venv "$WORK/venv"
export PATH="$WORK/venv/bin:$PATH"
"$WORK/venv/bin/python" -m pip install numpy
PYTHON="$WORK/venv/bin/python" bash tools/build/cabinet.sh "$WORK/cabinets"
```

Open `$WORK/cabinets/IRs` to hear the results in your own IR loader. See [DessCab](DessCab/README.md) for the speaker model, microphone and controls.

## Build the app, Audio Unit and VST3

Use the same terminal so `WORK` points to the external directory created above.

The full build uses the artwork and fonts from this revision and eight factory sounds from the matching DessAmp release. Use the matching [0.2.5 Mac installer](https://github.com/appdess/DessDSP/releases/tag/v0.2.5) to install the app, AU or VST3. You only need one of the three formats. The importer reads the four cabinets and four Fire model files, verifies each SHA-256 digest and writes a new private directory. It leaves the installed product, presets and audio settings untouched. Keep the sounds outside Git.

```sh
python3 -B tools/build/inputs_from_bundle.py /Applications/DessAmp.app "$WORK/inputs"
bash tools/build/mac.sh "$WORK/inputs" "$WORK/local" APP AU VST3
bash tools/build/check-mac.sh "$WORK/local"
```

Substitute the actual bundle path if you chose a different install location. A missing, altered or mismatched asset stops the build. For faster iterations, pass only `AU` as the last argument to `mac.sh`. The audio checks require the AU.

Use `bash tools/qa/editors.sh "$WORK/local" "$WORK/editors"` in a graphical Mac session to exercise the AU and VST3. It saves logs and screenshots to a new report directory. Verify physical audio routing and playing latency separately.

The test bundles stay in `$WORK/local/builds`. The bundles and executables use `DessAmp`. Bundle identifiers keep the `DessAmpVanta` suffix for existing sessions. These scripts leave your installed software alone and skip distribution signing. To try the packaged beta in a DAW, use the signed installer from the matching release.

See the [license](LICENSE) and [component notices](THIRD_PARTY_NOTICES.md) before sharing changes.
