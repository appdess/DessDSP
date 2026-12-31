#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
: "${BUILD_DIR:?Specify the configured build directory}"
: "${QA:?Specify a private validation directory}"
compiler="${LLVM_CXX:-/opt/homebrew/opt/llvm/bin/clang++}"
"$compiler" -std=c++23 -O2 -g -fsanitize=realtime -isysroot "$(xcrun --show-sdk-path)" \
 -fobjc-arc -I"$BUILD_DIR" -Isrc -Iplayer -framework Accelerate -framework AppKit \
 -framework AudioToolbox -framework AudioUnit tests/Realtime.mm -o "$BUILD_DIR/rtsan"
if "$BUILD_DIR/rtsan" control ignored >"$QA/san-control.log" 2>&1;then
 echo "Positive control was not intercepted" >&2; exit 1
fi
grep -qi 'unsafe-library-call\|call to real-time unsafe\|unsafe function' "$QA/san-control.log"
for test in core au;do
 "$BUILD_DIR/rtsan" "$test" "${STAGE:-$BUILD_DIR/stage}/DessCab.component" >"$QA/san-$test.log" 2>&1
 tail -1 "$QA/san-$test.log"
done
if [[ -n "${VSTSDK:-}" && -f "$BUILD_DIR/libsteinberg.a" ]]; then
  # Instrument only the processor entry, outside host setup, queues and GUI.
  mkdir -p "$QA/san-vst"
  cp "$QA/head.f32" "$QA/san-vst/head.f32"
  "$compiler" -std=c++23 -O2 -g -fsanitize=realtime -isysroot "$(xcrun --show-sdk-path)" \
    -fobjc-arc -DRELEASE=1 -isystem "$VSTSDK" -Isrc -Iplayer -framework Accelerate \
    -framework AppKit -framework AudioToolbox -framework AudioUnit tests/TestVST.mm \
    "$BUILD_DIR/libsteinberg.a" -o "$BUILD_DIR/rtsan-vst"
  "$BUILD_DIR/rtsan-vst" "${STAGE:-$BUILD_DIR/stage}/DessCab.vst3" "$QA/san-vst" >"$QA/san-vst.log" 2>&1
  cmp "$QA/VST3-sweep.f32" "$QA/san-vst/VST3-sweep.f32"
  tail -1 "$QA/san-vst.log"
fi
