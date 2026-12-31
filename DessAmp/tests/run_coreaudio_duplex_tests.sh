#!/bin/bash
set -euo pipefail

if [[ "$(uname -s)" != Darwin ]]; then
  echo "Skipping macOS CoreAudio tests on $(uname -s)"
  exit 0
fi

here="$(cd "$(dirname "$0")" && pwd)"
tmp="$(mktemp -d)"
trap 'rm -r "$tmp"' EXIT

clang++ -std=c++17 -D__MACOSX_CORE__ -Wno-deprecated-declarations -Wno-vla \
  -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer \
  -I"$here/../../iPlug2/Dependencies/IPlug/RTAudio" "$here/test_coreaudio_duplex.cpp" \
  -framework CoreAudio -framework CoreFoundation -o "$tmp/coreaudio_duplex"
"$tmp/coreaudio_duplex"
