#!/bin/zsh
set -euo pipefail

ROOT="${0:A:h:h}"
FILTER="$ROOT/.build/native-experimental/dell-c1765-rgb-experimental-filter"
RESOURCES="$ROOT/Assets/Dell-C1765-Experimental-Support"
RASTER="$ROOT/evidence/rgb-letter-native/20261216T002546Z/chart.ras"
WORK="$(mktemp -d /private/tmp/dell-rgb-owner-test.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

[[ -x "$FILTER" ]] || { print -u2 "Build the native experimental filters first"; exit 1; }
[[ -r "$RASTER" ]] || { print -u2 "Retained Letter diagnostic raster is missing"; exit 1; }

DELL_C1765_EXPERIMENTAL_RGB_RESOURCE_DIR="$RESOURCES" DEVICE_URI=usb://offline/ \
  "$FILTER" 699 example-user 'owner regression chart' 1 \
  'ColorModel=RGB PageSize=Letter DrvResolution=600dpi ImageType=Standard Screen=Auto TonerMode=False MediaType=Plain' \
  "$RASTER" >"$WORK/output.prn" 2>"$WORK/filter.stderr"

python3 - "$WORK/output.prn" <<'PY'
from pathlib import Path
import sys

data = Path(sys.argv[1]).read_bytes()
marker = b'@PJL SET JOBATTR="OWNR:'
start = data.index(marker) + len(marker)
end = data.index(b'"', start)
owner = data[start:end].decode('ascii')
if owner != 'example-user':
    raise SystemExit(f'expected sanitized CUPS user in PJL owner, got {owner!r}')
if b'@PJL SET JOBATTR="OWNR:offline"' in data:
    raise SystemExit('hard-coded offline owner remains in PJL')
print(f'RGB PJL owner regression passed: {owner}')
PY
