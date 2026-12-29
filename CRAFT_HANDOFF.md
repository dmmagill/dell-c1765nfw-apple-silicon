# Craft Anything handoff: Dell C1765nfw print component

## Repository and handoff point

Open `<project-directory>` as the Git
repository. Its `.git` directory is persistent and contains the printer and
scanner source baseline. Generated `dist/`, `.build/`, `target/`, and `evidence/`
are excluded from Git; the shared Mac workspace currently retains the offline
reference evidence and the built review package.

Current native Gray/Color print package:

- File: `dist/Dell-C1765nfw-Experimental-Review-20261217T121321Z.pkg`
- SHA-256: `59ec8fc204ae1bab33465dad97d3e255f24bdab82509cf819b8962be333cc40d`
- Package ID: `com.dell.c1765.experimental.review`
- Payload: one combined PPD, a dispatcher, two native ARM64 renderers, and
  three hash-pinned small binary resources.
- It has not been installed by the package build script. No queue or printer
  action is included.

## Read first

1. `DRIVER_COMPLETION_PLAN.md` — current support matrix and the remaining
   physical-host gates.
2. `PRINT_FILTER_RECOVERY.md` — the historical reverse-engineering record.
3. `Assets/Dell-C1765-Experimental-Support/README.md` — resource provenance,
   offsets, source file identities, and hashes.

## Source map

- `Sources/DellCUPSExperimentalDispatch/main.c`: selects Gray or RGB from an
  explicit `ColorModel`, or infers it from the first CUPS Raster header when
  macOS omits the default option; rejects option/header mismatches and execs
  the corresponding renderer under `CUPS_SERVERBIN`.
- `Sources/DellCUPSGrayExperimentalFilter/`: Gray A4/Letter renderer, secure
  document spool, and CUPS-independent page serializer.
- `Sources/DellCUPSRGBExperimentalFilter/main.c`: RGB A4/Letter conversion,
  screen replay, secure document spool, and page serializer.
- `Assets/Dell C1765nfw Experimental.ppd`: the combined Gray/Color PPD with A4 and Letter options.
- `Assets/Dell-C1765-Experimental-Support/`: only the small lookup and screen
  assets required at runtime.
- `scripts/build-native-experimental.zsh`: direct Clang ARM64 build.
- `scripts/package-native-experimental-review.zsh`: builds and fully audits a
  review package using staged CUPS pipelines. It never installs or prints.
- `scripts/validate-multipage-hbpl.mjs`: extracts JBIG pages and compares
  decoded bitmaps page-by-page against original-filter references.

The scanner implementation lives separately in `Sources/DellICAScanner/` and
`Sources/DellICAScannerRewrite/`. Do not rewrite or relocate it while merging
the print component. Craft owns the combined final installer and scanner/print
component integration.

## Verified scope

- Gray A4 and RGB A4: two-page CUPS-to-filter outputs decode to the original
  x86 reference planes exactly.
- RGB and Gray Letter: one-page CUPS-to-filter outputs decode to the original
  reference planes exactly.
- Unsupported Photo, truncated multi-page raster, and modified
  same-size RGB resource all fail with zero stdout.
- When macOS omits its default `ColorModel` option, the dispatcher identifies
  Gray versus RGB from the first CUPS Raster header. An explicit option that
  conflicts with the header fails closed.
- The full Mail scheduler option string from failed host job 160, including
  escaped multiword metadata and omitted one-choice PPD defaults, now passes
  the offline Letter replay and matches all four original planes.
- Requests for multiple copies fail with zero stdout. The document spool is
  capped at 512 MiB and rejects malformed or truncated later pages before
  emitting any document bytes.
- CUPS PPD validation passes. The captured two-page reference proves one
  PJL/JP job envelope, a PS/PE record per page, and one EOJ.
- PE initialization is still an explicit empirical fixed-profile policy,
  not recovered general field semantics. Do not broaden the supported options
  or paper modes without new reference and physical acceptance evidence.

The complete staged evidence is under
`evidence/native-combined-package/20261217T121321Z/`; original and native
two-page references are under `evidence/multipage-reference/20261217T/`.
Evidence is excluded from Git to keep the source repository compact, so preserve
these directories when moving the project between machines.

