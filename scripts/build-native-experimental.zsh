#!/bin/zsh
# Build the native ARM64 fixed-profile filters and dispatcher without SwiftPM.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SDK="$(xcrun --sdk macosx --show-sdk-path)"
OUT="$ROOT/.build/native-experimental"
mkdir -p "$OUT"
CLANG="$(xcrun --sdk macosx -f clang)"
COMMON=( -arch arm64 -O2 -Wall -Wextra -Werror -isysroot "$SDK" -I"$SDK/usr/include" )

"$CLANG" "${COMMON[@]}" \
  "$ROOT/Sources/DellCUPSRGBExperimentalFilter/main.c" -lcups \
  -o "$OUT/dell-c1765-rgb-experimental-filter"
"$CLANG" "${COMMON[@]}" \
  "$ROOT/Sources/DellCUPSGrayExperimentalFilter/main.c" \
  "$ROOT/Sources/DellCUPSGrayExperimentalFilter/gray_renderer.c" \
  "$ROOT/Sources/DellCUPSGrayExperimentalFilter/native_t82.c" -lcups \
  -o "$OUT/dell-c1765-gray-experimental-filter"
"$CLANG" "${COMMON[@]}" \
  "$ROOT/Sources/DellCUPSExperimentalDispatch/main.c" \
  -lcups \
  -o "$OUT/dell-c1765-experimental-dispatch"

for binary in "$OUT"/*; do
  [[ "$(lipo -archs "$binary")" == arm64 ]]
done
echo "Native ARM64 filters built in $OUT"
