#!/bin/bash
set -euo pipefail
src="$(cd "$(dirname "$0")/.." && pwd)"
: "${BUILD_DIR:?Set BUILD_DIR to a separate scratch directory}"
: "${AUSDK:?Set AUSDK to Apple AudioUnitSDK source directory}"
mkdir -p "$BUILD_DIR"
case "$(cd "$BUILD_DIR" && pwd -P)/" in "$src/"*) echo 'Keep build files outside the source' >&2; exit 2;; esac
cmake -S "$src" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 -DAUSDK="$AUSDK" -DVSTSDK="${VSTSDK:-}" -DDC_PYTHON="${DC_PYTHON:-/usr/bin/python3}"
