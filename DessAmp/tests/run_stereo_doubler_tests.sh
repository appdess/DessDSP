#!/usr/bin/env bash
set -Eeuo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
source_file="$repo_root/DessAmp/tests/test_stereo_doubler.cpp"
build_dir="${TMPDIR:-/tmp}/dessamp-player-shell-identity-test"
binary="$build_dir/test_stereo_doubler"

mkdir -p "$build_dir"
clang++ -std=c++17 -Wall -Wextra -Werror -O1 "$source_file" -o "$binary"
"$binary"
