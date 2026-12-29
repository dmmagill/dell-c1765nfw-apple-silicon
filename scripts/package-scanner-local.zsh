#!/bin/zsh
# Build a local scanner-only package. No installation, network access or queue edits.
set -euo pipefail
ROOT="${0:A:h:h}"
SOURCE="${1:-/Library/Image Capture/Devices/Dell C1765 MFP Scanner (ICA).app}"
NAME="Dell C1765 - Apple Silicon Debug"
BUNDLE="/Library/Image Capture/Devices/$NAME.app"
ID="com.dell.c1765.applesilicon.debug.ica"
STAMP="$(date -u +%Y%m%d%H%M%S)"
VERSION="0.1.$STAMP"
OUT="$ROOT/dist/Dell-C1765-Scanner-Local-$STAMP.pkg"
WORK="$(mktemp -d /private/tmp/dell-scanner-local.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
[[ -f "$SOURCE/Contents/Resources/ScannerProperties.plist" && -f "$SOURCE/Contents/Resources/DeviceMatchingInfo.plist" ]] || { echo "Original Dell ICA bundle resources are required." >&2; exit 1; }
mkdir -p "$WORK/payload${BUNDLE:h}" "$ROOT/dist"
DEST="$WORK/payload$BUNDLE"
ditto --noextattr --norsrc "$SOURCE" "$DEST"
rm -rf "$DEST/Contents/MacOS" "$DEST/Contents/_CodeSignature"
mkdir -p "$DEST/Contents/MacOS"
find "$DEST" -type f \( -name '*.dylib' -o -name '*.so' -o -name '._*' \) -delete
EXE="Dell C1765 Apple Silicon Debug ICA"
xcrun --sdk macosx clang -arch arm64 -O2 \
  "$ROOT/Sources/DellICAScannerRewrite/main.c" \
  -framework ICADevices -framework CFNetwork -framework ImageIO -framework CoreFoundation -framework CoreGraphics \
  -o "$DEST/Contents/MacOS/$EXE"
python3 - "$DEST/Contents/Info.plist" "$EXE" "$NAME" "$ID" "$VERSION" "$STAMP" <<'PY'
import sys, plistlib
from pathlib import Path
p=Path(sys.argv[1]); exe,name,ident,version,stamp=sys.argv[2:]
data=plistlib.loads(p.read_bytes())
data.update(CFBundleExecutable=exe, CFBundleName=name, CFBundleDisplayName=name,
            CFBundleIdentifier=ident, CFBundleShortVersionString=version, CFBundleVersion=stamp,
            NSLocalNetworkUsageDescription="Connect directly to the Dell scanner on the local network.",
            NSBonjourServices=["_printer._tcp."])
p.write_bytes(plistlib.dumps(data))
PY
printf 'APPL????' > "$DEST/Contents/PkgInfo"
xattr -cr "$DEST"
codesign --force --deep --sign - "$DEST"
find "$DEST" -type f -name '._*' -delete
[[ "$(lipo -archs "$DEST/Contents/MacOS/$EXE")" == arm64 ]]
# Reject any remaining Mach-O executable or library other than the new scanner.
while IFS= read -r -d '' f; do
  arch="$(lipo -archs "$f" 2>/dev/null || true)"
  [[ -z "$arch" || "$f" == "$DEST/Contents/MacOS/$EXE" ]] || { echo "Unexpected binary: $f" >&2; exit 1; }
done < <(find "$DEST" -type f -print0)
COPYFILE_DISABLE=1 pkgbuild --root "$WORK/payload" --identifier "$ID" --version "$VERSION" --install-location / "$OUT"
pkgutil --expand-full "$OUT" "$WORK/expanded"
CHECK="$WORK/expanded/Payload$BUNDLE"
[[ "$(lipo -archs "$CHECK/Contents/MacOS/$EXE")" == arm64 ]]
cmp "$SOURCE/Contents/Resources/ScannerProperties.plist" "$CHECK/Contents/Resources/ScannerProperties.plist"
xattr -cr "$CHECK"
codesign --verify --deep --strict "$CHECK"
shasum -a 256 "$OUT" > "$OUT.sha256"
echo "Local experimental scanner package: $OUT"
echo "Package structure and native executable checked; no installation or scan performed."
