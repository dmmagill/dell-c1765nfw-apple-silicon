#!/bin/sh
# SPDX-License-Identifier: MIT
# Analysis-only launcher for a copied original Dell filter.  It is never used
# by the package or production CUPS configuration.
set -eu

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root_dir=$(CDPATH= cd -- "$script_dir/.." && pwd)

export DYLD_INSERT_LIBRARIES="$root_dir/trace.dylib"
export DYLD_FORCE_FLAT_NAMESPACE=1
exec "$script_dir/dlthm1z-copy" "$@"