## Build/package commands

```zsh
cd "<project-directory>"
zsh scripts/build-native-experimental.zsh
zsh scripts/package-native-experimental-review.zsh
```

The package script expects the retained reference corpus and original decoder
tooling only for local staged validation; the installed filter itself does
not require Node, `jbgtopbm`, or the original Dell x86 dylib/LUT files.

## Remaining acceptance action

The combined package has been installed and exercised through the experimental
queue, but the physical Letter color result is malformed. The user reports
one sheet with enlarged/overlapping content and clipping. Their Mail preview
for the same message is clean at Letter, portrait, 100% scaling, and one page
per sheet. This is a release blocker, not a margin-tuning task.

The successful host log for Job 161 reports 94,453,263 raster bytes for side
1 (`4,911 × 6,411 × 3`), the dispatcher exited cleanly, and the socket
backend completed transmission to `192.0.2.10:9100`. The log contains no
retained raster pixels or transmitted HBPL capture, so it does not yet locate
the visual error.

The user supplied the same one-page Letter Mail PDF. An offline same-raster
comparison through the original x86_64 filter and native dispatcher produces
byte-identical decoded Y/M/C/K planes. PS geometry and JBIG image headers
match; only compressed-length fields differ in PS. Native and original JBIG
bodies differ but decode identically with the development decoder. The
comparison also found the PJL owner string differed. RGB source now emits
the sanitized CUPS user as `OWNR`, and `scripts/test-rgb-owner-pjl.zsh`
verifies that field offline against the retained Letter raster. The original
PE range is uninitialized stack data, while the native stream uses the
explicit experimental zero-fill/PE+9 policy. The original-PE chart printed with a layout defect. The original-JBIG
control remains inconclusive after a timeout. A stock reference using
two bits per sample exposed a job setup difference that prior checks missed.
See the December 18 entry in PRINT_FILTER_RECOVERY.md.

The next user-run check is the Letter color chart under
`evidence/letter-2bit/20261218/`. Compare the five gray squares and
three 7.5-inch rules. Source artwork clips the top swatches. Do not send
jobs automatically. Preserve the existing scanner and original queues.

## December 18 review update

The latest review package is `dist/Dell-C1765nfw-Experimental-Review-20261218T204154Z.pkg`, SHA-256 `e8090d108b0d80f44bbc66dff3b4261c7d176aafad2d8589156fbc2612008791`. The staged comparisons are under `evidence/native-combined-package/20261218T204154Z/`. The Letter Gray reference is `evidence/letter-2bit/20261218/stock-gray.prn`. The package has not been installed or physically validated.

RGB now uses the original filter's default two-bit packed-sample framing. Its physical placement remains unverified. The user reported that the previous Letter color chart was enlarged, overlapping and cropped. The next physical comparison uses `evidence/letter-2bit/20261218/letter-color.prn` (SHA-256 `8a6c9cff63e55d9b622f219fa8bd90cd2332ea9fea9dee7dda11804c5934060a`). Its top swatches extend beyond the chart source page, so use the three 7.5-inch lines below the swatches for scale. The user runs printer submissions in Terminal.

## Physical color comparison (December 18–29)

The user printed the corrected two-bit Letter chart and reported that its three
rules looked fine. The photo shows separated swatches, three continuous rules,
and readable text; the known source-artwork clipping is confined to the top.
Magenta appears absent: the intended magenta swatch is nearly white, red
appears yellow, and purple appears cyan. The user then printed the stock Dell
two-bit reference (`evidence/letter-2bit/20261218/stock-color.prn`) and reported
the same appearance. On December 29 the user supplied a photo of the printer's
own Color Test Page, independently generated by the device. It also shows
cyan/yellow/green and black without visibly distinct magenta/red. These results
strongly suggest a printer-side magenta delivery problem, but do not identify
the faulty component or prove full physical color fidelity.

The corrected two-bit framing has physical chart-placement evidence. Do not
change the color mapping to compensate for the suspected printer fault.
Check the magenta supply, cartridge seating and printer maintenance. Repeat
the device-generated test after servicing. Letter grayscale, real application
jobs through the updated combined package, and multiple physical pages remain
to be verified. The December 18 package remains the current staged candidate.
