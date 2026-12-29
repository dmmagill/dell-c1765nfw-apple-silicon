# Dell C1765nfw Apple Silicon print driver: release status

**Updated:** December 18, 2026
**Git root:** `app/`
**Goal for this stage:** one native ARM64 CUPS filter/PPD that handles the
validated grayscale and color profiles, ready for Craft Anything to combine
with the separate scanner component.

## Current result

A combined, review-only native package is built at:

`dist/Dell-C1765nfw-Experimental-Review-20261217T121321Z.pkg`

SHA-256:
`59ec8fc204ae1bab33465dad97d3e255f24bdab82509cf819b8962be333cc40d`

It contains exactly seven files: a combined PPD, a native ARM64 dispatcher,
the Gray and RGB native renderers, and three compact lookup/screen resources.
It contains no original filter, capture, Node/JBIG decoder, install script, or
queue operation. Its packaging script installs nothing and contacts no
printer.

### Latest host print result: blocked

The combined package was installed on the explicitly experimental
`Dell_Experimental_Driver` queue and a one-page Letter color job from Mail
reached the printer. The printer produced one sheet, but the output was
visibly enlarged/composited incorrectly: text and graphics overlap and the
page is clipped. The user's Mail print preview for that same two-page
message shows a clean first page at Letter, portrait, 100% scaling, and one
page per sheet. This rules out an obvious print-dialog scaling or N-up setting;
it does not identify which later stage is wrong.

The retained host log for successful Job 161 says `cgpdftoraster` wrote
94,453,263 bytes for side 1, exactly `4,911 × 6,411 × 3`, consistent with the
expected unpadded 24-bit Letter raster. The experimental dispatcher exited
without an error, the socket backend connected to `192.0.2.10:9100`, and
CUPS recorded Job completed. The log does not retain the raster pixels or a
copy of the transmitted HBPL, so it cannot localize the visible corruption by
itself.

The user then supplied a one-page Letter PDF of the same Mail page. It was
rasterized offline through the experimental PPD and fed to both the original
x86_64 filter and native dispatcher with the captured Mail scheduler options.
Both emitted identical decoded 10,240×6,411 Y/M/C/K planes. PS geometry and
all four JBIG image headers matched; expected compressed-length fields
differed. The native clean-room JBIG bodies differ bytewise from Dell's but
decode identically with the development decoder. The comparison initially
found an owner-string difference and 31 PE bytes; RGB source now uses the
sanitized CUPS user in the owner field, verified by
`scripts/test-rgb-owner-pjl.zsh`. Native PE uses the empirical zero-fill
plus PE+9=`01` policy, while original PE bytes in that range are uninitialized
stack residue. The original-PE control produced a sheet with a
layout defect. The original-JBIG control remains inconclusive after a
timeout. The stock and experimental PPDs produced identical Mail rasters.
The stock filter can switch job modes with no change to the JBIG bytes.
The revised RGB renderer emits BITSPERPIXEL=2 and JP+8/+9 = 00 00.
The Letter chart under `evidence/letter-2bit/20261218/` needs physical
scale confirmation. See PRINT_FILTER_RECOVERY.md for measurements.
The package above predates this correction.

The PPD exposes one Gray/Color queue. Supported fixed profile:

| Output | Paper | Resolution | Image type | Screen | Toner save | Validation |
| --- | --- | --- | --- | --- | --- | --- |
| Gray | A4 | 600 dpi | Standard | Auto | Off | One- and two-page CUPS paths; exact decoded K planes |
| RGB color | A4 | 600 dpi | Standard | Auto | Off | One- and two-page CUPS paths; exact decoded Y/M/C/K planes |
| RGB color | Letter | 600 dpi | Standard | Auto | Off | One-page CUPS path; exact decoded Y/M/C/K planes |

Other media, other resolutions, alternate image modes/screens,
toner save, duplex, and multiple copies are outside the supported profile.
The PPD constrains Gray+Letter, and the filter independently rejects it.

## Verified implementation and evidence

- The RGB and Gray renderers are separate native C targets selected by a small
  CUPS dispatcher. This avoids a large renderer rewrite while presenting one
  queue/PPD to the user.
