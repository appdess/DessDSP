#!/usr/bin/env bash
set -Eeuo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
build_dir="$(mktemp -d "${TMPDIR:-/tmp}/dessamp-cabinet-test.XXXXXX")"
trap 'rm -rf "$build_dir"' EXIT

"${CXX:-clang++}" -std=c++17 -Wall -Wextra -Werror -Wno-unused-parameter \
  -I "$repo_root/NeuralAmpModelerCore/Dependencies/nlohmann" \
  -I "$repo_root/NeuralAmpModelerCore/Dependencies/eigen" \
  "$repo_root/DessAmp/tests/test_imported_cabinet.cpp" "$repo_root/AudioDSPTools/dsp/wav.cpp" \
  -o "$build_dir/test_imported_cabinet"
"$build_dir/test_imported_cabinet" "$build_dir"
