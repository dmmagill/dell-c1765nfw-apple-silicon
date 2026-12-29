#!/bin/zsh
# Build and audit a review package only. No install, queue, listener, backend,
# physical printer, or network operation is performed by this script.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
VERSION="0.2.${STAMP//[!0-9]/}"
OUT="$ROOT/dist"
PKG="$OUT/Dell-C1765nfw-Experimental-Review-$STAMP.pkg"
WORK="$(mktemp -d /private/tmp/dell-c1765-combined-review.XXXXXX)"
RUN="$ROOT/evidence/native-combined-package/$STAMP"
PAYLOAD="$WORK/payload"
EXPANDED="$WORK/expanded"
STAGE="$WORK/serverbin"
trap 'rm -rf "$WORK"' EXIT

FILTER_DIR="/usr/libexec/cups/filter"
PPD_PATH="/Library/Printers/PPDs/Contents/Resources/Dell C1765nfw Experimental.ppd.gz"
SUPPORT_PATH="/Library/Application Support/Dell C1765 Experimental"
ASSETS="$ROOT/Assets/Dell-C1765-Experimental-Support"

zsh "$ROOT/scripts/build-native-experimental.zsh"
/usr/bin/cupstestppd -q -I filters "$ROOT/Assets/Dell C1765nfw Experimental.ppd"
echo "ca6d939d623afd1c8d9253f7f5efc9e76aff9ac7d2c081a2b7da0318d1a2bb02  $ASSETS/rgb-record6.bin" | shasum -a 256 -c -
echo "cbb6ae0a026af5ea7d45116de2d53318bdeeb3fa7f897b05d1c935208497e942  $ASSETS/rgb-normal-screen-tables.bin" | shasum -a 256 -c -
echo "f1b020ed82df1c9abcc96a1c64d85bcd9304811915c90b44fb04e5228539c690  $ASSETS/gray-normal-screen-black.bin" | shasum -a 256 -c -

mkdir -p "$PAYLOAD$FILTER_DIR" "$(dirname "$PAYLOAD$PPD_PATH")" "$PAYLOAD$SUPPORT_PATH" "$OUT" "$RUN"
install -m 755 "$ROOT/.build/native-experimental/dell-c1765-experimental-dispatch" "$PAYLOAD$FILTER_DIR/"
install -m 755 "$ROOT/.build/native-experimental/dell-c1765-gray-experimental-filter" "$PAYLOAD$FILTER_DIR/"
install -m 755 "$ROOT/.build/native-experimental/dell-c1765-rgb-experimental-filter" "$PAYLOAD$FILTER_DIR/"
install -m 644 "$ASSETS/rgb-record6.bin" "$PAYLOAD$SUPPORT_PATH/"
install -m 644 "$ASSETS/rgb-normal-screen-tables.bin" "$PAYLOAD$SUPPORT_PATH/"
install -m 644 "$ASSETS/gray-normal-screen-black.bin" "$PAYLOAD$SUPPORT_PATH/"
gzip -n -c "$ROOT/Assets/Dell C1765nfw Experimental.ppd" > "$PAYLOAD$PPD_PATH"
xattr -cr "$PAYLOAD"
find "$PAYLOAD" -name '._*' -type f -delete

pkgbuild --root "$PAYLOAD" --identifier com.dell.c1765.experimental.review \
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

