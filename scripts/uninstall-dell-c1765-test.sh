#!/bin/zsh
set -euo pipefail

if [[ "${1:-}" != "--yes" ]]; then
  print "This removes only the Dell C1765 Apple Silicon Debug module, its PPD profiles, and support files."
  print "Run again with: sudo '$0' --yes"
  exit 2
fi

rm -rf "/Library/Image Capture/Devices/Dell C1765 - Apple Silicon Debug.app"
rm -rf "/Library/Application Support/Dell C1765 Apple Silicon Debug"
rm -f "/Library/Printers/PPDs/Contents/Resources/Apple Silicon Dell C1765nf Color MFP.ppd.gz"
rm -f "/Library/Printers/PPDs/Contents/Resources/Apple Silicon Dell C1765nf Color MFP Fax.ppd.gz"
rm -f "/Library/Printers/PPDs/Contents/Resources/Apple Silicon Dell C1765nfw Color MFP.ppd.gz"
rm -f "/Library/Printers/PPDs/Contents/Resources/Apple Silicon Dell C1765nfw Color MFP Fax.ppd.gz"
rm -f "/usr/libexec/cups/filter/dell-c1765-print-filter"
rm -f "/usr/libexec/cups/filter/dell-c1765-fax-filter"
pkgutil --forget com.dell.c1765.applesilicon.debug.ica >/dev/null 2>&1 || true
print "Dell C1765 Apple Silicon Debug package removed; official Dell files were not touched."
