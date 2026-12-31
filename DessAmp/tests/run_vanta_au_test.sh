#!/usr/bin/env bash
set -euo pipefail
repo="$(cd "$(dirname "$0")/../.." && pwd)"
out="$(mktemp -d "${TMPDIR:-/tmp}/vanta-au.XXXXXX")"
trap 'rm -f "$out/test_vanta_au" "$out/"*.wav; rmdir "$out"' EXIT
core="$repo/NeuralAmpModelerCore"
clang++ -std=c++17 -Wall -Wextra -Werror -Wno-unused-parameter \
  -I "$core" -I "$core/Dependencies/nlohmann" -I "$core/Dependencies/eigen" \
  -framework AudioToolbox -framework AudioUnit -framework CoreFoundation \
  "$repo/DessAmp/tests/test_vanta_au.mm" -o "$out/test_vanta_au"
VANTA_TEST_DIR="$out" "$out/test_vanta_au" "$@"
