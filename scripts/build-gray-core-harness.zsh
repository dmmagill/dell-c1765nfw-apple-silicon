#!/bin/zsh
# SPDX-License-Identifier: MIT
# Builds an uninstalled ARM64 harness with only the extracted core and encoder.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-/private/tmp/dell-gray-core-harness}"
/usr/bin/clang -arch arm64 -std=c11 -O2 -Wall -Wextra -Werror \
  "$ROOT/scripts/gray-core-harness.c" \
  "$ROOT/Sources/DellCUPSGrayExperimentalFilter/gray_renderer.c" \
  "$ROOT/Sources/DellCUPSGrayExperimentalFilter/native_t82.c" \
  -o "$OUT"
/usr/bin/file "$OUT"
/usr/bin/otool -L "$OUT"