- The combined PPD preserves the original Dell custom sRGB color-matching
  declarations. Omitting these caused Gray PDF rasterization to differ even
  though its CUPS Raster header matched; the declarations are now regression
  checked against a two-page original-PDD raster.
- The original x86 filter emits one job envelope (`PJL`/`JP`), repeated page
  records (`PS`, four JBIG planes, `PE`), then one `EOJ`. The native filters
  implement that structure for up to 100 pages.
- The dispatcher infers the renderer from the actual first CUPS Raster header
  when macOS omits the default `ColorModel` option; conflicting explicit
  color selections are rejected.
- CUPS may omit the one-choice PPD defaults from filter options. The RGB
  renderer now treats absent Standard, Auto, toner-save-off, 600-dpi, and Plain
  choices as the PPD defaults while rejecting explicit alternatives. The full
  option string from Mail job 160 passes an offline Letter replay.
- Gray and RGB each match all decoded planes for a two-page A4 reference. RGB
  Letter matches all four planes for a one-page reference. Encoded JBIG bytes
  may differ; decoded pixels and page framing are the acceptance criteria.
- The filters spool the complete document with `cupsTempFd` and copy it to
  stdout only after the full raster succeeds. Truncated later-page input was
  verified to fail with zero stdout.
- Runtime lookup data is bundled and SHA-256 checked. RGB uses a 19,652-byte
  record-6 map plus 2,448 bytes of screen tables; Gray uses the 648-byte
  `NormalScreenBlack` table. No Dell dylib/LUT installation is required at
  runtime.
- Negative checks reject unsupported Photo, truncated input, and
  same-size altered RGB resource data, and multiple copies with zero output.
  The complete document spool is capped at 512 MiB; later-page failure still
  emits no partial HBPL document.
- `cupstestppd` passes. The staged package PPD and filter chain were exercised
  offline with a temporary `CUPS_SERVERBIN` and `DEVICE_URI=usb://offline/`.

Detailed retained evidence and hashes are in
`evidence/native-combined-package/20261217T121321Z/REPORT.md` and
`evidence/multipage-reference/20261217T/`. Large rasters, HBPL files, packages,
and evidence are intentionally excluded from Git; preserve these folders on
the shared Mac before cleanup.

## Remaining release gates

This is a locally validated review package, not yet the final printer driver.
The user-facing CUPS scheduler and printer have now exercised a combined
Letter color job, but physical output was malformed. These are the remaining
hardware/host acceptance checks:

1. The user checks Letter color using the two-bit chart. Confirm scale,
   all columns, and text placement before upgrading the experimental queue.
2. Compare physical grayscale and color on Letter, then multiple pages.
   Leave A4 hardware checks pending while only Letter stock is available.
3. Give Craft the source checkpoint, verified package hash, acceptance
   results and resource provenance for scanner integration. Keep physical
   prints under user control. Preserve all existing queues.

## Build and package

From the `app/` Git root:

```zsh
zsh scripts/build-native-experimental.zsh
zsh scripts/package-native-experimental-review.zsh
```

The package script builds ARM64 binaries, checks the PPD and pinned resources,
audits the seven-file package BOM, then repeats staged offline Gray/RGB tests.
It needs the persistent reference captures under `evidence/`; it never
installs, creates a queue, or submits a print job.

## PPD lifecycle

The PPD deprecation warning is expected on current macOS CUPS and does not
invalidate this requested native-filter/PPD stage. The renderer and stream
serializer are kept independent enough for a later Printer Application port;
that migration is not a prerequisite for Craft's current combined installer.

## December 18 update

Letter Gray is implemented and its staged output decodes identically to the fresh original-driver reference. A4 Gray, A4 and Letter RGB and existing rejection checks pass in the staged package. Physical validation of Letter Gray and of corrected two-bit RGB framing remains outstanding. See `CRAFT_HANDOFF.md` for package and print-control details.

## December 29 update

The corrected two-bit Letter color chart has acceptable apparent placement,
and the original Dell chart looks the same according to the user. Apparent
magenta loss is shared by both chart prints and the printer's own test page.
Troubleshoot the printer's magenta supply and repeat its internal test before
declaring physical color fidelity. Continue with Letter Gray and real
application/multiple-page acceptance using the validated combined candidate.
