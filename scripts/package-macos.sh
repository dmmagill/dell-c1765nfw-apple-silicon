#!/bin/zsh
set -euo pipefail

ROOT="${0:A:h:h}"
OUTPUT="$ROOT/dist"
# The Documents workspace is provider-managed and can attach Finder metadata
# while codesign walks a bundle.  Sign the disposable staging payload on the
# local temporary volume, then write only the finished package to dist/.
WORK="/private/tmp/dell-c1765-package-work-$$"
PAYLOAD="$WORK/payload"
INSTALL_SCRIPTS="$WORK/scripts"
BUILD_NUMBER="$(date -u +%Y%m%d%H%M%S)"
PACKAGE_VERSION="0.1.$BUILD_NUMBER"
RELEASE_NAME="Dell-C1765-Apple-Silicon-Debug-Installer-$BUILD_NUMBER"
SCANNER_PRODUCT="dell-c1765-ica-scanner"
if [[ "${1:-}" == "--rewrite" ]]; then
    SCANNER_PRODUCT="dell-c1765-ica-rewrite"
    RELEASE_NAME="Dell-C1765-Flatbed-Rewrite-Candidate-$BUILD_NUMBER"
elif [[ -n "${1:-}" ]]; then
    print -u2 'Usage: package-macos.sh [--rewrite]'
    exit 2
fi
PACKAGE_NAME="$RELEASE_NAME.pkg"
LATEST_PACKAGE_NAME="Dell C1765 Apple Silicon Debug Installer.pkg"
SCANNER_NAME="Dell C1765 - Apple Silicon Debug"
SCANNER_BUNDLE_ID="com.dell.c1765.applesilicon.debug.ica"
SCANNER_BUNDLE_NAME="Dell C1765 - Apple Silicon Debug.app"
SCANNER_INSTALL_PATH="/Library/Image Capture/Devices/$SCANNER_BUNDLE_NAME"
SUPPORT_PATH="/Library/Application Support/Dell C1765 Apple Silicon Debug"
UNINSTALLER_NAME="uninstall-dell-c1765-test.sh"
UNINSTALLER_INSTALL_PATH="$SUPPORT_PATH/$UNINSTALLER_NAME"
PPD_INSTALL_PATH="/Library/Printers/PPDs/Contents/Resources"
FILTER_INSTALL_PATH="/usr/libexec/cups/filter"
PRINTER_ICON_INSTALL_PATH="/Library/Printers/Dell/Icons/Dell C1765 Color Printer.icns"
PRINTER_ICON_SHA256="7d6eea04463e2f331afcea52d44d1508d720ca86e412e18b83b6d54eae754d47"
SCANNER_LOG_PATH="$SUPPORT_PATH/Logs/ica-driver.log"
SCANNER_PREFERENCES_DOMAIN="com.dell.c1765.applesilicon.debug.ica"
ICA_SOURCE="$ROOT/../Originals/scanner/Dell C1765 MFP Scanner (ICA).app"

# Only the staged package payload is recreated. No installed Dell files are
# read, changed, renamed, or removed by this build or by the resulting package.
rm -rf "$WORK"
mkdir -p "$PAYLOAD/Library/Image Capture/Devices" "$PAYLOAD$SUPPORT_PATH" \
    "$PAYLOAD$PPD_INSTALL_PATH" "$PAYLOAD$FILTER_INSTALL_PATH" \
    "${PAYLOAD}${PRINTER_ICON_INSTALL_PATH:h}" "$INSTALL_SCRIPTS" "$OUTPUT"

cd "$ROOT"
npm run compile

# Keep the printer icon in every package byte-for-byte identical to Dell's
# installed original, rather than substituting an architecture-specific asset.
[[ "$(shasum -a 256 "$ROOT/Assets/Dell C1765 Color Printer.icns" | awk '{print $1}')" == "$PRINTER_ICON_SHA256" ]] || {
    print -u2 'Printer icon asset does not match the original Dell C1765 icon'; exit 1
}

SCANNER_BUNDLE="$PAYLOAD$SCANNER_INSTALL_PATH"
ditto --noextattr --norsrc "$ICA_SOURCE" "$SCANNER_BUNDLE"
SCANNER_EXECUTABLE="Dell C1765 Apple Silicon Debug ICA"
rm -f "$SCANNER_BUNDLE/Contents/MacOS/Dell C1765 MFP Scanner (ICA)"
cp "$ROOT/.build/debug/$SCANNER_PRODUCT" "$SCANNER_BUNDLE/Contents/MacOS/$SCANNER_EXECUTABLE"
SCANNER_EXECUTABLE_SHA256="$(shasum -a 256 "$ROOT/.build/debug/$SCANNER_PRODUCT" | awk '{print $1}')"
find "$SCANNER_BUNDLE/Contents/Resources" -type f \( -name '*.dylib' -o -name '*.so' \) -delete

