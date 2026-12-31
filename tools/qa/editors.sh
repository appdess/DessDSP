#!/usr/bin/env bash
# Load by exact path in isolated Cocoa windows. No host registration.
set -euo pipefail
installed=false
if [[ $# -ge 1 && "$1" == "--installed" ]]; then
  installed=true
  shift
fi
if [[ $# != 2 || "$1" != /* || "$2" != /* ]]; then
  echo "Usage: $0 [--installed] /absolute/build-or-install-root /absolute/new-report-dir" >&2
  exit 2
fi
cd "$(dirname "$0")/../.."
out="$(cd "$1" && pwd -P)"
dir="$(python3 -c 'from pathlib import Path; import sys; print(Path(sys.argv[1]).resolve())' "$2")"
if $installed; then
  stem="$(cd "$out/Library/Audio/Plug-Ins" && pwd -P)"
  au="$stem/Components/DessAmp.component/Contents"
  vst="$stem/VST3/DessAmp.vst3"
else
  stem="$out/builds"
  au="$stem/AU/DessAmp.component/Contents"
  vst="$stem/VST3/DessAmp.vst3"
fi
case "$dir/" in //|"$PWD/"*|"$stem/"*|*.app/*|*.component/*|*.vst3/*)
  echo "Select a separate report directory." >&2; exit 2;;
esac
test -x "$au/MacOS/DessAmp"
test -x "$vst/Contents/MacOS/DessAmp"
mkdir -p "$(dirname "$dir")"
mkdir "$dir"
mkdir "$dir/proof"
export DESSAMP_TEST_REPORT="$dir"
tmp="$(mktemp -d "$dir/qa.XXXXXXXX")"
trap 'rm -r "$tmp"' EXIT
export DESSAMP_TEST_TEMP="$tmp"
common=(-std=c++17 -framework Cocoa -framework AudioToolbox -framework CoreFoundation)
core=NeuralAmpModelerCore
sdk=iPlug2/Dependencies/IPlug/VST3_SDK
clang++ "${common[@]}" -fobjc-arc -Wno-deprecated-declarations -Wno-unused-parameter \
  -IDessAmp/tests -I"$core" -I"$core/Dependencies/nlohmann" -I"$core/Dependencies/eigen" \
  -framework AudioUnit tools/qa/editor_au.mm -o "$tmp/editor_au"
clang++ "${common[@]}" -DNDEBUG -I"$sdk" tools/qa/editor_vst3.mm \
  "$sdk/pluginterfaces/base/"{funknown,coreiids}.cpp "$sdk/public.sdk/source/vst/vstinitiids.cpp" \
  "$sdk/public.sdk/source/common/memorystream.cpp" "$sdk/public.sdk/source/vst/hosting/parameterchanges.cpp" -o "$tmp/editor_vst3"

mkdir -p "$tmp/long-bank" "$tmp/cab-test" "$tmp/home/Library/Application Support"
export HOME="$tmp/home" CFFIXED_USER_HOME="$tmp/home"
for n in {1..16}; do
  cp "$au/Resources/IRs/Three 412.wav" "$tmp/long-bank/Cab $n.wav"
done
cp "$au/Resources/IRs/Three 412.wav" "$tmp/cab-test/Take 1.wav"
cp "$au/Resources/IRs/BASALT.wav" "$tmp/cab-test/Take 2.WAV"
cp "$au/Resources/IRs/SHFLD-Mix.wav" "$tmp/cab-test/Take 10.wav"
printf bad > "$tmp/cab-test/Take 3.wav"
shasum -a 256 "$au/MacOS/DessAmp" "$vst/Contents/MacOS/DessAmp" > "$dir/binaries.sha256"
"$tmp/editor_au" "$au/MacOS/DessAmp" factory > "$dir/factory.log" 2>&1
"$tmp/editor_au" "$au/MacOS/DessAmp" match > "$dir/match.log" 2>&1
"$tmp/editor_au" "$au/MacOS/DessAmp" controls > "$dir/controls.log" 2>&1
"$tmp/editor_au" "$au/MacOS/DessAmp" presets > "$dir/presets.log" 2>&1
"$tmp/editor_au" "$au/MacOS/DessAmp" pedals > "$dir/pedals.log" 2>&1
"$tmp/editor_au" "$au/MacOS/DessAmp" midi > "$dir/midi.log" 2>&1
"$tmp/editor_vst3" "$vst" > "$dir/vst3.log" 2>&1
for image in blue-boost double-take au-tuner-mute vst3-tuner-mute interface-header interface-open interface-apply interface-fire interface-vanta interface-lower interface-gain interface-outside vst3-interface controller conflict learned midi-cab au-cuts au-drive-switch au-sweep-up au-sweep-down vst3-drive-switch vst3-sweep-up vst3-sweep-down au au-fire au-pre au-pitch au-heel au-toe au-post au-feedback vst3-feedback basalt custom-next au-folder-scroll recalled vst3 vst3-fire vst3-grove vst3-pre vst3-pitch vst3-heel vst3-toe vst3-post; do
  test -s "$dir/proof/$image.png"
done
echo "AU control, IR browsing, MIDI Learn, preset and VST3 recall checks passed. Evidence in $dir"