# Run the package payload through the local CUPS filter chain with a staged
# server-bin. The only URI is a non-routable offline marker; no backend runs.
mkdir -p "$STAGE/filter" "$STAGE/dell-c1765-support"
cp "$CHECK$FILTER_DIR"/* "$STAGE/filter/"
cp "$CHECK$SUPPORT_PATH"/* "$STAGE/dell-c1765-support/"
install -m 755 /usr/libexec/cups/filter/cgpdftoraster "$STAGE/filter/cgpdftoraster"
PPD="$CHECK$PPD_PATH"
D="$ROOT/evidence/multipage-reference/20261217T"
RGB_PDF="$D/two-page-rgb.pdf"

CUPS_SERVERBIN="$STAGE" DEVICE_URI=usb://offline/ /usr/sbin/cupsfilter -e -p "$PPD" -i application/pdf -m printer/foo \
  -o ColorModel=RGB -o PageSize=A4 -o DrvResolution=600dpi -o ImageType=Standard -o Screen=Auto -o TonerMode=False -o MediaType=Plain \
  "$RGB_PDF" > "$RUN/rgb-a4-two-page.prn" 2> "$RUN/rgb-a4-two-page.stderr"
CUPS_SERVERBIN="$STAGE" DEVICE_URI=usb://offline/ /usr/sbin/cupsfilter -e -p "$PPD" -i application/pdf -m printer/foo \
  -o ColorModel=Gray -o PageSize=A4 -o DrvResolution=600dpi -o ImageType=Standard -o Screen=Auto -o TonerMode=False -o MediaType=Plain \
  "$RGB_PDF" > "$RUN/gray-a4-two-page.prn" 2> "$RUN/gray-a4-two-page.stderr"
CUPS_SERVERBIN="$STAGE" DEVICE_URI=usb://offline/ /usr/sbin/cupsfilter -e -p "$PPD" -i application/pdf -m printer/foo \
  -o ColorModel=RGB -o PageSize=Letter -o DrvResolution=600dpi -o ImageType=Standard -o Screen=Auto -o TonerMode=False -o MediaType=Plain \
  "$ROOT/evidence/rgb-letter-native/20261216T002546Z/chart.pdf" > "$RUN/rgb-letter-one-page.prn" 2> "$RUN/rgb-letter-one-page.stderr"
CUPS_SERVERBIN="$STAGE" DEVICE_URI=usb://offline/ /usr/sbin/cupsfilter -e -p "$PPD" -i application/pdf -m printer/foo \
  -o PageSize=A4 -o DrvResolution=600dpi -o ImageType=Standard -o Screen=Auto -o TonerMode=False -o MediaType=Plain \
  "$RGB_PDF" > "$RUN/rgb-a4-default-model-two-page.prn" 2> "$RUN/rgb-a4-default-model-two-page.stderr"

node "$ROOT/scripts/validate-multipage-hbpl.mjs" "$D/original-two-page.prn" "$RUN/rgb-a4-two-page.prn" "$RUN/validate-rgb-a4"
node "$ROOT/scripts/validate-multipage-hbpl.mjs" "$D/original-two-page-gray.prn" "$RUN/gray-a4-two-page.prn" "$RUN/validate-gray-a4"
node "$ROOT/scripts/validate-multipage-hbpl.mjs" "$ROOT/evidence/rgb-letter-native/20261216T002546Z/original.prn" "$RUN/rgb-letter-one-page.prn" "$RUN/validate-rgb-letter"
node "$ROOT/scripts/validate-multipage-hbpl.mjs" "$D/original-two-page.prn" "$RUN/rgb-a4-default-model-two-page.prn" "$RUN/validate-rgb-default-model"

# Exercise raster-header inference directly for Gray with no ColorModel token.
CUPS_SERVERBIN="$STAGE" "$STAGE/filter/dell-c1765-experimental-dispatch" 699 review inferred-gray.pdf 1 \
  'PageSize=A4 DrvResolution=600dpi ImageType=Standard Screen=Auto TonerMode=False MediaType=Plain' \
  "$D/two-page-gray.ras" > "$RUN/gray-a4-inferred-model-two-page.prn" 2> "$RUN/gray-a4-inferred-model-two-page.stderr"
node "$ROOT/scripts/validate-multipage-hbpl.mjs" "$D/original-two-page-gray.prn" "$RUN/gray-a4-inferred-model-two-page.prn" "$RUN/validate-gray-inferred-model"

# Match the scheduler metadata observed on the real Letter job, including the
# absent ColorModel and one-choice PPD defaults. This remains an offline run.
CUPS_SERVERBIN="$STAGE" "$STAGE/filter/dell-c1765-experimental-dispatch" 699 example-user 'Example document title' 1 \
  'AP_ColorMatchingMode=AP_VendorColorMatching AP_D_InputSlot= nocollate com.apple.print.DialogDismissedBy=Print com.apple.print.DocumentTicket.PMSpoolFormat=application/pdf com.apple.print.JobInfo.PMApplicationName=Mail com.apple.print.JobInfo.PMJobName=Example\ document\ title com.apple.print.JobInfo.PMJobOwner=example-user com.apple.print.pageRange=All\ 2\ Pages com.apple.print.PageToPaperMappingAllowScalingUp..b. com.apple.print.PageToPaperMappingMediaName=Letter com.apple.print.PageToPaperMappingType..n.=1 com.apple.print.PrinterInfo.PMColorDeviceID..n.=31286 com.apple.print.PrintSettings.PMColorSpaceModel..n.=2 com.apple.print.PrintSettings.PMCopies..n.=1 com.apple.print.PrintSettings.PMCopyCollate..b. com.apple.print.PrintSettings.PMDestinationType..n.=1 com.apple.print.PrintSettings.PMDuplexing..n.=1 com.apple.print.PrintSettings.PMFirstPage..n.=1 com.apple.print.PrintSettings.PMLastPage..n.=2147483647 com.apple.print.PrintSettings.PMPageRange..a.0..n.=1 com.apple.print.PrintSettings.PMPageRange..a.1..n.=2147483647 com.apple.print.totalPages..n.=2 DestinationPrinterID=Dell_Experimental_Driver media=Letter PaperInfoIsSuggested..b. pserrorhandler-requested=standard job-uuid=urn:uuid:test job-originating-host-name=localhost date-time-at-creation= date-time-at-processing= time-at-creation=1797509243 time-at-processing=1797509243 document-name-supplied=Example\ document\ title job-impressions=1 com.apple.print.PrintSettings.PMTotalSidesImaged..n.=1 sides=one-sided Duplex=None com.apple.print.PrintSettings.PMTotalBeginPages..n.=1 PageSize=Letter' \
  "$ROOT/evidence/rgb-letter-native/20261216T002546Z/chart.ras" > "$RUN/rgb-letter-scheduler-options.prn" 2> "$RUN/rgb-letter-scheduler-options.stderr"
node "$ROOT/scripts/validate-multipage-hbpl.mjs" "$ROOT/evidence/rgb-letter-native/20261216T002546Z/original.prn" "$RUN/rgb-letter-scheduler-options.prn" "$RUN/validate-rgb-letter-scheduler-options"

CUPS_SERVERBIN="$STAGE" DEVICE_URI=usb://offline/ /usr/sbin/cupsfilter -e -p "$PPD" -i application/pdf -m printer/foo \
  -o ColorModel=Gray -o PageSize=Letter -o DrvResolution=600dpi -o ImageType=Standard -o Screen=Auto -o TonerMode=False -o MediaType=Plain \
  "$ROOT/evidence/rgb-letter-native/20261216T002546Z/chart.pdf" > "$RUN/gray-letter-one-page.prn" 2> "$RUN/gray-letter-one-page.stderr"
node "$ROOT/scripts/validate-multipage-hbpl.mjs" "$ROOT/evidence/letter-2bit/20261218/stock-gray.prn" "$RUN/gray-letter-one-page.prn" "$RUN/validate-gray-letter"
set +e
CUPS_SERVERBIN="$STAGE" "$STAGE/filter/dell-c1765-experimental-dispatch" 699 review unsupported.pdf 1 \
  'ColorModel=RGB PageSize=A4 DrvResolution=600dpi ImageType=Photo Screen=Auto TonerMode=False MediaType=Plain' \
  "$D/two-page-rgb.ras" > "$RUN/rejected-photo.prn" 2> "$RUN/rejected-photo.stderr"
photo_rc=$?
set -e
[[ $photo_rc -eq 1 && ! -s "$RUN/rejected-photo.prn" ]]
set +e
CUPS_SERVERBIN="$STAGE" "$STAGE/filter/dell-c1765-experimental-dispatch" 699 review mismatched-color.pdf 1 \
  'ColorModel=Gray PageSize=A4 DrvResolution=600dpi ImageType=Standard Screen=Auto TonerMode=False MediaType=Plain' \
  "$D/two-page-rgb.ras" > "$RUN/rejected-color-model-mismatch.prn" 2> "$RUN/rejected-color-model-mismatch.stderr"
color_mismatch_rc=$?
CUPS_SERVERBIN="$STAGE" "$STAGE/filter/dell-c1765-experimental-dispatch" 699 review multiple-copies.pdf 2 \
  'ColorModel=RGB PageSize=A4 DrvResolution=600dpi ImageType=Standard Screen=Auto TonerMode=False MediaType=Plain' \
  "$D/two-page-rgb.ras" > "$RUN/rejected-multiple-copies.prn" 2> "$RUN/rejected-multiple-copies.stderr"
copies_rc=$?
set -e
[[ $copies_rc -eq 1 && ! -s "$RUN/rejected-multiple-copies.prn" ]]
[[ $color_mismatch_rc -eq 1 && ! -s "$RUN/rejected-color-model-mismatch.prn" ]]

# A valid first page followed by truncated raster data must not leak a partial
# HBPL document to stdout. The renderer writes to a secure spool until EOF.
python3 - "$D/two-page-rgb.ras" "$WORK/truncated-rgb.ras" <<'PY'
import sys
with open(sys.argv[1], 'rb') as src, open(sys.argv[2], 'wb') as dst:
    dst.write(src.read(100_000_000))
PY
set +e
CUPS_SERVERBIN="$STAGE" "$STAGE/filter/dell-c1765-experimental-dispatch" 699 review truncated.pdf 1 \
  'ColorModel=RGB PageSize=A4 DrvResolution=600dpi ImageType=Standard Screen=Auto TonerMode=False MediaType=Plain' \
  "$WORK/truncated-rgb.ras" > "$RUN/rejected-truncated-rgb.prn" 2> "$RUN/rejected-truncated-rgb.stderr"
truncated_rc=$?
set -e
[[ $truncated_rc -ne 0 && ! -s "$RUN/rejected-truncated-rgb.prn" ]]

# Same-length table corruption is rejected by embedded runtime hash checks.
BAD_STAGE="$WORK/bad-serverbin"
mkdir -p "$BAD_STAGE/filter" "$BAD_STAGE/dell-c1765-support"
cp "$CHECK$FILTER_DIR"/* "$BAD_STAGE/filter/"
cp "$CHECK$SUPPORT_PATH"/* "$BAD_STAGE/dell-c1765-support/"
python3 - "$BAD_STAGE/dell-c1765-support/rgb-record6.bin" <<'PY'
import sys
p=sys.argv[1]; b=bytearray(open(p,'rb').read()); b[0]^=1; open(p,'wb').write(b)
PY
set +e
CUPS_SERVERBIN="$BAD_STAGE" DELL_C1765_EXPERIMENTAL_RGB_RESOURCE_DIR="$BAD_STAGE/dell-c1765-support" "$BAD_STAGE/filter/dell-c1765-experimental-dispatch" 699 review altered-table.pdf 1 \
  'ColorModel=RGB PageSize=A4 DrvResolution=600dpi ImageType=Standard Screen=Auto TonerMode=False MediaType=Plain' \
  "$D/two-page-rgb.ras" > "$RUN/rejected-altered-resource.prn" 2> "$RUN/rejected-altered-resource.stderr"
altered_rc=$?
set -e
[[ $altered_rc -eq 1 && ! -s "$RUN/rejected-altered-resource.prn" ]]

shasum -a 256 "$PKG" "$RUN"/*.prn > "$RUN/hashes.txt"
cat > "$RUN/REPORT.md" <<EOF
# Native combined filter package validation

- Package: \`$(basename "$PKG")\`
- Package SHA-256: \`$(shasum -a 256 "$PKG" | awk '{print $1}')\`
- Package payload: exactly three ARM64 filters, one combined PPD, and three hash-pinned resource files.
- Two-page A4 RGB and Gray CUPS-to-filter runs: decoded planes match original x86 reference captures page-by-page.
- RGB default-model and Gray no-model runs: the dispatcher selects from the CUPS Raster header and decoded planes match the corresponding original captures.
- The complete option string observed in Mail job 160, including escaped metadata and omitted one-choice PPD defaults, passes the Letter renderer and matches the original planes.
- One-page Letter RGB and Gray runs match the decoded Dell reference planes.
- Photo and copies greater than one fail closed with zero stdout.
- Explicit ColorModel/raster mismatch, truncated second-page raster, and same-length altered support data fail closed with zero stdout.
- All runs used a staged CUPS server-bin and \`DEVICE_URI=usb://offline/\`; no queue, listener, backend, network, installation, or physical print was used.
- PE bytes remain fixed empirical policies for the validated profiles, not recovered general semantics.
EOF
shasum -a 256 "$PKG" > "$PKG.sha256"
echo "Review package built and fully staged-validated: $PKG"
echo "Evidence: $RUN"
