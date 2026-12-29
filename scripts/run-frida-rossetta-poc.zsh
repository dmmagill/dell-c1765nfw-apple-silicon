#!/bin/zsh
# Review-only proof-of-capability runner. Do not run this from Craft.
# It never installs Frida, uses sudo, changes SIP, or changes taskport policy.
set -euo pipefail

SCRIPT_DIR=${0:A:h}
MKTEMP=/usr/bin/mktemp
GREP=/usr/bin/grep
SED=/usr/bin/sed
for tool in "$MKTEMP" "$GREP" "$SED"; do
  [[ -x "$tool" ]] || { print -u2 "STOP: required system tool is unavailable: $tool"; exit 2; }
done
OUTDIR=$($MKTEMP -d /private/tmp/frida-rosetta-poc.XXXXXX)
BIN="$OUTDIR/frida-rosetta-poc"
LOG="$OUTDIR/frida-output.jsonl"

for required in clang frida; do
  command -v "$required" >/dev/null 2>&1 || {
    print -u2 "STOP: $required is not installed; this script will not install it."
    exit 2
  }
done

print "This test instruments only a new /private/tmp x86_64 fixture owned by this user."
print "It must be allowed by macOS taskgate/task_for_pid without SIP or policy changes."
print "Do not continue if the authorization prompt asks you to weaken security."
read 'reply?Type PROCEED-LOCAL-TEST to compile and run the harmless fixture: '
[[ "$reply" == PROCEED-LOCAL-TEST ]] || { print "Stopped."; exit 0; }

clang -arch x86_64 -g -Wl,-export_dynamic \
  "$SCRIPT_DIR/frida-rossetta-poc-main.c" "$SCRIPT_DIR/frida-rossetta-poc.S" \
  -o "$BIN"

# Frida spawns this child paused, loads the agent, then resumes it.  Do not
# substitute a system binary or the Dell filter. Any task_for_pid/signing error
# is a hard failure; the script does not retry with sudo or security changes.
if ! frida -q -f "$BIN" -l "$SCRIPT_DIR/frida-rossetta-poc-agent.js" \
    >"$LOG" 2>&1; then
  print -u2 "STOP: Frida could not attach/spawn without existing authorization."
  print -u2 "Artifacts retained at: $OUTDIR"
  exit 3
fi

# Frida's CLI renders send() payloads as JSON.  Accept spacing and any CLI
# prefix, but parse only the actual event payload fields.
json_field() {
  local line=$1 key=$2
  print -r -- "$line" | "$SED" -nE \
    "s/.*\\\"${key}\\\"[[:space:]]*:[[:space:]]*(\\\"[^\\\"]*\\\"|[[:alnum:]]+).*/\\1/p" | \
    "$SED" -E 's/^"(.*)"$/\1/'
}

for event in armed before after; do
  count=$($GREP -Ec "\\\"event\\\"[[:space:]]*:[[:space:]]*\\\"$event\\\"" "$LOG" || true)
  [[ "$count" == 1 ]] || {
    print -u2 "STOP: expected exactly one $event record; observed $count."
    print -u2 "Artifacts retained at: $OUTDIR"
    exit 4
  }
done

ARMED=$($GREP -E "\\\"event\\\"[[:space:]]*:[[:space:]]*\\\"armed\\\"" "$LOG")
BEFORE=$($GREP -E "\\\"event\\\"[[:space:]]*:[[:space:]]*\\\"before\\\"" "$LOG")
AFTER=$($GREP -E "\\\"event\\\"[[:space:]]*:[[:space:]]*\\\"after\\\"" "$LOG")

armed_before=$(json_field "$ARMED" before)
armed_after=$(json_field "$ARMED" after)
armed_cell=$(json_field "$ARMED" cell)
armed_bytes=$(json_field "$ARMED" expectedBytes)
before_pc=$(json_field "$BEFORE" pc)
before_rax=$(json_field "$BEFORE" rax)
before_al=$(json_field "$BEFORE" al)
before_rcx=$(json_field "$BEFORE" rcx)
before_memory=$(json_field "$BEFORE" memoryBefore)
after_pc=$(json_field "$AFTER" pc)
after_cell=$(json_field "$AFTER" memoryAddress)
after_memory=$(json_field "$AFTER" memoryAfter)
after_target=$(json_field "$AFTER" matchingTarget)

if [[ "$armed_bytes" != 0001 || "$before_pc" != "$armed_before" || \
      "$before_rax" != 0x1122334455667788 || "$before_al" != 136 || \
      "$before_rcx" != "$armed_cell" || "$before_memory" != 16 || \
      "$after_pc" != "$armed_after" || "$after_cell" != "$armed_cell" || \
      "$after_memory" != 152 || "$after_target" != true ]]; then
  print -u2 "STOP: Frida records did not prove the expected pre/post instruction state."
  print -u2 "Artifacts retained at: $OUTDIR"
  exit 4
fi

probe_count=$($GREP -cFx 'probe-cell=98' "$LOG" || true)
[[ "$probe_count" == 1 ]] || {
  print -u2 "STOP: expected exactly one successful child result (probe-cell=98); observed $probe_count."
  print -u2 "Artifacts retained at: $OUTDIR"
  exit 4
}
print "PASS: one verified before/after instruction event and one successful child exit."
print "Artifacts retained at: $OUTDIR"
