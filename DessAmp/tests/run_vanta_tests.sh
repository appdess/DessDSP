#!/usr/bin/env bash
set -euo pipefail
project="$(cd "$(dirname "$0")/../.." && pwd)"
core="$project/NeuralAmpModelerCore"
out="$(mktemp -d "${TMPDIR:-/tmp}/vanta.XXXXXX")"
trap 'rm -f "$out/test_vanta" "$out/test_interface_input"; rmdir "$out"' EXIT
"${CXX:-clang++}" -std=c++17 -O2 -Wall -Wextra -Werror -I "$core" \
  "$project/DessAmp/tests/test_vanta.cpp" "$core/tools/test/allocation_tracking.cpp" \
  -ldl -o "$out/test_vanta"
"$out/test_vanta"
"${CXX:-clang++}" -std=c++17 -O2 -Wall -Wextra -Werror \
  "$project/DessAmp/tests/test_interface_input.cpp" -o "$out/test_interface_input"
"$out/test_interface_input"
