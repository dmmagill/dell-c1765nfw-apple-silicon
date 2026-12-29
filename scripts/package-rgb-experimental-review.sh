#!/bin/zsh
# SPDX-License-Identifier: MIT
# Build and inspect a review artifact only. It never installs, starts CUPS,
# creates a queue, or contacts a printer.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/dist"
WORK="$(mktemp -d /private/tmp/dell-rgb-experimental-package.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
PAYLOAD="$WORK/payload"
STAMP="$(date -u +%Y%m%d%H%M%S)"
VERSION="0.1.$STAMP"
NAME="Dell-C1765-RGB-Experimental-Review-$STAMP.pkg"
FILTER="/usr/libexec/cups/filter/dell-c1765-rgb-experimental-filter"
PPD="/Library/Printers/PPDs/Contents/Resources/Dell C1765 RGB Experimental.ppd.gz"

cd "$ROOT"
CLANG_MODULE_CACHE_PATH=/private/tmp/color-laser-clang-cache \
SWIFTPM_MODULECACHE_OVERRIDE=/private/tmp/color-laser-swiftpm-cache \
swift build --product dell-c1765-rgb-experimental-filter --disable-sandbox

mkdir -p "$PAYLOAD/usr/libexec/cups/filter" \
  "$PAYLOAD/Library/Printers/PPDs/Contents/Resources" "$OUT"
install -m 755 "$ROOT/.build/debug/dell-c1765-rgb-experimental-filter" "$PAYLOAD$FILTER"
gzip -n -c "$ROOT/Assets/Dell C1765 RGB Experimental.ppd" > "$PAYLOAD$PPD"
xattr -cr "$PAYLOAD"
find "$PAYLOAD" -name '._*' -type f -delete

pkgbuild --root "$PAYLOAD" --identifier com.dell.c1765.rgb.experimental.review \
  --version "$VERSION" --install-location / "$OUT/$NAME"

EXPANDED="$WORK/expanded"
pkgutil --expand-full "$OUT/$NAME" "$EXPANDED"
CHECK="$EXPANDED/Payload"
[[ -x "$CHECK$FILTER" ]]
[[ "$(lipo -archs "$CHECK$FILTER")" == *arm64* ]]
[[ ! "$(lipo -archs "$CHECK$FILTER")" == *x86_64* ]]
gzip -dc "$CHECK$PPD" | grep -Fx '*cupsFilter: "application/vnd.cups-raster 0 dell-c1765-rgb-experimental-filter"' >/dev/null
gzip -dc "$CHECK$PPD" | grep -Fx '*PageSize Letter/US Letter: "<</PageSize [612 792]/ImagingBBox null>>setpagedevice"' >/dev/null
gzip -dc "$CHECK$PPD" | grep -Fx '*ColorModel RGB/Color: "<</cupsBitsPerPixel 24/cupsBitsPerColor 8/cupsColorSpace 1/cupsColorOrder 0>>setpagedevice"' >/dev/null
gzip -dc "$CHECK$PPD" | grep -Fx '*MediaType Plain/Plain: "<</MediaType(Plain)/cupsMediaType 0>>setpagedevice"' >/dev/null
! strings "$CHECK$FILTER" | grep -Eiq 'node|jbgtopbm|clean-room-t82-minimal|template'
[[ -z "$(find "$CHECK" -type f \( -name '*.prn' -o -name '*.jbg' -o -name '*.pbm' -o -name '*.ras' -o -name '*.mjs' -o -name '*node*' \) -print -quit)" ]]
[[ ! -e "$CHECK/usr/libexec/cups/filter/dell-c1765-print-filter" ]]
[[ ! -e "$CHECK/usr/libexec/cups/filter/dell-c1765-gray-experimental-filter" ]]
[[ ! -e "$CHECK/Library/Printers/PPDs/Contents/Resources/Dell C1765 Gray Experimental.ppd.gz" ]]
[[ -z "$(find "$EXPANDED" -path '*/Scripts/*' -type f -print -quit)" ]]
shasum -a 256 "$OUT/$NAME" > "$OUT/$NAME.sha256"
print "Review package built and audited: $OUT/$NAME"
