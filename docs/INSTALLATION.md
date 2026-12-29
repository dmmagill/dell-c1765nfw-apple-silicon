# Local experimental installation

Review the package first. These commands target an Apple Silicon Mac with the
original Dell files available. Both package builders run without sudo; installation
is a separate user action. Do not install on a system you depend on without
a backup. The package can overwrite earlier versions of this project's own
experimental files. It does not replace the original Dell driver.

## Printer

Run the local printer build in the repository root, then use Finder to open
the resulting `dist/Dell-C1765nfw-Experimental-Local-*.pkg`. Select the
experimental PPD in Printers & Scanners, or create an isolated queue manually:

```sh
# Replace the example address with the actual printer IP.
PRINTER_IP=192.0.2.10
sudo lpadmin -p DellC1765NativeExperimental -E \
  -v "socket://$PRINTER_IP:9100" \
  -P "/Library/Printers/PPDs/Contents/Resources/Dell C1765nfw Experimental.ppd.gz" \
  -o printer-is-shared=false -o PageSize=Letter -o ColorModel=RGB
lpstat -v DellC1765NativeExperimental
```

This creates a real printer destination; it does not submit a page. Set the
actual paper size and choose Gray or Color in the print dialog. Use one copy
and plain paper, first with a synthetic chart. Do not assume successful CUPS
completion proves paper output. The older physical layout defect was addressed by
two-bit RGB framing; real application jobs and complete physical fidelity still
need tests.

## Scanner

Open the local scanner package after inspecting it. Log out and back in if
Image Capture does not discover the new module. macOS may ask for Local Network
permission. Select the scanner in Image Capture and first test overview and a
single-page scan. The native scanner uses Bonjour or ICA-supplied network
address; its optional `TemporaryScannerAddress` preference can be set for
diagnostic use:

```sh
defaults write com.dell.c1765.applesilicon.debug.ica TemporaryScannerAddress -string 192.0.2.10
# Remove the override when done:
defaults delete com.dell.c1765.applesilicon.debug.ica TemporaryScannerAddress
```

Replace the example address with your scanner's real address. No setting is
required for a normal discovered scanner. Fax is not supported.

## Rollback

Remove only the experimental queue in Printers & Scanners (or use
`sudo lpadmin -x DellC1765NativeExperimental`). Before deleting the native
filters or PPD, check that no other queue uses them. The print package owns
these exact paths:

- `/usr/libexec/cups/filter/dell-c1765-experimental-dispatch`
- `/usr/libexec/cups/filter/dell-c1765-gray-experimental-filter`
- `/usr/libexec/cups/filter/dell-c1765-rgb-experimental-filter`
- `/Library/Printers/PPDs/Contents/Resources/Dell C1765nfw Experimental.ppd.gz`
- Three pinned table files in `/Library/Application Support/Dell C1765 Experimental`

Remove only those specific files after removing every experimental queue that
uses them, then forget receipt `com.dell.c1765.experimental.review`.
For the scanner, remove only
`/Library/Image Capture/Devices/Dell C1765 - Apple Silicon Debug.app`
and forget receipt `com.dell.c1765.applesilicon.debug.ica`. This does not
remove the original Dell scanner. Do not delete the entire Dell vendor folder.
The historical debug installer owns additional files; refer to its own audit
and uninstall instructions only for that installer.
