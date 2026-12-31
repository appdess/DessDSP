#!/usr/bin/env bash
set -euo pipefail
out="$(mktemp -d "${TMPDIR:-/tmp}/dessamp-board.XXXXXX")"
trap 'rm -rf "$out"' EXIT
clang++ -O2 -std=c++17 -Wall -Wextra -Werror "$(dirname "$0")/test_bend.cpp" -o "$out/bend"
"$out/bend"
if [[ "${1:-}" == --controls-only ]]; then exit 0; fi
clang++ -O2 -std=c++17 -Wall -Wextra -Werror "$(dirname "$0")/test_pedalboard.cpp" -o "$out/check"
"$out/check"
clang++ -O2 -std=c++17 -Wall -Wextra -Werror "$(dirname "$0")/test_cabinet_pedals.cpp" -o "$out/cabinet"
"$out/cabinet"
