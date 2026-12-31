#!/usr/bin/env bash
# Run only against an explicit build output folder. No system AU registration.
set -euo pipefail
if [[ $# != 1 || "$1" != /* || "$1" == / ]]; then
  echo "Usage: $0 /absolute/path/to/build-root" >&2
  exit 2
fi
root="$(cd "$1" && pwd -P)"
repo="$(cd "$(dirname "$0")/../.." && pwd -P)"
cd "$repo"
testdir="$repo/DessAmp/tests"
component="$root/builds/AU/DessAmp.component/Contents"
test -x "$component/MacOS/DessAmp"
mkdir -p "$root/scratch.noindex/tmp"
export TMPDIR="$root/scratch.noindex/tmp" PYTHONDONTWRITEBYTECODE=1
bash "$testdir/run_vanta_tests.sh"
bash "$testdir/run_au_state_migration_test.sh" --component-binary "$component/MacOS/DessAmp"
bash "$testdir/run_vanta_au_test.sh" --component-binary "$component/MacOS/DessAmp"
bash "$testdir/run_coreaudio_duplex_tests.sh"
python3 -B -m unittest discover -s "$testdir" -p "test_*.py"
bash "$testdir/run_vanta_fire_test.sh" "$component/Resources/Fire"
