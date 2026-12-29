# Dell C1765 RGB Experimental — Review Package

This package installs only a separate ARM64 review filter and PPD. It neither
modifies a production Dell filter nor the installed Gray experimental filter,
and it creates no queue or print job.

The filter accepts only true 8-bit, 24-bit chunky RGB CUPS Raster at 600 dpi:
`4769x6828` A4 or `4911x6411` Letter, with `ImageType=Standard`, `Screen=Auto`,
and `TonerMode=False`. Every other option, raster layout, size, or unobserved
status branch fails before stdout.

CUPS can omit default `DrvResolution=600dpi` and `MediaType=Plain` from the
filter option string even when they are selected in the PPD. The filter
therefore validates those values when present, but permits their omission:
the PPD has only the fixed 600-dpi/Plain choices, and the raster header is
independently checked for 600 dpi. Any explicit conflicting value still
fails closed.

At runtime it reads these existing Dell data files, which are not packaged:

    /Library/Printers/Dell/lib/dlthm1zlut.dat
    /Library/Printers/Dell/lib/dlthm1zcl.dylib

Missing, unreadable, or truncated support data causes zero printer output.
The package contains no Node, JBIG-KIT, JavaScript, reference HBPL stream, or
captured page pixels. The native clean-room encoder is built into the filter;
JBIG-KIT remains development-only.

The serializer derives job metadata, A4/Letter PS geometry, and payload
lengths; PE bytes 6–63 are zero except PE-relative byte 9, which is set to
`0x01` under an explicit empirically validated A4/Letter RGB
Standard/Auto/TonerMode=False policy. This does not recover PE field meaning
or establish safety outside that narrow profile.

## Review-only manual installation and rollback

Do not run these commands until the package has been reviewed.

    sudo installer -pkg "Dell-C1765-RGB-Experimental-Review-<timestamp>.pkg" -target /

If separately approved, create a new queue using only this PPD and a reviewed
URI; never alter an existing Dell queue.

    sudo lpadmin -p DellC1765-RGB-Experimental -E \
      -v "socket://PRINTER_ADDRESS:9100" \
      -P "/Library/Printers/PPDs/Contents/Resources/Dell C1765 RGB Experimental.ppd.gz"

To remove only the review package artifacts:

    sudo lpadmin -x DellC1765-RGB-Experimental
    sudo rm -f /usr/libexec/cups/filter/dell-c1765-rgb-experimental-filter
    sudo rm -f "/Library/Printers/PPDs/Contents/Resources/Dell C1765 RGB Experimental.ppd.gz"
    sudo pkgutil --forget com.dell.c1765.rgb.experimental.review
