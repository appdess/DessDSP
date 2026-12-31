#!/usr/bin/env bash
set -euo pipefail
repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
test_dir="$(mktemp -d "${TMPDIR:-/tmp}/dessamp-interface-input.XXXXXX")"
trap 'rm -f "$test_dir/test_interface_input"; rmdir "$test_dir"' EXIT
clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
  "$repo_root/DessAmp/tests/test_interface_input.cpp" -o "$test_dir/test_interface_input"
"$test_dir/test_interface_input"
