#!/bin/zsh
# SPDX-License-Identifier: MIT
# Build only a review artifact. This script never installs a package, creates
# a CUPS queue, changes a production filter, or contacts a printer.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/dist"
WORK="$(mktemp -d /private/tmp/dell-gray-experimental-package.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
PAYLOAD="$WORK/payload"
VERSION="0.1.$(date -u +%Y%m%d%H%M%S)"
NAME="Dell-C1765-Gray-Experimental-Review-$(date -u +%Y%m%d%H%M%S).pkg"
SUPPORT="/Library/Application Support/Dell C1765 Gray Experimental"
PPD="/Library/Printers/PPDs/Contents/Resources/Dell C1765 Gray Experimental.ppd.gz"
FILTER="/usr/libexec/cups/filter/dell-c1765-gray-experimental-filter"
TABLE="/Library/Application Support/Dell C1765 Gray Experimental/normal-screen-black-648.bin"
TEMPLATE="/Library/Application Support/Dell C1765 Gray Experimental/gray-a4-600-standard-auto-false-template.prn"

[[ -f "$TABLE" && "$(wc -c < "$TABLE" | tr -d ' ')" == "648" ]] || {
    print -u2 "Missing recovered 648-byte Gray screen table: $TABLE"; exit 1
}
[[ -f "$TEMPLATE" ]] || { print -u2 "Missing retained one-plane framing template: $TEMPLATE"; exit 1; }

cd "$ROOT"
CLANG_MODULE_CACHE_PATH=/private/tmp/color-laser-clang-cache \
SWIFTPM_MODULECACHE_OVERRIDE=/private/tmp/color-laser-swiftpm-cache \
swift build --product dell-c1765-gray-experimental-filter --disable-sandbox

mkdir -p "$PAYLOAD/usr/libexec/cups/filter" \
    "$PAYLOAD/Library/Printers/PPDs/Contents/Resources" "$PAYLOAD$SUPPORT" "$OUT"
install -m 755 "$ROOT/.build/debug/dell-c1765-gray-experimental-filter" "$PAYLOAD$FILTER"
install -m 644 "$TABLE" "$PAYLOAD$SUPPORT/normal-screen-black-648.bin"
install -m 644 "$TEMPLATE" "$PAYLOAD$SUPPORT/gray-a4-600-standard-auto-false-template.prn"
install -m 644 "$ROOT/experimental/GRAY_EXPERIMENTAL_REVIEW.md" "$PAYLOAD$SUPPORT/README.md"
gzip -n -c "$ROOT/Assets/Dell C1765 Gray Experimental.ppd" > "$PAYLOAD$PPD"
# Metadata sidecars are not payload data.  Keep the review artifact portable
# and fail validation if the managed Documents volume reattaches any.
xattr -cr "$PAYLOAD"
find "$PAYLOAD" -name '._*' -type f -delete

COPYFILE_DISABLE=1 pkgbuild --root "$PAYLOAD" \
    --identifier com.dell.c1765.gray.experimental.review \
    --version "$VERSION" --install-location / "$OUT/$NAME"

EXPANDED="$WORK/expanded"
pkgutil --expand-full "$OUT/$NAME" "$EXPANDED"
CHECK="$EXPANDED/Payload"
[[ -x "$CHECK$FILTER" ]]
[[ "$(lipo -archs "$CHECK$FILTER")" == *arm64* ]]
[[ ! "$(lipo -archs "$CHECK$FILTER")" == *x86_64* ]]
[[ "$(wc -c < "$CHECK$SUPPORT/normal-screen-black-648.bin" | tr -d ' ')" == "648" ]]
cmp "$TABLE" "$CHECK$SUPPORT/normal-screen-black-648.bin"
cmp "$TEMPLATE" "$CHECK$SUPPORT/gray-a4-600-standard-auto-false-template.prn"
[[ ! -e "$CHECK$SUPPORT/build-gray-key-review-candidate.mjs" ]]
[[ ! -e "$CHECK$SUPPORT/clean-room-t82-minimal.mjs" ]]
! strings "$CHECK$FILTER" | grep -Eiq 'node|jbgtopbm|homebrew'
gzip -dc "$CHECK$PPD" | grep -Fx '*cupsFilter: "application/vnd.cups-raster 0 dell-c1765-gray-experimental-filter"' >/dev/null
gzip -dc "$CHECK$PPD" | grep -Fx '*DefaultPageSize: A4' >/dev/null
gzip -dc "$CHECK$PPD" | grep -Fx '*DefaultDrvResolution: 600dpi' >/dev/null
grep -Fq 'PE bytes 6' "$CHECK$SUPPORT/README.md"
[[ ! -e "$CHECK/Library/Printers/PPDs/Contents/Resources/Apple Silicon Dell C1765nfw Color MFP.ppd.gz" ]]
[[ ! -e "$CHECK/usr/libexec/cups/filter/dell-c1765-print-filter" ]]
[[ -z "$(find "$CHECK" -name '._*' -type f -print -quit)" ]]
print "Review package built and validated: $OUT/$NAME"
