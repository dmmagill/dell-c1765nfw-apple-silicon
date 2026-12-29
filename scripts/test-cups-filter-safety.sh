#!/bin/zsh
set -euo pipefail

ROOT="${0:A:h:h}"
FILTER="$ROOT/.build/debug/dell-c1765-print-filter"
WORK="$(mktemp -d /private/tmp/dell-cups-filter-test.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT

# A non-raster input must fail and must never leak bytes to the printer stream.
printf 'not a CUPS raster job' > "$WORK/input"
if "$FILTER" 1 user title 1 '' "$WORK/input" > "$WORK/stdout" 2> "$WORK/stderr"; then
    print -u2 'Filter accepted an invalid CUPS Raster job'
    exit 1
fi
[[ ! -s "$WORK/stdout" ]] || { print -u2 'Filter wrote printer bytes for invalid input'; exit 1; }
grep -Fq 'could not open CUPS Raster input' "$WORK/stderr"
print 'CUPS filter safety test passed'
