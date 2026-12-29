# Dell C1765 Gray Experimental — Review Package

This package is a separate, review-only experiment. It does not replace or
remove the existing Dell or production Apple Silicon filters, PPDs, or queues,
and its installer does not create a queue or submit a job.

The included filter accepts only one profile: a one-page true 8-bit,
one-component CUPS Raster at 4769×6828 (A4, 600 dpi) with:

    ColorModel=Gray PageSize=A4 ImageType=Standard Screen=Auto TonerMode=False

The experimental PPD supplies those five fixed defaults. CUPS normally passes
an empty option string when only PPD defaults are in use; the filter accepts
that one empty case as this PPD profile. Any explicit color model, page size,
resolution, raster layout, ImageType, Screen, TonerMode, or extra PPD option
outside the listed profile exits failed before writing printer bytes.

## Review evidence

- The phase-aligned all-values fixture and the mixed PDF fixture (text,
  fine lines, gradient, tonal texture, and neutral patches) both produced
  K bitmaps identical to the original x86 Dell filter, including every
  10240×6828 decoded bit and padding byte.
- RGB, PageSize=Letter, a header-declared 300×300 raster, and an extra duplex
  option each emitted zero stdout bytes and failed closed.
- The clean-room encoder's decoded K plane is independently checked with the
  development-only JBIG-KIT decoder. JBIG-KIT is not included in this package.
- On 2026-12-15, the fixed profile also completed one end-to-end acceptance
  test: CUPS produced the verified raster, the experimental filter emitted a
  537,787-byte HBPL capture (SHA-256
  `4bf152ee1bfd0b18d549b40a1072866d19f8fa3a3d3a400505f2f57b3c4819cc`), and
  the user reported that the unchanged captured stream printed a good Gray
  chart. This validates this profile only; it is not a complete color driver.

## Important limitation

The HBPL envelope preserves the tested PJL/JP/PS fields and updates the proven
K payload-length fields. PE bytes 6–63 are zeroed solely because that behavior
worked for prior reviewed captures; their meanings are not recovered and this
does not establish general safety for other jobs or settings.

The installed filter uses its bundled native ARM64 helper and has no CUPS-time
dependency on Node, `jbgtopbm`, Homebrew, or GPL JBIG-KIT. The decoder remains
development-only; a missing experimental support file causes failure before
stdout.

## Manual review installation and rollback

Do not run these commands until the package and its checks are reviewed.

1. Install the package manually:

       sudo installer -pkg "Dell-C1765-Gray-Experimental-Review-<timestamp>.pkg" -target /

2. If and only if you approve an isolated queue, create it manually. Replace
   the device URI with the intended Dell endpoint; do not reuse or edit an
   existing queue:

       sudo lpadmin -p DellC1765-Gray-Experimental -E \
         -v "socket://PRINTER_ADDRESS:9100" \
         -P "/Library/Printers/PPDs/Contents/Resources/Dell C1765 Gray Experimental.ppd.gz"

3. To remove only the experimental queue and package files:

       sudo lpadmin -x DellC1765-Gray-Experimental
       sudo rm -f /usr/libexec/cups/filter/dell-c1765-gray-experimental-filter
       sudo rm -f "/Library/Printers/PPDs/Contents/Resources/Dell C1765 Gray Experimental.ppd.gz"
       sudo rm -rf "/Library/Application Support/Dell C1765 Gray Experimental"
       sudo pkgutil --forget com.dell.c1765.gray.experimental.review

These commands leave every existing Dell and production queue/filter intact.
