#!/bin/bash
# Run against actual staged bundles in headless hosts. No device or install.
set -euo pipefail
cd "$(dirname "$0")/.."
: "${BUILD_DIR:?Set BUILD_DIR to the out-of-tree CMake build}"
: "${QA:?Set QA to a private, disposable test directory}"
: "${OUT:?Set OUT to a private directory containing the generated bank}"
: "${HEAD_AUDIO:?Set HEAD_AUDIO to the permitted raw head render used for the test}"
export PYTHONDONTWRITEBYTECODE=1 OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1 VECLIB_MAXIMUM_THREADS=1
py=${DC_PYTHON:-/usr/bin/python3}
b=$BUILD_DIR
s=${STAGE:-$b/stage}
mkdir -p "$QA"
case "$(cd "$QA" && pwd -P)/" in "$PWD/"*) echo 'Keep validation outside source.' >&2; exit 2;; esac
au="$s/DessCab.component"
vst="$s/DessCab.vst3"
listen="$s/DessCab Listen.app"
verify_bundle(){
  local bundle="$1" exe="$2" linked="$3"
  plutil -lint "$bundle/Contents/Info.plist"
  # Local tests load staged binaries directly. Check sealed bundles if supplied.
  if [[ -d "$bundle/Contents/_CodeSignature" ]]; then
    codesign --verify --strict --deep "$bundle"
  else
    # ld signed this Mach-O before the test harness formed a bundle.
    # Inspect that file outside the bundle, then prove the copy is identical.
    codesign --verify --strict "$linked"
    cmp "$linked" "$bundle/Contents/MacOS/$exe"
  fi
  [[ "$(lipo -archs "$bundle/Contents/MacOS/$exe")" == arm64 ]]
  shasum -a 256 "$bundle/Contents/MacOS/$exe"
  otool -L "$bundle/Contents/MacOS/$exe" > "$QA/$(basename "$bundle").libraries"
  if tail -n +2 "$QA/$(basename "$bundle").libraries" | grep -Ev '^[[:space:]]+(/System/Library/|/usr/lib/)'; then
    echo "Unexpected dependency" >&2; exit 1
  fi
}
verify_bundle "$au" DessCab "$b/libdcau.so"
"$py" tests/regenerate.py "$QA" "${DESSCAB_BANK:-$OUT/DessCab Collection/IRs}" "$b/Design.h" | tee "$QA/regenerate.log"
"$b/core" "$QA/chart.f32" | tee "$QA/core.log"
"$b/bank" "$QA/bank.f32" | tee "$QA/bank.log"
if [[ -n "${ALT_HEAD_F32:-}" ]]; then
  "$py" tests/bank.py "$QA" "$HEAD_AUDIO" "$ALT_HEAD_F32" | tee "$QA/bank-levels.log"
fi
"$py" tests/compare.py "$QA" "$OUT" "$HEAD_AUDIO"
"$b/testau" "$au" "$QA" | tee "$QA/au-host.log"
"$b/editorau" "$au" "$QA/AU" | tee "$QA/au-editor.log"
if cmp -s "$QA/AU-home.png" "$QA/AU-external.png"; then
  echo 'Missing host-driven editor update' >&2; exit 1
fi
names=(AU)
if [[ -x "$b/testvst" ]]; then
  verify_bundle "$vst" DessCab "$b/libdcvst.so"
  "$b/testvst" "$vst" "$QA" | tee "$QA/vst-host.log"
  names+=(VST3)
  for file in "$QA"/AU-*.f32; do cmp "$file" "$QA/VST3-${file##*/AU-}"; done
  if [[ -n "${VALIDATOR:-}" ]]; then
    "$VALIDATOR" "$vst" >"$QA/validator.log" 2>&1
    grep -E 'Result: [1-9][0-9]* tests passed, 0 tests failed' "$QA/validator.log"
  fi
fi
"$py" tests/compare.py "$QA" "$OUT" "$HEAD_AUDIO" "${names[@]}" | tee "$QA/null.log"
"$py" tests/analysis.py "$QA" AU | tee "$QA/au-grid.log"
if [[ -n "${ALT_HEAD_F32:-}" ]]; then
  "$py" tests/analysis.py "$QA" AU "$ALT_HEAD_F32" >"$QA/second-grid.log"
fi
"$py" tests/portable.py "$QA" "$OUT" "$b/portable" | tee "$QA/portable.log"
if [[ -n "${PREVIOUS_STAGE:-}" ]]; then
  scratch=$(mktemp -d "$QA/legacy.XXXXXX")
  {
    "$b/testau" "$PREVIOUS_STAGE/DessCab.component" "$scratch" --write-old
    "$b/testau" "$au" "$scratch" --read-old
    if [[ -x "$b/testvst" && -d "$PREVIOUS_STAGE/DessCab.vst3" ]]; then
      "$b/testvst" "$PREVIOUS_STAGE/DessCab.vst3" "$scratch" --write-old
      "$b/testvst" "$vst" "$scratch" --read-old
    fi
  } | tee "$QA/legacy.log"
fi
if [[ -n "${MIC_REEL:-}" ]]; then
  "$py" tests/mic_reel.py "$QA" "$MIC_REEL" | tee "$QA/mic-reel.log"
fi
if [[ -d "$listen" ]]; then
  verify_bundle "$listen" DessCabListen "$b/listenhost"
  "$listen/Contents/MacOS/DessCabListen" --verify "$QA"
  "$py" tests/check_listen.py "$QA" "$OUT" | tee "$QA/listen.log"
fi
echo 'All selected offline tests passed.'
