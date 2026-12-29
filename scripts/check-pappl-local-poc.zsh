#!/bin/zsh
# Read-only prerequisite probe for the uninstalled PAPPL proof of concept.
# It neither opens a listener nor starts an IPP server.
set -eu

typeset -r pkg_config="${PKG_CONFIG:-/opt/homebrew/bin/pkg-config}"
if [[ ! -x "$pkg_config" ]]; then
  print -r -- "PAPPL_UNAVAILABLE: pkg-config was not found at $pkg_config"
  exit 77
fi
if ! "$pkg_config" --exists pappl; then
  print -r -- "PAPPL_UNAVAILABLE: no pappl pkg-config package is installed"
  exit 77
fi

typeset cflags
cflags="$("$pkg_config" --cflags pappl)"
if ! print -r -- '#include <pappl/pappl.h>' | /usr/bin/cc -x c -fsyntax-only $=cflags -; then
  print -r -- "PAPPL_UNAVAILABLE: pappl headers failed a syntax-only compile"
  exit 78
fi
print -r -- "PAPPL_AVAILABLE: $($pkg_config --modversion pappl)"
