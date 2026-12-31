#!/usr/bin/env bash
# Verify the three cabinet designs and standalone portable engine, without a plug-in SDK.
set -euo pipefail
repo="$(cd "$(dirname "$0")/../.." && pwd -P)"
if [[ $# != 1 || "$1" != /* || "$1" == / ]]; then
  echo "Usage: $0 /absolute/external/cabinet-output" >&2
  exit 2
fi
python="${PYTHON:-python3}"
export PYTHONDONTWRITEBYTECODE=1
out="$("$python" -c 'from pathlib import Path; import sys; print(Path(sys.argv[1]).resolve())' "$1")"
case "$out/" in //|"$repo/"*) echo "Select an external output folder." >&2; exit 2;; esac
mkdir -p "$out"
cd "$repo"
if [[ -L "$out/IRs" ]]; then echo "Refusing linked IR folder." >&2; exit 2; fi
tmp="$(mktemp -d "$out/cabinet.XXXXXXXX")"
trap 'rm -r "$tmp"' EXIT
"$python" -B DessCab/tools/synthesize.py --wav "$out/IRs" --header "$tmp/Design.h"
"$python" -B - "$out/IRs" <<'PY'
import hashlib
from pathlib import Path
import sys
import wave
sys.path.insert(0, "DessAmp/scripts")
from vanta_resources import DESSCAB
bank = Path(sys.argv[1])
if set(p.name for p in bank.glob("*.wav")) != DESSCAB.keys():
    sys.exit("Unexpected WAV inventory")
for name, expected in DESSCAB.items():
    p = bank / name
    if p.is_symlink() or hashlib.sha256(p.read_bytes()).hexdigest() != expected:
        sys.exit(f"Changed IR {name}")
    with wave.open(str(p), "rb") as source:
        if source.getparams()[:4] != (1, 3, 48000, 4096):
            sys.exit(f"Unexpected WAV format {name}")
print(f"Verified {len(DESSCAB)} original cabinet WAVs at 48 kHz, mono, PCM24, 4096 taps.")
PY
"${CXX:-clang++}" -std=c++23 -O2 -I"$tmp" -IDessCab/src -IDessCab/player \
  DessCab/tests/core.cpp -framework Accelerate -framework AudioToolbox -framework CoreAudio -o "$tmp/core"
"$tmp/core" "$tmp/curves.f32"
mv "$tmp/curves.f32" "$out/curves.f32"
echo "Verified cabinet engine and display curves."