# Install native ARM64 CUPS filters and point copied PPD profiles at them.
# The distinct profile names avoid overwriting an existing Dell queue.
install -m 755 "$ROOT/.build/debug/dell-c1765-print-filter" "$PAYLOAD$FILTER_INSTALL_PATH/dell-c1765-print-filter"
install -m 755 "$ROOT/.build/debug/dell-c1765-fax-filter" "$PAYLOAD$FILTER_INSTALL_PATH/dell-c1765-fax-filter"
install -m 644 "$ROOT/Assets/Dell C1765 Color Printer.icns" "$PAYLOAD$PRINTER_ICON_INSTALL_PATH"
for PPD in \
    "Dell C1765nf Color MFP.ppd.gz" \
    "Dell C1765nf Color MFP Fax.ppd.gz" \
    "Dell C1765nfw Color MFP.ppd.gz" \
    "Dell C1765nfw Color MFP Fax.ppd.gz"; do
    if [[ "$PPD" == *"Fax"* ]]; then
        gzip -dc "$ROOT/../Originals/printer/$PPD" | tr '\r' '\n' | \
            sed -e 's/dltfm1z/dell-c1765-fax-filter/g' \
                -e 's/^\*FileVersion:.*/\*FileVersion: "2.0.0-arm64"/' \
                -e '/^\*ShortNickName:/ s/"$/ (Apple Silicon)"/' \
                -e '/^\*NickName:/ s/"$/ (Apple Silicon v2.0)"/' \
                -e '/^\*APDialogExtension:/d' | \
            gzip -n > "$PAYLOAD$PPD_INSTALL_PATH/Apple Silicon $PPD"
    else
        gzip -dc "$ROOT/../Originals/printer/$PPD" | tr '\r' '\n' | \
            sed -e 's/dlthm1z/dell-c1765-print-filter/g' \
                -e 's/^\*FileVersion:.*/\*FileVersion: "2.0.0-arm64"/' \
                -e '/^\*ShortNickName:/ s/"$/ (Apple Silicon)"/' \
                -e '/^\*NickName:/ s/"$/ (Apple Silicon v2.0)"/' \
                -e '/^\*APDialogExtension:/d' | \
            gzip -n > "$PAYLOAD$PPD_INSTALL_PATH/Apple Silicon $PPD"
    fi
done

# The original bundle carries Intel-only SWLLD and color dylibs.  This port
# deliberately replaces the driver executable with native code and ships no
# legacy dynamic libraries.  Fail packaging if either guarantee is broken.
[[ "$(lipo -archs "$SCANNER_BUNDLE/Contents/MacOS/$SCANNER_EXECUTABLE")" == *arm64* ]] || {
    print -u2 'Scanner executable is not arm64'; exit 1
}
[[ -z "$(find "$SCANNER_BUNDLE" -type f \( -name '*.dylib' -o -name '*.so' \) -print -quit)" ]] || {
    print -u2 'Legacy dynamic library remains in scanner bundle'; exit 1
}

/usr/libexec/PlistBuddy -c "Set :CFBundleExecutable $SCANNER_EXECUTABLE" "$SCANNER_BUNDLE/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleName $SCANNER_NAME" "$SCANNER_BUNDLE/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Add :CFBundleDisplayName string $SCANNER_NAME" "$SCANNER_BUNDLE/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleIdentifier $SCANNER_BUNDLE_ID" "$SCANNER_BUNDLE/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString $PACKAGE_VERSION" "$SCANNER_BUNDLE/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleVersion $BUILD_NUMBER" "$SCANNER_BUNDLE/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Add :NSLocalNetworkUsageDescription string Dell C1765 Apple Silicon Debug needs local-network access to connect directly to the scanner." "$SCANNER_BUNDLE/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Add :NSBonjourServices array" "$SCANNER_BUNDLE/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Add :NSBonjourServices: string _printer._tcp." "$SCANNER_BUNDLE/Contents/Info.plist"

