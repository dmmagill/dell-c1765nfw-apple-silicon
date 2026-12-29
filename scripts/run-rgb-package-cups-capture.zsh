#!/bin/zsh
set -euo pipefail

# Offline scheduler validation for the RGB review package.
# The only backend URI used here is socket://127.0.0.1:19101.

ROOT="${0:A:h:h}"
PKG="$ROOT/dist/Dell-C1765-RGB-Experimental-Review-20261217020807.pkg"
EXPECTED_PKG_SHA="53ccda0ec56cb27d4d98e682b04ffb17901ee707df9b1f969de54ec47c5079ee"
FILTER="/usr/libexec/cups/filter/dell-c1765-rgb-experimental-filter"
PPD="/Library/Printers/PPDs/Contents/Resources/Dell C1765 RGB Experimental.ppd.gz"
QUEUE="DellC1765RGBLoopbackCapture"
URI="socket://127.0.0.1:19101"
PORT=19101
CAPTURE_TIMEOUT_SECONDS=600
PKG_ID="com.dell.c1765.rgb.experimental.review"
MODE="${1:-both}"

RUN=""
LISTENER_PID=""
QUEUE_CREATED=0
CURRENT_JOB_ID=""

cleanup() {
  local rc=$?
  trap - EXIT INT TERM

  if [[ -n "$LISTENER_PID" ]]; then
    kill "$LISTENER_PID" 2>/dev/null || true
    wait "$LISTENER_PID" 2>/dev/null || true
  fi

  if (( rc != 0 )) && [[ -n "$CURRENT_JOB_ID" ]]; then
    /usr/bin/cancel "$CURRENT_JOB_ID" 2>/dev/null || true
  fi

  if (( QUEUE_CREATED )); then
    if sudo /usr/sbin/lpadmin -x "$QUEUE"; then
      QUEUE_CREATED=0
    else
      echo "Cleanup warning: could not remove the RGB loopback queue."
    fi
  fi

  if [[ -n "$RUN" ]]; then
    if (( rc == 0 )); then
      echo "A4/Letter capture results retained at: $RUN"
    else
      echo "Test stopped (status $rc); logs, if any, are at: $RUN"
    fi
  fi
  exit "$rc"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

stop() {
  print -u2 -- "STOP: $*"
  return 1
}

[[ "$MODE" == "both" || "$MODE" == "letter-only" ]] || stop "usage: $0 [both|letter-only]"

# Preflight package, dependencies, fixtures, queue name, and port.
[[ "$(shasum -a 256 "$PKG" | awk '{print $1}')" == "$EXPECTED_PKG_SHA" ]] || stop "package SHA-256 mismatch"
command -v node >/dev/null || stop "Node is required only for local stream extraction"
[[ -x /opt/homebrew/bin/jbgtopbm ]] || stop "jbgtopbm is missing"
[[ -r /Library/Printers/Dell/lib/dlthm1zlut.dat && -r /Library/Printers/Dell/lib/dlthm1zcl.dylib ]] || stop "Dell LUT/screen-table support files are missing"

A4_PDF="$ROOT/evidence/pe-zero-reproduction/20261215T232648Z/color-diagnostic.pdf"
A4_REF="$ROOT/evidence/pe-zero-reproduction/20261215T232648Z/color-diagnostic.clean-room-jbig.pe6-63-zeroed.REVIEW-ONLY.prn.components"
LETTER_PDF="$ROOT/evidence/rgb-letter-native/20261216T002546Z/chart.pdf"
LETTER_REF="$ROOT/evidence/rgb-letter-native/20261216T002546Z/planes"
UNSUPPORTED_RAS="$ROOT/evidence/rgb-package-staged/20261216T161942Z/a4.ras"
[[ -f "$A4_PDF" && -f "$A4_REF/Y.original-decoded.pbm" ]] || stop "A4 PDF/reference fixture is missing"
[[ -f "$LETTER_PDF" && -f "$LETTER_REF/plane0.pbm" ]] || stop "Letter PDF/reference fixture is missing"
[[ -f "$UNSUPPORTED_RAS" ]] || stop "unsupported-option raster fixture is missing"

if /usr/bin/lpstat -p "$QUEUE" >/dev/null 2>&1; then
  stop "queue $QUEUE already exists; inspect it before proceeding"
fi
if /usr/sbin/lsof -nP -iTCP:"$PORT" -sTCP:LISTEN >/dev/null 2>&1; then
  stop "localhost port $PORT is already occupied"
fi

print -- "Auditing the RGB review package and its two-file payload..."
AUDIT_PARENT="$(mktemp -d /private/tmp/dell-rgb-package-audit.XXXXXX)"
pkgutil --expand-full "$PKG" "$AUDIT_PARENT/expanded"
PAYLOAD="$AUDIT_PARENT/expanded/Payload"
python3 - "$PAYLOAD" <<'PY'
from pathlib import Path
import sys
root = Path(sys.argv[1])
actual = sorted("/" + p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file())
expected = sorted([
    "/Library/Printers/PPDs/Contents/Resources/Dell C1765 RGB Experimental.ppd.gz",
    "/usr/libexec/cups/filter/dell-c1765-rgb-experimental-filter",
])
if actual != expected:
    raise SystemExit(f"STOP: unexpected package payload: {actual!r}")
PY
rm -rf "$AUDIT_PARENT"

print -- "Installing the reviewed RGB filter and PPD..."
sudo /usr/sbin/installer -pkg "$PKG" -target /
[[ -x "$FILTER" && -f "$PPD" ]] || stop "installed filter or PPD is missing"

mkdir -p "$ROOT/evidence/rgb-package-cups-test"
RUN="$(mktemp -d "$ROOT/evidence/rgb-package-cups-test/run-XXXXXXXX")"

print -- "Creating a temporary queue pointed only at $URI..."
sudo /usr/sbin/lpadmin -p "$QUEUE" -E -v "$URI" -P "$PPD" \
  -o printer-is-shared=false \
  -o ColorModel=RGB -o PageSize=A4 -o DrvResolution=600dpi \
  -o ImageType=Standard -o Screen=Auto -o TonerMode=False -o MediaType=Plain
QUEUE_CREATED=1
/usr/bin/lpstat -v "$QUEUE" | /usr/bin/grep -Fqx "device for $QUEUE: $URI" || stop "queue URI is not localhost-only"

start_listener() {
  local tag="$1"
  local capture="$RUN/$tag.prn"
  local ready="$RUN/$tag.ready.json"

  if /usr/sbin/lsof -nP -iTCP:"$PORT" -sTCP:LISTEN >/dev/null 2>&1; then
    stop "localhost port $PORT became occupied"
    return 1
  fi

  python3 - "$capture" "$ready" "$PORT" >"$RUN/$tag.listener.log" 2>&1 <<'PY' &
import json, os, socket, sys
capture, ready, port = sys.argv[1], sys.argv[2], int(sys.argv[3])
s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(("127.0.0.1", port))
s.listen(1)
with open(ready + ".tmp", "w") as f:
    json.dump({"pid": os.getpid(), "host": "127.0.0.1", "port": port}, f)
os.replace(ready + ".tmp", ready)
s.settimeout(600)
conn, peer = s.accept()
if peer[0] != "127.0.0.1":
    raise RuntimeError(f"refusing non-loopback peer: {peer!r}")
fd = os.open(capture, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
count = 0
with conn, os.fdopen(fd, "wb") as out:
    while chunk := conn.recv(65536):
        out.write(chunk)
        count += len(chunk)
s.close()
with open(ready + ".received", "w") as f:
    json.dump({"peer": peer[0], "bytes": count}, f)
PY
  LISTENER_PID=$!

  local ready_ok=0
  for _ in {1..10}; do
    if [[ -f "$ready" ]]; then ready_ok=1; break; fi
    if ! kill -0 "$LISTENER_PID" 2>/dev/null; then
      cat "$RUN/$tag.listener.log" >&2
      stop "listener failed to bind"
      return 1
    fi
    sleep 1
  done
  (( ready_ok )) || { stop "listener readiness timeout"; return 1; }
  python3 - "$ready" "$LISTENER_PID" <<'PY'
import json, sys
actual = json.load(open(sys.argv[1]))
expected = {"pid": int(sys.argv[2]), "host": "127.0.0.1", "port": 19101}
assert actual == expected, (actual, expected)
PY
}

submit_and_verify() {
  local tag="$1" page="$2" pdf="$3" width="$4" height="$5" ref_dir="$6"
  shift 6
  local -a refs
  refs=("$@")
  [[ ${#refs[@]} -eq 4 ]] || stop "expected four reference planes"

  start_listener "$tag"
  local job_output job_id
  job_output=$(/usr/bin/lp -d "$QUEUE" \
    -o ColorModel=RGB -o PageSize="$page" -o DrvResolution=600dpi \
    -o ImageType=Standard -o Screen=Auto -o TonerMode=False -o MediaType=Plain \
    "$pdf") || stop "$tag CUPS submission failed"
  # CUPS prints: "request id is QUEUE-N (1 file(s))". Avoid zsh's
  # extended-glob repetition syntax here; it is option-dependent.
  job_id="$(printf '%s\n' "$job_output" | awk '$1 == "request" && $2 == "id" && $3 == "is" { print $4; exit }')"
  CURRENT_JOB_ID="$job_id"
  printf '%s\n' "$job_id" | /usr/bin/grep -Eq "^${QUEUE}-[0-9]+$" || stop "could not parse CUPS job ID: $job_output"

  print -- "Submitted $tag job $job_id to the localhost capture; waiting up to ${CAPTURE_TIMEOUT_SECONDS}s."
  local received=0 elapsed=0
  while (( elapsed < CAPTURE_TIMEOUT_SECONDS )); do
    if [[ -f "$RUN/$tag.ready.json.received" && -s "$RUN/$tag.prn" ]]; then received=1; break; fi
    if ! kill -0 "$LISTENER_PID" 2>/dev/null; then
      print -u2 -- "$tag listener exited before receiving the job."
      break
    fi
    if (( elapsed > 0 && elapsed % 5 == 0 )); then
      local current_status
      current_status="$(/usr/bin/lpstat -l -o "$QUEUE" 2>&1 || true)"
      if [[ "$current_status" == *"job-completed-with-errors"* ]]; then
        print -u2 -- "$current_status"
        stop "$tag CUPS job failed before reaching the localhost listener"
      fi
    fi
    if (( elapsed > 0 && elapsed % 30 == 0 )); then
      print -- "$tag: still waiting (${elapsed}s elapsed); current CUPS job status:"
      /usr/bin/lpstat -l -o "$QUEUE" 2>&1 || true
    fi
    sleep 1
    elapsed=$(( elapsed + 1 ))
  done
  (( received )) || stop "$tag capture timed out or was empty"
  wait "$LISTENER_PID" || stop "$tag listener failed"
  LISTENER_PID=""
  CURRENT_JOB_ID=""

  python3 - "$RUN/$tag.prn" "$RUN/$tag.ready.json.received" <<'PY'
import json, os, sys
assert json.load(open(sys.argv[2]))["bytes"] == os.path.getsize(sys.argv[1])
assert json.load(open(sys.argv[2]))["peer"] == "127.0.0.1"
PY

  node "$ROOT/scripts/extract-hbpl-jbig-planes.mjs" \
    "$RUN/$tag.prn" "$RUN/$tag-components" >"$RUN/$tag-extract.json"
  python3 - "$RUN/$tag.prn" <<'PY'
import sys
b = open(sys.argv[1], "rb").read()
ps = b.find(b"\x1bPS<")
assert ps >= 0
lengths = [int.from_bytes(b[ps+26+i*4:ps+29+i*4], "little") for i in range(4)]
pe = ps + 64 + sum(lengths)
rec = b[pe:pe+64]
assert rec[:6] == b"\x1bPE<\0\0"
assert rec[9] == 1
assert all(v == 0 for i, v in enumerate(rec[6:64], 6) if i != 9)
PY

  local i ref
  for i in 0 1 2 3; do
    /opt/homebrew/bin/jbgtopbm "$RUN/$tag-components/plane$i.jbg" >"$RUN/$tag-plane$i.pbm"
    ref="$ref_dir/${refs[$((i+1))]}"
    cmp -s "$RUN/$tag-plane$i.pbm" "$ref" || stop "$tag decoded plane $i differs from reference"
  done

  python3 - "$RUN/$tag-plane0.pbm" "$width" "$height" <<'PY'
import sys
with open(sys.argv[1], "rb") as f:
    assert f.readline().strip() == b"P4"
    dimensions = []
    while len(dimensions) < 2:
        line = f.readline()
        if not line:
            raise SystemExit("truncated PBM header")
        if line.lstrip().startswith(b"#"):
            continue
        dimensions.extend(line.split())
    assert tuple(map(int, dimensions[:2])) == tuple(map(int, sys.argv[2:]))
PY
  shasum -a 256 "$RUN/$tag.prn" "$RUN"/"$tag"-plane*.pbm >"$RUN/$tag-hashes.txt"
  print "PASS: $tag captured; PE+9 and all four decoded planes verified."
}

if [[ "$MODE" == "both" ]]; then
  submit_and_verify "a4" "A4" "$A4_PDF" 10240 6828 "$A4_REF" \
    "Y.original-decoded.pbm" "M.original-decoded.pbm" "C.original-decoded.pbm" "K.original-decoded.pbm"
fi
submit_and_verify "letter" "Letter" "$LETTER_PDF" 10240 6411 "$LETTER_REF" \
  "plane0.pbm" "plane1.pbm" "plane2.pbm" "plane3.pbm"

set +e
"$FILTER" 699 review unsupported.pdf 1 \
  'ColorModel=RGB PageSize=A4 DrvResolution=600dpi ImageType=Photo Screen=Auto TonerMode=False MediaType=Plain' \
  "$UNSUPPORTED_RAS" >"$RUN/unsupported.stdout" 2>"$RUN/unsupported.stderr"
unsupported_rc=$?
set -e
[[ $unsupported_rc -eq 1 && "$(wc -c <"$RUN/unsupported.stdout" | tr -d '[:space:]')" == 0 ]] || stop "Photo profile did not fail closed"

if [[ "$MODE" == "both" ]]; then
  echo "PASS: A4 and Letter CUPS captures match all reference planes; unsupported Photo failed closed."
else
  echo "PASS: Letter CUPS capture matches all reference planes; unsupported Photo failed closed."
fi
echo "Evidence: $RUN"
