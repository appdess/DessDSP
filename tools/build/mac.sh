#!/usr/bin/env bash
# Build the selected native targets into a dedicated external directory.
set -euo pipefail
repo="$(cd "$(dirname "$0")/../.." && pwd -P)"
if [[ $# -lt 2 || "$1" != /* || "$2" != /* ]]; then
  echo "Usage: $0 /absolute/path/to/PrivateAssets /absolute/external/build-root [AU APP VST3]" >&2
  exit 2
fi
inputs="$(cd "$1" && pwd -P)"
root="$(python3 -c 'from pathlib import Path; import sys; print(Path(sys.argv[1]).resolve())' "$2")"
shift 2
if [[ $# == 0 ]]; then set -- AU APP VST3; fi
for target in "$@"; do
  case "$target" in AU|APP|VST3) ;; *) echo "Unexpected format $target" >&2; exit 2;; esac
done
case "$inputs/" in "$repo/"*) echo "Select inputs outside the checkout." >&2; exit 2;; esac
case "$root/" in //|"$repo/"*|"$inputs/"*) echo "Use a separate external build directory." >&2; exit 2;; esac
for folder in DessCab Factory Fire; do
  [[ -d "$inputs/$folder" && ! -L "$inputs/$folder" ]] || { echo "Missing real input folder: $folder" >&2; exit 1; }
done
project="$repo/DessAmp"
work="$root/scratch.noindex"
for directory in "$work" "$root/builds" "$work/products" "$work/obj" "$work/sym"; do
  [[ ! -L "$directory" ]] || { echo "Refusing linked output $directory" >&2; exit 2; }
  mkdir -p "$directory"
done

export PYTHONDONTWRITEBYTECODE=1
for target in "$@"; do
  case "$target" in
    AU) ext=component;;
    APP) ext=app;;
    VST3) ext=vst3;;
  esac
  bundle="$root/builds/$target/DessAmp.$ext"
  for directory in "$root/builds/$target" "$bundle" "$work/products/$target" "$work/obj/$target" "$work/sym/$target"; do
    [[ ! -L "$directory" ]] || { echo "Refusing linked output $directory" >&2; exit 2; }
  done
  xcodebuild -project "$project/projects/DessAmp-macOS.xcodeproj" -jobs "${VANTA_JOBS:-1}" \
    -target "$target" -configuration Release ARCHS=arm64 ONLY_ACTIVE_ARCH=YES MACOSX_DEPLOYMENT_TARGET=12.0 \
    CODE_SIGNING_ALLOWED=NO CODE_SIGNING_REQUIRED=NO \
    VANTA_FACTORY_DIR="$inputs/Factory" VANTA_IR_DIR="$inputs/DessCab" VANTA_FIRE_DIR="$inputs/Fire" \
    CONFIGURATION_BUILD_DIR="$work/products/$target" SYMROOT="$work/sym/$target" \
    OBJROOT="$work/obj/$target" DSTROOT="$root/builds/$target" build
  test -x "$bundle/Contents/MacOS/DessAmp"
  for resource in DessAmp/vanta@2x.png DessAmp/vanta-pedals-pre@2x.png DessAmp/vanta-pedals-post@2x.png DessAmp/vanta-treadle@2x.png IRs/SHFLD-Mix.wav 'IRs/Three 412.wav' IRs/BASALT.wav 'IRs/Grove 412.wav' Fire/Original.dess PrivacyInfo.xcprivacy; do
    test -f "$bundle/Contents/Resources/$resource"
  done
  echo "Built $bundle"
done
