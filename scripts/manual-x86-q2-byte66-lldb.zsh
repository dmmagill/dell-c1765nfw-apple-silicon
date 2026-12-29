#!/bin/zsh
# Review-only Terminal script.  Do not run this from Craft.
# It debugs a disposable copy and writes only under /private/tmp.
set -euo pipefail

XCODE="/private/tmp/xcode-26.6-xip-expanded/Xcode.app"
DEV="$XCODE/Contents/Developer"
LLDB="$DEV/usr/bin/lldb"
FILTER="/private/tmp/dell-caller-boundary-probe/dlthm1z-copy"
PPD="/etc/cups/ppd/Dell_Original_Driver.ppd"
RASTER="/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-lut-grid-study-kWEH1I/record6-grid.ras"
BASELINE="/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-lut-grid-study-kWEH1I/record6-grid-standard-auto-false.prn"
HELPER="${0:A:h}/manual_x86_q2_byte66_lldb.py"

for path in "$LLDB" "$FILTER" "$PPD" "$RASTER" "$BASELINE" "$HELPER"; do
  [[ -e "$path" ]] || { print -u2 "Missing required path: $path"; exit 2; }
done
print -u2 "STOP — this review run may enumerate locally attached USB devices."
print -u2 "Verify that the Dell C1765 is NOT USB-attached before continuing."
read -r "operator_confirmation?Type NO-USB-DELL to continue: "
[[ "$operator_confirmation" == "NO-USB-DELL" ]] || {
  print -u2 "Stopped before creating artifacts or launching the filter."
  exit 3
}
RUN_DIR=$(/usr/bin/mktemp -d "/private/tmp/dell-lldb-q2-byte66-review.XXXXXX")
print -u2 "LLDB review artifacts: $RUN_DIR"
export DELL_LLDB_Q2_TRACE="$RUN_DIR/q2-byte66.jsonl"
OUT="$RUN_DIR/offline-output.prn"
ERR="$RUN_DIR/offline-filter.stderr"
LLDB_COMMAND_FILE="$RUN_DIR/lldb-commands.txt"

# Use a regular command file instead of /dev/stdin.  Some LLDB builds consume
# the heredoc only as the command-source wrapper and never execute its body.
/bin/cat > "$LLDB_COMMAND_FILE" <<LLDB_COMMANDS
target create --arch x86_64 "$FILTER"
settings set target.run-args 1 example-user record6-grid.ras 1 "ColorModel=RGB PageSize=A4 ImageType=Standard Screen=Auto TonerMode=False" "$RASTER"
settings set target.env-vars PPD="$PPD" DEVICE_URI=usb://offline/ CUPS_SERVERROOT=/etc/cups
command script import "$HELPER"
script manual_x86_q2_byte66_lldb.configure()
# dlthm1z installs SIGALRM for its own timer callback.  Deliver it unchanged
# but do not let LLDB stop the review run before the target callback executes.
process handle SIGALRM -s false -n false -p true
process launch -o "$OUT" -e "$ERR"
# Rosetta reports the pending symbol location as a trace stop without running
# its callback.  Install an address breakpoint now that the library is mapped.
script manual_x86_q2_byte66_lldb.install_loaded_callback()
# Xcode LLDB reports a trace stop while the dynamically loaded color library
# is first mapped.  Resume once so the deferred callback breakpoint can arm
# its one q2-store breakpoint; its callback itself auto-continues.
process continue
script manual_x86_q2_byte66_lldb.capture_stop_if_any()
script manual_x86_q2_byte66_lldb.finalize()
LLDB_COMMANDS

# This is the standard CUPS filter ABI, directly launching only the already
# existing disposable ad-hoc-signed copy.  dlthm1z tests usb:// before
# GetIPFromURI: the USB branches at 0x80f4..0x813f and 0xa524..0xa64c bypass
# GetIPFromURI/NetworkReadStatus, where its only getaddrinfo/socket/connect
# calls occur.  Those USB branches may call CUPS' local side-channel API or
# enumerate USB devices; inherited side-channel descriptors are closed below.
{ exec 3<&-; } 2>/dev/null || true
{ exec 4<&-; } 2>/dev/null || true
/usr/bin/arch -x86_64 /usr/bin/env DEVELOPER_DIR="$DEV" "$LLDB" --batch -s "$LLDB_COMMAND_FILE"

# A second, shell-level assertion makes the review fail even if an LLDB
# command-error exit status is not propagated by this LLDB build.
/usr/bin/python3 - "$DELL_LLDB_Q2_TRACE" <<'PY'
import json
import sys
from pathlib import Path

events = [json.loads(line) for line in Path(sys.argv[1]).read_text().splitlines()]
before = [event for event in events if event["event"] == "q2-byte66-before-store"]
after = [event for event in events if event["event"] == "q2-byte66-after-store"]
expected = {"source": 0, "source_call": 54, "q2_sample": 264}
if len(before) != 1 or len(after) != 1 or any(
        {key: event.get(key) for key in expected} != expected for event in before + after):
    raise SystemExit("did not record exactly one expected q2 byte-66 before/after pair")
print("q2-byte66-event-count=pass")
PY

# The established comparison normalizes only known stack-dependent ESC PE<
# bytes +6..63.  Any other difference fails this review run.
/usr/bin/python3 - "$BASELINE" "$OUT" <<'PY'
import sys
from pathlib import Path

def normalized(data):
    at = data.find(b"\x1bPE<")
    if at < 0 or at + 64 > len(data):
        raise SystemExit("missing or truncated ESC PE< record")
    return data[:at + 6] + b"\0" * 58 + data[at + 64:]

baseline, observed = map(lambda path: Path(path).read_bytes(), sys.argv[1:])
if normalized(baseline) != normalized(observed):
    raise SystemExit("normalized output differs from retained baseline")
print("normalized-output-parity=pass")
PY

print "Review artifacts: $RUN_DIR"
