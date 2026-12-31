#!/usr/bin/env bash
# The normal test gate is public. This extra check uses the owner's private files.
set -euo pipefail
repo="$(cd "$(dirname "$0")/../.." && pwd)"
core="$repo/NeuralAmpModelerCore"
test -f "${1:?Pass the staged Contents/Resources/Fire directory}/Original.dess"
out="$(mktemp -d "${TMPDIR:-/tmp}/vanta-fire.XXXXXX")"
trap 'rm -f "$out/test_vanta_fire"; rmdir "$out"' EXIT
"${CXX:-clang++}" -std=c++17 -O3 -DDESSAMP_VANTA=1 \
  -I"$core" -I"$core/Dependencies/eigen" -I"$core/Dependencies/nlohmann" \
  "$repo/DessAmp/tests/test_vanta_fire.cpp" "$core"/NAM/*.cpp \
  "$core/tools/test/allocation_tracking.cpp" -ldl -o "$out/test_vanta_fire"
"$out/test_vanta_fire" "$1"
