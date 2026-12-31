#!/usr/bin/env bash
set -Eeuo pipefail

root_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
build_dir="$(mktemp -d "${TMPDIR:-/tmp}/dessamp-resampling-tests.XXXXXX")"
trap 'rm -rf "$build_dir"' EXIT
sanitizers="${DESSAMP_RESAMPLING_SANITIZERS:-address,undefined}"

"${CXX:-clang++}" \
  -std=c++17 \
  -I"$root_dir/AudioDSPTools" \
  -fsanitize="$sanitizers" \
  -fno-omit-frame-pointer \
  -pthread \
  "$root_dir/AudioDSPTools/tests/test_resampling_container.cpp" \
  -o "$build_dir/test_resampling_container"

UBSAN_OPTIONS="${UBSAN_OPTIONS:-halt_on_error=1}" "$build_dir/test_resampling_container"
