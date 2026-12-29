#!/bin/zsh
# Build and audit a review package only. No install, queue, listener, backend,
# physical printer, or network operation is performed by this script.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
VERSION="0.2.${STAMP//[!0-9]/}"
OUT="$ROOT/dist"
PKG="$OUT/Dell-C1765nfw-Experimental-Local-$STAMP.pkg"
WORK="$(mktemp -d /private/tmp/dell-c1765-combined-review.XXXXXX)"
PAYLOAD="$WORK/payload"
EXPANDED="$WORK/expanded"
STAGE="$WORK/serverbin"
trap 'rm -rf "$WORK"' EXIT

FILTER_DIR="/usr/libexec/cups/filter"
PPD_PATH="/Library/Printers/PPDs/Contents/Resources/Dell C1765nfw Experimental.ppd.gz"
SUPPORT_PATH="/Library/Application Support/Dell C1765 Experimental"
ASSETS="$ROOT/Assets/Dell-C1765-Experimental-Support"

python3 "$ROOT/scripts/extract-dell-resources.py" --lib-dir "${DELL_VENDOR_LIB_DIR:-/Library/Printers/Dell/lib}"
zsh "$ROOT/scripts/build-native-experimental.zsh"
/usr/bin/cupstestppd -q -I filters "$ROOT/Assets/Dell C1765nfw Experimental.ppd"
echo "ca6d939d623afd1c8d9253f7f5efc9e76aff9ac7d2c081a2b7da0318d1a2bb02  $ASSETS/rgb-record6.bin" | shasum -a 256 -c -
echo "cbb6ae0a026af5ea7d45116de2d53318bdeeb3fa7f897b05d1c935208497e942  $ASSETS/rgb-normal-screen-tables.bin" | shasum -a 256 -c -
echo "f1b020ed82df1c9abcc96a1c64d85bcd9304811915c90b44fb04e5228539c690  $ASSETS/gray-normal-screen-black.bin" | shasum -a 256 -c -

mkdir -p "$PAYLOAD$FILTER_DIR" "$(dirname "$PAYLOAD$PPD_PATH")" "$PAYLOAD$SUPPORT_PATH" "$OUT"
install -m 755 "$ROOT/.build/native-experimental/dell-c1765-experimental-dispatch" "$PAYLOAD$FILTER_DIR/"
install -m 755 "$ROOT/.build/native-experimental/dell-c1765-gray-experimental-filter" "$PAYLOAD$FILTER_DIR/"
install -m 755 "$ROOT/.build/native-experimental/dell-c1765-rgb-experimental-filter" "$PAYLOAD$FILTER_DIR/"
install -m 644 "$ASSETS/rgb-record6.bin" "$PAYLOAD$SUPPORT_PATH/"
install -m 644 "$ASSETS/rgb-normal-screen-tables.bin" "$PAYLOAD$SUPPORT_PATH/"
install -m 644 "$ASSETS/gray-normal-screen-black.bin" "$PAYLOAD$SUPPORT_PATH/"
gzip -n -c "$ROOT/Assets/Dell C1765nfw Experimental.ppd" > "$PAYLOAD$PPD_PATH"
xattr -cr "$PAYLOAD"
find "$PAYLOAD" -name '._*' -type f -delete

COPYFILE_DISABLE=1 pkgbuild --root "$PAYLOAD" --identifier com.dell.c1765.experimental.review \
  --version "$VERSION" --install-location / "$PKG"
pkgutil --expand-full "$PKG" "$EXPANDED"
CHECK="$EXPANDED/Payload"
python3 - "$CHECK" "$FILTER_DIR" "$PPD_PATH" "$SUPPORT_PATH" <<'PY'
from pathlib import Path
import sys
root=Path(sys.argv[1]); fdir,ppd,support=sys.argv[2:]
expected=sorted([
 fdir+'/dell-c1765-experimental-dispatch',
 fdir+'/dell-c1765-gray-experimental-filter',
 fdir+'/dell-c1765-rgb-experimental-filter',
 ppd,
 support+'/rgb-record6.bin',
 support+'/rgb-normal-screen-tables.bin',
 support+'/gray-normal-screen-black.bin',
])
actual=sorted('/'+p.relative_to(root).as_posix() for p in root.rglob('*') if p.is_file())
if actual!=expected: raise SystemExit(f'package BOM mismatch: {actual!r}')
PY
for name in dell-c1765-experimental-dispatch dell-c1765-gray-experimental-filter dell-c1765-rgb-experimental-filter; do
  [[ "$(lipo -archs "$CHECK$FILTER_DIR/$name")" == arm64 ]]
done
gzip -dc "$CHECK$PPD_PATH" | grep -Fqx '*cupsFilter: "application/vnd.cups-raster 0 dell-c1765-experimental-dispatch"'
if gzip -dc "$CHECK$PPD_PATH" | grep -Fq '*UIConstraints: *PageSize Letter *ColorModel Gray'; then
  echo "Grayscale must be available on Letter" >&2
  exit 1
fi


shasum -a 256 "$PKG" > "$PKG.sha256"
echo "Local experimental printer package: $PKG"
echo "Package payload and architecture checked. Full reference-corpus validation is separate. Nothing installed or printed."