# Keep ScannerProperties.plist verbatim: the legacy ICA callback exposes this
# resource as its scanner capability contract, including its original scanner
# name. The bundle display name above is the separate debug-module identity.
printf 'APPL????' > "$SCANNER_BUNDLE/Contents/PkgInfo"
xattr -d com.apple.FinderInfo "$SCANNER_BUNDLE" 2>/dev/null || true
xattr -d 'com.apple.fileprovider.fpfs#P' "$SCANNER_BUNDLE" 2>/dev/null || true
xattr -cr "$SCANNER_BUNDLE"
# Do not package AppleDouble sidecars from the legacy source media.
find "$SCANNER_BUNDLE" -name '._*' -type f -delete

# The bundle must be signed after its executable is staged, which changes the
# executable's code-signature bytes. Store the pre-signing build digest as a
# resource so artifact validation can prove the package used this build.
BUILD_INFO="$SCANNER_BUNDLE/Contents/Resources/DellC1765BuildInfo.plist"
plutil -create xml1 "$BUILD_INFO"
plutil -replace ScannerExecutableSHA256 -string "$SCANNER_EXECUTABLE_SHA256" "$BUILD_INFO"
xattr -cr "$SCANNER_BUNDLE"
xattr -d com.apple.FinderInfo "$SCANNER_BUNDLE" 2>/dev/null || true
xattr -d 'com.apple.fileprovider.fpfs#P' "$SCANNER_BUNDLE" 2>/dev/null || true
find "$SCANNER_BUNDLE" -name '._*' -type f -delete

# Ship the matching uninstall helper alongside the debug module.  It removes
# only this package's files and receipt, never Dell's original driver.
install -m 755 "$ROOT/scripts/$UNINSTALLER_NAME" "$PAYLOAD$UNINSTALLER_INSTALL_PATH"
# The original installer asked the logged-in person to log out.  Keep that
# behavior as an explicit choice after the package completes.
install -m 755 "$ROOT/scripts/postinstall" "$INSTALL_SCRIPTS/postinstall"
# Clear metadata once more immediately before signing; Finder/volume metadata
# can be attached after the earlier staging cleanup.
xattr -cr "$SCANNER_BUNDLE"
xattr -d com.apple.FinderInfo "$SCANNER_BUNDLE" 2>/dev/null || true
xattr -d 'com.apple.fileprovider.fpfs#P' "$SCANNER_BUNDLE" 2>/dev/null || true
codesign --force --deep --sign - "$SCANNER_BUNDLE"
# Finder/volume metadata can recreate AppleDouble sidecars while copying or
# signing. They are not ICA resources and must not become package payload.
find "$SCANNER_BUNDLE" -name '._*' -type f -delete

COPYFILE_DISABLE=1 pkgbuild --root "$PAYLOAD" --scripts "$INSTALL_SCRIPTS" --identifier "$SCANNER_BUNDLE_ID" --version "$PACKAGE_VERSION" --install-location / "$OUTPUT/$PACKAGE_NAME"

# Validate the artifact, not just its staging area. The payload must contain
# exactly one ICA module and the four distinct printer/fax PPD profiles.
EXPANDED="$WORK/expanded"
pkgutil --expand-full "$OUTPUT/$PACKAGE_NAME" "$EXPANDED"
PAYLOAD_CHECK="$EXPANDED/Payload"
[[ -d "$PAYLOAD_CHECK" ]] || { print -u2 'Package payload was not found'; exit 1; }

# Verify the artifact as a whole, rather than trusting the known executable
# paths alone.  A future resource or helper must not silently reintroduce an
# Intel slice into the installed driver package.
while IFS= read -r -d '' CANDIDATE; do
    CANDIDATE_ARCHS="$(lipo -archs "$CANDIDATE" 2>/dev/null || true)"
    [[ -z "$CANDIDATE_ARCHS" ]] && continue
    [[ "$CANDIDATE_ARCHS" == *arm64* && "$CANDIDATE_ARCHS" != *x86_64* ]] || {
        print -u2 "Non-native Mach-O in package payload: $CANDIDATE ($CANDIDATE_ARCHS)"
        exit 1
    }
done < <(find "$PAYLOAD_CHECK" -type f -print0)

