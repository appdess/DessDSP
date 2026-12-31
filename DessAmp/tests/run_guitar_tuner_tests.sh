#!/usr/bin/env bash
set -euo pipefail

tests=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp -d "${TMPDIR:-/tmp}/dessamp-tuner.XXXXXX")
trap 'rm -rf "$out"' EXIT
clang++ -std=c++17 -O2 -Wall -Wextra -Werror "$tests/test_guitar_tuner.cpp" -o "$out/check"
"$out/check"
