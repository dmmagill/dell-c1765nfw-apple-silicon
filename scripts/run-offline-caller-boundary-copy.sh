#!/bin/sh
# SPDX-License-Identifier: MIT
# Used only with an analysis-only copied filter under CUPS_SERVERBIN.
set -eu
script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
probe_root=$(CDPATH= cd -- "$script_dir/../.." && pwd)
# cupsfilter deliberately strips arbitrary DELL_* variables.  When this
# script is installed as the only filter in a disposable CUPS_SERVERBIN tree,
# use its sibling probe files; explicit variables remain supported for direct
# analysis runs.  It never names an installed filter or library.
: "${DELL_CALLER_TRACE_DYLIB:=$probe_root/pointer-trace.dylib}"
: "${DELL_CALLER_COPY:=$probe_root/dlthm1z-copy}"
[ -r "$DELL_CALLER_TRACE_DYLIB" ] && [ -x "$DELL_CALLER_COPY" ] || {
  echo "offline caller probe files missing" >&2
  exit 127
}
# Optional disposable-only configuration is deliberately read from beside the
# copied executable because cupsfilter strips arbitrary inherited variables.
[ ! -r "$probe_root/probe.env" ] || . "$probe_root/probe.env"
export DYLD_INSERT_LIBRARIES="$DELL_CALLER_TRACE_DYLIB"
export DYLD_FORCE_FLAT_NAMESPACE=1
exec "$DELL_CALLER_COPY" "$@"
