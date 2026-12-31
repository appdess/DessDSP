#!/usr/bin/env bash
# Called by the repository gate with the configured CMake build of the native Core.
set -euo pipefail
core_build=${1:?pass the Core CMake build directory}
root=$(cd "$(dirname "$0")/../.." && pwd)
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT
cd "$root"
objects=()
while IFS= read -r -d '' object; do objects+=("$object"); done < <(find "$core_build/tools/CMakeFiles/nam_core_tools.dir" -name '*.o' -print0)
xcrun --sdk macosx clang++ -isysroot "$(xcrun --sdk macosx --show-sdk-path)" -std=c++17 -fobjc-arc \
  -DDESSAMP_TONE3000_CLIENT_ID=fixture -INeuralAmpModelerCore/Dependencies/nlohmann \
  -INeuralAmpModelerCore/Dependencies/eigen DessAmp/tests/test_tone3000_picker.mm \
  "${objects[@]}" -framework AppKit -framework AuthenticationServices -o "$scratch/test"
for model in wavenet wavenet_a2_max; do
  "$scratch/test" "NeuralAmpModelerCore/example_models/$model.nam" "$scratch/library"
done
