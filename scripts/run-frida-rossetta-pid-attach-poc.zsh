#!/bin/zsh
# Review-only PID-attach proof. Do not run this from Craft.
# It does not install Frida, use sudo, change SIP, or change task_for_pid policy.
set -euo pipefail

SCRIPT_DIR=${0:A:h}
MKTEMP=/usr/bin/mktemp
GREP=/usr/bin/grep
ARCH=/usr/bin/arch
for tool in "$MKTEMP" "$GREP" "$ARCH"; do
  [[ -x "$tool" ]] || { print -u2 "STOP: required system tool is unavailable: $tool"; exit 2; }
done
for required in clang python3; do
  command -v "$required" >/dev/null 2>&1 || {
    print -u2 "STOP: $required is unavailable; this script will not install it."
    exit 2
  }
done

OUTDIR=$($MKTEMP -d /private/tmp/frida-rosetta-pid-attach.XXXXXX)
BIN="$OUTDIR/frida-rosetta-attach-poc"
FIXTURE_LOG="$OUTDIR/fixture.log"
RESULT="$OUTDIR/attach-result.json"

print "This starts only a new local x86_64 fixture in /private/tmp and attaches by PID."
print "It is a diagnostic for a spawn-time dyld failure, not evidence that attach will work."
print "Do not continue if macOS asks to weaken SIP, task_for_pid, or any security policy."
read 'reply?Type PROCEED-LOCAL-ATTACH-TEST to compile and run the harmless fixture: '
[[ "$reply" == PROCEED-LOCAL-ATTACH-TEST ]] || { print "Stopped."; exit 0; }

clang -arch x86_64 -g -Wl,-export_dynamic \
  "$SCRIPT_DIR/frida-rossetta-attach-main.c" "$SCRIPT_DIR/frida-rossetta-poc.S" \
  -o "$BIN"

"$ARCH" -x86_64 "$BIN" >"$FIXTURE_LOG" 2>&1 &
fixture_pid=$!
cleanup() { kill "$fixture_pid" 2>/dev/null || true; }
trap cleanup EXIT INT TERM

for _ in {1..100}; do
  if "$GREP" -q "FRIDA_ROSETTA_READY pid=$fixture_pid" "$FIXTURE_LOG"; then break; fi
  sleep 0.1
done
"$GREP" -q "FRIDA_ROSETTA_READY pid=$fixture_pid" "$FIXTURE_LOG" || {
  print -u2 "STOP: local fixture did not reach its waiting state. Artifacts: $OUTDIR"
  exit 3
}

# attach() will either use existing task_for_pid authorization or fail. It must
# never be retried with security changes. The controller signals the fixture
# only after the agent's actual 'armed' message arrives.
if ! python3 "$SCRIPT_DIR/frida-rossetta-pid-attach.py" --pid "$fixture_pid" \
    --agent "$SCRIPT_DIR/frida-rossetta-poc-agent.js" --result "$RESULT"; then
  print -u2 "STOP: PID attach did not establish capability. Artifacts: $OUTDIR"
  exit 4
fi
wait "$fixture_pid"
trap - EXIT INT TERM

"$GREP" -qFx 'probe-cell=98' "$FIXTURE_LOG" && [[ -s "$RESULT" ]] || {
  print -u2 "STOP: fixture exit/result validation failed. Artifacts: $OUTDIR"
  exit 4
}
print "PASS: PID attach, x86_64 register/memory validation, and harmless child exit succeeded."
print "Artifacts retained at: $OUTDIR"