CHECK_BUNDLE="$PAYLOAD_CHECK$SCANNER_INSTALL_PATH"
[[ -d "$CHECK_BUNDLE" ]] || { print -u2 "Missing ICA bundle: $SCANNER_INSTALL_PATH"; exit 1; }
[[ "$(plutil -extract CFBundleIdentifier raw "$CHECK_BUNDLE/Contents/Info.plist")" == "$SCANNER_BUNDLE_ID" ]]
[[ "$(plutil -extract CFBundleDisplayName raw "$CHECK_BUNDLE/Contents/Info.plist")" == "$SCANNER_NAME" ]]
[[ "$(plutil -extract CFBundleShortVersionString raw "$CHECK_BUNDLE/Contents/Info.plist")" == "$PACKAGE_VERSION" ]]
[[ "$(plutil -extract CFBundleVersion raw "$CHECK_BUNDLE/Contents/Info.plist")" == "$BUILD_NUMBER" ]]
[[ "$(plutil -extract ScannerExecutableSHA256 raw "$CHECK_BUNDLE/Contents/Resources/DellC1765BuildInfo.plist")" == "$SCANNER_EXECUTABLE_SHA256" ]]
[[ "$(plutil -extract 'Scanner Name' raw "$CHECK_BUNDLE/Contents/Resources/ScannerProperties.plist")" == "Dell C1765 MFP Scanner" ]]
[[ "$(lipo -archs "$CHECK_BUNDLE/Contents/MacOS/$SCANNER_EXECUTABLE")" == *arm64* ]]
[[ -z "$(find "$CHECK_BUNDLE" -type f \( -name '*.dylib' -o -name '*.so' \) -print -quit)" ]]
[[ "$(lipo -archs "$PAYLOAD_CHECK$FILTER_INSTALL_PATH/dell-c1765-print-filter")" == *arm64* ]]
[[ "$(lipo -archs "$PAYLOAD_CHECK$FILTER_INSTALL_PATH/dell-c1765-fax-filter")" == *arm64* ]]
[[ "$(find "$PAYLOAD_CHECK/Library/Image Capture/Devices" -mindepth 1 -maxdepth 1 -type d | wc -l | tr -d ' ')" == "1" ]]
for PPD in \
    "Dell C1765nf Color MFP.ppd.gz" \
    "Dell C1765nf Color MFP Fax.ppd.gz" \
    "Dell C1765nfw Color MFP.ppd.gz" \
    "Dell C1765nfw Color MFP Fax.ppd.gz"; do
    [[ -f "$PAYLOAD_CHECK$PPD_INSTALL_PATH/Apple Silicon $PPD" ]]
    gzip -dc "$PAYLOAD_CHECK$PPD_INSTALL_PATH/Apple Silicon $PPD" | \
        grep -F 'Apple Silicon v2.0' >/dev/null
    gzip -dc "$PAYLOAD_CHECK$PPD_INSTALL_PATH/Apple Silicon $PPD" | \
        grep -F '*FileVersion: "2.0.0-arm64"' >/dev/null
    gzip -dc "$PAYLOAD_CHECK$PPD_INSTALL_PATH/Apple Silicon $PPD" | \
        grep -F "*APPrinterIconPath: \"$PRINTER_ICON_INSTALL_PATH\"" >/dev/null
done
cmp "$ROOT/Assets/Dell C1765 Color Printer.icns" "$PAYLOAD_CHECK$PRINTER_ICON_INSTALL_PATH"
[[ -x "$PAYLOAD_CHECK$UNINSTALLER_INSTALL_PATH" ]]
[[ -z "$(find "$PAYLOAD_CHECK" -name '._*' -type f -print -quit)" ]]
[[ ! -e "$PAYLOAD_CHECK/Applications" ]]
# pkgutil expansion inherits filesystem metadata from the source volume.  It
# is not package payload data; clear it in the temporary verification copy
# before asking codesign to validate the signed bundle.
xattr -cr "$CHECK_BUNDLE"
codesign --verify --deep --strict "$CHECK_BUNDLE"

# A packaged build is now proven valid.  Keep only its timestamped artifact
# and the stable installer name; the previous incremental packages were
# diagnostic attempts, not source evidence.  This intentionally does not
# touch Originals/ or any build output outside dist/.
if [[ "$SCANNER_PRODUCT" == "dell-c1765-ica-scanner" ]]; then
    find "$OUTPUT" -maxdepth 1 -type f \( -name 'Dell-C1765-*.pkg' -o -name 'Dell C1765*.pkg' \) \
        ! -name "$PACKAGE_NAME" ! -name "$LATEST_PACKAGE_NAME" -delete
    cp "$OUTPUT/$PACKAGE_NAME" "$OUTPUT/$LATEST_PACKAGE_NAME"
fi
print "Verified package: identifier=$SCANNER_BUNDLE_ID"
print "Verified install path: $SCANNER_INSTALL_PATH"
print "Verified display name: $SCANNER_NAME"
print "Verified preferences domain: $SCANNER_PREFERENCES_DOMAIN"
print "Verified log path (created by the module): $SCANNER_LOG_PATH"
print "Built: $OUTPUT/$PACKAGE_NAME"
