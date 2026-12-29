# Dell C1765nfw Apple Silicon driver port

An independent, experimental native macOS port for the Dell C1765nf/C1765nfw
color multifunction printer family. Developed by Derek Magill with AI-assisted
reverse engineering and implementation. The development printer is being retired
after a suspected magenta hardware fault, so this repository preserves the work
for others to continue. Not an official Dell driver or a supported production
release.

## What is implemented

| Component | Status |
| --- | --- |
| Printing, grayscale | Native ARM64 CUPS renderer, A4 and US Letter, 600 dpi. Gray A4 physically printed; Gray Letter offline reference parity. |
| Printing, RGB color | Native ARM64 record-6 converter, screening, two-bit packed-sample HBPL framing, and clean-room JBIG1/T.82 encoding. A4 and Letter offline reference parity. Corrected Letter color chart physically printed with acceptable placement; missing magenta also occurred on the stock driver and printer-generated test. Full physical color accuracy remains unverified. |
| Multipage printing | Two-page A4 Gray and RGB offline parity. Physical multipage, copies and broader options not release-validated. |
| Scanning | Native ARM64 Image Capture (ICA) network scanner, direct TCP on port 23010, with flatbed/ADF transport and ICA notification/file handling. Reported working during development; independent physical regression and all scan modes still need validation. |
| Fax | Source and investigation included. Fax wire encoding was not recovered; the stub deliberately emits no printer bytes. Not a working fax driver. |
| Setup utility | Swift and Rust setup/settings work retained for further development. |

The combined printer PPD accepts only Gray/RGB, US Letter/A4, 600 dpi,
Standard, Auto, toner save off, Plain, and supported single-copy jobs.
Unsupported or malformed jobs fail closed. Legacy CUPS filter/PPD interfaces
are deprecated on macOS; this release does not implement an IPP printer app.
No USB scanner transport is claimed.

## Build locally on an Apple Silicon Mac

Requirements: macOS with the Xcode or Command Line Tools SDK, Python 3, and
the original Dell driver resources from a copy you are entitled to use.
The printer filters have no runtime Node, JBIG-KIT, Rosetta, or Intel Dell
executable dependency.

Compile the three native printer binaries without vendor resources:

```sh
zsh scripts/build-native-experimental.zsh
```

Build a local printer package from installed, hash-pinned Dell LUT and
screen data:

```sh
zsh scripts/package-printer-local.zsh
```

If the original Dell library files are stored elsewhere,
set `DELL_VENDOR_LIB_DIR` to that directory. The extractor validates the
complete source file hashes and every extracted resource hash before building.
See [resource provenance](Assets/Dell-C1765-Experimental-Support/README.md).

Build the network scanner package from the original, locally supplied ICA
bundle, using the native rewrite target:

```sh
zsh scripts/package-scanner-local.zsh "/Library/Image Capture/Devices/Dell C1765 MFP Scanner (ICA).app"
```

Both scripts create packages in `dist/`, verify the staged payload and native
architecture, and do not install, create queues, or contact a printer. The
scanner script keeps the original local matching/capability resources, replaces
the executable, and removes legacy dynamic libraries. The packages are
experimental, locally built, unsigned installer packages (the scanner
application is ad-hoc signed). Do not redistribute packages containing
vendor resources without the appropriate permission.

See [local installation and rollback](docs/INSTALLATION.md) for manual testing.
The original Dell queue and scanner are intended to remain available as a
fallback. No fax package is recommended.

## Source and development material

- `Sources/DellCUPSExperimentalDispatch/`: CUPS raster-profile dispatcher.
- `Sources/DellCUPSGrayExperimentalFilter/`: Gray rendering, HBPL
  serialization, and native T.82 encoder.
- `Sources/DellCUPSRGBExperimentalFilter/`: RGB rendering and HBPL serializer.
- `Sources/DellICAScanner/` and `Sources/DellICAScannerRewrite/`: scanner
  implementation and rewrite target.
- `Sources/DellCUPSFaxFilter/`: fail-closed fax placeholder.
- `Assets/`: experimental PPD definitions and resource provenance.
- `fixtures/`, `diagnostics/`, `scripts/`: synthetic tests, offline analysis,
  instrumentation and historical packaging tools.
- [Printer recovery notebook](PRINT_FILTER_RECOVERY.md)
- [Development completion plan](DRIVER_COMPLETION_PLAN.md) and
  [Craft handoff](CRAFT_HANDOFF.md) (historical records)
- [Scanner path analysis](scan-path-analysis.md) and
  [forensic findings](FORENSIC_FINDINGS.md)
- [Original installed file inventory](ORIGINAL_DELL_DRIVER_FILE_BOM.md)
- [Development milestones](docs/DEVELOPMENT_MILESTONES.md)

Some older scripts and notebooks refer to a private reference corpus, local
temporary directories, installed original filters, or specific captures that are
not included. They document the investigative process, not a turnkey test
suite. See [validation and limitations](docs/VALIDATION.md) before running them.
Use the two local package builders above instead of historical combined
scanner/fax/debug installer scripts.

## License and provenance

The original project code and documentation are published under the
[MIT License](LICENSE). Dell and its product names identify compatible
hardware only. No affiliation or endorsement is implied.

The original Dell binaries, PPDs, proprietary LUT/screen data, ICA resources,
icons, DMGs, installer packages, private documents, raw packet captures,
logs, and reference print/scan images are not distributed in this repository.
Locally extracted vendor data is outside the MIT license. Vendor files must
be supplied locally by the user. Third-party development tools retain their
own licenses. See [provenance](docs/PROVENANCE.md).

Contributions that improve physical validation, test reproducibility, fax support
or a modern IPP renderer are welcome. Please do not submit proprietary files
or logs containing personal information.
