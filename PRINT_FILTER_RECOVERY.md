# Dell C1765nfw print-filter recovery boundary

The original x86_64 `dlthm1z` was examined only statically. The following byte
layout is established by the original filter's disassembly; unknown fields are
not emitted by the ARM64 filter.

## Offline original capture

`/tmp/dell-c1765-original-reference.prn` is a 15,183-byte original-filter
capture for a one-page A4/600 RGB CUPS Raster input (4,769×6,828 pixels,
24 bits/pixel, 14,307 bytes/line). It was inspected byte-for-byte without a
printer backend.

| Offset | Length | Bytes / value | Source and confidence |
| --- | ---: | --- | --- |
| 0–383 | 384 | PJL, ending `@PJL ENTER LANGUAGE=HBPL\r\n` | `_Setup`; observed, high |
| 384–447 | 64 | `1b 4a 50 04 01 00 00 01 01 01` followed by zero bytes | original stdout write; fixed-prefix/size observed, high; field meanings unknown |
| 448–511 | 64 | `1b 50 53 3c 00 14 00 00 ac 1a 00 00 00 70 15 02 fc 38 ...` | original `_gdiStartPage` stdout write; fixed size/bytes observed, high; field meanings and byte order not yet established |
| 512–15,099 | 14,588 | compressed payload | original JBIG writes; total length observed, high; plane boundaries unknown from a text-only page |
| 15,100–15,163 | 64 | `1b 50 45 3c 00 00 00 00` followed by data/zeros | original end-page stdout write; fixed prefix/size observed, high; remaining field meanings unknown |
| 15,164–15,182 | 19 | `1b 25 2d 31 32 33 34 35 58 40 50 4a 4c 20 45 4f 4a 0d 0a` | original final stdout write; observed, high |

`RENDERMODE=COLOR` selects the device color path. `BITSPERPIXEL=1` does not
contradict the 24-bit RGB CUPS input: the original code reads RGB rows, derives
one-bit device planes, and passes each plane to `JBIGCompress`; its color path
writes Y/M/C/K compressed plane data. The capture is text-only, so it cannot
prove the full-color plane boundaries, polarity, or RGB-to-CMYK conversion.

## Offline color capture

The installed `/usr/libexec/cups/filter/dlthm1z` was verified to match the
known SHA-256. A deterministic PDF containing white, black, cyan, magenta and
yellow regions was rendered with `cupsfilter -e -p
/etc/cups/ppd/Dell_Original_Driver.ppd`; stdout alone was captured in
`/private/tmp/dell-c1765-color-reference.prn`. No CUPS backend or printer was
invoked. The run completed successfully and generated a 306 KB HBPL stream.

Its framing confirms the same PJL, JP/PS/PE records, and EOJ structure, but it
sets `BITSPERPIXEL=2`, whereas the text capture sets it to `1`. The original
`_Setup` chooses those values from its internal `IsSWIFT` state, so neither
value can be hardcoded from the PPD or CUPS RGB depth. This color capture also
contains only one immediately identifiable JBIG header at payload offset 517;
the remaining plane boundaries cannot yet be established from signatures
alone. The required next comparison is controlled monochrome and single-color
captures, followed by a byte-level trace of the original's one-bit-plane
buffers and each `JBIGCompress` output length.

## Controlled single-color captures

Six further one-page A4/600 RGB PDFs (white, black, cyan, magenta, yellow,
and a small RGB swatch page) were passed through the installed original filter
using `cupsfilter -e -p /etc/cups/ppd/Dell_Original_Driver.ppd`; each command
redirected stdout to a local `.prn` file under
`/private/tmp/dell-hbpl-planes.vCL6xl/`. No backend was selected or invoked.
PJL job metadata (`HOST`, `USER`, `DOCU`, and `OWNR`) was excluded from binary
comparisons; the binary region begins at `ESC JP`.

These captures establish the following start-page (`ESC PS<`) fields across
multiple, independently rendered pages. Offsets are relative to the 64-byte
record; multi-byte quantities are little-endian.

| Bytes | Value / role | Verification | Confidence |
| --- | --- | --- | --- |
| 0–3 | `1b 50 53 3c` (`ESC PS<`) | identical in all six captures and original stdout path | high |
| 8–11 | `0x00001aac` = 6,828 | equals the A4 CUPS Raster page height in every capture | high |
| 16–18 | total compressed payload length (24-bit LE) | equals `ESC PE` offset minus `ESC PS` offset minus 64 for all six pages | high |
| 20–22 | `01 01 01` | fixed in all captures; meaning not recovered | observed only |
| 23–24 | `0x0258` = 600 | equals selected 600 dpi in every capture | high |
| 26–28 | Y JBIG byte length (24-bit LE) | first payload segment; lengths plus M/C/K sum to total | high |
| 30–32 | M JBIG byte length (24-bit LE) | second payload segment; sum check | high |
| 34–36 | C JBIG byte length (24-bit LE) | third payload segment; sum check | high |
| 38–40 | K JBIG byte length (24-bit LE) | fourth payload segment; sum check | high |

For each capture, those four 24-bit lengths sum exactly to bytes between the
64-byte `ESC PS<` record and the 64-byte `ESC PE<` record. The resulting plane
boundaries are therefore established as `Y | M | C | K`, consistent with the
original main routine's stdout order. The minimum encoded plane is 236 bytes:
white produces four 236-byte streams; cyan expands only Y and C; magenta only
M; yellow only Y. This verifies the record's per-plane length fields and
ordering, but does **not** establish plane polarity, dither/threshold,
RGB-to-plane conversion, or byte-for-byte JBIG encoder compatibility.

The white page was captured twice. Apart from the 64-byte `ESC PE<` record,
whose varying bytes remain unexplained, the `ESC JP` through payload region was
identical. The JP record itself was identical in every controlled capture:
`1b 4a 50 04 01 00 00 01` followed by zeroes. Its field meanings, and the
unexplained `ESC PS<` bytes 4–7 and 12–15, remain unknown.

## Page-setting deltas and conversion boundary

The original was also run directly, with its stdout redirected to a local file,
on the exact CUPS Raster files produced by the same explicit-PPD `cupsfilter`
invocations. This did not invoke a backend. The corresponding CUPS headers
were inspected with `cupsRasterReadHeader2`:

| Input | CUPS Raster width × height | Bits/pixel / color space | `ESC PS<` deltas |
| --- | --- | --- | --- |
| A4 RGB | 4,769 × 6,828 | 24 / RGB | bytes 4–7 = `00 14 00 00`; 8–11 = `ac 1a 00 00`; byte 20 = `01`; byte 22 = `01` |
| Letter RGB | 4,911 × 6,411 | 24 / RGB | bytes 4–7 unchanged; 8–11 = `0b 19 00 00`; byte 20 = `04`; byte 22 = `01` |
| A4 Gray | 4,769 × 6,828 | 8 / grayscale | bytes 4–7 and 8–11 unchanged; byte 20 = `01`; byte 22 = `00`; only K length (38–40) is nonzero |

Static code now resolves several previously unknown `ESC PS<` fields:

| Offset | Width | Observed values | Source / evidence | Status |
| --- | ---: | --- | --- | --- |
| 4–7 | 32-bit | A4 and Letter `00 14 00 00` (5,120 LE) | `_FWPaperWidthInPixel` is written at `gdiStartPage+4`; static media branch rounds/chooses a device width distinct from `cupsWidth` | verified source, units device pixels |
| 8–11 | 32-bit | A4 `6,828`; Letter `6,411` (LE) | `var_248` is written at `gdiStartPage+8`; equals matching CUPS Raster `cupsHeight` in both captures | verified |
| 12–15 | 32-bit | A4 `34,959,360`; Letter `32,824,320` (LE) | code computes `cupsHeight × 8 × ceil(FWPaperWidthInPixel / 8)` and stores it at `+12`; both values match | verified allocation/capacity value; printer semantics unknown |
| 16–19 | 32-bit | 944–3,365,300 in controlled pages | sum of final JBIG plane lengths is written at `+16` | verified total compressed length |
| 20 | 8-bit | A4 `1`; Letter `4` | static page-size/media branch writes `gdiStartPage+20`; mapped values are observed only for A4 and Letter | verified source; incomplete value map |
| 21 | 8-bit | `1` in all captures | static media-type branch writes `gdiStartPage+21`; the tested PPD choice is plain media | source verified; meaning/value map incomplete |
| 22 | 8-bit | RGB `1`; Gray `0` | color path writes one, grayscale path leaves zero; matches RGB/Gray CUPS header and payload count | verified color-mode flag |
| 23 | 8-bit | `0` | no varying capture or decisive static assignment | unknown |
| 24–25 | 16-bit | `600` LE | static code stores `var_2ac`; it matches PPD/CUPS 600 dpi, but the available PPD exposes no alternate resolution | observed and source-linked; units not independently varied |
| 26–40 | 4 × 24-bit | Y/M/C/K byte lengths | final `JbigCompressDataLen{Y,M,C,K}` values are stored by the main routine | verified |
| 41–63 | 23 bytes | zero in these captures | no code/data-source recovery yet | unknown/reserved |

The color CUPS Raster samples are exact RGB at the patch centers (`white =
ff/ff/ff`, `black = 00/00/00`, `cyan = 00/ff/ff`, `magenta = ff/00/ff`, and
`yellow = ff/ff/00`). The original code creates distinct Y/M/C/K one-bit
buffers and passes them to `JBIGCompress` using output IDs 3/2/1/0,
respectively, then writes them Y/M/C/K. However, the recovered original binary
contains only the encoder. The local decoder is `jbig2dec`, which rejects an
extracted original plane as “not a JBIG2 file header”; JBIG2 is a different
format and cannot validate these JBIG/T.82 planes. Rosetta debugging also
could not launch under LLDB in this environment, so the pre-compression plane
buffers could not be safely inspected.

Consequently there is no decoded-pixel comparison yet and no proof of bit
polarity, row bit order, padding bits, dithering, or RGB-to-CMYK conversion.
The required missing artifact is a compatible JBIG/T.82 decoder (or an
offline debugger/memory dump of `_JBIGCompress` arguments from the original
filter). Until one is available, the fail-closed ARM64 filter must not emit an
HBPL stream.

## Standalone decoder diagnostic path

The environment contains `jbig2dec` only; it implements JBIG2 / ITU-T T.88
and is not usable for these streams. Homebrew identifies, but does not have
installed, `jbigkit` 2.2: JBIG-KIT implements JBIG1 / ITU-T T.82 and provides
the `jbg_dec_in` decoder API and `jbgtopbm` utility. Its license is
GPL-2.0-or-later, so it must remain a separate diagnostic dependency unless a
later licensing decision explicitly permits a GPL component in the driver.

The approved analysis-only sequence is: build JBIG-KIT in a temporary
directory; use `pbmtojbg` then `jbgtopbm` on a known PBM fixture to prove a
lossless round trip; then pass each already length-delimited Dell Y/M/C/K
segment to `jbgtopbm` (or a small `jbg_dec_in` harness). The decoded PBMs can
then be compared row-by-row against the saved matching CUPS Raster pages,
including both candidate bit polarities and both row orientations. Only that
comparison can establish plane meaning, bit polarity, row order, and padding.

Before JBIG-KIT was installed locally, this sandbox could not obtain its
source: it was absent from the Homebrew cellar/cache, and a direct download of
the official 2.2 archive failed because shell DNS could not resolve
`www.cl.cam.ac.uk`. No unvalidated substitute was used; the subsequent local
installation unblocked the isolated diagnostic without changing the production
filter.

## JBIG-KIT diagnostic result

JBIG-KIT 2.2 is now locally installed at `/opt/homebrew/bin`. Its `jbgtopbm`
utility accepts a JBIG1 BIE input file (or stdin) and writes a PBM bitmap; its
relevant diagnostic options are `-d` (header/marker report), `-p` (select an
input bit plane), `-m` (concatenated BIE sequence), `-x`/`-y` (resolution
limit), and `-b` (binary rather than Gray multi-plane coding). `pbmtojbg`
provides the inverse encoder. This is an analysis-only GPL-2.0-or-later
dependency; it is not linked, copied, or redistributed by the production
driver/package.

Before reading Dell data, a 13×5 binary PBM fixture was encoded with
`pbmtojbg -q -d 0 -s 5`, decoded with `jbgtopbm`, and compared pixel-for-pixel
after PBM header normalization. The comparison passed. The four segments of
each Dell capture were then extracted using the already verified 24-bit
Y/M/C/K lengths and decoded successfully. `jbgtopbm -d` reports every Dell
segment as a one-plane, 10,240×6,828 BIE with `order = 0`, `options = 64
(LRLTWO)`, 54 stripes, and 8,739,840 decoded bytes.

The following independent comparison uses the cyan fixture, whose matching
CUPS Raster pixels are exactly `00 ff ff` within a rectangle at raster
coordinates x=505–4,263 and y=505–6,322:

| Decoded plane | Set bits | Set-bit bounding box | Result |
| --- | ---: | --- | --- |
| Y | 7,188,774 | x=1,010–8,527; y=505–6,322 | active |
| M | 0 | none | inactive |
| C | 24,945,894 | x=1,010–8,527; y=505–6,322 | active, dominant |
| K | 0 | none | inactive |

The other known-color captures confirm the labels rather than merely relying
on their stream order: yellow activates Y only (39,689,610 bits), magenta
activates M only (32,690,937 bits), and black activates all four with K
dominant (41,613,277 K bits). The original main routine independently assigns
output IDs Y=3, M=2, C=1, K=0 before writing the streams in Y/M/C/K order.
The smaller Y component for cyan and CMY components for black demonstrate that
the original performs a nontrivial color conversion/halftone; these captures
do not justify replacing it with a naïve RGB complement.

PBM value 1 is the asserted toner bit: all four decoded white-page planes are
all zero, while the known-color rectangles create set bits only within their
matching page areas. Row order is top-to-bottom: decoded y=505–6,322 equals
the CUPS Raster y bounds without reversal. Horizontal placement is at twice
the CUPS Raster x coordinate (`505–4,263` maps to `1,010–8,527`), but adjacent
decoded bits are not generally equal, so this is a 2× device-space conversion
with halftoning rather than a proven duplicate-bit rule. The 10,240-wide
decoded planes have zero set bits in the leading margin and in the trailing
region after `2 × cupsWidth` (x≥9,538), proving zero padding for the tested
pages. These results establish decoder-compatible stream geometry, plane
polarity, row order, and tested-page padding, but do not yet reproduce the
original RGB-to-CMYK/halftone algorithm; the production filter remains
fail-closed.

## Offline color-conversion and screening study

New, separate A4/600 RGB test PDFs were rendered to matching CUPS Raster files
and passed through the original filter only via `cupsfilter -e -p
/etc/cups/ppd/Dell_Original_Driver.ppd`; stdout was captured locally and all
four BIEs decoded with the analysis-only JBIG-KIT tool. No backend was used.
The fixtures comprise a nine-step gray ramp (0, 32, …, 255), a nine-patch RGB
grid, and five copies of a 128-gray rectangle shifted by one input raster pixel
at a time.

Interior decoded coverage (asserted-bit fraction) is below. It is measurement
data, not a proposed replacement transform.

| Input RGB | Y | M | C | K |
| --- | ---: | ---: | ---: | ---: |
| 0,0,0 | .4444 | .5000 | .5000 | .9514 |
| 255,0,0 | .8333 | .9557 | .0000 | .0000 |
| 0,255,0 | .7153 | .0000 | .5235 | .0000 |
| 0,0,255 | .0255 | .5000 | .8906 | .0000 |
| 0,255,255 | .1644 | .0000 | .5703 | .0000 |
| 255,0,255 | .0000 | .7474 | .0000 | .0000 |
| 255,255,0 | .9075 | .0000 | .0000 | .0000 |
| 128,128,128 | .2060 | .1979 | .2344 | .2222 |
| 255,128,0 | .8333 | .4505 | .0000 | .0000 |

The grayscale K coverage is .9514, .6690, .4607, .3217, .2222, .0741, 0,
0, 0 at input values 0, 32, …, 255. This demonstrates black generation and
CMY contribution that are neither RGB complements nor a simple per-channel
threshold. It agrees with the original filter dynamically loading
`dlthm1zcl.dylib` and calling the NTDCMS/screen path; that library exports
`LUTRGB2CMYK`, `ICMRGB2CMYK`, `UpdateCMYKUcr`, `OrderDither`, and
`UpdateScreenTRC`. The installed companion artifacts are
`dlthm1zlut.dat` (SHA-256 `80d9af2bf6f0937492ff58f80bd4d5f05f729e53048726c4c854cf058bdeac03`)
and `dlthm1zpl.icm` (SHA-256
`0e50c9f767e90500b46614a65b0aeffa1a082fb09c7b40b5528a5da2e4fa2f19`).

For the K plane of uniform 128-gray, autocorrelation is exactly zero at a
shift of 18 decoded pixels in both x and y, establishing an 18×18 ordered
screen (324 threshold positions) for this mode. The original routine uses the
PPD's default `Screen=Auto` and calls `UpdateScreenTRC`; this links the
observed screen to the selected original path rather than a guessed generic
dither. The screen is absolute in device coordinates: an input rectangle
shifted one through four CUPS Raster pixels produced an unchanged bitmap in
the common interior at the same decoded coordinates. An 18×18 tile learned
from shifts 0–2 predicted every K bit of held-out shifts 3 and 4 across
5,004,501 pixels each (zero mismatches). The horizontal device conversion is
still 2×, so those one-raster-pixel moves affect edges but not the screen phase
in the overlapping solid region.

This is a reliable specification only for the tested mode: 600 dpi, RGB,
default color balances, `Screen=Auto`, and uniform 128-gray K screening. The
exact RGB-to-CMYK LUT/profile interpretation, per-plane screen tiles, tone
curve interpolation, and behavior for other PPD screen/color-balance options
remain unrecovered. To reproduce the encoder safely, obtain a direct trace or
call-level characterization of the proprietary NTDCMS input/output buffers,
or recover and validate the relevant LUT/ICM format. Do not replace those
steps with the coverage table or a generic CMYK/dither implementation.

| Stream item | Recovered layout | Evidence |
| --- | --- | --- |
| Job language | `@PJL ENTER LANGUAGE=HBPL\r\n` | original string table and `_Setup` (`ev_f75720bc96db8cfb42af933f4e1b1b994303b398dff6a373fbdb336718d34c51`) |
| Start-page record | 64 bytes, first four bytes `1b 50 53 3c` (`ESC PS<`) | original main writes `_gdiStartPage` with `fwrite(..., 0x40, ...)` |
| Color payload | JBIG payloads in `Y`, `M`, `C`, `K` order | original main writes `JbigCompressDataY`, then M, C, K |
| Gray payload | one K JBIG payload | original main calls `JBIGCompress(..., K, 0)` on its 8-bit path |
| End-page record | 64 bytes, first four bytes `1b 50 45 3c` (`ESC PE<`); byte 4 is zero and byte 5 reflects cancellation | original main stores those bytes immediately before the 64-byte write |
| JBIG geometry | one plane; width passed as two times `FWPaperWidthInPixel`; height is page height; stripe height equals page height; order 0; options `0x40` | `_JBIGCompress` (`ev_5a1b799ed1b21a37f6b68d37226858bd446635b0ef879602d61fa71116e945a6`) |

Not recovered: every remaining start-page field and its units/byte order,
accepted CUPS color/header combinations, RGB/CMYK conversion, polarity,
dithering threshold, bit packing, row padding, and the exact embedded JBIG
encoder behavior. The ARM64 print filter therefore consumes and validates CUPS
Raster but sends no printer bytes and returns an error. The fax filter remains
separately fail-closed because no fax stream has been recovered.

To implement printing, retain the original `dlthm1z` executable and produce a
controlled offline CUPS-Raster-to-stdout capture for each monochrome and RGB
test page, then compare page records and compressed plane bytes against a
native encoder before sending anything to a printer.

## Even/odd ramp LUT experiment

To separate calibration from validation, seven color families (gray, red,
green, blue, cyan, magenta, and yellow) were captured at even input levels
0–240 (`train`) and the interleaved odd-offset levels 8–248 (`hold`). Every
page used A4, 600 dpi, RGB, default media/color balances, and `Screen=Auto`.
Matching CUPS Raster pages and all decoded planes are retained under
`/private/tmp/dell-hbpl-lut-study.cEmboe/`; all original-filter invocations
used the explicit PPD and captured stdout locally.

For a screen-cell-level held-out prediction, each 8-offset tile was predicted
from the same-color preceding 16-step training tile with the recovered
absolute 18×18 phase. Per-plane mismatches (out of 5,184 decoded bits per
color family) were:

| Family | Y | M | C | K |
| --- | ---: | ---: | ---: | ---: |
| Gray | 164 | 192 | 147 | 321 |
| Red | 230 | 79 | 180 | 269 |
| Green | 174 | 187 | 129 | 219 |
| Blue | 148 | 219 | 137 | 239 |
| Cyan | 116 | 194 | 177 | 259 |
| Magenta | 186 | 174 | 213 | 244 |
| Yellow | 91 | 188 | 159 | 249 |

Thus the screen placement is recovered, but a nearest sampled coverage curve
does not reproduce unseen bits (roughly 1.8–6.2% mismatch). Linear
interpolation of the two neighboring training **coverage counts** is much
closer—mean absolute error 0.47–3.83 of 324 cells per plane/family—but still
has maxima of 34.5 cells in the sampled blue C and 24 cells in magenta K.
This is evidence that a fine-grained calibration/LUT and possibly profile
logic is active; it is not sufficient to claim an exact color-conversion
model.

Static evidence supports that conclusion. `dlthm1zcl.dylib` exports
`StartColorConvert`, `LUTRGB2CMYK`, `ICMRGB2CMYK`, `DEFRGB2CMYK_Original`,
`UpdateCMYKUcr`, `OrderDither`, and `UpdateScreenTRC`; the original filter
loads the color library, initializes four NTDCMS contexts, calls
`UpdateScreenTonerTRC`, and has access to the Dell LUT and ICM artifacts
recorded above. The capture study supports input/output coverage curves only
over the tested 0–248 range and default RGB settings. It does not establish
the proprietary LUT interpolation, ICC/profile selection, UCR rule, per-plane
screen ranks for all tone levels, or non-default PPD behavior. Those missing
artifacts/ABI semantics must be recovered or traced before a native encoder
can predict held-out color bits accurately enough to enable printing.

## Held-out mismatch analysis

The nearest-lower 16-step tone model was examined at every screen cell rather
than only as an aggregate percentage. Its errors are not uniform. The largest
single held-out tile errors (out of 324 cells) are blue/K at input 8 (93),
magenta/K at 8 (88), cyan/M at 8 (72), green/M at 8 (72), yellow/K at 8 (64),
and cyan/K at 24 (63). Summed over the seven color families, K errors are
strongly concentrated in dark tones: 402, 320, 261, 160, and 196 cells at
input 8, 24, 40, 56, and 72, then fall to 20 at 168 and zero at 200–232.
Y/M/C also have tone-specific spikes (for example M=416 cells at value 8 and
C=123 at 24 across the families), rather than a single fixed global offset.

An attempted stronger model used one global 18×18 rank order per output plane,
learned from all 112 training tiles, and a linearly interpolated target
coverage. It is evidence against a universal per-plane tone-LUT plus fixed
screen: it worsened several held-out families drastically—for example gray
M/C to 28.93%/30.21%, green C to 37.88%, cyan Y to 38.62%, and magenta C to
35.12% bit mismatch. Within a single color family, sorted training bitsets
also fail the nested-threshold test (adjacent-set violations include gray
M=618, gray C=530, green C=739, and blue M=697 cell removals). A simple
ordered screen with a scalar per-plane coverage value would produce nested bit
sets, so the observation rules that model out for these captures.

Measured facts: the 18×18 absolute screen is exact for uniform 128-gray K;
the listed errors cluster at low K tones and vary by input color; and the
original code/library exposes CMYK conversion, UCR, color-management and
screening entry points. The evidence supports cross-channel/color-dependent
processing, not a standard independent CMYK curve, but it does **not** reveal
which of the LUT, ICM profile, UCR, or screening modes causes each mismatch.
Attributing an individual mismatch to a specific proprietary routine would be
a guess.

### Readiness and a separate experimental branch

The original stream's PJL/HBPL framing, 64-byte record size, tested start-page
length fields, Y/M/C/K segment boundaries, JBIG1 decode geometry, polarity,
row order, and padding are independently observed offline. They are not yet a
complete native print protocol: JP/PE semantics still have unknown bytes, and
an ARM64 JBIG encoder has not been shown byte-compatible with Dell's original
encoder. Most importantly, the color path fails held-out prediction. Therefore
the production filter must remain fail-closed.

If separately approved, an **experimental, non-production branch** could use
a documented standard RGB→CMYK/ICC transform and a documented ordered-dither
screen, clearly labelled as an uncalibrated substitute. Expected limitations
include different hue/neutral balance, black generation, toner coverage,
halftone texture, edge behavior, and no claim of Dell color fidelity. Its safe
sequence is: generate synthetic CUPS Raster inputs; emit a local HBPL file
only; decode its BIEs and compare geometry/records/bitmaps with both the
standard model and original captures; verify write/error handling; then obtain
explicit approval before any queue installation or physical-page test. It must
not reuse the GPL diagnostic decoder in a distributed driver, and it must not
be merged into the fail-closed production filter without those approvals and
successful offline validation.

### Dark-tone RGB grid (offline only)

A separate dark-tone study used four 4×4 training pages covering every RGB
combination of `{0,32,64,96}` and one held-out page containing neutral,
near-neutral, and chromatic points between those grid values.  Each PDF was
rendered to a retained CUPS Raster file at the same A4/600/default-option
settings, run through the original filter with `cupsfilter -e -p
/etc/cups/ppd/Dell_Original_Driver.ppd`, and captured to a local `.prn` file.
The four JBIG1 streams were decoded with the analysis-only, GPL-2.0-or-later
JBIG-KIT tool; no backend or physical printer was used.  Coverage below is the
asserted-bit fraction of the already-recovered 18×18 screen sample.

| RGB input | Y | M | C | K | Total |
| --- | ---: | ---: | ---: | ---: | ---: |
| 16,16,16 | .4213 | .4349 | .4011 | .8773 | 2.1345 |
| 16,32,16 | .7153 | .3464 | .6042 | .5532 | 2.2190 |
| 32,16,16 | .5301 | .7396 | .3412 | .6065 | 2.2174 |
| 16,16,32 | .3866 | .7500 | .8906 | .4444 | 2.4716 |
| 48,48,48 | .2824 | .2500 | .2813 | .6065 | 1.4201 |
| 48,64,48 | .4977 | .2526 | .5000 | .4329 | 1.6832 |
| 64,48,48 | .3750 | .4063 | .2500 | .4606 | 1.4919 |
| 48,48,64 | .3240 | .5000 | .5651 | .3820 | 1.7711 |
| 80,80,80 | .2222 | .2500 | .2500 | .4167 | 1.1389 |
| 80,96,80 | .4329 | .2500 | .4167 | .2431 | 1.3426 |
| 96,80,80 | .2593 | .2760 | .2500 | .3703 | 1.1556 |
| 80,80,96 | .2315 | .3594 | .4453 | .2222 | 1.2583 |

This is direct evidence of black generation and color-dependent CMY
replacement: at the three neutral points K is .8773, .6065, and .4167, while
a one-channel increase can reduce K substantially and redistribute coverage
among Y/M/C.  It is not evidence for a fixed total-ink cap: the measured
totals range from 1.1389 to 2.4716 in this set, including nearby dark colors.
It is consistent with undercolor removal/black generation, but does not prove
the precise rule or distinguish it from a 3D color transform that includes
those operations.

As a deliberately weak held-out baseline, each held-out point was assigned
the coverage of its lower `{0,32,64,96}` RGB grid corner.  Its mean absolute
coverage errors over the 16 held-out colors were Y .0807, M .0820, C .0706,
and K .0632.  The individual K errors ranged from .0000 (48,80,16) to .1597
(48,48,64); the corresponding near-neutral examples were .0741 at 16,16,16,
.0625 at 48,48,48, and .0439 at 80,80,80.  Thus even an RGB-dependent lookup
grid at this spacing does not predict dark tones closely enough to derive
plane bits.  This is a coverage comparison, not a bit-exact screen model.

Static evidence supports, but does not finish, that conclusion.  The installed
`dlthm1zcl.dylib` exports `StartColorConvert`, `RGB2CMYK`, and
`UpdateScreenTRC`, and contains the strings `Enable UCR by Setting`, `CMYK
3DLUT=`, `RGB 3DLUT=`, `Printer ICC Profile`, and `TonerSaveMode`.  Earlier
symbol recovery also identified `LUTRGB2CMYK`, `ICMRGB2CMYK`,
`UpdateCMYKUcr`, `LUTCubicCMYK`, and `DEFRGB2CMYK_Original`.  These establish
that the original has branches capable of LUT/ICC conversion and UCR, but the
present captures and static names do not reveal the selected branch, table
format, or its buffer-level inputs and outputs.  Calling the behavior a
specific UCR formula, a total-ink limiter, or a standard CMYK transform would
therefore be speculation.

The independently validated portions remain the PJL/HBPL framing, the tested
64-byte record sizing and start-page length fields, plane boundaries,
JBIG1/T.82 decoding geometry, asserted-bit polarity, top-to-bottom rows, and
tested zero padding.  JP/PE semantics and full record bytes are still partly
unknown, and no native encoder is byte-compatible yet.  If recovery of the
proprietary transform proves impractical, the only safe alternative is the
separate, explicitly labelled approximate prototype described above: a
documented RGB→CMYK/ICC transform plus documented dither, evaluated into
local files only.  It would have expected hue/neutral, black-generation,
toner-coverage, screen-texture, and edge-behavior differences from Dell's
output and must not replace the fail-closed production filter without separate
approval and offline validation.

## Approximate-color prototype gate (not implemented)

The requested approximate color path is intentionally **not implemented yet**.
The prerequisite that the printer protocol and encoder be independently
verified is not met, so an executable that emits even a local approximate HBPL
file would conflate a color experiment with unresolved wire-format behavior.
The production ARM64 filter is unchanged and remains fail-closed.

| Component | Offline evidence | Remaining uncertainty / gate |
| --- | --- | --- |
| PJL/HBPL framing | `ENTER LANGUAGE=HBPL`, `ESC JP`, `ESC PS<`, payload, `ESC PE<`, and EOJ order observed in multiple original-filter captures | Dynamic PJL fields are known to be metadata, but JP field semantics and some PE bytes are unresolved. |
| Page records | 64-byte size; PS offsets 4–22 and 24–40 are measured or source-linked as documented above; all four payload lengths sum exactly | PS byte 23 and bytes 41–63 are unknown; media-code map is incomplete; PE dynamic/cancellation fields are not fully mapped. |
| Plane order/boundaries | Four 24-bit PS lengths establish contiguous Y, M, C, K segments; original stdout order agrees | Valid only for the recovered A4/600 test modes; no proof that all PPD combinations use the same semantics. |
| JBIG stream decoding | Original plane streams decode offline as JBIG1/T.82 with the recorded geometry, polarity, row order, and padding | No native ARM64 encoder has been proven byte- or printer-compatible with Dell's encoder, including its complete parameter/framing behavior. |
| Screen and color path | Absolute 18×18 K screen is exact only for uniform RGB 128 at A4/600/default `Screen=Auto`; the selector/importer, LUT records, RGB axes, interpolation layout, UCR endpoint handoff, and final C/M/Y/K-to-JBIG routing are statically mapped | Numerical LUT lane-to-toner mapping, transfer behavior, optional setting-file UCR mutations, and per-plane screen behavior remain unresolved. |

An approximate prototype may be considered only after the unresolved HBPL
record bytes and a compatible ARM64 JBIG encoder are independently validated.
It should be a separate executable or test-only target, never the production
filter: accept a retained CUPS Raster fixture, use a documented RGB→CMYK
method with explicitly configurable black generation/UCR, apply the recovered
screen only to the mode where it was measured, write a local artifact, then
decode and inspect it offline.  It must label its planes as an approximation
and report color differences rather than claiming Dell equivalence.  No
installation, queue change, or physical print is authorized by that plan.

The available JBIG-KIT tools are GPL-2.0-or-later and are used only as an
offline diagnostic decoder/fixture encoder.  Linking or redistributing
JBIG-KIT in a distributable driver would carry GPL obligations, so it cannot
be selected for the proprietary-driver package without an explicit licensing
decision.  A separately licensed or permissively licensed JBIG1/T.82 encoder
would still require byte-level and printer-acceptance validation; none is
identified or approved here.

## Record-field follow-up: JP invariance and PS byte 23

The first outstanding record blocker was the semantic meaning of the 64-byte
`ESC JP` record.  A focused offline comparison used the same A4 source PDF
with the original PPD/filter and captured stdout locally under
`/private/tmp/dell-jp-field.*`; no backend was invoked.  The following seven
successful runs all produced exactly the same JP bytes at the first `ESC JP`
offset (373 for RGB, 377 for the Gray capture because the dynamic PJL header
length changed):

```
1b 4a 50 04 01 00 00 01 00 00 00 00 ... 00   (64 bytes)
```

The runs were default RGB, `MediaType=Coated`, `ImageRotation=True`,
`TonerMode=True`, `Screen=Standard`, `ColorModel=Gray`, and the earlier
default original-filter captures.  Payload lengths changed where expected
(for example rotation, toner mode, and Gray), but no JP byte did.  This
verifies the literal record value over multiple color, media, and raster-mode
captures; it does **not** establish what byte 3 (`04`), byte 4 (`01`), or byte
7 (`01`) mean.  The remaining JP semantic blocker is therefore not resolved.
The specific additional offline capture that can test job/page dependence is a
two-page PDF with distinct solid patches, run once one-sided and once with
each `DrvDuplex` mode using the explicit PPD; compare every JP/PE record by
page.  If it remains invariant, only an HBPL specification or a decisive
static trace of the record initializer can assign semantics.

The next field tested was the otherwise unexplained `ESC PS<` byte 23.
It remained zero in nine successful comparisons: default A4 RGB; A5, B5,
Legal, and C5 page sizes; Coated media; rotation; toner-saving; Standard
screen; and Gray.  The tests also independently extended the observed page
code map at byte 20 to B5=2, A5=3, Legal=7, and C5=11 (in addition to prior
A4=1 and Letter=4), and showed byte 21 changing from Plain=1 to Coated=4 and
Envelope/C5=3.  These are observed mappings, not a complete enumeration.
Byte 23 is therefore verified as a fixed zero in the tested 600-dpi modes,
but its semantic role remains unknown.  A non-600-dpi PPD/raster capture, if
the original driver exposes one, is the exact offline test needed to see
whether it is a resolution high byte or mode field; otherwise a static write
trace is required.  No production filter code was changed by either test.

## Byte-diff matrix for safe-mode gating

This matrix compares the 64-byte records in retained offline captures.  The
controlled inputs are in `/private/tmp/dell-jp-field.*`,
`/private/tmp/dell-ps-field.*`, and `/private/tmp/dell-ps-size.*`; every one
used the original filter through the explicit PPD and redirected stdout to a
local file.  A two-page version of the same fixture was also captured in
`/private/tmp/dell-record-matrix.*`.  It produced two PS/PE pairs in one-sided
mode.  Both duplex choices reached rasterization but the original filter
stopped before emitting output with `IPC shmget error -> Operation not
permitted`, so duplex has no valid record capture in this environment.

| Record bytes | Classification | Evidence / supported mapping |
| --- | --- | --- |
| JP 0–63 | invariant in all successful cases | Exact 64-byte value is `1b 4a 50 04 01 00 00 01` followed by 56 zero bytes in default, A5/B5/Legal/C5, Coated, rotation, toner-save, Standard screen, and Gray captures. Safe as a literal only for this captured original-driver family; semantics of bytes 3, 4, and 7 remain unassigned. |
| PS 0–3 | invariant framing | `ESC PS<` in every successful capture. |
| PS 4–7 | page-size-dependent | device widths: A4/Letter/Legal=5120, B5=4608, A5=3584, C5=4096. Safe only for these measured size values. |
| PS 8–11 | page-size-dependent | CUPS page height: A4=6828, Letter=6411, Legal=8211, B5=5886, A5=4769, C5=5219. |
| PS 12–15 | derived from size | exactly `height × 8 × ceil(width/8)` in every tested size; safe for a future encoder only after width/height are otherwise supported. |
| PS 16–19 and 26–40 | payload-dependent | total and Y/M/C/K JBIG lengths vary with page pixels, color mode, rotation, toner-save, and page geometry; values are verified only as post-encode lengths, not constants. |
| PS 20 | page-size-dependent | observed map A4=1, B5=2, A5=3, Letter=4, Legal=7, C5=11. All other media sizes remain unsupported. |
| PS 21 | media-type-dependent | Plain=1, Coated=4, C5 Envelope=3. Other types remain unsupported. |
| PS 22 | color-mode-dependent | RGB=1 and Gray=0. |
| PS 23 | invariant in tested modes, unexplained | zero in every successful 600-dpi capture; do not assign semantics or rely on it outside that mode. |
| PS 24–25 | invariant in tested modes | little-endian 600 in every capture. The PPD exposes no alternate resolution, so no resolution map exists. |
| PS 41–63 | invariant in tested modes | zero in every capture; role unproven. |
| PE 0–7 | partly invariant framing | `ESC PE<` followed by four zero bytes in every successful non-cancelled capture. |
| PE 8–39 and 48–59 | unexplained and not stable | bytes vary between repeated/default-option captures as well as option changes; the prior white repeat also varied in PE while JP-through-payload matched. They cannot safely be synthesized from the current evidence. |
| PE 40–47 and 60–63 | observed constant in current non-cancelled captures | zeroes at 40–47 and `02 00 00 00` at 60–63; semantics remain unproven. |

Orientation (`ImageRotation=True`) and toner-saving changed compressed payload
lengths but no mapped fixed JP/PS field.  `Screen=Standard` produced the same
fixed records as Auto for this fixture.  Resolution is explicitly **untested**
because this PPD exposes only 600 dpi.  Duplex is explicitly **unsupported**
because no successful offline filter output could be obtained under the
environment's IPC restriction.

The matrix improves a narrow one-page A4/600/RGB/Plain/one-sided record map,
but it does not clear the prototype gate.  In particular, non-repeatable PE
bytes have no proven source or safe fixed value, and the ARM64 JBIG1/T.82
encoder has not been proven stream-compatible.  Therefore no local-emitting
prototype was created: doing so would manufacture an unverified end-page
record and encoder behavior.  The exact next offline evidence is either (1)
a static trace identifying every PE-byte store and its data source, together
with repeated captures proving deterministic initialization, or (2) a vendor
HBPL specification.  A valid two-page duplex capture must additionally be
run in an environment that permits the original filter's System V shared
memory setup before duplex can enter any supported set.

## End-page record and native JBIG diagnostic follow-up

### `ESC PE<`: the changing bytes are not a recoverable page formula

Three repeated, byte-identical-input A4/600/RGB/Plain offline runs were made
through the original PPD/filter and captured under
`/private/tmp/dell-pe-repeat.*`.  The end-page records agree at offsets 0–31,
33, 40–56, and 59–63, but differ between runs at offsets 32, 34–39, and
57–58.  In the three runs, respectively, those byte groups were:

| Offsets | Run 1 | Run 2 | Run 3 |
| --- | --- | --- | --- |
| 32 | `5b` | `59` | `70` |
| 34–39 | `d2 8d 6c 27 ba 6f` | `dc 7a f1 b0 b2 85` | `89 18 b0 8c f7 9d` |
| 57–58 | `50 16` | `a0 15` | `00 21` |

Page content, dimensions, and options were unchanged, so no page setting,
plane length, or payload property can explain those values.  The retained
original-filter pseudocode provides the matching construction evidence: each
normal end-page path writes `ESC PE<` into a 64-byte stack object, explicitly
stores zero only at record bytes 4 and 5, and immediately calls
`fwrite(object, 0x40, 1, stdout)`.  It does not initialize the remaining
bytes before that write.  The varying groups above are consequently
uninitialized stack residue, not an HBPL field that can be mapped safely.
Some other trailing bytes happen to be stable in a restricted run, but the
construction trace proves that stability is incidental rather than a
guarantee.  A safe replacement cannot copy them, zero-fill them, or claim a
formula from these captures without an HBPL specification or a printer-side
acceptance test; neither is available in this pass.  This blocker remains.

### ARM64 JBIG1/T.82 encoder diagnostic

The locally installed `/opt/homebrew/bin/pbmtojbg` is a native ARM64
JBIG-KIT 2.2 encoder.  It was used only under `/private/tmp/dell-arm64-jbig.*`
to encode the retained decoded bitmaps, never linked into or copied to the
driver package.  With these explicit options:

```
pbmtojbg -q -d 0 -s 128 -m 0 -o 0 -p 64 input.pbm output.jbg
```

the generated BIH matches the original Dell captures on the required decoded
parameters: `DL=0`, `D=0`, `P=1`, width 10,240, height 6,828, `L0=128`,
`MX=0`, `MY=0`, order 0, options `0x40` (`LRLTWO`), and 54 stripes.  Its
first 20 header bytes are byte-identical to the original test-plane header.
All twelve encode/decode comparisons passed byte-for-byte at PBM level:
Y/M/C/K for a mixed dark-color page, Y/M/C/K for a separate training page,
and all four planes of an all-white page.  Those comparisons include the full
10,240×6,828 bitmap, hence leading/trailing zero padding and page edges.

Compressed payloads are deliberately not byte-identical: on the mixed test
page, Dell versus ARM64-JBIG-KIT lengths were Y 489,066/471,965; M
1,392,778/1,387,606; C 801,118/792,204; K 616,597/599,152 bytes.  This is
expected for a valid adaptive encoder and means the PS length fields must be
computed from the new output, not copied from Dell.  It does not establish
that the printer accepts the alternative arithmetic stream, so printer-wire
compatibility is still unverified.

JBIG-KIT is GPL-2.0-or-later.  It remains an analysis-only dependency;
linking or redistributing it in the production driver would require an
explicit GPL licensing decision.  Thus the PE residue blocker and the lack of
printer-acceptance evidence still prevent assembly of a complete local HBPL
stream.  The exact next evidence is an authoritative HBPL end-record
specification (or a controlled printer acceptance test after approval) and,
separately, licensing approval plus an offline-to-printer compatibility plan
for the encoder.

## Test-only ARM64 candidate (not production)

`scripts/build-hbpl-test-candidate.mjs` is an isolated local-file generator
and parser, deliberately outside the SwiftPM targets, installer, and CUPS
filter paths.  It invokes the locally installed ARM64 JBIG-KIT `pbmtojbg` and
`jbgtopbm` tools at runtime with the validated diagnostic settings, creates a
sparse monochrome A4/600/Plain/one-sided K plane, and writes a `.prn` file
only when given an explicit output path.  It has no backend, network, queue,
or installation operation.

The candidate uses only the measured narrow-mode JP literal and PS geometry:
device width 5120, height 6828, capacity 34,959,360, A4 code 1, Plain code 1,
Gray flag 0, 600 dpi, zero Y/M/C lengths, and a K length calculated from the
new JBIG output.  Its parser verifies record sizes, Y/M/C/K boundaries, the
trailer, JBIG BIH values, and a byte-for-byte decoded PBM comparison covering
the full image including padding and edges.

Its `ESC PE<` record is **not recovered Dell behavior**: all bytes after the
four-byte marker are deterministically zero as an explicit test hypothesis.
It never copies the original filter's uninitialized stack contents.  JBIG-KIT
is GPL-2.0-or-later and this test-only script must not be included in a
distributable package without an explicit GPL-compliance decision.  The normal
Apple Silicon filter remains fail-closed; this artifact is not evidence of
printer acceptance.

### Manual, separate experimental-queue procedure (only after review)

These are instructions for a person to perform manually; the project does not
run them.  They deliberately create a **raw** queue so CUPS transmits the
already-generated candidate unchanged, rather than replacing either existing
Dell queue or invoking the fail-closed filter.  Substitute the printer's
actual static address for `PRINTER_IP` and use a unique queue name:

```sh
# Create a temporary raw queue; this does not modify either existing Dell queue.
sudo lpadmin -p DellC1765-HBPL-Experimental -E \
  -v 'socket://PRINTER_IP:9100' -m raw

# Confirm the target and send exactly one local candidate file.
lpstat -v DellC1765-HBPL-Experimental
lp -d DellC1765-HBPL-Experimental -o raw /private/tmp/dell-hbpl-test-candidate.prn
lpstat -W not-completed -o DellC1765-HBPL-Experimental

# If the job must be stopped, cancel it and disable the experimental queue.
cancel -a DellC1765-HBPL-Experimental
sudo cupsdisable DellC1765-HBPL-Experimental

# Remove the temporary queue when the single-page check is complete.
sudo lpadmin -x DellC1765-HBPL-Experimental
```

Before submitting, verify that `lpstat -v` shows the experimental queue and
the intended printer address.  After the check, verify that `lpstat -p` still
shows the normal Apple Silicon queue (which must remain stopped/fail-closed)
and the original Dell queue as the working fallback.  Do not select either of
those existing queues for this candidate.

### Original-PE hybrid diagnostic

`scripts/build-hbpl-original-pe-hybrid.mjs` is a second, test-only local-file
tool.  It accepts a candidate file and an original capture, calculates the
candidate's payload boundary from its PS length fields, replaces exactly the
following 64-byte `ESC PE<` record with the original capture's one-page PE
record, and rejects any layout/trailer mismatch.  It also rejects a result if
any byte outside that record changes.  The resulting hybrid is a diagnostic
for the PE hypothesis only; it does not recover PE semantics and must not be
sent automatically.

## Static color-library trace (December 2026)

This section records a read-only static trace of the original x86_64 color
path.  It does not alter the ARM64 filter, package, queues, or printer state.
The analyzed print library is
`/Library/Printers/Dell/lib/dlthm1zcl.dylib`, SHA-256
`6756d993c902979381d875cf92a18b1f4e1d2947d4e1c7f2422239f3068ee82b`.
Its two retained data companions are `dlthm1zlut.dat`, SHA-256
`80d9af2bf6f0937492ff58f80bd4d5f05f729e53048726c4c854cf058bdeac03`, and
`dlthm1zpl.icm`, SHA-256
`0e50c9f767e90500b46614a65b0aeffa1a082fb09c7b40b5528a5da2e4fa2f19`.

### Confirmed filter-to-library call path

`dlthm1z` opens the library by its fixed installed path, then resolves these
symbols using `dlsym`: `NTDCMS`, `InitNTDCMS`, `CreateNTDCMS`, `EndNTDCMS`,
`StartColorAdjust`, `StartAdjustJob`, `UpdateScreenThread`, `UpdateScreenTRC`,
and `UpdateScreenTonerTRC`.  The loader aborts if the library cannot be
opened.  This is direct static evidence from `_InitDllInterface` at
`0x1000040f0` in `dlthm1z` (Craft evidence
`ev_026defc7ef3c63f42e42f2f7d1dfb6f9820da7ddd7c337c16a1331fb115ee5ae`).
It confirms that the printer filter uses this DLL interface rather than an
in-filter generic CMYK transform.

### Recovered conversion-branch map

The following is a map of the library's *observed selector*, not a claim about
which branch the original filter chose for any particular page. The selector
is the low four bits of a per-source state word read by `_StartColorConvert`.
Its ownership, raster-derived baseline, `ImageType` contribution, and the
effective selector for the supported C1765nfw/nf Product paths are recovered
below. The branch used by a particular saved capture is not established by
the static trace alone.

| Selector condition | Confirmed inputs and setup | Confirmed function sequence | Data files | Capture evidence | Status / boundary |
| --- | --- | --- | --- | --- | --- |
| Low nibble = `0` | A source index is supplied to `_StartColorConvert`; the existing per-source initialization count is returned. | No conversion-state allocation or import call occurs in this routine. | None demonstrated. | None; no capture is tied to this state. | **Confirmed control flow.** It does not establish that conversion is bypassed overall. |
| Low nibble = `1` | Source index, source metadata, and a newly allocated conversion-state block; then a color-table import is requested. | `InportLutFunction(source)` → `InportColorTable(channelCount, source)`. | No call-site proves the file argument is `dlthm1zlut.dat`. That installed file is a plausible LUT artifact only. | Captures disprove a universal per-plane curve but cannot distinguish this branch from ICC/special/default behavior. | **Confirmed dispatch; file binding and runtime use are unknown.** |
| Low nibble = `2` | Same source-state setup and color-table import. | `InportIcmFunction(source)` → `InportColorTable(channelCount, source)`. | `dlthm1zpl.icm` is a valid Dell CMYK/Lab ICC profile with A2B*, B2A*, gamut, and TRC tags. No call trace binds it to this function or identifies intent/tag. | Color-dependent dark-tone K/CMY behavior is compatible with ICC conversion but does not prove it. | **Confirmed dispatch and profile inventory; runtime profile selection is unknown.** |
| Low nibble = `8` | Same source-state setup and color-table import. | `InportSpcFunction(source)` → `InportColorTable(channelCount, source)`. | None identified. | None. | **Confirmed dispatch only.** “SPC” is a symbol-derived name, not a recovered format or PPD feature. |
| Other nonzero low-nibble value | Same source-state setup and color-table import. | `InportDefFunction(source)` → `InportColorTable(channelCount, source)`. | No file is required by the dispatch itself. A separately recovered `_RGB2CMYK` fallback exists. | The default A4/600 capture has an exact 18x18 K screen at RGB 128, but that says nothing about which pre-screen conversion branch supplied K. | **Confirmed dispatch.** It is a hypothesis, not a conclusion, that this route calls the simple fallback for the default capture. |

`_RGB2CMYK` at `0xfa31` is a confirmed simple subtractive fallback: it
complements RGB, uses the minimum complemented component as K, and subtracts
that K from the other three channels (Craft evidence
`ev_e1ba7811a51cfd01d63d0cb1561299f55b23f73ecfbd6155e92deea063a5d535`).
The branch map proves this function exists; it does not yet prove which
imported conversion function calls it, or that it was used by any saved job.

### 3D-LUT and UCR subpath

`Initial3DLUT` is separately recovered at `0xd4d4`.  It receives a pathname
argument, opens it, reads a table-count/directory region beginning around file
offset `0x18`, chooses a table offset, and reads table payload bytes.  The
routine logs either `RGB 3DLUT=` or `CMYK 3DLUT=`, and has distinct image and
graphic payload handling.  On its CMYK handling path it calls
`UpdateCMYKUcr`.  This is direct static behavior, not an inference from
captures (Craft evidence `ev_068cbe2b94bc09945332942e85b5c827e51676c6bcb3a0edbf026937c774ff78`).

For the C1765 `HTPath` basename, the resolver's fallback constructs
`dlthm1zlut.dat` in the same directory when its first mode-specific LUT name
does not open.  The installed C1765 library directory contains that fallback
file and not the primary `*.LUT` alternatives, so this pathname is now
statically and filesystem-supported for the C1765 fallback path.  Its
directory schema and the default Gray table selection are documented below.
The still-unrecovered facts are non-default image/graphic table-number inputs,
interpolation method, and how PPD options/raster metadata feed those choices.

`UpdateCMYKUcr` has two distinct behaviors. In the normal C1765 branch it
transfers a selected endpoint word from paired record 3 into conversion state;
it does not build or apply a UCR curve during that call. A separate
setting-file branch mutates record-3 positions using an internal byte table,
but its consumer and activation source are unresolved. The controlled
dark-color captures show color-dependent black generation and CMY reduction,
but do not prove that this optional routine produced them (Craft evidence
`ev_2eb1c8acfa985a963d512c7d6b0ad7b51c1601868bc7b6389fe870d5f0baaecf`).

### Screen branch map

| Library surface | Confirmed inputs or setting names | Confirmed sequence / output evidence | What remains a hypothesis |
| --- | --- | --- | --- |
| `UpdateScreenTonerTRC` / `UpdateScreenTRC` | Library strings name `TonerSaveMode`, `Screen Default`, `Screen: Fineness`, `Screen: Standard`, and screen-table variants. `dlthm1z` resolves both functions. | The filter stores `Screen`'s word at descriptor `+0x2c`; `StartLineAlloc` copies its high byte to source `+0x75`. Thus Auto/Standard map to 0, Fineness to 2, and Gradation to 3. In the non-null TRC path, only source value 2 selects `FinenessCMYK{Low,Mid,High}`; 0 and 3 select `NormalCMYK{Low,Mid,High}`. Default A4/600 `Screen=Auto` captures decode to the exact absolute 18x18 K ordered screen at uniform RGB 128. | The actual per-plane table values, phase, and behavioral differences for non-default choices remain unmeasured. |
| `StartDither` / `OrderDither` | Their exported symbols confirm an ordered-dither implementation exists. | The 18x18 periodic K pattern and held-out shifted-patch phase measurements are capture evidence for ordered screening in that narrow mode. | That these exact functions generated every plane, or that the K tile applies to Y/M/C, is not established. |

Static symbol/string evidence for this screen map is
`ev_115af6ec9a637ed91484c5f15d46d14589598c199b3c7849d2f7c15dc7a0b2f8`.
The PPD-facing `Screen` argument values are statically mapped above; capture
evidence for actual screening behavior is limited to the tested default
`Screen=Auto` mode. No behavioral conclusion is made for Fineness, Standard,
toner-save, or other raster resolutions.

### Filter-side population and settings handoff

The selector ownership is now resolved.  `dlthm1z` zeroes and builds a
0x50-byte `_m_ntdColor` descriptor, then passes its address to `InitNTDCMS`.
`InitNTDCMS` copies that descriptor to the library-global `_IMAGESET` and
calls `StartLineAlloc(0)`.  `StartLineAlloc` allocates/zeroes the private
`_SOURCEINF` record, copies `_IMAGESET.HTMethod` (descriptor offset `0x18`)
to source-record offset `0x30`, and `StartColorConvert` later tests the low
four bits of that source field.  Thus, the filter supplies the **initial**
method value; the library creates the per-source state and owns the actual
selector field.

There is one confirmed library override: when descriptor `HTPath` (offset
`0x48`) is nonempty, `StartLineAlloc` takes the final component of that path
and overwrites source offset `0x30` according to a short filename pattern.
The recovered outcomes include `0`, `1`, `2`, and `3`, but the decompiler does
not recover the complete pattern safely enough to assign human-readable engine
names.  This is a path-name/engine override, not a recovered PPD mapping.

The original filter demonstrably sets descriptor offset `0x18` before calling
`InitNTDCMS`: it establishes a baseline from the raster bit-depth path, calls
`fillImgType("ImageType", ...)`, and ORs that helper's recovered result into
the field. The confirmed `ImageType` outputs are recorded below; the baseline
predicate and combined values are resolved in the `HTMethod` baseline section.
No other PPD choice is proven to write that field.

| Upstream setting | What `dlthm1z` demonstrably does | What is demonstrably passed or used downstream | Not established |
| --- | --- | --- | --- |
| CUPS job options and PPD | Parses the CUPS option string with `cupsParseOptions`, opens the PPD named by the CUPS environment, and queries marked choices with `ppdFindMarkedChoice`. | `ImageType` is processed by `fillImgType` before `InitNTDCMS`; its per-choice outputs and `HTMethod` expressions are recorded below. `Media` and `ImageRotation` are also queried directly. | Other PPD-to-library mappings and an ABI map for every DLL call. |
| Raster header | Opens CUPS Raster and calls `cupsRasterReadHeader`/`cupsRasterReadPixels`. Its diagnostic format string names page width/height, `cupsMediaType`, `MediaType`, `OutputType`, bits/pixel, colorspace, bytes/line, and `HWResolution`. | Header geometry, color-space/bits-per-pixel, bytes/line, and resolution are consumed by the filter's own page/raster handling. | Which, if any, of these values become DLL mode/ICC/LUT selector inputs rather than only page/HBPL geometry inputs. |
| `ColorModel` | The original PPD sets RGB to 24-bit, 8-bit/component, `cupsColorSpace=1`, `cupsColorOrder=0`; Gray sets 8-bit, `cupsColorSpace=0`. Controlled captures verify RGB produces four Y/M/C/K planes and Gray changes PS byte 22 to zero. | The filter's 8-bit Gray path sets `_OutputColorID=0` and baseline `0x48`; its 24-bit RGB path sets `_OutputColorID=1` and baseline `0x44`. Combined with `ImageType`, these reach selector `8`, `12`, or `4`; for C1765 Product `HTPath`, those selectors remain effective. Static importer/converter paths are mapped below. | Which per-source converter ran in a particular saved job, and whether separate LUT/ICC/UCR stages elsewhere in the library participate in its complete output. |
| `DrvResolution` | The PPD exposes only 600 dpi and sets `[600 600]`; every controlled capture was 600 dpi. | `HWResolution` is available from the raster header; the emitted PS record uses little-endian 600 in the tested mode. | A resolution-dependent color/screen branch or table selection. |
| `PageSize` / `MediaType` | The PPD supplies page geometry and numeric `cupsMediaType`; the filter queries `Media`, and controlled captures prove page/media changes alter recovered HBPL page-record fields. | These settings are proven for page setup/HBPL records. | That any page size or media type is handed to the color-library selector or changes its conversion path. |
| `Screen` | PPD exposes Auto/Fineness/Standard/Gradation. `fillScreen` writes 0/0x200/0x300 to descriptor `+0x2c`, and `StartLineAlloc` transfers the high byte to source `+0x75` as 0/2/3. The filter calls `UpdateScreenTonerTRC` once per context with `_TonerMode` and either null or decoded device-status data. | Default `Screen=Auto` capture evidence proves the 18x18 K ordered screen in the narrow A4/600/RGB mode. The static non-null TRC path selects Fineness CMYK tables only for value 2; values 0 and 3 select Normal CMYK tables. | Which screen-array table `StartScreen` actually selects in each C1765 mode, its phase/value layout, and measured output differences between choices. |
| `TonerMode` | PPD exposes a Boolean; the filter parses `True` into `_TonerMode` and passes it as a separate argument to each `UpdateScreenTonerTRC` call. | Value 1 writes `1` to the individual context's screen-state word `+0x08`; false leaves its calloc-initialized zero. This routine does not select or write a Normal/Fineness/Gradation table based on the Boolean. | A later reader of that state word and the resulting decoded-plane effect. |
| `ImageRotation` | The filter queries it directly and rearranges plane-buffer offsets when true. | Rotation affects filter-side bit-buffer positioning before compression. | That it reaches the color library or alters LUT/ICC/UCR/screen selection. |
| `ImageType` and 12 color-density controls | The PPD exposes Standard/Photo/Graphics and low/mid/high adjustments for Y/M/C/K. | `fillImgType` results are confirmed: Standard `0/0`, Photo `1/4`, Graphics `3/4` (first output / HTMethod modifier). The combined baseline expressions and low nibbles are tabulated below. The density controls remain only PPD-visible in this trace. | Any image-versus-graphic 3D-LUT selection, color-balance application, or UCR impact. The names are suggestive only. |

The direct filter evidence is the saved `_main` trace in
`ev_f75720bc96db8cfb42af933f4e1b1b994303b398dff6a373fbdb336718d34c51.json`:
it records the CUPS raster calls, PPD parsing/query calls, descriptor setup,
four `InitNTDCMS` calls, four `StartAdjustJob` calls, four `CreateNTDCMS`
calls, four per-plane `UpdateScreenTonerTRC` invocations, and the header
fields named in diagnostics.  The library-side evidence is
`InitNTDCMS` at `0x290f2` (`ev_780daeb73882055e05a4db8689fa4295afff8b9b2f27e88492d4233b7d1d461d`),
`CreateNTDCMS` at `0x29540` (`ev_cceecd488c0b60f8fcc240c5b741a3b146f5a136b66d069a83854841c529d0ee`),
and `StartLineAlloc` at `0x23fa0`
(`ev_6f17cf09d5a0526eb68a1daf4aa4b70819daae0d241db69a384c81bbe84fb411`).
`CreateNTDCMS` orders the processing setup as CIS/info, descreen/scale,
color-remove, input adjustment, filter, color conversion, pixel-to-line,
output adjustment/scale, halftone, RET, and line output.  It does not itself
write the selector before invoking `StartColorConvert`.

### `ImageType` to `HTMethod` trace

`fillImgType` is now recovered at `dlthm1z:0x1000037f0` (Craft evidence
`ev_293038e6b71f82153256b8de10ecb0dabe2bcb87a8455f3239a4ab454588c2e8`).
It queries the marked `ImageType` PPD choice and writes two 32-bit outputs.
In the call immediately before `InitNTDCMS`, the first output is written to
the descriptor at `+0x28`; the second is ORed into `HTMethod` at `+0x18`.
This corrects the earlier broad wording: `ImageType` supplies an input to
`HTMethod`, but the recovered PPD choices do not each select a different
low-nibble conversion branch.

| PPD `ImageType` choice | `fillImgType` result: first output (`+0x28`) | `fillImgType` result: second output ORed into `HTMethod` | Confirmed resulting `HTMethod` expression before `InitNTDCMS` | Confidence / limit |
| --- | ---: | ---: | --- | --- |
| `Standard` (the PPD default) | `0` (function clears outputs and has no `Standard` match) | `0` | baseline `B` | **Confirmed.** `B` is `0x44` for the RGB path and `0x48` for the Gray path; see the resolved baseline section below. |
| `Photo` | `1` | `4` | `B | 0x04` | **Confirmed.** This does not identify `1`'s semantic name or prove a particular 3D-LUT/ICC path. |
| `Graphics` | `3` | `4` | `B | 0x04` | **Confirmed.** It shares the recovered HTMethod modifier with Photo; it differs in descriptor `+0x28`. |

The resolved RGB/Gray baseline table below gives the initial low nibble
presented to `StartColorConvert`. For the supported C1765nfw/nf Product paths,
the fixed `HTPath` basename does not override it, as detailed below. The
library maps nibble `8` to its special importer, while `4` and `12` use its
default-importer case. This is a recovered dispatch rule, not proof that a
saved capture exercised each listed setting.

The helper also recognizes `TextPhoto` and two unrecovered string literals,
but they are not active choices in the supplied C1765nfw PPD and are not
assigned PPD names here.  `TextPhoto` writes first output `0` and second
output `4`; the unknown literals yield first outputs `2` and `4`, respectively,
and second output `4`.  These are static facts only and must not be presented
as supported C1765nfw options.  No controlled capture independently changes
`ImageType`, so there is presently no capture evidence for its resulting color
or screening behavior.

### `HTMethod` baseline: resolved predicate and raster path

The baseline assignment immediately preceding `fillImgType` is now recovered
from the x86_64 instructions, rather than inferred from the lifter:

```text
0x1000069c9  xor    %eax,%eax
0x1000069cb  cmp    $1,_OutputColorID
0x1000069d2  setne  %al
0x1000069d5  lea    0x44(,%rax,4),%eax
0x1000069dc  mov    %eax,_m_ntdColor+0x18
```

This proves the baseline equation `B = 0x44 + 4 * (_OutputColorID != 1)`:
`B=0x44` when `_OutputColorID==1`, and `B=0x48` for every other value.  The
four descriptor copies and `InitNTDCMS` calls follow the `fillScreen` call.
The later `fillImgType` result is ORed into this same word; no PPD lookup
appears between this baseline store and that OR.

The input chain is also confirmed at the filter level.  After each
`cupsRasterReadHeader`, the filter uses its local 8-bit raster case to set
`_OutputColorID=0`; the alternate case sets `_OutputColorID=1` and allocates
three-byte RGB working lines.  The saved pseudo-code's named diagnostic fields
and branching data identify the local tested value as `cupsBitsPerPixel`:
the original PPD produces Gray with `cupsBitsPerPixel=8` and RGB with
`cupsBitsPerPixel=24`.  Therefore the recovered, supported inputs are:

| Raster / PPD path | `_OutputColorID` | Baseline `B` at descriptor `+0x18` | Status |
| --- | ---: | ---: | --- |
| PPD `ColorModel=Gray` → CUPS Raster `cupsBitsPerPixel=8` | `0` | `0x48` | **Confirmed.** The filter explicitly takes the 8-bit branch and writes zero. |
| PPD `ColorModel=RGB` → CUPS Raster `cupsBitsPerPixel=24` | `1` | `0x44` | **Confirmed.** The filter's non-8-bit path writes one and uses RGB-sized working buffers. |
| Other raster bit depths / colorspaces | not captured | unknown beyond the instruction equation | **Unknown.** The code tests only equality with 8 on this path; it has not been validated for other inputs. |

`PageSize`, `MediaType`, `Screen`, `TonerMode`, `ImageRotation`, and the
color-density PPD controls are not on this baseline's instruction path.  They
may change other descriptor fields or later processing, but there is no static
evidence that they control this `0x44`/`0x48` choice.

Combining the confirmed baseline and `fillImgType` outputs gives the exact
pre-`InitNTDCMS` expression below.  The final column is the low nibble that
`StartLineAlloc` initially copies to per-source state. The following section
checks whether the supported driver's `HTPath` changes that value.

| ColorModel baseline | `ImageType=Standard` | `ImageType=Photo` | `ImageType=Graphics` |
| --- | --- | --- | --- |
| Gray: `B=0x48` | `0x48 | 0 = 0x48`; nibble `8` | `0x48 | 4 = 0x4c`; nibble `12` | `0x48 | 4 = 0x4c`; nibble `12` |
| RGB: `B=0x44` | `0x44 | 0 = 0x44`; nibble `4` | `0x44 | 4 = 0x44`; nibble `4` | `0x44 | 4 = 0x44`; nibble `4` |

Accordingly, the library's recovered dispatch selects its special importer
only for the Gray/Standard initial nibble `8`; all listed RGB cases and
Gray/Photo/Graphics use the default-importer case (`4` or `12`).  This is a
static control-flow conclusion for the supported C1765nfw/nf Product paths,
whose `dlthm1z` basename does not trigger an override. It does not prove final
color quality or that a saved capture exercised every `ImageType`; no capture
in the retained color study varied `ImageType`.

### `HTPath` population and effective selector

The descriptor's `HTPath` is the pointer-sized field at `+0x48`.  Both
original-filter setup copies begin by clearing all 0x50 descriptor bytes with
`memset`, so the field is null unless a later branch writes it.  The complete
recovered non-null write sequence is:

```text
if PPD Product == "(Dell C1765nfw Color MFP)"
   or PPD Product == "(Dell C1765nf Color MFP)":
    _m_ntdColor.HTPath = "/Library/Printers/Dell/lib/dlthm1z"
else:
    HTPath remains null
```

The two `Product` comparisons and static pathname occur in both equivalent
setup paths (`0x100006b20..0x100006b4a` and
`0x1000090bb..0x1000090e5`).  There is no recovered write from a CUPS raster
field, job option, `ImageType`, `Screen`, media choice, or user-supplied path.
For this project’s original C1765nfw PPD, the Product string makes the path
non-null.  This is **confirmed static behavior**, not an inferred association
with the installed library filename.

Before each of the second, third, and fourth `InitNTDCMS` calls, the filter
copies eight contiguous 64-bit fields from the original descriptor beginning
at `+0x10` into `_m_ntdColor1`, `_m_ntdColor2`, and `_m_ntdColor3`, then
replaces only their per-context lock/callback fields.  The eighth copied word
is `HTPath` at `+0x48`; all four contexts therefore receive the same null or
`dlthm1z` pointer.  No separate write to any clone's `+0x48` field was found.

`StartLineAlloc` derives an engine basename from a non-null `HTPath` and can
override the per-source selector.  For the only recovered populated value,
the basename is exactly `dlthm1z` (seven characters).  Its final `z` fails
every recovered seven-character override test (`n`, `m`, `p`, `k`, or the
separate bounded bit-set test), so this basename causes **no selector write**.
The library therefore retains the initial `HTMethod` value for the supplied
C1765nfw/C1765nf Product branch.  The other possible basename patterns are
library behavior, but no `dlthm1z` caller in the recovered filter populates
them; they remain hypotheses for an unobserved caller/product.

| Descriptor path state before `InitNTDCMS` | Initial selector from `HTMethod` | Effective selector after `StartLineAlloc` | Evidence status |
| --- | --- | --- | --- |
| Null (Product absent or not either recovered C1765 Product) | low nibble of the table above | unchanged | **Confirmed library behavior**, but this product path was not captured. |
| `/Library/Printers/Dell/lib/dlthm1z` (C1765nfw or C1765nf Product) | Gray/Standard `8`; Gray/Photo or Graphics `12`; RGB Standard/Photo/Graphics `4` | unchanged: `8`, `12`, or `4`, respectively | **Confirmed.** Static filter write/copies plus static basename test. |
| Any other non-null path/basename | low nibble of `HTMethod` before override | unknown; may be overwritten with 0/1/2/3 by library filename rules | **Hypothesis only.** No producing `dlthm1z` path was recovered. |

The relevant original-filter evidence is the saved `main` pseudocode
`ev_f75720bc96db8cfb42af933f4e1b1b994303b398dff6a373fbdb336718d34c51.json`;
the `HTPath` extraction/override behavior is in library `StartLineAlloc`,
`ev_6f17cf09d5a0526eb68a1daf4aa4b70819daae0d241db69a384c81bbe84fb411`.

### Selector 4 and selector 8 conversion call paths

`StartColorConvert` dispatches on `SOURCEINF.mode & 0x0f`.  Selectors `4`
and `12` take the same **default** importer, `InportDefFunction`; selector
`8` takes `InportSpcFunction`.  Both importers install a per-source line
conversion function according to library-private input/output color codes and
then `StartColorConvert` continues with `InportColorTable`.  The numeric
color-code meanings below are inferred only where the filter descriptor and
function names agree; the branch reachability is static, but not a claim that
every listed converter ran for a saved capture.

| Effective selector | Static sequence | RGB/CMYK route | Gray route | LUT, ICC, UCR inputs |
| --- | --- | --- | --- | --- |
| `4` or `12` | `StartColorConvert` → `InportDefFunction` → `InportColorTable` → later default converter selected by input/output codes | `InportDefFunction` can install `DEFRGB2CMYK`; that routine performs table-driven, multi-axis interpolation from the conversion state. `DEFRGB2CMYK_Gray` is a related table-driven RGB-to-CMYK-gray routine that handles source/blank state and toner-curve cases. | The same importer has distinct `DEFGray2Key`, `DEFGray2CMYK`, `DEFGray2Gray`, `DEFRGB2Gray`, and 16-bit variants; it does not require `DEFRGB2CMYK` for a Gray input. | The first argument to `InportColorTable` is `ChannelNumber(source+0x72)`, **not this selector**. For C1765 RGB output code `4`, it takes `Initial3DLUT` and the resolver falls back to `/Library/Printers/Dell/lib/dlthm1zlut.dat`; the `SOURCEINF+0x72 == 4` guard calls `UpdateCMYKUcr`. Directory bounds are mapped below; node semantics and UCR table contents remain unknown. |
| `8` | `StartColorConvert` → `InportSpcFunction` → `InportColorTable(channelCount, source)` → later special converter selected by input/output codes | `InportSpcFunction` can install `SPCRGB2CMYK`. That routine is a simple subtractive transform: complement R/G/B, use the minimum complemented component as K, subtract K from the three chromatic channels, and store C/M/Y/K. | It has separately named `SPCGray2*`, `SPCRGB2Mono*`, and RGB/Gray 8/16-bit conversion choices. Its importer also allocates/builds special tone tables, including a `pow`-based curve on some color-code paths. | For Gray/Standard, the filter writes output color code `9` to descriptor `+0x39`; it becomes `SOURCEINF+0x72`. `ChannelNumber(9)=1`, which invokes `Initial3DLUT`. Its UCR call is guarded by `SOURCEINF+0x72 == 4`, so it **does not apply** to this code-9 path. |

For the recovered C1765 descriptor values, Gray/Standard initially produces
selector `8`, while Gray/Photo/Graphics produces `12` and all listed RGB
choices produce `4`.  Since the C1765 `dlthm1z` HTPath basename does not
override the selector, these are also the effective static routes for those
settings.  The retained controlled RGB captures therefore fall on the
selector-4 default-importer route, but their color-dependent dark-tone output
shows that treating the default path as the simple `SPCRGB2CMYK` arithmetic
would be wrong.

The actual default RGB routine (`DEFRGB2CMYK`) and the `_Gray` variant read
prepared conversion-table/state memory and use weighted/interpolated table
lookups; they are not equivalent to the library's separately exported
minimal `_RGB2CMYK` helper.  Conversely, the special RGB routine's arithmetic
is directly recoverable but has not been shown to be printer-equivalent for
the original Gray path.  No capture yet exercises Gray/Standard selector 8
through the full filter and decodes its plane results, so its end-to-end
output behavior remains unvalidated.

Evidence: selector dispatch `ev_58490bff19fcef6a04eac880d9ca0747eab765505d40cbc5e844b7ab25d794e4`;
default importer `ev_b63084e5be91e425224c714094241dd94d8562ad8b65a503bc5059085e5e947c`;
special importer `ev_16f711372db026842a249bcb51715928868e7a93beb0b2630ee22a30e43317e0`;
default table converters `ev_be0f6ccb054e8b067f165a2df27b7b3ea3347a5355d41f881cf2d89e101f8be2`
and `ev_94dfc99556e3f1970f2f0ed084fc4095e7ee82b3b2b4188c4808463763067db2`;
special arithmetic converter `ev_7b38a7a2344897909816dff626c3df644b40612e23f778b55b8fd8f3f467d060`.

### Default RGB conversion-table provenance (`InportColorTable`)

This is the recovered data path for the default RGB-to-CMYK routine.  It is
important that there are two independent selectors: `StartColorConvert` first
uses `SOURCEINF+0x30 & 0x0f` to choose the **converter importer**; it then
passes `ChannelNumber(SOURCEINF+0x72)` as the first argument to
`InportColorTable`.  The latter value controls the table loader.  It is not
the former HTMethod/selector value.

1. `StartColorConvert(sourceIndex)` allocates and clears a 0x68-byte
   per-source conversion-state block at `SOURCEINF[sourceIndex]+0xc0`.  It
   stores the channel-count result as state byte `+0`, selects the default
   importer for selector 4/12, and calls `InportColorTable(channelCount,
   sourceIndex)`.
2. `InportColorTable` masks `channelCount` to its low nibble and dispatches
   through the table at dylib offset `0x8600`.  The recovered targets are:

   | Low nibble | Target | Confirmed action |
   | --- | --- | --- |
   | 1, 4 | `0x836f` | Calls `GetColorFileName`, then `Initial3DLUT`. |
   | 2 | `0x83cf` | Calls `GetColorFileName`, then `InitialICMForm`; stores the returned ICM object at conversion-state `+0x50`. |
   | 3, 5, 6, 7 | `0x8516` | No loader call in this routine. |
   | 8 | `0x836f` | Calls `GetColorFileName`, then takes the explicitly separate `Initial1DLUT` branch. |

   Therefore, the C1765 four-channel destination used by `DEFRGB2CMYK` takes
   the `Initial3DLUT` path. The retained RGB captures use this path; the static
   call sequence alone does not prove the semantic name of every other color
   code or the behavior of untested PPD variants.
3. The 3D loader passes `GetColorFileName` the source's path field
   (`SOURCEINF+0x60`), fields at `+0x3c` and `+0x40`, and the channel-count
   value. For C1765, the resolver falls back to
   `/Library/Printers/Dell/lib/dlthm1zlut.dat` when its mode-specific name
   does not open.
4. `Initial3DLUT` reads the 12-entry end-offset directory beginning at
   `0x18`, creates a table object through `LutTableInfo`, and installs its
   pointer at conversion-state `+0x08`. The first record is
   `[0x4c, 0x4d10)`, length `0x4cc4` (19,652 bytes), equal to `17^3 * 4`.
   This size match does not prove channel order, component encoding, or node
   semantics; the directory and record bounds are documented below.
5. `DEFRGB2CMYK` obtains the state block from `SOURCEINF+0xc0`, dereferences
   the table-object pointer at state `+0x08`, and performs weighted lookups
   using generated grid support and strides 1156/68/4. The later trace maps
   these axes to R/G/B. Output lanes are bytes 0–3, but no recovered
   instruction joins those byte offsets to toner IDs. Endpoint fields `+0x30`
   and `+0x34` are used only in special/fallback input cases.

**Confirmed boundary.** The C1765 fallback filename, loader/control flow,
source-state offsets, dispatch entries, 12-entry directory, RGB axes, and
17×17×17 four-byte-node interpolation are static facts. Lane-to-toner meaning,
node component encoding, other table-number selection, and the numerical
RGB-to-CMYK transform remain unknown. Normal C1765 UCR handling is an endpoint
transfer; the optional setting-file table mutation is not shown active. The
confirmed file and observed captures do not justify substituting a generic
3D LUT or claiming Dell color equivalence.

Evidence: `StartColorConvert` call and allocations
`ev_58490bff19fcef6a04eac880d9ca0747eab765505d40cbc5e844b7ab25d794e4`;
`InportColorTable` dispatch and its `GetColorFileName`/`Initial3DLUT` calls
`ev_6463887ca6d2e05fb68fdd50127b038df418b54210b2bd101ff209d507257297`;
`Initial3DLUT` file/table handling
`ev_068cbe2b94bc09945332942e85b5c827e51676c6bcb3a0edbf026937c774ff78`;
and `DEFRGB2CMYK` table accesses
`ev_94dfc99556e3f1970f2f0ed084fc4095e7ee82b3b2b4188c4808463763067db2`.

### Gray/Standard (selector 8): channel-count loader and UCR result

The Gray/Standard path can now be resolved without treating selector `8` as
the table-loader selector.  The original filter first identifies the 8-bit
Gray raster path by setting `_OutputColorID=0`.  Its descriptor initialization
then computes and writes `HTColorO` at descriptor `+0x39` as
`4 + 5 * (_OutputColorID != 1)`, so the Gray value is `9` (the RGB value is
`4`).  `InitNTDCMS` copies that descriptor byte into `IMAGESET+0x39`, and
`StartLineAlloc` copies it again to `SOURCEINF+0x72`.

`StartColorConvert` passes that byte to `ChannelNumber`.  The recovered
22-entry `ChannelNumber` table maps input code `9` to `1`; `InportColorTable`
therefore enters its low-nibble-1 target and calls `GetColorFileName` followed
by `Initial3DLUT`.  This is the **3D-LUT** loader, not `Initial1DLUT` (which
is reached only when the channel-count low nibble is `8`).  The selected
converter importer remains the independently selected special importer
because the Gray/Standard HTMethod nibble is `8`.

The 3D-loader's UCR subpath is not reached for this Gray path.  Its static
branch tests `SOURCEINF+0x72 == 4` before calling `UpdateCMYKUcr`; code `9`
takes the other branch, labelled `RGB 3DLUT=` by the library.  That label is
the original routine's branch label, not evidence that the CUPS input was RGB.
This establishes non-reachability of this particular UCR call for
Gray/Standard; it does not rule out other gray, toner, or screen adjustments
elsewhere in the special conversion pipeline.

Evidence: original-filter descriptor stores at `dlthm1z:0x100006ac8` through
`0x100006ad6`; library descriptor copies in `_InitNTDCMS` (`+0x39` to
`IMAGESET+0x39`) and `_StartLineAlloc` (`IMAGESET+0x39` to
`SOURCEINF+0x72`); `ChannelNumber` at `0x61d9`; `InportColorTable`
`ev_6463887ca6d2e05fb68fdd50127b038df418b54210b2bd101ff209d507257297`;
and the `SOURCEINF+0x72 == 4` UCR guard in `Initial3DLUT`
`ev_068cbe2b94bc09945332942e85b5c827e51676c6bcb3a0edbf026937c774ff78`.

### C1765 LUT filename resolution and directory selection

`GetColorFileName` receives the C1765 descriptor path
`/Library/Printers/Dell/lib/dlthm1z` as its first argument.  It splits that
path into directory `/Library/Printers/Dell/lib/` and basename `dlthm1z`.
For the normal 3D-LUT modes (including channel-count 1 and 4), it first forms
a mode/format-specific `*.LUT` candidate and checks that it can be opened.
The particular first suffix depends on a source field passed as the fifth
argument, which has not yet been tied to a CUPS or PPD setting.  If that
candidate cannot be opened, the resolver deterministically forms:

```text
/Library/Printers/Dell/lib/ + dlthm1z + lut.dat
= /Library/Printers/Dell/lib/dlthm1zlut.dat
```

It checks the fallback with `fopen` before returning success.  The installed
C1765 library directory contains `dlthm1zlut.dat` and no mode-specific
`*.LUT` sibling, so the fallback is the recovered C1765 path.  This establishes
the actual source file without claiming that the unknown primary-suffix input
has been decoded.

`Initial3DLUT` interprets that file as follows (all 32-bit values are read
directly by the x86_64 code and the observed file values are little-endian):

| File range / value | Verified interpretation |
| --- | --- |
| `0x00..0x17` | Opaque 24-byte preamble (the installed file contains the known ASCII timestamp). The loader does not use it in this path. |
| `u32le @ 0x18 = 12` | Directory count. |
| `u32le @ 0x1c + 4*i`, `i=0..11` | Ascending end offsets for the 12 table records: `0x4d10`, `0x99d4`, …, `0x3997c`. The final value equals the file size (235,900 bytes). |
| Table 0 | Start is computed as `0x1c + 4*count = 0x4c`; end is directory entry 0 (`0x4d10`), hence length `0x4cc4` (19,652 bytes). |
| Table `n>0` | The loader seeks to directory word `n-1` for the start and reads the next directory word for the end; it uses `end - start` as the record length. |
| Out-of-range/zero table number | The loader falls back to the table-0 calculation above. |

For C1765 Gray/Standard, the already recovered `SOURCEINF+0x72=9` branch
sets the `Initial3DLUT` table-number input to the resolver's success result
(`0`).  It therefore selects table 0: bytes `[0x4c, 0x4d10)`, length
`0x4cc4`.  The routine reads those bytes into the `LutTableInfo` allocation at
per-source conversion-state `+0x08`.  Its four leading bytes are inspected as
an unsigned-byte sum before the table object is configured; the static lift
does not recover a semantic field name for them.

For source output code 4, `Initial3DLUT` selects primary and paired records
from setting/source fields and may load paired graphic data and call
`UpdateCMYKUcr`; Gray/Standard does not take this code-4 branch. The normal
C1765 code-4 selection (primary record 6, paired record 3) is recovered below.
The semantic names of the 12 tables, the exact primary `*.LUT` filename
choice, and non-default code-4 settings remain unresolved.

Evidence: `GetColorFileName` at dylib `0x1dba8` (including its fallback
construction and `fopen` checks), and `Initial3DLUT` at `0xd4d4` (directory
reads, start/end arithmetic, and payload loading), retained in
`ev_068cbe2b94bc09945332942e85b5c827e51676c6bcb3a0edbf026937c774ff78`;
the installed `dlthm1zlut.dat` header and file length were inspected read-only.

### Code-4 (CMYK destination) record selection and paired data

The code-4 branch is now statically mapped.  It is entered only when
`SOURCEINF+0x72 == 4`; the C1765 RGB descriptor writes that value, whereas
Gray/Standard writes 9.  The table-number logic uses two values: a primary
record index (`r12` in the original) and a paired-record index (the companion
value later used only by the code-4 branch).  Table indices below are
zero-based, matching the 12-entry directory described above.

| Condition | Primary index requested | Paired index requested | Result against the 12-record file |
| --- | ---: | ---: | --- |
| Normal C1765 initialization: `VerifySettingFile(4)==0`, source `+0x54=0` | 6 | 3 | Loads record 6 (`[0x1cce4, 0x219a8)`) then record 3 (`[0xe698, 0x1335c)`); each is `0x4cc4` bytes. |
| Same branch, source `+0x54=1` | 14 | 11 | Out-of-range primary falls back to record 0; paired record 11 is requested. |
| Same branch, source `+0x54=2` | 15 | 12 | Primary and paired requests fall back to record 0. |
| Same branch, source `+0x54=3` | 16 | 13 | Primary and paired requests fall back to record 0. |
| `VerifySettingFile(4)!=0` and a nonzero resolver result 1–4 | `[1, 9, 1, 10]` | `[0, 9, 2, 10]` | These are direct constant arrays in the library. The normal C1765 resolver success result is zero, so this alternative mapping is not reached by the recovered normal call. |

The source `+0x54` field is zeroed when `StartLineAlloc` creates the source.
The exported `UpdatePerryTonerSave(source, value)` is the recovered writer: it
stores `value & 3` there.  No original-filter call or PPD binding for that
export has been recovered, so the nonzero rows are proven library behavior,
not supported C1765 PPD settings.  With the initial zero value, the normal
C1765 code-4 result is therefore primary record 6 plus paired record 3.

After loading the primary record, the code-4 branch computes the paired
record's start/end from the same directory, requires its length to equal the
primary length, and reads it immediately after the primary data in the
`LutTableInfo` allocation.  It then calls `UpdateCMYKUcr(table,
SOURCEINF+0x3c, header-derived-flag)`.  Thus paired data and the UCR call are
both contingent on all of: output code 4, a valid accepted primary size
(`0x0b64` or `0x4cc4`), a selected paired range of the same length, and a
successful file read.  The third UCR argument is derived from the selected
record's first four bytes and color-code checks; its semantic meaning is still
unknown.  No such paired read or UCR call exists for the code-9 Gray/Standard
path.

Evidence: `Initial3DLUT` at `0xd4d4` through `0xd994`, including the
`VerifySettingFile(4)` split, constant selection arrays, directory lookups,
paired `fread`, and `UpdateCMYKUcr` call;
`UpdatePerryTonerSave` at `0x6407` writes `SOURCEINF+0x54`.  The stated record
offsets and sizes were checked read-only against the installed
`dlthm1zlut.dat` directory.

### Records 6 and 3 inside `LutTableInfo` and the default RGB converter

For normal C1765 code-4 initialization, `Initial3DLUT` calls
`LutTableInfo(17, 1, 1, headerFlag)`: the `0x4cc4` record size selects 17,
the output-code-4 comparison supplies the second `1`, and the low-nibble-4
loader mode supplies the third `1`.  The following object layout is directly
written by `LutTableInfo`; all values below are bytes unless stated otherwise.

| `LutTableInfo` field | Value in this path | Proven role |
| --- | ---: | --- |
| `+0x00` | 17 | Grid side count. |
| `+0x04` | 4 | Base node stride. |
| `+0x08` | 68 | `4 * 17`; one grid-axis stride. |
| `+0x10` | 1156 | `4 * 17 * 17`; another grid-axis stride. |
| `+0x20` | 19,652 (`0x4cc4`) | One loaded-record length, exactly `17^3 * 4`. |
| `+0x24` | 16 | `256 / (17 - 1)`, used in the input quantizer setup. |
| `+0x28` | 4 | Quantizer shift class chosen for a 16-step interval. |
| `+0x2c` | `0x7838` | Offset from the object base to the primary record buffer. |
| `+0x30` | record-6 endpoint word | Set by `Initial3DLUT`; used by `DEFRGB2CMYK` only in its special/fallback input cases. |
| `+0x34` | record-3 endpoint word | Set by `UpdateCMYKUcr`; likewise read by `DEFRGB2CMYK` only in its special/fallback input cases. |
| `+0x38..+0x1837` | generated 256-entry lookup/interpolation support | Built from the fields above by `LutTableInfo`; it is not copied from either Dell record. |

The normal loader first reads record 6 (`[0x1cce4, 0x219a8)`) into
`object + 0x7838`.  It then reads record 3 (`[0xe698, 0x1335c)`) immediately
after it, at `object + 0x7838 + 0x4cc4`.  The first four bytes of record 6
are all zero, so the loader's byte-sum test sets `headerFlag=1` for this
installed record.  It consequently stores the last little-endian words:

| Destination | Source record byte range | Observed word |
| --- | --- | --- |
| object `+0x30` | record 6 `+0x4cc0..+0x4cc3` | `b4 bf a4 fb` (`0xfba4bfb4` as little-endian `u32`) |
| object `+0x34` | record 3 `+0x4cc0..+0x4cc3` | `00 00 00 ff` (`0xff000000` as little-endian `u32`) |

`DEFRGB2CMYK` obtains this object from per-source state `+0x08`, adds field
`+0x2c` to obtain record 6, and uses its generated `+0x38..+0x1837` support
table to form three axis offsets with strides 1156, 68, and 4.  It reads four
successive unsigned bytes from each selected node.  The conversion loop makes
four weighted node contributions for each output lane, uses integer arithmetic
and a right shift by 7 before packing four output bytes.  This proves a
17×17×17, four-byte-per-node, fixed-point interpolated table. The following
trace maps its axes to R/G/B; it does **not** establish which physical toner
is lane 0–3 or a named color-space/transfer function.

Record 3 is not passed as an independent RGB conversion grid.  For the normal
no-setting-file branch, `UpdateCMYKUcr` computes its address from
`object+0x2c + object+0x20`, selects its first or last word from the same
`headerFlag`, and writes that word to object `+0x34`.  With setting-file mode
enabled it instead performs additional table updates, but that setting path
is not shown active for the C1765 filter.  The static trace therefore proves
where the record-3 bytes enter state, but not a numerical UCR curve or its
semantic channel mapping.

The retained RGB captures are compatible with this structure: they contain
four decoded output planes and show color-combination-dependent dark-tone
behavior that a 3D four-lane table can express, while the separately recovered
18×18 screen occurs later.  They cannot directly validate node values, lane
names, or the UCR endpoint word because they observe halftoned printer planes,
not the `DEFRGB2CMYK` buffer.  In particular, the previous 1.8–6.2% held-out
errors from a fixed per-plane LUT/screen model do not contradict this recovered
3D-table path, but are not numerical confirmation of it.

Evidence: `LutTableInfo` at dylib `0x3a693`; normal record reads and endpoint
stores in `Initial3DLUT` at `0xd8ad..0xdbec`; record-3 handling in
`UpdateCMYKUcr` at `0xde96`; and `DEFRGB2CMYK` at `0xb0ff`.  Record bytes were
inspected read-only in the installed `dlthm1zlut.dat`; no printer job ran.

### Default RGB byte axes, output lanes, and record-3 UCR handling

The C1765 PPD's RGB raster path is confirmed as 24-bit RGB, with a descriptor
input-color code of 2 and output-color code of 4.  `InportDefFunction` selects
`DEFRGB2CMYK` for that source/destination combination.  In its conversion
loop, the input pointer is `SOURCEINF+0x80 + 3*p + 2`; the three axis bytes
are read at pointer offsets `-2`, `-1`, and `0`, respectively.  The generated
support table maps them as follows:

| CUPS RGB byte | Record-6 grid stride | Direct instruction evidence |
| --- | ---: | --- |
| R (`input[-2]`) | 1156 = `4 * 17 * 17` | First support-table lookup at object `+0x38/+0x44`. |
| G (`input[-1]`) | 68 = `4 * 17` | Second lookup at `+0x3c/+0x48`. |
| B (`input[0]`) | 4 | Third lookup at `+0x40/+0x4c`. |

Thus record 6 is addressed as a 17×17×17 RGB grid whose node is four adjacent
unsigned bytes.  The converter reads each node's byte offsets 0, 1, 2, and 3,
applies the same fixed-point four-contribution interpolation to each lane,
and writes the resulting packed word to `SOURCEINF+0x88 + 4*p`.  On this
little-endian host, record lane 0 becomes output byte 0, lane 1 output byte 1,
lane 2 output byte 2, and lane 3 output byte 3.

The instruction stream does **not** attach toner names to those four output
lanes.  The original filter later proves device-plane/output-ID mapping
`Y=3`, `M=2`, `C=1`, `K=0` and serializes Y/M/C/K, while the color captures
confirm those payload labels.  However, no recovered instruction joins a
particular `DEFRGB2CMYK` output-byte offset to one of those IDs.  Calling the
table lanes `C/M/Y/K` in that order would therefore be a conventional guess,
not a recovered fact.  The captured yellow/magenta/cyan/black pages are
consistent with a four-lane conversion feeding the four device planes, but
halftoning and later plane routing prevent them from proving this byte-offset
mapping.

`UpdateCMYKUcr` has a narrower confirmed role than its name suggests.  In the
normal C1765 branch (`VerifySettingFile(4)==0`), it does not build or traverse
a curve: it computes the record-3 base as `object+0x2c + object+0x20`, selects
the first or last `u32` according to `headerFlag`, and stores that word at
object `+0x34`.  `DEFRGB2CMYK` reads `+0x34` only in its special/fallback input
case; its ordinary RGB interpolation reads record 6, not record 3.  For the
installed normal selection, `headerFlag=1`, so this value is record 3's final
word `0xff000000`.

When the setting-file branch is enabled, `UpdateCMYKUcr` does modify record-3
positions: for a 17-side object it walks 17 locations spaced by 1228 bytes
(`4 + 4*17*(17+1)`), writes zeroes to the first three bytes, and fills the
fourth from an internal byte table sampled at a 16-step interval.  It still
sets object `+0x34` from the selected record endpoint afterward.  The consumer
of those modified record-3 positions and the setting that enables this branch
have not been recovered, so this proves an optional table mutation—not a
complete UCR curve formula or its application to normal C1765 RGB pixels.

Evidence: RGB CUPS/descriptor setup and later device output IDs are documented
from the original `dlthm1z` trace; byte/stride accesses are
`DEFRGB2CMYK` at `0xb1e7..0xb245`; normal and setting-file record-3 behavior
is `UpdateCMYKUcr` at `0xde96`.  No production filter change or printer job
was made.

### Comparison with controlled captures

The captures independently confirm the results expected from a nontrivial
library color path: decoded planes are top-to-bottom, asserted toner bits with
zero padding, and use `Y/M/C/K` payload order.  At A4/600/default settings,
the K plane for uniform RGB 128 follows the recovered absolute 18x18 ordered
screen exactly.  The held-out color captures then depart from every universal
per-plane tone-LUT model by 1.8–6.2% bits, with errors concentrated in dark
tones and dependent on the RGB combination.  The dense dark-color grid also
measured color-dependent K generation and CMY reduction, without a fixed
total-ink cap.  Those measurements are consistent with the library's
LUT/ICC/UCR branches and separate screening controls; they do **not** identify
which branch was selected in a particular capture or recover its numerical
transform.

### Unresolved, material details

The exact filter arguments/configuration values that choose LUT/ICC/special
conversion beyond the recovered initial selector remain unknown, as do the
3D-LUT directory/table format, ICC rendering intent/tag selection,
image-versus-graphic selection, UCR table semantics, and most
PPD-option-to-library mappings. The static
output has register-level type recovery and a built-in decompiler fallback,
so its offsets and numeric selector values must not be treated as a stable
public ABI.  Resolving those details requires either a safe, instrumented
offline run that logs the original library's configuration calls, or a more
complete decompiler trace tied to controlled one-variable captures.  Until
then, the production ARM64 filter remains fail-closed and no Dell-equivalent
color encoder is claimed.

### `DEFRGB2CMYK` four-byte result through the original output path

This trace follows the normal C1765 RGB input / CMYK-output configuration
(source color code 2, destination color code 4). It distinguishes the four
table-result lanes from named printer planes: static code proves their packing
and the final printer-plane routing, but not a direct lane-to-plane join.

| Stage | Directly established pointer/offset transformation | Lane handling | Confidence |
| --- | --- | --- | --- |
| 3D-LUT conversion | `DEFRGB2CMYK` writes through the pointer stored at `SOURCEINF+0x88`, at `*(ptr + 4*p)`. | On this little-endian host, record-node byte offsets 0, 1, 2, 3 become result-byte offsets 0, 1, 2, 3. | Confirmed |
| Pixel-to-line selection | The later raw-instruction predicate audit supersedes this row: the C1765 RGB descriptor has source code 2, destination code 4, and `HTMethod=0x44`, whose `0x70` test takes the table entry registering `Buffer2LineCMYK`. | The four converter bytes are split directly to the four `+0x98` slices. | Confirmed; see “C1765 RGB pixel-to-line predicate resolution” below. |
| Pixel-to-line copy | `Buffer2Color` exists and copies `+0x88` to `+0x90`, but is not the selected C1765 RGB path under the resolved predicates. | Its interleaved copy is therefore not part of the established retained-RGB sample ancestry. | Confirmed non-selection for the resolved C1765 RGB descriptor. |
| Library output/halftone bridge | Later library stages return packed one-bit data through the four filter-supplied `LockBuffer*`/`dupUnlockBuffer*` pairs. The destination is `one_bitlinebuff0`, `1`, `2`, or `3`, not a pointer into `+0x88`/`+0x90`. | The interleaved byte-to-screened-bit conversion happens inside those later library stages. The static calls establish this boundary, not a byte-lane-to-segment correspondence across it. | Boundary confirmed; correspondence unproven |
| Filter plane split | In color mode each `dupUnlockBufferN` copies `2*B` bytes from callback-buffer offsets `0`, `2B`, `4B`, `6B` to `pOffsetC<N>`, `pOffsetM<N>`, `pOffsetY<N>`, `pOffsetK<N>` (`B = ceil(FWPaperWidthInPixel/8)`). These initially point to `one_bitbuffC`, `M`, `Y`, `K`. | The callback-buffer segment order is C/M/Y/K and the named full-page buffers advance separately. It does not identify the original `+0x88` lane. | Confirmed split; no upstream lane identity |
| JBIG input | `JBIGThreadY/M/C/K` pass `one_bitbuffY/M/C/K` to `JBIGCompress`. | Final output IDs are Y=3, M=2, C=1, K=0, and their handlers serialize streams Y/M/C/K. | Confirmed |

| `DEFRGB2CMYK` result byte | Proven route | Final `JBIGCompress` ID | What cannot be claimed |
| ---: | --- | --- | --- |
| 0 | `*(ptr +0x88)+4*p` → identical byte at `*(ptr +0x90)+4*p` | Not individually traceable | Not proven Y, M, C, or K. |
| 1 | `*(ptr +0x88)+4*p+1` → identical byte at `*(ptr +0x90)+4*p+1` | Not individually traceable | Not proven Y, M, C, or K. |
| 2 | `*(ptr +0x88)+4*p+2` → identical byte at `*(ptr +0x90)+4*p+2` | Not individually traceable | Not proven Y, M, C, or K. |
| 3 | `*(ptr +0x88)+4*p+3` → identical byte at `*(ptr +0x90)+4*p+3` | Not individually traceable | Not proven Y, M, C, or K. |

Individual byte identity stops being statically recoverable at the library's
post-`Buffer2Color` output path, which emits a packed one-bit C/M/Y/K line
into the filter-owned callback buffer after screening and any intervening
per-channel work. It is not a copy or a channel-name-bearing ABI. The original
filter then makes the downstream mapping explicit: segment C reaches
`one_bitbuffC`/ID 1, M reaches `one_bitbuffM`/ID 2, Y reaches
`one_bitbuffY`/ID 3, and K reaches `one_bitbuffK`/ID 0. That is a proven
plane/output-ID mapping only; equating it with converter byte offsets is an
inference.

The four `InitNTDCMS` descriptors are otherwise cloned before initialization;
their directly visible difference is the callback pair: descriptor 0 uses
`LockBuffer`/`dupUnlockBuffer`, and descriptors 1–3 use the matching numbered
pairs. Four separate callback buffers therefore exist, but this alone does
not label converter lanes or prove a per-descriptor lane selector.

Evidence: `DEFRGB2CMYK` at dylib `0xb1e7..0xb245`; `StartPixelToLine` at
`0x2d740` and `Buffer2Color` at `0x2eb41`; the unselected generic splitter at
`0x2dfff`; descriptor initialization in `dlthm1z` at `0x69a1..0x6e03`; color
callback splitting in `dupUnlockBuffer*` (for example `0xdda0..0xe0df`); and
`JBIGThreadY/M/C/K` at `0x3c00..0x3d2f`. This was a read-only static trace; no
production filter or printer state changed.

### Offline instrumentation feasibility: converter lanes to callback segments

The retained fixtures can execute the original filter completely offline: the
installed x86_64 `dlthm1z` runs under Rosetta with a retained CUPS Raster on
stdin and redirects its HBPL result to a local `.prn` file. A white RGB A4
fixture produced the expected local 1,524-byte stream this way; no CUPS
backend, printer connection, or production-filter modification was involved.

The required in-process observation is not currently feasible on this host.
The following are direct observations, rather than conclusions from lane or
toner names:

| Attempt | Direct result | Consequence |
| --- | --- | --- |
| LLDB x86_64 launch, including `--stop-at-entry` | LLDB creates the x86_64 target but immediately reports `process exited with status -1 (lost connection)`. A pending `_JBIGCompress` breakpoint never resolves. The same result occurred with the retained cyan Raster fixture and explicit original-PPD environment. | No breakpoints can capture `SOURCEINF+0x88`, `+0x90`, or callback arguments. |
| DTrace process probing | `dtrace` fails before starting a target: SIP reports `Operation not permitted`. | It cannot provide a function-entry or memory-copy trace. |
| x86_64 `DYLD_INSERT_LIBRARIES` probe | A local x86_64 dylib with a stderr constructor was supplied to an ordinary offline filter run. The job completed and wrote the normal 1,524-byte local output, but the constructor emitted nothing. The filter is signed with hardened-runtime flag `0x10000`. | The injected interposer was not loaded, so it cannot hook `memcpy`, `LockBuffer*`, or callback functions. The test does not establish why the dynamic loader rejected/suppressed it beyond this hardened signed-process observation. |

Therefore no dynamic bytes at `SOURCEINF+0x88`, `SOURCEINF+0x90`, or the
post-screen callback boundary were captured, and the controlled solid-color
fixtures cannot be used to establish a lane-to-C/M/Y/K mapping in the current
environment. The static stopping point remains after the proven
`Buffer2Color` copy from `+0x88` to `+0x90`, before the library's screened
callback buffer. The later filter-only split from that callback buffer to
named C/M/Y/K full-page buffers remains independently proven, but it must not
be back-propagated to label result bytes 0–3.

The minimum additional capability needed is an offline x86_64/Rosetta-aware
debugger that can stop this process, or a permitted process-tracing facility
able to dump the relevant buffers/callback arguments. With either, run the
existing white, black, cyan, magenta, and yellow CUPS Raster fixtures using
the original PPD and redirected stdout, recording a consistent pixel range at
`+0x88`, `+0x90`, and each callback buffer. This is a test plan only, not a
claim that conventional CMYK lane order applies.

### Statistical lane-to-plane comparison from retained endpoint fixtures

This is an offline statistical check, not a replacement for the unavailable
in-process trace. The retained white, black, cyan, magenta, and yellow Raster
fixtures have exact interior RGB values of `(255,255,255)`, `(0,0,0)`,
`(0,255,255)`, `(255,0,255)`, and `(255,255,0)`. For these endpoint values,
the 17-cube interpolation selects its endpoint node, so reconstruction is
the four record-6 bytes at `base + Rindex*1156 + Gindex*68 + Bindex*4`, where
each index is 0 or 16. This validates the LUT-node values for this limited
test, but does not exercise fractional interpolation.

| Fixture RGB | reconstructed lanes 0,1,2,3 | decoded Y coverage | M | C | K |
| --- | --- | ---: | ---: | ---: | ---: |
| white 255/255/255 | 180, 191, 164, 251 | 0.000% | 0.000% | 0.000% | 0.000% |
| black 0/0/0 | 0, 0, 0, 0 | 44.444% | 50.000% | 50.000% | 95.138% |
| cyan 0/255/255 | 0, 255, 246, 0 | 16.435% | 0.000% | 57.033% | 0.000% |
| magenta 255/0/255 | 202, 0, 232, 0 | 0.000% | 74.740% | 0.000% | 0.000% |
| yellow 255/255/0 | 249, 185, 3, 0 | 90.740% | 0.000% | 0.000% | 0.000% |

Coverage is the asserted-bit fraction inside each decoded page's colored
rectangle, not a raw whole-page count. The comparison tests each bijection of
the four LUT lanes onto output planes. For every candidate, each plane's
Pearson correlation is computed across the five fixtures between its assigned
lane value and its decoded coverage; since the leading relationships are
negative, the score is the mean of the four *absolute* correlations. This
deliberately permits an unknown coverage polarity and makes the test only a
ranking statistic, not a transfer-function proof.

| Rank | assignment `(Y,M,C,K) ← lanes` | correlations `(Y,M,C,K)` | mean absolute correlation |
| ---: | --- | --- | ---: |
| 1 | (2,1,0,3) | -0.825, -0.942, -0.974, -0.250 | 0.748 |
| 2 | (3,1,0,2) | -0.442, -0.942, -0.974, -0.599 | 0.739 |
| 3 | (2,3,0,1) | -0.825, -0.396, -0.974, -0.596 | 0.698 |
| 4 | (2,1,3,0) | -0.825, -0.942, -0.407, -0.599 | 0.693 |
| 5 | (0,1,3,2) | +0.191, -0.942, -0.407, -0.599 | 0.535 |
| 6 | (3,2,0,1) | -0.442, +0.074, -0.974, -0.596 | 0.521 |
| 7 | (1,3,0,2) | +0.102, -0.396, -0.974, -0.599 | 0.517 |
| 8 | (3,1,2,0) | -0.442, -0.942, +0.016, -0.599 | 0.500 |
| 9 | (2,3,1,0) | -0.825, -0.396, +0.074, -0.599 | 0.473 |
| 10 | (2,0,3,1) | -0.825, -0.039, -0.407, -0.596 | 0.467 |
| 11 | (0,1,2,3) | +0.191, -0.942, +0.016, -0.250 | 0.350 |
| 12 | (1,2,0,3) | +0.102, +0.074, -0.974, -0.250 | 0.350 |
| 13 | (0,2,3,1) | +0.191, +0.074, -0.407, -0.596 | 0.317 |
| 14 | (0,3,1,2) | +0.191, -0.396, +0.074, -0.599 | 0.315 |
| 15 | (0,3,2,1) | +0.191, -0.396, +0.016, -0.596 | 0.300 |
| 16 | (3,2,1,0) | -0.442, +0.074, +0.074, -0.599 | 0.297 |
| 17 | (2,0,1,3) | -0.825, -0.039, +0.074, -0.250 | 0.297 |
| 18 | (1,2,3,0) | +0.102, +0.074, -0.407, -0.599 | 0.295 |
| 19 | (3,0,1,2) | -0.442, -0.039, +0.074, -0.599 | 0.289 |
| 20 | (1,0,3,2) | +0.102, -0.039, -0.407, -0.599 | 0.286 |
| 21 | (1,3,2,0) | +0.102, -0.396, +0.016, -0.599 | 0.278 |
| 22 | (3,0,2,1) | -0.442, -0.039, +0.016, -0.596 | 0.273 |
| 23 | (0,2,1,3) | +0.191, +0.074, +0.074, -0.250 | 0.147 |
| 24 | (1,0,2,3) | +0.102, -0.039, +0.016, -0.250 | 0.102 |

The top-ranked assignment is lane 0 to C, lane 1 to M, lane 2 to Y, and lane
3 to K. Its mean absolute correlation is only 0.009 above the runner-up, which
differs in the weakly constrained Y/K assignment; this is a ranking lead, not
a decisive statistical separation. The individual correlations support C
and M most strongly, Y less strongly, and K weakly. Five endpoint samples, a
nonlinear downstream screen, and color-dependent processing prevent proof.
No source instruction or observed callback-byte trace establishes this
mapping, so the production encoder must continue to treat it as unresolved.

### Provisional lane convention for forward experimental work

For the next experimental reconstruction steps, use the conventional CMYK
lane order as an explicit working assumption: lane 0=C, lane 1=M, lane 2=Y,
lane 3=K. The expanded endpoint and RGB-ramp comparisons rank this assignment
first, but the correlation margins and the lane-3/K result are not decisive,
and no direct instruction trace joins these LUT bytes to named planes. Keep
the assumption labeled in any experimental code, output, and comparison
reports; it is not a recovered fact and does not change the production
filter's fail-closed status. Revisit it if later screening/plane comparisons
conflict with the expected channel behavior.

Evidence: record-6 bytes were read from the installed original
`dlthm1zlut.dat` using the previously recovered `17×17×17×4` layout;
coverages were measured from the retained JBIG-KIT-decoded original Y/M/C/K
PBMs. No filter, package, queue, or printer was modified or contacted.

### Extended statistical comparison: retained RGB ramps

The retained offline LUT study supplies 224 further measured patch samples:
seven RGB families (gray, red, green, blue, cyan, magenta, yellow), each with
16 grid-aligned training tones (`0..240` by 16) and 16 held-out half-step
tones (`8..248` by 16). The matching Raster fixtures establish the RGB inputs
as respectively `(t,t,t)`, `(t,0,0)`, `(0,t,0)`, `(0,0,t)`, `(0,t,t)`,
`(t,0,t)`, and `(t,t,0)`; `coverage.tsv` records the corresponding decoded
Y/M/C/K patch coverages.

For the 112 training samples, every component falls exactly on a recovered
17-cube node, so lane values are direct bytes from record 6 with no
interpolation assumption. Testing every one of the 24 bijections again gives:

| Rank | `(Y,M,C,K) ← lanes` | correlations `(Y,M,C,K)` | mean absolute correlation |
| ---: | --- | --- | ---: |
| 1 | (2,1,0,3) | -0.760, -0.844, -0.824, -0.162 | 0.647 |
| 2 | (3,1,0,2) | -0.298, -0.844, -0.824, -0.479 | 0.611 |
| 3 | (2,1,3,0) | -0.760, -0.844, -0.305, -0.412 | 0.580 |
| 4 | (2,3,0,1) | -0.760, -0.288, -0.824, -0.403 | 0.569 |
| 5 | (0,1,3,2) | +0.219, -0.844, -0.305, -0.479 | 0.462 |

The remaining 19 assignments all score at or below 0.441. As a consistency
check only, the 112 half-step samples were also reconstructed with the
recovered four-vertex, 7-bit-normalized interpolation structure. That test
has a residual implementation assumption about support-table vertex ordering,
so it is not used as primary evidence; nevertheless it produces the same
leader `(2,1,0,3)` at 0.654, ahead of `(3,1,0,2)` at 0.614.

Representative reconstructed lane values and decoded coverages demonstrate
the broader sample range: gray 128 gives lanes `90,80,73,61` and coverage
`Y/M/C/K=0.206/0.198/0.234/0.222`; red 128 gives `106,0,30,0` and
`0.961/0.956/0.250/0.090`; cyan 120 gives `0,143.5,94.5,0` and
`0.303/0.250/0.938/0.097`; yellow 136 gives `155,112.5,0,0` and
`0.961/0.250/0.250/0.042`.

The extended data strengthens the earlier statistical ranking but still does
not prove lane names: it observes a nonlinear, color-dependent LUT plus
screened output coverage, not an individual byte crossing the callback
boundary. The K association remains particularly weak. The normal filter
therefore remains fail-closed and the proposed C/M/Y/K lane order remains
evidence, not a recovered ABI fact.

### Per-context screening and toner-curve configuration

**Scope and lane label.**  This section uses the working convention **context
0=C, 1=M, 2=Y, 3=K** only because the statistical comparison above ranks that
assignment first.  It is an assumption, not an ABI fact.  The instructions
below prove four numbered contexts and four numbered output buffers, but no
instruction directly assigns a toner name to a context.  In particular, the
`0..3` arguments below must not be read as a proof of CMYK order.

#### Confirmed filter-to-library setup

For a color job, the x86_64 filter calls `CreateNTDCMS` for four contexts and
then makes these calls, in order (filter `0x100007014..0x10000705e`):

| Context index | `UpdateScreenThread` arguments | Later `UpdateScreenTonerTRC` arguments | Provisional lane label |
| ---: | --- | --- | --- |
| 0 | `(job0, 4, 0)` | `(job0, TonerMode, NULL)` | C *(assumption)* |
| 1 | `(job1, 4, 1)` | `(job1, TonerMode, NULL)` | M *(assumption)* |
| 2 | `(job2, 4, 2)` | `(job2, TonerMode, NULL)` | Y *(assumption)* |
| 3 | `(job3, 4, 3)` | `(job3, TonerMode, NULL)` | K *(assumption)* |

`UpdateScreenThread` stores the numeric context index and mode `4` in the
screen state allocated at `SOURCEINF + 0x120` (library
`0x353xx..0x356xx`).  This proves that four distinct screen states are
configured before conversion.  The main path rejects a negative return from
each `UpdateScreenThread` call, but it does **not** test the return values of
the four `UpdateScreenTonerTRC` calls.

The filter obtains the PPD `Screen` choice through `fillScreen` before
`InitNTDCMS` and ORs its value into the descriptor passed to the library.
`fillScreen` (`dlthm1z` `0x1000038e0`) proves this map:

| PPD `Screen` choice | Descriptor contribution | Evidence |
| --- | ---: | --- |
| `Auto` | `0x000` | explicit `strcasecmp("Auto")` store |
| `Standard` | `0x000` | explicit `strcasecmp("Standard")` store |
| `Fineness` | `0x200` | explicit immediate store |
| `Gradation` | `0x300` | explicit immediate store |

Thus Auto and Standard are indistinguishable at this call boundary.  The
mapping beyond that boundary is now also directly recovered: the filter ORs
this word into descriptor `m_ntdColor+0x2c`; `InitNTDCMS` copies it to
`IMAGESET+0x2c`; and `StartLineAlloc` stores its high byte in source `+0x75`.
The result is `0→0`, `0x200→2`, and `0x300→3`.  In the non-null TRC path,
`UpdateScreenTonerTRC` selects `FinenessCMYK{Low,Mid,High}` only for source
byte 2; it selects `NormalCMYK{Low,Mid,High}` for source bytes 0 and 3
(library `0x358f8..0x3592c`).

`TonerMode` is independently recovered: the PPD's Boolean choice is compared
with `"True"` and stored as `_TonerMode` (filter `0x100005f1d..0x100005f2a`),
then passed in `ESI` to every `UpdateScreenTonerTRC` invocation.  Within that
routine, a true mode records an enable flag in its context's screen state.
This proves a per-context toner-save control input, but not its numerical
effect on a decoded plane.

#### Toner-curve path: what is and is not active in the captured jobs

`UpdateScreenTonerTRC(context, tonerMode, trcBytes)` first handles the
single-channel special case.  For a four-channel context and a non-null third
argument, it reads twelve signed bytes as three four-value groups: offsets
`0..3` (Mid), `4..7` (Low), and `8..11` (High).  It then builds per-channel
curve material using either the Normal or Fineness CMYK Low/Mid/High tables
described above.  This is direct control-flow evidence for its table inputs;
it does not prove a named toner order for the four byte lanes.

The ordinary offline capture path supplies `NULL` as that third argument.  At
`0x3582c..0x36003`, the library tests it and takes the `"TRC NULL"` path
instead of reading those twelve bytes.  Since the filter ignores the return
value, the main captures do **not** establish that custom density curves were
installed.  A later device-status branch can call the same routine with a
non-null pointer at `status + 0x54` (filter
`0x10000a56e..0x10000a5bd`), but no retained offline fixture contains or
decodes that status structure.  Therefore the following are intentionally
unknown: the semantic source of those 12 bytes, their relationship to the
PPD's twelve `DLColorDensity{Cyan,Magenta,Yellow,Black}{Low,Mid,High}`
choices, and the effect of `TonerMode=True` on actual coverage.

#### Ordered-screen construction and callback boundary

`StartDither` creates the ordered-dither state after the color state has been
initialized.  Its confirmed inputs are the configured plane count at the
screen object `+0x0c`, `StandardDitherInfo`, `ScreenC`, and `HalftoneTRC0`.
For each numbered plane it allocates a threshold-table area sized from the
dither-info entries, derives table values from `ScreenC` plus the halftone TRC,
and registers `OrderDither` as the callback.  These names and pointer
relationships are direct disassembly facts; table dimensions and the numeric
threshold values have not been extracted from the data section.

`OrderDither` then iterates its numbered planes, obtains a per-plane value
from the screen-state array, compares each converted sample with that plane's
threshold, and sets a bit through that plane's packed-output mask.  Its output
is staged in the per-plane buffer array rooted at `SOURCEINF + 0x98`, after
which the library callback reaches the original filter.  The filter-side
callback splitter copies four packed segments to `one_bitbuffC`,
`one_bitbuffM`, `one_bitbuffY`, and `one_bitbuffK`; its later compression
threads use IDs C=1, M=2, Y=3, K=0.  This proves the callback-to-filter buffer
names and compression IDs, but still does not prove which numbered screen
context populated each segment.

The existing JBIG-KIT-decoded default fixtures independently show asserted
toner bits, top-to-bottom rows, and zero padding.  In the tightly defined
A4/600/RGB/default-`Screen=Auto` uniform-128-gray case, the K-labelled output
buffer has an exact absolute 18x18 ordered screen: a tile trained on shifts
0--2 predicted every bit of held-out shifts 3--4.  That is strong evidence
that the recovered ordered-dither path is active for that output in that mode.
It does **not** establish the screen dimensions, phase, table, or transfer
curve for the other three buffers, nor does it distinguish Auto from Standard.

#### Evidence boundary and next offline comparison

The confirmed chain is: PPD `Screen` and `TonerMode` are parsed by the filter;
four numbered library contexts receive the screen mode and the toner-mode
argument; the library constructs ordered-dither state and produces four packed
callback segments; the filter labels those segments C/M/Y/K before JBIG
compression.  The unproved links are: numbered context to named segment,
per-plane matrix/phase values, descriptor-byte `+0x75` for every PPD screen
choice, and the runtime non-null TRC/status payload.

The focused non-printer test needed to resolve the first two screen questions
is four otherwise identical solid/shifted raster fixtures, one for each PPD
`Screen` choice, decoded per plane and compared at identical device
coordinates.  A separate offline fixture that reaches the retained
device-status branch (or a static decode of its `+0x54` payload) is required
before assigning the PPD density controls to the twelve custom-TRC bytes.
Until then, no experimental or production encoder should claim recovered
per-toner screen or curve equivalence.

### Static resolution: `fillScreen` word, source `+0x75`, and toner-save state

This section separates instruction-level facts from the provisional lane
labels used in the four-context table.  It supersedes the earlier statement
that the descriptor-to-`+0x75` relationship was unknown.

#### Machine-code facts

`fillScreen` returns its result through the stack slot passed by the filter.
Immediately afterward, the filter ORs that 32-bit result into
`m_ntdColor+0x2c` (`dlthm1z` `0x100006c0d..0x100006c13`).  The other three
descriptors are copied from the same initialized descriptor before their own
`InitNTDCMS` calls.  `InitNTDCMS` copies all 0x50 descriptor bytes to
`IMAGESET`; `StartLineAlloc` then executes:

```text
load  EAX, [IMAGESET + 0x2c]
store low byte AL through its local setup path
store high byte AH, [SOURCEINF[context] + 0x75]
```

at library `0x24116..0x24123`.  No semantic interpretation is needed for that
transfer: it proves the following exact setting values in every one of the
four source records.

| PPD `Screen` | Descriptor `+0x2c` value | Source `+0x75` | Direct downstream `UpdateScreenTonerTRC` selection when a non-null TRC pointer is supplied |
| --- | ---: | ---: | --- |
| Auto | `0x00000000` | 0 | `NormalCMYKMid`, `NormalCMYKLow`, `NormalCMYKHigh` |
| Standard | `0x00000000` | 0 | `NormalCMYKMid`, `NormalCMYKLow`, `NormalCMYKHigh` |
| Fineness | `0x00000200` | 2 | `FinenessCMYKMid`, `FinenessCMYKLow`, `FinenessCMYKHigh` |
| Gradation | `0x00000300` | 3 | `NormalCMYKMid`, `NormalCMYKLow`, `NormalCMYKHigh` |

The last column follows the three `cmove` instructions at
`dlthm1zcl.dylib:0x358f8..0x35930`: each changes from a Normal table to its
Fineness counterpart only when `SOURCEINF+0x75 == 2`.  It is a precise table
family result for `UpdateScreenTonerTRC`, not a claim that Gradation has no
effect elsewhere.  `StartScreen` contains separate branches and table symbols
named `Normal*`, `Fineness*`, and `Gradation*`, so a screen-table selection
also occurs later; its exact C1765 RGB/600 route still depends on other source
fields and was not inferred merely from these names.

For the regular offline filter path, all four calls pass a null third argument.
The null test at `0x3582c..0x3582f` therefore jumps to `"TRC NULL"` and
returns `-1` before any of the table-family code above executes.  The filter
does not test that return.  Consequently, the table-family map is a recovered
capability of the library and status-update path, but it is not proof that the
normal offline captures installed a custom curve.

The later status-update path is distinct: after a successful device-status
condition, the filter passes the same `status + 0x54` pointer as argument 3 to
each of the four calls (`0x10000a56e..0x10000a5bd`).  With a non-null pointer
and a four-plane screen object, the library reads signed bytes 0--3 as Mid,
4--7 as Low, and 8--11 as High.  It combines them with the selected
Normal/Fineness table family, generates local 256-entry response material, and
copies that material into the context's screen state.  The value/layout of the
status payload itself is not recovered, so no PPD density-control mapping is
claimed.

`TonerMode` has a narrower, directly proven effect.  The filter compares the
marked PPD text with `"True"`, yielding `_TonerMode` 0 or 1.  In
`UpdateScreenTonerTRC`, only value 1 takes the early enable branch and writes
the 32-bit value `1` to that context's allocated screen-state word `+0x08`
(`0x35769..0x35790`).  The false case makes no compensating write; the state
was allocated by `calloc`, so it remains zero unless another routine changes
it.  Neither branch changes a Normal/Fineness/Gradation table pointer, and the
TRC table-family comparison does not test this Boolean.  A later reader of
the `+0x08` word has not yet been tied to a particular emitted plane, so its
coverage effect remains unknown.

#### Four-context ledger (provisional lane labels)

The following repeats the known facts per context.  “C/M/Y/K” is solely the
agreed statistical working convention `0=C, 1=M, 2=Y, 3=K`; it is **not** a
machine-code proof that a context reaches that named toner buffer.

| Context / provisional lane | Screen value reaching `+0x75` | Normal/Fineness TRC family if status pointer is non-null | Regular offline call's TRC input/output | `TonerMode=True` proven state change |
| --- | ---: | --- | --- | --- |
| 0 / C *(assumption)* | 0, 2, or 3 according to the common PPD mapping above | Normal for 0/3; Fineness for 2 | `NULL` → `TRC NULL`, return `-1`; no custom table generated | context-0 screen state `+0x08 = 1` |
| 1 / M *(assumption)* | same common value | Normal for 0/3; Fineness for 2 | `NULL` → `TRC NULL`, return `-1`; no custom table generated | context-1 screen state `+0x08 = 1` |
| 2 / Y *(assumption)* | same common value | Normal for 0/3; Fineness for 2 | `NULL` → `TRC NULL`, return `-1`; no custom table generated | context-2 screen state `+0x08 = 1` |
| 3 / K *(assumption)* | same common value | Normal for 0/3; Fineness for 2 | `NULL` → `TRC NULL`, return `-1`; no custom table generated | context-3 screen state `+0x08 = 1` |

This demonstrates that the static routine does not choose four different
Normal/Fineness families by context: every context starts from the same
descriptor-derived `+0x75`, and the status branch supplies the same base
pointer to all four calls.  The twelve-byte payload is *internally* treated as
four lanes in each Low/Mid/High group, but assigning its lane positions to
C/M/Y/K depends on the provisional convention and is not recorded as fact.

#### Capture evidence and remaining work

The existing decoded fixtures provide only two relevant observed facts: the
default Auto mode produced the exact absolute 18x18 screen in the K-labelled
buffer for uniform RGB 128, and a Standard fixture had the same fixed HBPL
record fields as Auto.  They do not compare decoded planes at Fineness or
Gradation, and they do not isolate TonerMode coverage.  Thus they neither
validate the table contents above nor contradict the static mapping.

Remaining unknowns are: the exact `StartScreen` branch for C1765 RGB/600 and
each PPD screen value; the four screen matrices, dimensions, and phases; the
meaning and producer of the non-null `status+0x54` 12-byte TRC payload; the
later consumer of screen-state `+0x08`; and the direct context-to-toner link.
The next concrete offline experiment is to render one identical shifted,
known-color Raster page under Auto, Fineness, Standard, and Gradation, decode
all four original JBIG planes, and compare coverage and device-coordinate
phase.  The next static trace is to follow reads of the screen-state `+0x08`
word and the `StartScreen` dispatch conditions for C1765 RGB/600.  Neither
requires modifying the production filter or contacting the printer.

### Static trace: CMYK TRC table bytes and context transformation

This section records the table bytes and their instruction-level flow through
`UpdateScreenTonerTRC`.  “Lane 0=C, 1=M, 2=Y, 3=K” is used only in the last
table as the agreed **provisional** convention.  The original instructions
refer only to numeric lanes 0--3 and do not assign toner names.

#### Confirmed table storage and contents

The six symbols form 1,024-byte (`4 × 256`) signed-byte regions in the
original x86_64 library.  The code indexes a lane-relative table with the
signed status value plus `0x7f`; table addressing is therefore a machine-code
fact, while the semantic name `CMYK` comes only from the exported symbols.

| Table | Virtual address | Static content | Four lane summaries: signed min..max; samples at byte indices 0/63/127/191/255 |
| --- | ---: | --- | --- |
| `NormalCMYKLow` | `0x0a90d0` | initialized 1,024 bytes; SHA-256 `e02af25925b614f7a74fc54976933ce7b630d962a16723fa843459f062992bcd` | 0: −22..28; 25/25/0/−21/28; 1: −31..38; 28/28/0/−31/38; 2: −31..38; 38/38/0/−31/25; 3: −21..25; 25/25/0/−21/0 |
| `NormalCMYKMid` | `0x0aa640` | 1,024-byte zero-filled region | all lanes 0..0; 0/0/0/0/0 |
| `NormalCMYKHigh` | `0x0a94d0` | initialized 1,024 bytes; SHA-256 `274a86106a10ae865a96ac05edbb68f9285e5df698757391bdb26ffd2ad1b55a` | 0: −33..36; 29/29/0/−33/36; 1: −39..36; 36/36/0/−39/36; 2: −36..36; 36/36/0/−36/34; 3: −36..34; 34/34/0/−36/0 |
| `FinenessCMYKLow` | `0x0a98d0` | initialized 1,024 bytes; SHA-256 `fb7afc49c25859a9062ddfc4d831276468571c1635acce6faa7a14b81466a5a7` | 0: −21..38; 34/34/0/−21/38; 1: −26..41; 38/38/0/−26/41; 2: −33..41; 41/41/0/−33/35; 3: −21..35; 35/35/0/−20/0 |
| `FinenessCMYKMid` | `0x0aaa40` | 1,024-byte zero-filled region | all lanes 0..0; 0/0/0/0/0 |
| `FinenessCMYKHigh` | `0x0a9cd0` | initialized 1,024 bytes; SHA-256 `4ee9cc58d7e5c55f11c430625ff94a7873d636539c79df19dff0d5cedc757e16` | 0: −35..38; 38/38/0/−35/36; 1: −34..40; 36/36/0/−34/40; 2: −37..40; 40/40/0/−37/38; 3: −37..38; 38/38/0/−37/0 |

The hashes cover the full 1,024 bytes, not only the sample entries.  They are
provided so an analysis tool can reproduce the exact table material without
mistaking a few samples for the entire curve.  The zero-filled Mid symbols are
in a zero-fill data area; their initial static contents are all zero.

#### Confirmed transformation for a non-null status TRC pointer

For a four-plane source (`SOURCEINF+0x72 == 4`), the routine runs numeric lane
`p=0..3` on **each** invocation, including each of the four context indices.
It selects all three Normal table bases, or all three Fineness bases, once per
invocation according only to source `+0x75==2`.  It then computes addresses
equivalent to:

```text
mid[p]  = byte_add(MidBase[p][ status[p + 0] + 0x7f ],  midAnchor[p])
low[p]  = byte_add(LowBase[p][ status[p + 4] + 0x7f ],  lowAnchor[p])
high[p] = byte_add(HighBase[p][status[p + 8] + 0x7f ], highAnchor[p])
```

Here `byte_add` is the code's 8-bit `addb` operation, before later
interpolation/clamping.  The static anchor bytes, in numeric lane order, are:

| Control point | Anchors for lanes 0/1/2/3 | Instruction basis |
| --- | --- | --- |
| Mid | 150 / 156 / 153 / 135 | initial local bytes at `0x35755` (`0x87999c96`) |
| Low | 51 / 51 / 51 / 51 | initial local bytes at `0x3574b` (`0x33333333`) |
| High | 194 / 199 / 199 / 173 | initial local bytes at `0x3575f` (`0xadc7c7c2`) |

Thus a zero byte in each of the twelve status positions produces those anchor
values, because each table's index-127 entry is zero.  This statement is
about the original arithmetic, not about the printer's resulting coverage.
The routine subsequently linearly fills/clamps 256-entry local mappings from
the Low/Mid/High controls and remaps the allocated per-plane screen buffers
through those mappings (`0x35d03..0x35ffe`).  It writes through the context's
screen-state `+0x18` pointer array; the disassembly establishes that this is
per-context state, but does not give a toner name to its numeric subarrays.

The status pointer is the only source of variable curve input recovered in
this routine.  In the usual offline CUPS path it is null, so the function
returns on the `TRC NULL` branch before reading a table or writing the
per-plane remapping.  On the later device-status path, the same `status+0x54`
base is passed to all four context calls.  Therefore, absent an unrecovered
context-specific mutation elsewhere, the code starts all four contexts from
the same 12 input bytes and the same table family; context index alone does
not select a separate Normal/Fineness table.

#### TonerMode: proven boundary

`TonerMode=True` executes before the null-pointer check and writes `1` to the
current context's screen-state word `+0x08`.  False skips that write, leaving
the calloc-established zero.  The table-base selection, status-byte indexing,
anchor values, interpolation loop, and screen-buffer remapping contain no
branch on that word or on the TonerMode argument after the initial write.
No reader of this word has yet been statically connected to a later emitted
callback/JBIG plane, so a changed printable output is **not** proven.  The
existing fixture set contains both ordinary/default jobs and a `TonerMode=True`
run, but it does not provide an otherwise-identical decoded-plane pair; it
cannot establish a coverage effect.

#### Context ledger (with provisional labels)

| Context index / provisional label | Directly proven curve work when status pointer is non-null | What depends on the convention |
| --- | --- | --- |
| 0 / C *(provisional)* | applies numeric table lanes 0--3 and all 12 status bytes; writes its own state `+0x18` mappings | calling this context “C” |
| 1 / M *(provisional)* | identical numeric table-lane and status-byte loop, in context-1 state | calling this context “M” |
| 2 / Y *(provisional)* | identical numeric table-lane and status-byte loop, in context-2 state | calling this context “Y” |
| 3 / K *(provisional)* | identical numeric table-lane and status-byte loop, in context-3 state | calling this context “K” |

The next unresolved point is the producer/meaning of `status+0x54` and the
first downstream reader of screen-state word `+0x08`.  A focused static trace
of `DecodStatusFromDeviceID` into that status structure, followed by a trace
from the state flag into the selected screening callback, would establish
whether toner-save modifies the 12 input bytes, a later screen mode, or only
an otherwise-unused state marker.  A paired offline capture with only
`TonerMode` toggled and decoded planes would then test that recovered path
without contacting the printer.

### Final table-to-screen-buffer write path

The final part of `UpdateScreenTonerTRC` has now been traced through its
per-context state write.  This supplies a stronger result than simply naming
the state `+0x18` pointer array: it establishes the numeric curve-map to
screen-buffer mapping and the byte arithmetic.  It does **not** attach toner
names to those numeric buffers.

#### Directly proven data flow

After deriving the Low/Mid/High controls from the selected Normal/Fineness
static tables and the 12-byte non-null input, the routine creates four local
256-byte maps.  For each map it starts from the identity sequence 0--255,
piecewise linearly replaces the Low-to-Mid and Mid-to-High spans, and clamps
each generated byte to `[0,255]` (`0x35d03..0x35ecb`).  The endpoints and
special handling when anchors are out of order are instruction-visible; no
assumption about printer colour behavior is required.

It then loops over each output screen-buffer index `q` in the current
context's `state+0x18` pointer array.  In the four-channel source case
(`SOURCEINF+0x72 == 4`), the instructions derive:

| Destination screen-buffer index `q` | Source screen-buffer index | Local 256-byte curve-map index used |
| ---: | ---: | ---: |
| 0 | 0 | 2 |
| 1 | 1 | 1 |
| 2 | 2 | 0 |
| 3 | 3 | 3 |

For every source byte `v` in the selected source screen buffer, it loads
`curve[mapIndex][v]` and writes the clamped expression
`clamp(2*v - curve[mapIndex][v], 0, 255)` to the same-numbered destination
buffer (`0x35f69..0x35fa3`).  The loop bounds come from the per-buffer
dimensions at state `+0x10`; the buffer pointers originate at state `+0x18`.
Thus, for a four-channel source, the routine rewrites each context's four
allocated screen buffers in place using a numeric curve order `[2,1,0,3]`.

A later screen callback reads that same context's `+0x18` pointer array as
threshold data before comparing converted samples and adding output bits
(for example the screen-callback path around `0x39187..0x3937f`).  This
confirms that the rewritten bytes reach the screening stage, rather than
being a disconnected diagnostic buffer.  The callback eventually enters the
filter's packed callback buffers, but this trace does not prove which numeric
screen buffer corresponds to C, M, Y, or K.

#### Interpretation boundary and offline evidence

The numeric `[2,1,0,3]` curve-to-screen-buffer order is independently the
same ordering that led the earlier statistical study to prefer provisional
`0=C, 1=M, 2=Y, 3=K`.  That agreement is useful corroboration, but it remains
an inference: the table/map instructions contain no toner names, and the
callback-to-JBIG trace has not directly joined a numbered source buffer to a
named toner plane.  The recovered original capture fixtures therefore remain
evidence only for their decoded named-plane patterns, not proof of a numeric
table-lane name.

The standard offline CUPS captures cannot observe this particular table path:
they use the routine's null-input branch, which returns before the local maps
or `state+0x18` rewrites are created.  They do establish that the later
screening path is active in the default mode (the exact K-labelled 18x18
pattern), but they cannot test status-driven Normal/Fineness adjustments.

The next unresolved point is to recover a non-null `status+0x54` payload and
tie it to a capture, or to execute the original filter offline with an
equivalent status fixture if its device-status decoder can be safely isolated.
That would permit a byte-for-byte prediction of the modified screen-buffer
thresholds and an offline decoded-plane comparison.  Until then, the table
content and transformation are static facts; any claimed toner-specific
coverage effect would be premature.

### Static crosswalk: numeric screen buffers to HBPL JBIG IDs

This trace starts with the numeric screen-buffer array, rather than with a
toner-table name.  It establishes the complete index-preserving path for the
four-channel `ScreenBit2CMYK` callback and then separates that fact from the
still-unresolved question of whether this is the callback selected in every
C1765 configuration.

#### Confirmed instruction-level path

`ScreenBit2CMYK` first obtains the current context's screen-state object at
`SOURCEINF + context*0x1e0 + 0x120`.  It loads the screen-buffer pointer
vector from `screenState+0x18` at dylib `0x3947a..0x39486`.  Its four entries
are used as four independent threshold-data bases; the same routine obtains
the four sample inputs from `SOURCEINF+0x98` and obtains the four packed
output-segment pointers from the line-allocation object at
`SOURCEINF+0xf8+0x30` (`0x39522..0x3955d`).  The pixel loop reads and updates
the entries in matching numeric order.  In particular, its output stores are
through the saved pointers from `+0x30`, `+0x38`, `+0x40`, and `+0x48`, while
the four respective input/threshold paths remain separately indexed
(`0x39674..0x39787`).  No channel-name-bearing operation occurs in this
routine.

Before that loop, `ScreenBit2CMYK` clears the contiguous packed destination at
line-allocation `+0x28` (`0x3944f..0x3945b`).  The four `+0x30` vector entries
therefore designate four segments within the exact object later delivered to
the filter.  `BitToDevice` calls the filter callback at source `+0x128`, then
copies that `+0x28` packed object to the returned address
(`0x24dac..0x24dc9`).  The original filter's four callbacks are trivial:
`LockBuffer`, `LockBuffer1`, `LockBuffer2`, and `LockBuffer3` return
`one_bitlinebuff0`, `1`, `2`, and `3`, respectively
(`dlthm1z 0x3630..0x366b`).  Thus the library does not relabel or reorder the
four segments while handing one completed packed line to a filter callback.

For color output, each corresponding `dupUnlockBuffer*` function splits that
line with the same fixed offsets.  With `B = ceil(FWPaperWidthInPixel/8)`, the
code copies `2B` bytes from offsets `0`, `2B`, `4B`, and `6B` into the four
filter destinations.  The unnumbered callback shows this directly at
`dlthm1z 0xe7d9..0xe8d2`; numbered callbacks repeat the same offset sequence
(for example `0xe50f..0xe5ea` and `0xe1c0..0xe29b`).  Finally the four
compression wrappers pass those destinations to `JBIGCompress`:
`one_bitbuffC` with ID 1 (`0x3ca7..0x3cbd`), `one_bitbuffM` with ID 2
(`0x3c57..0x3c6d`), `one_bitbuffY` with ID 3 (`0x3c07..0x3c1d`), and
`one_bitbuffK` with ID 0 (`0x3cf7..0x3d0a`).

#### Numeric crosswalk (confirmed for `ScreenBit2CMYK`)

| Numeric screen buffer | Curve-map lane when the non-null TRC path runs | Library packed callback segment | Filter destination symbol | `JBIGCompress` ID | What is actually proven |
| ---: | ---: | ---: | --- | ---: | --- |
| 0 | 2 | offset `0` | `one_bitbuffC` | 1 | screen vector entry 0 feeds packed segment 0; filter routes that segment to the symbol and ID shown. |
| 1 | 1 | offset `2B` | `one_bitbuffM` | 2 | screen vector entry 1 feeds packed segment 1; filter routes that segment to the symbol and ID shown. |
| 2 | 0 | offset `4B` | `one_bitbuffY` | 3 | screen vector entry 2 feeds packed segment 2; filter routes that segment to the symbol and ID shown. |
| 3 | 3 | offset `6B` | `one_bitbuffK` | 0 | screen vector entry 3 feeds packed segment 3; filter routes that segment to the symbol and ID shown. |

The curve-map column is the independently recovered `[2,1,0,3]` order from
`UpdateScreenTonerTRC`; it only applies when that routine receives non-null
status/TRC input.  The destination-symbol spellings are useful filter
implementation identifiers, but **not** proof of toner semantics.  Under the
agreed provisional convention they correspond to C/M/Y/K, respectively; this
document does not elevate that convention to a static fact.

#### Remaining static boundary

The index crosswalk above is proven only along the `ScreenBit2CMYK` function
body.  `StartScreen` contains multiple screening callback choices, and this
pass has not traced the C1765 default selector all the way to a unique
`ScreenBit2CMYK` registration for every raster/PPD combination.  Consequently
the mapping is sufficient to show exactly what the numeric buffers mean *if
this four-channel callback is selected*, but it is not yet a universal claim
for every original-driver path.  The next static task is to follow the
C1765/RGB source settings through `StartScreen` to the function-pointer write
at `SOURCEINF+0x140`; a controlled offline capture can then verify that the
observed callback configuration uses this path.  Production code remains
fail-closed and unchanged.

### Offline implementation boundary: packed callback segments to JBIG planes

#### Smallest confirmed end-to-end stage

The smallest useful implementation is **not** CUPS Raster conversion and is
**not** a complete HBPL writer.  It is an analysis-only
`packed-callback-frame → four JBIG1/T.82 plane files` harness.  Its input is
already-screened, one-bit data in the exact segment order the original filter
splits.  Its output is four independently decodable JBIG streams annotated
with the original filter's numeric IDs.  This stage is completely downstream
of the unresolved RGB conversion, toner curves, ordered-screen selection,
PJL/page records, and `ESC PE<` behavior.

For the measured A4/600 geometry, set `W = 5120`, `H = 6828`, and
`B = ceil(W/8) = 640`.  A single canonical callback frame is exactly `8B =
5120` bytes, laid out as four `2B = 1280`-byte, MSB-first packed segments:

```
bytes [0, 1280)       numeric screen-buffer/segment 0
bytes [1280, 2560)    numeric screen-buffer/segment 1
bytes [2560, 3840)    numeric screen-buffer/segment 2
bytes [3840, 5120)    numeric screen-buffer/segment 3
```

The harness accepts exactly `H` such frames, de-interleaves each segment into
one `10240 × 6828` 1-bit image (row stride `1280` bytes), and preserves every
input bit, including zero padding.  The doubled 10,240-pixel width is not an
inference: it is the width passed by the original `JBIGThread*` wrappers
(`FWPaperWidthInPixel * 2`) and is independently the decoded Dell BIH width.
The harness must reject short frames, extra frames, a nonzero/unknown geometry
selection, or a stride other than 1280 in this narrow mode; it must not invent
any RGB-to-screen or named-toner interpretation.

| Numeric segment | Verified output mapping | Harness output |
| ---: | --- | --- |
| 0 | filter stores it in `one_bitbuffC`, then calls `JBIGCompress(..., ID=1)` | `plane-id-1.jbg` |
| 1 | filter stores it in `one_bitbuffM`, then calls `JBIGCompress(..., ID=2)` | `plane-id-2.jbg` |
| 2 | filter stores it in `one_bitbuffY`, then calls `JBIGCompress(..., ID=3)` | `plane-id-3.jbg` |
| 3 | filter stores it in `one_bitbuffK`, then calls `JBIGCompress(..., ID=0)` | `plane-id-0.jbg` |

The symbols in this table are routing labels from the original filter only.
They are not evidence that numeric segment 0, 1, 2, or 3 has a particular
toner meaning.  The existing provisional C/M/Y/K convention must stay out of
the harness API and its expected-output assertions.

For diagnostic encoding only, the established native ARM64 JBIG-KIT command is
`pbmtojbg -q -d 0 -s 128 -m 0 -o 0 -p 64`.  It produces the independently
validated BIH values `XD=10240`, `YD=6828`, `DL=0`, `D=0`, `P=1`, `L0=128`,
`MX=MY=0`, order 0, and options 64 (`LRLTWO`).  The expected result is a
valid, decodable stream per numeric ID, **not** byte-for-byte equality with
Dell's adaptive compressed payload.  JBIG-KIT remains GPL-2.0-or-later and
must be invoked only by a local analysis tool, never linked into the
production filter or packaged for distribution without an explicit licensing
decision.

#### Offline validation plan and retained-capture comparison

1. Decode each original captured payload with `jbgtopbm` and retain its full
   PBM pixel bytes.  The retained A4/600 captures already provide four such
   `10240 × 6828` planes with asserted-bit polarity, top-to-bottom rows, and
   zero padding verified.
2. Form a synthetic canonical callback fixture by placing the decoded original
   plane bytes in numeric order: original ID 1 into segment 0, ID 2 into
   segment 1, ID 3 into segment 2, and ID 0 into segment 3; interleave the
   four 1280-byte rows into each 5120-byte callback frame.
3. Run the new harness.  De-interleave its pre-encode bitmaps and compare all
   four byte arrays with the original decoded PBMs.  This validates the
   numeric segment/ID crosswalk, frame offsets, row order, packing, and
   padding without relying on a color name.
4. Encode the four PBMs, decode them again with `jbgtopbm`, and require an
   exact byte comparison over all `1280 × 6828` bytes per plane.  Also inspect
   the BIH values above.  Compressed length and payload bytes may differ from
   Dell's original capture and must be reported, not treated as a failure.
5. Repeat with an all-zero fixture plus a fixture whose four numeric segments
   have distinct sparse bit patterns.  The latter detects any accidental
   segment swap even when a retained color page has near-empty planes.

This is a meaningful comparison against existing captures: it verifies that
the original captured plane bits can be reconstructed exactly through the
confirmed segment wire layout.  It does **not** compare a generated complete
HBPL job, and therefore makes no printer-acceptance claim.  The current
`build-hbpl-test-candidate.mjs` intentionally remains a separate historical
whole-stream experiment; its JP/PS/PE choices are outside this narrower
validation boundary and must not be reused as validation for it.

#### What remains outside the boundary

| Unresolved question | Effect on the packed-segment/JBIG harness | Effect on a faithful CUPS-Raster-to-printer prototype |
| --- | --- | --- |
| Which `StartScreen` branch installs `ScreenBit2CMYK` for each C1765 source/PPD mode | Does not block: the harness declares its input as already-screened segments. | Blocks: without the callback selector, a reimplementation cannot claim to use the original screen routine for arbitrary jobs. |
| Exact library callback scheduling and assignment of filter callback buffer 0/1/2/3 | Does not block canonical frame de-interleaving: every `dupUnlockBuffer*` uses the same four segment offsets. | Blocks a byte-faithful library/callback ABI clone until line/chunk cadence is recovered. |
| RGB/LUT/UCR conversion, numeric converter-lane meaning, and per-plane ordered-screen phase | Does not block: no RGB samples are accepted. | Blocks faithful color reproduction and makes toner labels unsupported. |
| Non-null device-status/TRC payload and its `[2,1,0,3]` curve modification | Does not block: fixtures are already screened and the harness only records the numeric mapping. | Blocks reproduction of status-dependent screening/toner-save behavior. |
| Dell-specific compressed-byte behavior and JBIG-KIT distribution terms | Does not block decode/round-trip diagnostics, provided the tool stays local and GPL-separated. | Blocks a distributable ARM64 encoder choice; printer acceptance of an alternative encoder is also unproven. |
| JP/PS option coverage and variable `ESC PE<` fields | Does not block: no HBPL record is emitted. | Blocks a complete safe printer stream outside the previously measured test cases. |

Accordingly, this stage can be implemented and validated now as an isolated
offline diagnostic.  Everything upstream may remain behind the production
filter's existing fail-closed boundary.  The selector and library-call-path
questions only become blockers when a future task proposes accepting CUPS
Raster or replacing the original filter's callback pipeline; they do not
justify weakening that boundary now.

### Implemented offline packed-callback/JBIG diagnostic

`app/scripts/packed-callback-jbig-diagnostic.mjs` implements the narrow
diagnostic boundary above.  It is a standalone Node script; it is not listed
in `Package.swift`, is not called by either CUPS filter, has no CUPS/backend or
network code, and never writes an HBPL stream.  It reads only retained decoded
PBMs and original JBIG payloads from a supplied fixture directory, reconstructs
the canonical callback frames, then uses local ARM64 JBIG-KIT solely to
validate a decode/encode round trip.

Run it against a retained fixture with:

```sh
cd app
node scripts/packed-callback-jbig-diagnostic.mjs \
  --fixture /private/tmp/dell-hbpl-lut-study.cEmboe/cyan-hold
```

The optional `--output-dir /absolute/new/directory` preserves the reconstructed
`callback-frames.bin`, one PBM/JBIG/decoded-PBM set per numeric segment, and
`report.json`.  The script refuses to overwrite an existing output directory.
Without that option it uses a newly-created local temporary directory.  Its
only external executables are `/opt/homebrew/bin/pbmtojbg` and `jbgtopbm` (or
the corresponding explicit `JBIG_PBMTOJBG`/`JBIG_JBGTOPBM` environment
overrides); both remain GPL-2.0-or-later analysis dependencies.

#### Retained-capture result

The command above completed offline against the retained `cyan-hold` capture.
For every numeric segment, reconstructed pixels compared byte-for-byte with
the retained decoded source and the generated JBIG stream decoded back to the
same pixels with zero differing bytes.  These comparisons cover all
`1280 × 6828 = 8,739,840` bytes per segment, including the preserved padding.

| Numeric segment → JBIG ID | Original JBIG bytes | Generated JBIG bytes | Pixel reconstruction differences | Generated-decode differences | Compressed-byte differences | First compressed-byte difference |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 0 → 1 | 837,962 | 827,290 | 0 | 0 | 830,059 | 23 |
| 1 → 2 | 1,054,597 | 1,044,024 | 0 | 0 | 1,043,075 | 23 |
| 2 → 3 | 246,049 | 224,777 | 0 | 0 | 244,069 | 23 |
| 3 → 0 | 468,855 | 460,359 | 0 | 0 | 463,783 | 23 |

The script also requires the generated BIH to report the confirmed
`10240×6828`, `DL=0`, `D=0`, `P=1`, `L0=128`, `MX=MY=0`, order 0, and
`LRLTWO` options.  The differing compressed bytes beginning at offset 23 are
expected for the independently valid adaptive encoder; they are reported as
data, not accepted as Dell byte equivalence.  The frame/segment fixture and
the ID table use numeric identifiers only.  The retained file letters and
filter variable names are not used to assign toner meaning.

Limits: this validates only the confirmed callback-frame segment boundaries,
numeric routing, packing, and diagnostic JBIG compatibility.  It cannot prove
that the printer accepts the alternative encoder, establish the selected
library screening callback, recover RGB-to-screen behavior, or make an HBPL
page record/end record safe.  Those unresolved parts remain outside the
harness and behind the unchanged production filter's fail-closed boundary.

### Retained-capture JBIG coding-parameter audit

The diagnostic now independently decodes both sides of every comparison: it
uses `pbmtojbg` only to create the diagnostic stream and invokes the separate
`jbgtopbm` executable on (a) the retained original Dell JBIG stream and (b)
the newly generated JBIG stream.  The decoder verifies both streams' BIH
fields before producing PBM output.  This is an independent encoder/decoder
execution path, but not an independently authored decoder implementation:
both programs are JBIG-KIT 2.2.  The environment has no second installed
JBIG1/T.82 decoder (`jbig2dec` is JBIG2/T.88 and was not used).  That
limitation is recorded rather than treating a JBIG2 decoder as validation.

The full retained `/private/tmp/dell-hbpl-lut-study.cEmboe` fixture set has 14
captures (`blue`, `cyan`, `gray`, `green`, `magenta`, `red`, and `yellow`, each
with `train` and `hold` variants), for 56 original plane streams.  Each capture
was passed to `packed-callback-jbig-diagnostic.mjs`.  For all 56 pairs the
decoder reported identical coding parameters:

| Field | Original Dell stream | Diagnostic stream |
| --- | ---: | ---: |
| `XD`, `YD` | 10,240, 6,828 | 10,240, 6,828 |
| `DL`, `D`, `P` | 0, 0, 1 | 0, 0, 1 |
| `L0`, `MX`, `MY` | 128, 0, 0 | 128, 0, 0 |
| Order, options, stripe count | 0, `LRLTWO`/64, 54 | 0, `LRLTWO`/64, 54 |

For every retained plane, the newly decoded original stream matched its
retained PBM byte-for-byte, and the newly decoded diagnostic stream matched
the same PBM byte-for-byte.  That is 56 successful full-plane comparisons of
8,739,840 bytes each.  The plane/order statement remains numeric: each
fixture was constructed and checked with the proven routing
`segment 0→ID 1`, `1→2`, `2→3`, and `3→0`.  A single-plane JBIG BIH does not
carry a C/M/Y/K semantic label, so neither the decoder results nor this audit
assign toner names to those indices.

All original/diagnostic compressed payload pairs differ after offset 23 while
their reported BIH values and decoded pixels agree.  For example, the
`cyan-hold` sizes were 837,962/827,290 (ID 1), 1,054,597/1,044,024 (ID 2),
246,049/224,777 (ID 3), and 468,855/460,359 bytes (ID 0), with first differing
byte 23 in each pair.  Across the full set, some diagnostic streams are
shorter and some longer.  This is consistent with valid JBIG arithmetic coding
choosing different adaptive coding decisions after the shared initial control
bytes; it is not evidence of changed dimensions, plane bits, or plane order.
The retained evidence does not establish byte-for-byte Dell encoder
equivalence.

Most importantly, valid decoding and matching BIH/pixels do **not** establish
printer compatibility.  No diagnostic JBIG stream was transmitted in this
audit, and offline decoding cannot determine whether the printer accepts all
legal T.82 coding decisions made by a different encoder.  It therefore cannot
clear a printer-safe prototype gate.

#### License and prototype gate

JBIG-KIT 2.2, including `pbmtojbg` and `jbgtopbm`, is GPL-2.0-or-later.  It
remains outside SwiftPM targets, the production filter, installer, and package
payload.  Linking it into or redistributing it with a distributable driver
would require an explicit GPL-compliance decision; until then it is
incompatible with the current proprietary-driver packaging assumptions.  A
replacement encoder must have terms approved for the intended distribution and
must repeat this header/decoded-pixel matrix before it can replace the
diagnostic tool.

Before any printer-safe prototype can use this encoder or a replacement, all
of the following remain required: (1) an approved distribution/license
decision or a suitable replacement encoder; (2) an explicitly approved,
isolated printer-acceptance test for its alternate compressed output; (3) a
complete proven HBPL stream for the supported mode, including the unresolved
`ESC PE<` bytes and page-record limits; and (4) if the prototype accepts CUPS
Raster rather than pre-screened callback frames, recovery of the library
selector, RGB/LUT/UCR path, and screen/callback scheduling.  Until those
separate gates are satisfied, this diagnostic provides offline evidence only
and the production filter must remain fail-closed.

### Distribution-suitable JBIG encoder inventory

This inventory is intentionally limited to the project and local machine; no
new dependency was downloaded.  No locally installed encoder is currently
suitable for the intended distributable driver.  The result is based on the
installed formula/license metadata and files, rather than inferring a license
from a library name.

| Candidate | Local ARM64 evidence | Local license evidence | T.82/raw-HBPL suitability | Result |
| --- | --- | --- | --- | --- |
| JBIG-KIT 2.2: `pbmtojbg`, `libjbig.a` | `/opt/homebrew/bin/pbmtojbg` is a Mach-O arm64 executable; `libjbig.a` is installed. | Homebrew formula records `GPL-2.0-or-later`; the installed `COPYING` is GPL version 2 text. | Exact diagnostic match for the recovered BIH/coding parameters and 56-plane decoded-pixel matrix. It writes raw JBIG1/T.82 BIEs. | Technically capable, but **analysis-only** unless the project explicitly elects GPL-compliant distribution. Not eligible for the present driver package. |
| JBIG2 encoder 0.32: `jbig2`, `libjbig2enc.dylib` | Both are Mach-O arm64. | Local formula records `Apache-2.0`. | Its own help describes symbol/generic-region JBIG2 output; it is not JBIG1/T.82 and cannot produce the recovered Dell BIEs. | License-compatible but format-incompatible; reject. |
| JBIG2 decoder 0.20: `jbig2dec`, `libjbig2dec.dylib` | Mach-O arm64, decoder only. | Local formula records `AGPL-3.0-or-later`. | Its help accepts `.jbig2` streams, not T.82; it has no encoder path. | Reject on format, capability, and license. |
| Homebrew libtiff 4.7.2 | `libtiff.dylib` is ARM64. | Local formula records the `libtiff` license. | `tiffcp -c` does not list JBIG; `otool -L` has no `libjbig` dependency. Its installed manual says its optional JBIG codec requires JBIG-KIT, and a TIFF wrapper would not itself provide the raw recovered BIE interface. | Not built with a usable JBIG codec; rebuilding it would reintroduce the GPL JBIG-KIT dependency and still be the wrong abstraction. |
| macOS system libraries / project dependencies | No system `libjbig` or T.82 encoder was found; production sources contain no encoder dependency. | No applicable candidate. | No raw T.82 encoding API found. | No candidate. |
| Original Dell x86_64 filter/library | x86_64 only; not an ARM64 library. | Proprietary Dell artifact; no redistribution or source license was found in the project. | Demonstrates Dell behavior only. | Not a porting/distribution candidate. |

The 56-plane harness is the capability comparison for the only technically
relevant local encoder, JBIG-KIT: every generated stream has the same decoded
dimensions and BIH values as its Dell counterpart and exactly the same decoded
pixels, but its adaptive payload differs beginning at byte offset 23.  No
license-compatible local candidate can be run against that matrix because the
other installed encoders are JBIG2 rather than T.82.

#### Clean replacement path if GPL is not adopted

The clean path is a new, isolated ARM64 JBIG1/T.82 encoder implementation (or
a separately obtained permissively/commercially licensed one after legal
review), not a translation or extraction of JBIG-KIT or the Dell binary.  Its
implementation scope should be limited initially to the recovered one-plane
profile: MSB-first `10240×6828` bitmaps, `DL=0`, `D=0`, `P=1`, `L0=128`,
`MX=MY=0`, order 0, options 64/`LRLTWO`, and 54 stripes.  It must expose only
the numeric segment-to-ID interface (`0→1`, `1→2`, `2→3`, `3→0`), not a
toner-named or CUPS-Raster interface.

Before it can be considered for packaging, the replacement needs: a
specification/license review for the implementation source; deterministic
unit tests; malformed-input and bounds tests; an independent T.82 decoder
obtained under acceptable terms; exact decoded-pixel and BIH comparisons for
all 56 retained planes; the existing callback-frame packing test; and a
repeatable output policy.  Byte-identical Dell payloads are not currently a
requirement because the proven JBIG parameters permit adaptive differences,
but any claimed compatibility must be backed by a separately approved printer
acceptance test.

Even after an acceptable encoder exists, it does not make a printer-safe
driver on its own: the HBPL end-page record/page-record limits and the
upstream selector/color/screen path remain separate gates.  Therefore neither
this inventory nor the clean replacement plan changes the production filter
or authorizes a print job.

### Clean-room ARM64 encoder request: current validation blocker

The normative source for a clean implementation is publicly available from
the ITU as Recommendation T.82 (03/93), with Technical Corrigenda 1 and 2;
the official index identifies it as the progressive bi-level compression
recommendation and offers the base PDF as a free download.  That establishes a
standards provenance for a future implementation, but it is not permission to
copy JBIG-KIT or Dell source.  No JBIG-KIT source was used or copied into this
project.

An encoder has **not** been added in this pass.  Implementing a production
claiming arithmetic encoder from the standard while the only local T.82
decoder is JBIG-KIT would not satisfy the requested independent-decoder
validation: `pbmtojbg` and `jbgtopbm` are distinct executables but the same
GPL codebase.  The other locally installed decoder, `jbig2dec`, explicitly
accepts JBIG2 streams and is not a T.82 decoder.  A header-only or fixture
replay implementation would likewise not be an encoder and has deliberately
not been presented as one.

The exact next clean-room implementation sequence is therefore: obtain and
record a separately implemented, license-reviewed T.82 decoder; implement
the recovered one-plane profile solely from the T.82 text and locally written
tests; compare every generated plane with that independent decoder and the
existing 56-plane matrix; then retain JBIG-KIT only as a separate diagnostic
cross-check.  The required profile is already documented above: 10,240×6,828
MSB-first, `DL=0`, `D=0`, `P=1`, `L0=128`, `MX=MY=0`, order 0, options
`LRLTWO`/64, and 54 stripes.  This keeps the clean-room encoder isolated from
the production filter until licensing, complete HBPL framing, and an approved
printer-acceptance test are separately resolved.

### Original Dell binary JBIG1/T.82 decoder audit (static, offline)

Scope is every Mach-O retained under `Originals/` plus the installed original C1765 print/fax filters, their two Dell colour libraries, and the four Dell PDE executables. This is a read-only audit; it did not run a filter, invoke a backend, or add a dependency. All eleven Mach-Os are **x86_64-only**. A decoder candidate would need a path that accepts an encoded BIE/byte stream, performs JBIG input/arithmetic decoding, and produces bitmap lines or pixels; a symbol containing “decode” alone is not sufficient.

| File | SHA-256 | JBIG/T.82 evidence and caller/data flow | Classification | Offline decoder available? |
| --- | --- | --- | --- | --- |
| `/usr/libexec/cups/filter/dlthm1z` | `135d4b7e4124dd62048a9013153f18c75d614696236818438e8214d6b082f2b3` | Statically linked `jbfEncode*` family only. `JBIGCompress` at `0x100003a30` creates an encoder (`jbfEncodeInitWithVersion`), sets image/one plane/stripe/order/options, writes a header, feeds raw bitmap lines to `jbfEncodeLine`, then ends it. Its four callers pass screened buffers to the encoder and route resulting bytes into HBPL output buffers. No `jbfDecode*` API, JBIG input handler, or encoded-input-to-pixel path was found. | Confirmed T.82 **encoder**, not decoder. | No. It can run offline only as a CUPS-Raster → HBPL/JBIG encoder through `cupsfilter`; it has no decoder entry point for a retained BIE. |
| `/usr/libexec/cups/filter/dltfm1z` | `403771a2892a775d08d6c7b98b07af6e8105f31893df94ffd2b975276345f1ea` | `JBIGCompress` at `0x100001bb4` has the same encode-only sequence: init, image-size, one-plane, stripe/order/options setters, output handler, header/start, raw-line `jbfEncodeLine`, and end. Its callback appends encoder bytes to fax colour buffers. No JBIG decode API or reverse byte-stream path was found. | Confirmed T.82 **encoder**, not decoder. | No generic decoder entry point. It is a fax-filter encoder, not a retained-stream decoder. |
| `/Library/Printers/Dell/lib/dlthm1zcl.dylib` | `6756d993c902979381d875cf92a18b1f4e1d2947d4e1c7f2422239f3068ee82b` | No `jbf`, `jbig`, `T.82`, or BIH symbol/string; no JBIG-linked dependency. Existing static trace shows it emits screened callback data upstream of `dlthm1z`, whose caller then invokes `JBIGCompress`. | Colour/screen producer upstream of encoder; no decoder evidence. | No. |
| `/Library/Printers/Dell/lib/dltfm1zcl.dylib` | `c2cb1835e2d019f47da9f5a10227aa9283955c317b588dd2782b443c19a554a5` | No JBIG symbols/strings/dependency and no caller path accepting a BIE. | No JBIG codec evidence. | No. |
| `Originals/scanner/.../Dell C1765 MFP Scanner (ICA)` | `8af63105ff6bbde081e388b3fe4ec90a69e61c7244501327d5d03e1f9f0942b1` | No JBIG symbols/strings/dependency. | No JBIG codec evidence. | No. |
| `Originals/scanner/.../SWLLD.dylib` | `1df52b12cc2b8b9275a93de0495be38fb309f6c5359717f2c6464ffba15b02cd` | Its `Decode` exports parse scanner-protocol request/response objects (`C*Req`/`C*Rsp`), not JBIG: no JBIG symbol/string/dependency or BIE-to-bitmap data flow. | Scanner protocol decoding only; no JBIG decoder evidence. | No. |
| `Originals/scanner/.../dltsm1zcl.dylib` | `f8db66bdd19fcf9842f908cc3924b8d85ce2e4021dc0aa1feea077c2985c6fc9` | No JBIG symbols/strings/dependency. | No JBIG codec evidence. | No. |
| `/Library/Printers/Dell/PDEs/.../DellC1765nf` | `51f8365323a18ed6b23a8aff7c07cebf690d0bcd7f159b384cf914a0a0aa382f` | No JBIG symbols/strings/dependency. | Print-dialog component; no JBIG codec evidence. | No. |
| `/Library/Printers/Dell/PDEs/.../DellC1765nfFax` | `412ce3dd70ae8ece35a65daedf9ffd8e1b708810f11b32c4b13ca1862e036310` | Its `decode*` Objective-C methods parse address-book/RIFF/device-format records, not JBIG; no JBIG API/string/dependency or bitmap decoder flow. | Fax-dialog data parsing only; no JBIG decoder evidence. | No. |
| `/Library/Printers/Dell/PDEs/.../DellC1765nfw` | `70cfad7980377def49bd054f4e5dafa13ba0c67ca217a3be194bc7fe876f430b` | No JBIG symbols/strings/dependency. | Print-dialog component; no JBIG codec evidence. | No. |
| `/Library/Printers/Dell/PDEs/.../DellC1765nfwFax` | `c9822733c5b43a2837ce33e6c6a2b21fcb9f6faa24ac3f197eb1af4d1648ff8e` | Same non-JBIG address-book/RIFF `decode*` methods as `nfFax`; no JBIG input-to-pixel path. | Fax-dialog data parsing only; no JBIG decoder evidence. | No. |

The positive evidence is the two compressor callers, not their names: both take raw screened one-bit rows and only send emitted bytes to per-plane output callbacks. Conversely, the full symbol/string/dependency inventory found no `jbfDecode*` API and no path from an encoded Dell payload to an image buffer. That establishes the available original-code paths inspected here as encode-only; it does not claim a stripped, unreachable decoder can be ruled out by a name scan alone.

No decoder from this Dell set is suitable to invoke offline on retained streams. The binaries are proprietary Dell x86_64 artifacts with no source or redistribution license found in the retained set, so they are neither an ARM64 dependency nor a distribution option. `dlthm1zcl.dylib` also depends on the non-retained proprietary `ntdcmsmac` library. JBIG-KIT remains a separate GPL-2.0-or-later analysis tool, not a Dell component or production dependency; this audit changes none of the fail-closed filter or package decisions.

### Clean-room encoder validation boundary (reassessed)

The test-only `/opt/homebrew/bin/jbgtopbm` decoder is an acceptable oracle for a separately authored encoder: it is a separate executable, is not linked into the diagnostic target, and a clean-room implementation must neither invoke `pbmtojbg` nor copy, link, bundle, or ship JBIG-KIT code or data. Its GPL-2.0-or-later terms remain confined to the local development tool provided it is not distributed with the driver or used by a shipped execution path. The decoder establishes decoded dimensions and bits; it cannot establish Dell printer acceptance.

The authoritative implementation source is [ITU-T T.82 (03/93), clauses 6.2, 6.7, and 6.8, Table 24, and clause 7](https://www.itu.int/rec/T-REC-T.82-199303-I), including its corrections. For the recovered Dell profile the implementation must emit a 20-octet BIH followed by 54 protected stripe entities for `DL=0`, `D=0`, `P=1`, `10240×6828`, `L0=128`, `MX=MY=0`, order 0, and options `0x40`; it must implement the two-line lowest-resolution template, Table-24 QM state transitions, byte stuffing, stripe state carry/reset behavior, and arithmetic termination from the standard. A fixture-replay writer, uncompressed surrogate, or a call to `pbmtojbg` would not meet that definition and must not be reported as a clean-room encoder.

No such encoder has been added in this pass. This note intentionally keeps the existing diagnostic script's JBIG-KIT *encoder* path classified as legacy analysis-only and separate from any future clean-room target; the requested 56-plane validation becomes meaningful only after the normative encoder exists. The production filter remains fail-closed and untouched.

### Minimal clean-room T.82 probe (current failing layer)

`scripts/clean-room-t82-minimal.mjs` and
`scripts/test-clean-room-t82-minimal.mjs` are a new, offline-only probe, not a
driver target. They implement only the first supported subset from T.82:
one 1–128-pixel row, one plane/layer/stripe, `L0=128`, `MX=MY=0`, order 0,
options `0x40`, Figure-15 two-line context, BIH construction, a Table-24 QM
state trace, arithmetic termination, `0xff` stuffing, and `ESC SDRST`.
Unsupported geometry/options fail before any stream is emitted. The module was
written from the official text named above; it does not import JBIG-KIT and
never calls its encoder.

The development-only `jbgtopbm` oracle gives the following enabled diagnostic
matrix: 1×1 zero **passes** and 1×1 one **passes**. All runs, odd widths, and
multi-stripe cases remain disabled pending a separately reviewed expansion.
The artifacts contain the BIH, raw/protected data and a per-symbol
`{CX,state,MPS,A,C}` trace. Thus BIH parsing, stripe boundary syntax, and the
all-MPS first symbol are accepted. For the 1×1 one trace, the verified inputs
are `CX=0`, `ST[0]=0`, `MPS[0]=0`, and `Qe[0]=0x5a1d`; the current prototype
then takes the T.82 LPS branch, obtains `A=0xb43a` and `C=0x14bc6` after the
required renormalization, changes `ST[0]` to 1, and toggles `MPS[0]` to 1.
Those state inputs and state transition agree with Table 24. The former
reported divergence was in the *test harness*, not the encoder or decoder:
its PBM reader selected the first header newline rather than the newline after
the height field, so it inspected ASCII header padding as the first bitmap byte.
The corrected token reader now inspects the decoded P4 payload and reports the
expected one bit. This is diagnostic evidence only; printer acceptance remains
unproven and production remains unchanged.

For the currently enabled 1×1 termination trace, the zero/MPS case enters
termination with `A=0xa5e3`, `C=0`, `CT=11`; T.82 CLEARBITS and FINALWRITES
produce `00 00 00`, then FLUSH removes the leading byte and trailing zeroes,
leaving no protected data before `ff03`. The one/LPS case enters with
`A=0xb43a`, `C=0x14bc6`, `CT=10`; CLEARBITS selects `C=0x18000`, and
FINALWRITES emits `00 c0 00`, which FLUSH reduces to raw `c0`. The prototype
does not take a carry path in either case (`C<<CT` is below `0x7ffffff`), and
no extra padding/marker is prescribed by the tested profile. The decoder
accepts both SDEs without an error, and the corrected P4 payload reader shows
that each decoded bit equals its intended source bit. Accordingly no
output-bit forcing, padding insertion, image-value branch, or unproven
termination change was made.

### Two-pixel clean-room probe: vertical-case root cause

The harness permits only the explicitly enumerated probes: 1×1, 1×2, 2×1,
and 2×2. All source patterns for each enabled geometry are decoded using
the separate JBIG-KIT `jbgtopbm` oracle; all other dimensions remain rejected
by the encoder.

The apparent 1×2 failures (`01→00`, `11→10`, with source bits listed
top-to-bottom) were not encoder failures. The saved 1×2 streams already
decoded to PBM payload rows `00 80` and `80 80`, respectively. The first
divergence was the test reader: for the second row it selected the correct row
byte but calculated the bit position from the *global* flattened index, using
bit 6 rather than bit 7 for column zero. It therefore read the padding bit.
The correction uses `column = index % width` both for byte selection and for
the MSB-first shift. This is standard PBM row addressing, not an encoder
change.

For the vertical traces, pixel 0 is `(x=0,y=0,CX=0)` and pixel 1 is
`(x=0,y=1)`: it uses `CX=0` when the top pixel is zero and `CX=16` when it is
one. The traces retain the pre/post `A`, `C`, state, MPS, Qe-derived decision,
raw arithmetic bytes, and protected `ff03` stripe ending. The direct decode
and corrected row-relative reader agree on every tested bit. Results are
**PASS** for 1×1 `0/1`, 1×2 `00/01/10/11`, and 2×1 `00/01/10/11`. This only
validates the restricted diagnostic subset; it neither validates general
template geometry nor authorizes a printer stream or a production change.

### Figure-15 context audit and 2×2 gate

> Historical note: the seven-neighbour interpretation in this section was
> superseded by the decoder-side 10-bit Figure-15 trace below. It is retained
> only to explain the earlier 2×2 investigation; the later decoder-trace
> section is the current implementation rule.

The recovered BIH has options `0x40`: `LRLTWO=1`, selecting the T.82 6.7.1
two-line lowest-resolution template (Figure 15), with `MX=MY=0` fixing the
adaptive-template pixel at its default. The former `CX=(top<<4)|left` was
therefore incomplete: it omitted four specified neighbours. The diagnostic
now uses this fixed, documented mapping (T.82 permits a fixed ordering of
template values when forming CX):

| CX weight | Figure-15 neighbour | Relative position |
| --- | --- | --- |
| 64 | X1 | previous row, x−3 |
| 32 | X2 | previous row, x−2 |
| 16 | X3 | previous row, x−1 |
| 8 | X4 | previous row, x |
| 4 | X5 | previous row, x+1 |
| 2 | X6 | current row, x−2 |
| 1 | A | current row, x−1 |

T.82’s off-image rule supplies zero for each unavailable neighbour. Thus the
first 2×2 pixel has `CX=0`; top-row `(1,0)` can use A; bottom-left `(0,1)`
can use X4/X5; and bottom-right `(1,1)` can use X3/X4/X6/A, including the
requested both-top-and-left condition. Per-pixel traces record those CX values
and QM pre/post state for every generated case.

This corrected context calculation preserves all 1×1, 1×2, and 2×1 results.

### 2×2 QM conditional-exchange diagnosis and correction

Before changing the encoder, the three failing streams were read directly as
P4 payload rows, independently of the harness bit extraction: `0001` decoded
as rows `00 00` (expected `00 40`), `0010` as `00 00` (expected `00 80`), and
`0011` as `00 80` (expected `00 c0`). This rules out a header, row-stride, or
padding error in the test reader.

The traces then show the same first divergence in each case. At the second
top-row pixel `(1,0)`, Figure-15 gives every neighbour zero and hence
`CX=0`; it is an MPS conditional exchange with `ST=0`, `MPS=0`,
`Qe=0x5a1d`, pre-state `A=0xa5e3/C=0/CT=11`, and post-state
`A=0xb43a/C=0x978c/CT=10` after one renormalization. The former code left
`ST[0]` at zero on that arm. T.82 6.8.2.6 states that the `NMPS` move occurs
when an MPS observation requires renormalization; Figure 24 places that move
on the renormalized MPS path, including this conditional exchange. Table 24
therefore requires `ST[0]=NMPS[0]=1`.

That missing state transition explains the failures without invoking a
template or framing hypothesis. For `0001`, the next two pixels have all-zero
Figure-15 neighbours (`CX=0`); the corrected third pixel uses state 1 and
`Qe=0x2586`, and the final LPS begins at
`A=0x8eb4/C=0x978c/CT=10`, ends at `A=0x9618/C=0x40328/CT=8`, and produces
raw arithmetic byte `90` rather than the incorrect `70`. For `0010` and
`0011`, the bottom-left LPS is likewise processed in state 1; the
bottom-right has neighbour A=1 and all other Figure-15 neighbours zero, so
`CX=1`, with its independent initial state 0. The corrected traces emit `a0`
and `98` respectively. No emitted byte occurs during the four pixel calls;
the bytes arise during the specified CLEARBITS/FINALWRITES/FLUSH sequence,
and the stripe terminator remains unchanged. Thus there is no evidence that
the defect was stripe construction or stream framing.

The diagnostic now advances `ST[CX]` on both renormalized MPS arms, records
the full Figure-15 neighbour vector in every trace, and otherwise leaves the
QM, termination, and stripe code unchanged. The development-only
`jbgtopbm` oracle decodes all 16 exhaustive 2×2 inputs and every previously
enabled 1×1, 1×2, and 2×1 input with exact bits. No geometry beyond 2×2 is
enabled, this does not validate the Dell-sized profile, and the production
filter remains fail-closed and untouched.

### 3×3 exhaustive diagnostic gate (unresolved)

The offline-only probe now permits exactly 3×3 in addition to the 1×1, 1×2,
2×1, and 2×2 regression geometries; all other sizes remain rejected. Its
test enumerates every 3×3 bitmap (`000000000` through `111111111`) and reads
each `jbgtopbm` P4 payload row by row with MSB-first bits. The complete run
has 512 3×3 cases: 390 exact decodes and 122 mismatches. Every smaller
regression case still passes.

The first controlled failure is source `000001000`, which differs from the
all-zero passing case only at raster-scan pixel 5, `(x=2,y=1)`. Its raw
decoded P4 rows are `00 20 80`: after masking the five unused low bits of
each three-pixel row, that is decoded pixels `000 / 001 / 100`, while the
expected rows are `000 / 001 / 000`. Thus the first incorrect decoded pixel
is pixel 6, `(x=0,y=2)`, not a PBM header or row-padding artifact.

The saved per-pixel trace for that case records these relevant facts. Pixel 5
has all seven Figure-15 neighbours zero, `CX=0`, `ST=2`, `MPS=0`,
`Qe=0x1114`, and is the intended LPS; it changes the state to 16 and,
after three renormalizations, has `A=0x88a0`, `C=0xefb20`, `CT=6`. The first
wrong-output position, pixel 6, again has all-zero neighbours and `CX=0`; it
is an intended MPS with `ST=16`, `MPS=0`, `Qe=0x2cf2`, pre-state
`A=0x88a0/C=0xefb20/CT=6`, and post-state
`A=0xb75c/C=0x1df640/CT=5` after one renormalization and `NMPS[16]=17`.
No byte is emitted during either pixel; the complete stripe is finalized as
raw `78` plus protected `ff03`. The preceding all-zero case is a passing
one-bit control.

This rules out the Figure-15 neighbour selection for the first wrong pixel:
both the failing and control path use `CX=0` there. Table-24 values and the
recorded state transitions follow the specified arrays, but the local
encoder trace alone cannot reveal the decoder's first arithmetic decision.
The current evidence therefore narrows the failure to the still-unvalidated
QM arithmetic/flush implementation (not PBM extraction, the seven-neighbour
context calculation, or stripe-marker syntax), but does not establish a
spec-supported replacement operation. No correction was made. The 3×3
matrix is intentionally retained as the next arithmetic-coder gate; it does
not authorize larger geometries, Dell-sized planes, production use, or a
printer test.

### Selected single-stripe width and padding matrix

The offline diagnostic now admits only the following additional geometries:
widths 7, 8, 9, 15, 16, and 17 at heights 3 and 4. These are all below the
single `L0=128` stripe height; every other newly requested geometry remains
rejected, and no multi-stripe input is accepted.

For each of the 12 geometry pairs, the corpus contains all-zero/all-one,
alternating rows, alternating columns, top-left/top-right/bottom-left/
bottom-right and mid-row edge impulses, plus four deterministic LCG patterns.
The test compares every decoded PBM pixel row by row. For widths 7, 9, 15, and
17 it separately verifies that the unused low bits of each decoded row's final
byte are zero; no padding exception occurred.

The retained traces verify the 10-bit Figure-15 layout at both boundaries and
row transitions. For example, on `17x4-edge-tl`, the first pixel below the
left-edge one has `CX=64` from the prior-row `top` neighbour; at the following
pixel it is `CX=128` from `topMinus1`. On `17x4-edge-tr`, the next-row pixels
at x=14, 15, and 16 receive `CX=16`, `32`, and `64` respectively from
`topPlus2`, `topPlus1`, and `top`; unavailable edge neighbours remain zero.

The selected matrix produces multiple BYTEOUT events and BYTEOUT carries (for
example, several deterministic 7-, 15-, 16-, and 17-wide patterns). Its visual
fixtures did not produce a stuffed byte, so a deterministic `7x3` targeted
fixture `100100101111101001000` was added: raw `b2 ff 88` is protected as
`b2 ff 00 88`, with a trace showing the `stack-ff` path. This confirms byte
output, carry, and stuffing without enabling a wider or multi-stripe test.

All **745** enabled cases pass: the prior 576 plus 169 selected-width cases.
No new encoder correction was required; the Figure-15 context and buffered
output/flush logic remain unchanged. This is offline diagnostic validation
only and does not authorize a production-filter, packaging, queue, or printer
change.

### 3×3 single-one isolation (no encoder change)

To isolate the 3×3 gate without changing the encoder, the all-zero bitmap and
each of the nine single-one bitmaps were encoded and decoded separately. The
P4 payload rows below are the bytes directly returned by `jbgtopbm`; comparison
uses only the top three MSB-first bits of each row, keeping PBM extraction
separate from the encoder trace.

| Input (raster order) | Decoded P4 rows | First incorrect pixel |
| --- | --- | --- |
| `000000000` | `00 00 00` | none |
| `000000001` | `00 00 20` | none |
| `000000010` | `00 00 40` | none |
| `000000100` | `00 00 80` | none |
| `000001000` | `00 20 80` | index 6, `(0,2)`: expected 0, got 1 |
| `000010000` | `00 40 00` | none |
| `000100000` | `00 80 00` | none |
| `001000000` | `20 00 c0` | index 6, `(0,2)`: expected 0, got 1 |
| `010000000` | `40 00 00` | none |
| `100000000` | `80 00 00` | none |

The first failing single-one stream in the requested order is `000001000`.
Its trace is identical to the all-zero trace through pixel 4. At pixel 5,
the intended LPS correctly changes the expected coding inputs from
`CX=0/ST=2/MPS=0/Qe=0x1114/A=0xc148/C=0x12f18/CT=9` to
`ST=16/A=0x88a0/C=0xefb20/CT=6` after three renormalizations. The all-zero
control instead takes MPS and remains `ST=2/A=0xb034/C=0x12f18/CT=9`.
At pixel 6, the failing input and its top/left Figure-15 neighbours are all
zero, so its context is still `CX=0`; it takes MPS with
`ST=16/MPS=0/Qe=0x2cf2`, becoming `ST=17/A=0xb75c/C=0x1df640/CT=5` after
one renormalization. There are no emitted or stuffed bytes in either trace
before termination. The all-zero control also has no pre-termination byte
output; their final raw/protected streams are respectively `60 ff03` and
`78 ff03`.

No recorded symbol state, Table-24 transition, context value, or arithmetic
interval update in this comparison has been shown to disagree with T.82.
The protected stripe ending `ff03` is also not itself a standards violation:
T.82 Table 12 permits either normal end `ff02` or reset end `ff03`; the latter
only affects state initialization for a following stripe, which these one-
stripe probes do not have. Therefore no encoder change is justified. The
remaining discrepancy is in the still-unvalidated arithmetic coding path
between the trace and the decoder's first wrong decision, and must be traced
against a normative decoder sequence before expanding the probe.

### 3×3 right-edge placement audit (no encoder change)

The two failing single-one placements were compared with the same source bit
at columns 0 and 1 of the same row. The top-row group is `100000000` /
`010000000` / `001000000`; only the right-edge case `001000000` fails. The
second-row group is `000100000` / `000010000` / `000001000`; only the
right-edge case `000001000` fails. The left and centre controls decode
exactly, so a right-edge template or next-row boundary rule was checked before
considering an arithmetic-coder edit.

For the Figure-15 two-line template, the diagnostic records the seven source
coordinates as `X1=(x-3,y-1)`, `X2=(x-2,y-1)`, `X3=(x-1,y-1)`,
`X4=(x,y-1)`, `X5=(x+1,y-1)`, `X6=(x-2,y)`, and `A=(x-1,y)`, with CX weights
64, 32, 16, 8, 4, 2, and 1. T.82 6.7.1 selects Figure 15 for `LRLTWO=1` and
applies the edge rules of 6.1.2: unavailable top, left, and right references
are background zero. This makes every unavailable reference in the top-row
cases zero. On the first pixel of the next row, X4/X5 carry the preceding
row's actual bit where in range; no future-row value may be used.

| One location | Last pixel of its row | First pixel of next row | Trace result |
| --- | --- | --- | --- |
| top-left `(0,0)` | `(2,0)`: `X6=1`, other six 0, `CX=2`, MPS, `ST 0→1`, `A b43a→b43a`, `C 2978c→52f18`, `CT 9→8`, one renorm | `(0,1)`: `X4=1`, other six 0, `CX=8`, MPS, `ST 0→1`, `A b43a→b43a`, `C 52f18→a5e30`, `CT 8→7`, one renorm | exact decode |
| top-centre `(1,0)` | `(2,0)`: `A=1`, other six 0, `CX=1`, conditional MPS, `ST 0→1`, `A 978c→b43a`, `C 0→7ade`, `CT 10→9`, one renorm | `(0,1)`: `X5=1`, other six 0, `CX=4`, MPS, `ST 0→1`, `A b43a→b43a`, `C 7ade→f5bc`, `CT 9→8`, one renorm | exact decode |
| top-right `(2,0)` | all seven 0, `CX=0`, LPS, `ST 1→14`, `A b43a→9618`, `C 978c→49900`, `CT 10→8`, two renorms | `(0,1)`: all seven 0, `CX=0`, conditional MPS, `ST 14→15`, `A 9618→b4fe`, `C 49900→9a932`, `CT 8→7`, one renorm | fails later at `(0,2)` |
| row-2 left `(0,1)` | `(2,1)`: `X6=1`, other six 0, `CX=2`, MPS, `ST 0→1`, `A b43a→b43a`, `C 87dc6→10fb8c`, `CT 7→6`, one renorm | `(0,2)`: `X4=1`, other six 0, `CX=8`, MPS, `ST 0→1`, `A b43a→b43a`, `C 10fb8c→21f718`, `CT 6→5`, one renorm | exact decode |
| row-2 centre `(1,1)` | `(2,1)`: `A=1`, other six 0, `CX=1`, conditional MPS, `ST 0→1`, `A 88a0→b43a`, `C f8300→1f6306`, `CT 6→5`, one renorm | `(0,2)`: `X5=1`, other six 0, `CX=4`, MPS, `ST 0→1`, `A b43a→b43a`, `C 1f6306→3ec60c`, `CT 5→4`, one renorm | exact decode |
| row-2 right `(2,1)` | all seven 0, `CX=0`, LPS, `ST 2→16`, `A c148→88a0`, `C 12f18→efa60`, `CT 9→6`, three renorms | `(0,2)`: all seven 0, `CX=0`, MPS, `ST 16→17`, `A 88a0→b75c`, `C efa60→1df4c0`, `CT 6→5`, one renorm | fails at this pixel |

All six traces have no byte output or `0xff` stuffing before FLUSH. Their
stripe endings are respectively raw/protected `a840/a840ff03`,
`2380/2380ff03`, `9b/9bff03`, `88/88ff03`, `7dc0/7dc0ff03`, and
`78/78ff03`. Table 12 permits `ff03` as the reset-at-stripe-end alternative;
there is no later stripe here on which its reset semantics could act.

No first encoder step violating the checked Figure-15 or edge requirements
was found. In particular, the right-edge one itself has no off-image template
reference, and the following row's first pixel correctly uses its actual
above-row `X4` only when the one is at column 0. The remaining evidence needed
is a normative decoder-side state trace (or an independently implemented
decoder trace) for the right-edge LPS sequence, to locate the first arithmetic
decision whose interval differs; the encoder remains unchanged.

### Decoder-side Figure-15 trace: 10-bit context correction

The locally installed JBIG-KIT package contains its source at
`/opt/homebrew/opt/jbigkit/src/jbig.c` and `jbig_ar.c`. A copy was made only
under `/private/tmp/jbigkit-decoder-trace`, instrumented there, and compiled
as an ARM64 analysis executable. It was neither added to this project nor
linked into a production target. Its GPL-2.0-or-later source and temporary
binary remain analysis-only.

The trace exposed a concrete standards mismatch in the former diagnostic
encoder. For old stream `001000000`, the decoder's first post-row pixel,
`(0,1)`, used `CX=16`; the encoder trace used `CX=0`. For old stream
`000001000`, the corresponding first pixel of the third row, `(0,2)`, also
used decoder `CX=16` but encoder `CX=0`. In both cases the arithmetic state,
MPS, Qe, interval registers, byte consumption, and decoded symbol remained
well-defined; the disagreement starts with the context supplied to the
arithmetic coder before the eventual pixel mismatch.

This agrees with T.82 Figure 15 and the decoder's direct lowest-layer
expression: the two-line template has a **10-bit**, not 7-bit, context. With
the default AT location (`MX=MY=0`), its fixed layout is:

| CX weight | Pixel coordinate relative to target |
| --- | --- |
| 512, 256, 128, 64, 32, 16 | previous row `x−3`, `x−2`, `x−1`, `x`, `x+1`, `x+2` |
| 8, 4, 2, 1 | current row `x−4`, `x−3`, `x−2`, `x−1` |

T.82 6.7.1 requires Figure 15 for `LRLTWO=1`; its 6.1.2 edge rule gives zero
for references above, left of, or right of the image. This exactly explains
the decoder's `CX=16` when a one at the right edge of the preceding row is
the `x+2` neighbour of the next row's first pixel. The old seven-neighbour
layout omitted that required bit and used an incompatible adapter array size.

The isolated diagnostic target was therefore corrected to its 10-bit
Figure-15 context and 4096 context states. Re-running the temporary decoder
trace on both formerly failing streams and their four same-row controls now
shows the same CX sequence and decoded pixels. The exhaustive 3×3 matrix
improved from 390/512 to **511/512** exact decodes; the only remaining failure
is `111111011`, which stays an independent arithmetic/flush investigation.
All 1×1, 1×2, 2×1, and 2×2 regression cases remain exact. No production
filter, package, or printer state was changed.

### Final 3×3 failure: T.82 BYTEOUT/FLUSH correction

The final failing input `111111011` was verified directly before editing. Its
old protected stream was raw `00 a0` plus `ff03`, and `jbgtopbm` returned P4
payload rows `60 60 80` (`011 / 011 / 100`) instead of the expected
`e0 e0 60` (`111 / 111 / 011`). The temporary decoder trace therefore
diverged at its first symbol; this is an output-code-value issue, not a
Figure-15-context mismatch.

The encoder trace through all nine symbols remained internally consistent
with the corrected 10-bit CX layout. The last symbol triggers the first
BYTEOUT; the prior diagnostic initialized `BUFFER` to zero and then removed
only one byte during FLUSH. That creates a synthetic zero code byte when the
buffer has not yet received an actual byte. T.82 6.8.2.8/6.8.2.9 and
Figures 26, 28--30 require an initially empty buffered byte, then conditional
emission during FINALWRITES; trailing zeroes may be suppressed. This is a
specific standards mismatch in byte output/termination, not in QM state
transitions, stuffing, or the stripe ending.

The offline diagnostic now represents empty `BUFFER` as `-1`, performs the
specified conditional final-byte emission, and records a separate termination
trace. For this bitmap the corrected values are pre-termination
`A=0xb43a`, `C=0x47afe`, `CT=8`, `SC=1`, `BUFFER=-1`; CLEARBITS selects
`C=0x58000`, FINALWRITES uses `C=0x5000000`, and it emits raw `ff a0`.
Protection yields `ff 00 a0 ff 03`. The decoder's P4 payload is now exactly
`e0 e0 60`; its per-symbol CX/state/decision trace agrees with the source
trace through the full stream.

The complete enabled matrix now passes: all 2 cases at 1×1, all 4 at 1×2,
all 4 at 2×1, all 16 at 2×2, and all 512 at 3×3 (**538/538**). No geometry
beyond 3×3 is enabled, and this diagnostic result does not authorize the
production filter, a driver package, or a printer test.

### 4×4 offline byte-output coverage corpus

The diagnostic target now permits a fixed 4×4 corpus while retaining all 538
earlier 1×1 through 3×3 regression inputs. It still rejects every larger
geometry and all multi-stripe input. The corpus has 38 decoded, pixel-compared
fixtures: all-zero/all-one; both checkerboards; four one-row and four
one-column patterns; all 16 one-bit impulses; eight deterministic LCG patterns;
and two targeted byte-output fixtures.

Every decoded PBM row and pixel matches its source bitmap. The test writes an
offline trace for each fixture, including every `BYTEOUT` event and its
`BUFFER`, `SC`, `C`, `CT`, emitted bytes, and path, as well as the independent
CLEARBITS/FINALWRITES termination record. Coverage is confirmed rather than
inferred:

| Required path | Fixture and observed trace |
| --- | --- |
| Multiple BYTEOUT events | `4x4-byteout-multi` (`0000011100001011`) has two normal BYTEOUT events. |
| BYTEOUT carry | `4x4-byteout-carry` (`0000111001110111`) has a normal BYTEOUT followed by a carry BYTEOUT (`t=257`), with buffered byte incremented before output. |
| `0xff` stack and stuffing | `4x4-one` takes `stack-ff`; raw `ff60` becomes protected `ff0060`, proving the required stuffing. |
| Normal final-byte path | `4x4-zero` and most corpus cases take the normal FINALWRITES path. |
| Carry final-byte path | `4x4-row-3` and `4x4-impulse-2` take the carry FINALWRITES path. |

The initial visual corpus did not reach multiple BYTEOUTs or a BYTEOUT carry,
so the two targeted 4×4 bitmaps were found by a local exhaustive 4×4 search
and retained as deterministic regressions. No encoder correction was needed:
the 10-bit Figure-15 mapping and corrected buffered-output/flush path remained
unchanged. The complete enabled suite is now **576/576 pass** (538 previous
cases plus 38 4×4 fixtures). This is offline diagnostic evidence only and
does not authorize a larger geometry, production-filter change, package, or
printer test.

### Production-width single-stripe diagnostic expansion (blocked)

The offline-only harness now retains all **745** prior passing cases and adds
60 lazy-generated fixtures at the recovered production width `XD=10240`, for
`YD=1`, `2`, `127`, and `128`.  Each height has all-zero, all-one,
alternating-bit, alternating-row, deterministic LCG pseudo-random, and ten
edge impulses (x=0, 7, 8, 9, and 10239 in both the first and last row).  The
test verifies every decoded PBM bit row-by-row, verifies all 20 BIH bytes
(`DL=0`, `D=0`, `P=1`, big-endian XD/YD, `L0=128`, `MX=MY=0`, options `0x40`),
and rejects all geometries other than the prior fixed probes and these four
single-stripe sizes.  The fixtures are created one at a time so their source
arrays are not retained concurrently; the run's maximum Node RSS was
398,659,936 bytes.

The structured fixtures and every edge impulse decode exactly, including row
0/1/final-row boundary traces and x=0/7/8/9/10239.  Six high-entropy cases
do **not** decode: pseudo-random rows at heights 1, 2, 127, and 128, plus
alternating rows at heights 127 and 128.  `jbgtopbm` reports invalid BIE data;
the alternating-row height-127 trace reaches this at decoder byte 41, while
the random height-127 trace reaches it at byte 70,137.  The latter exercises
1,331 BYTEOUT events; the former ends after a long low-entropy tail.  This
proves the current minimal encoder is not yet safe for production-width,
high-entropy input.  No encoder behavior was changed: the next required step
is a decoder-side arithmetic/byte-output trace that identifies the first
invalid state or byte for one failing random stream, compared with a passing
control.  Multi-stripe input and unrestricted dimensions remain disabled, and
the production filter and printer remain untouched.

### Production-width failure diagnosis and Table-24 correction

The former six failures were checked against their saved old output files with
the temporary analysis-only JBIG-KIT decoder trace and a row-relative source
comparison:

| Old fixture | First bad decoded pixel (x, y) | Expected → decoded |
| --- | --- | --- |
| `10240x1-prng` | (71, 0) | 0 → 1 |
| `10240x2-prng` | (71, 0) | 0 → 1 |
| `10240x127-rows` | (0, 9) | 1 → 0 |
| `10240x127-prng` | (71, 0) | 0 → 1 |
| `10240x128-rows` | (0, 9) | 1 → 0 |
| `10240x128-prng` | (71, 0) | 0 → 1 |

The temporary decoder read the exact saved `.jbg` artifact, while the harness
checks the generated P4 payload by `(row * stride) + floor(x / 8)`, MSB first,
and validates its length and padding.  Therefore the h=1 random divergence is
not stale output or a PBM-row-offset error.

At the first h=1 random divergence, the Figure-15 neighbours are
`0000000110`, CX is 6, and both sides enter state 80 with Qe `0x5832`.
The encoder had MPS 1, `A=0xa16a`, `C=0x1c2620`, `CT=6`, chose LPS for source
bit 0, and incorrectly retained MPS 1.  The decoder had MPS 0 and decoded 1
at the same context/state; its `A` is also `0xa16a` (its C/CT representation
uses a different scale).  This is prior to a new input byte, carry, stuffing,
or termination.

The proven cause was an incorrect transcription of the T.82 Table-24 `SWTCH`
bit set.  The normative NLPS entries that switch MPS are states **0, 14, 36,
64, 80, 88, 95, 105, 110, and 112**; the old set omitted state 80 and used
wrong later indices.  Only that diagnostic table was corrected.  The full
offline run now passes all **805** cases (745 prior regressions plus 60
production-width fixtures), including every decoded pixel, row edge, and BIH
field; production code and the printer remain untouched.

RSS is from `process.memoryUsage().rss` in the Node parent after its
short-lived `jbgtopbm` child exits, so it measures the harness/V8 heap, not a
live decoder process.  It rose from 25 MB at 10240×1 zero to 333 MB at
10240×127 random and peaked at **398,036,528 bytes** at 10240×128 zero, then
fell to 292 MB at the final 10240×128 edge impulse: allocator retention is
visible, but it does not grow monotonically across fixtures.  No memory
optimization was made.

### 10,240-pixel multi-stripe SDRST boundary matrix

The offline diagnostic now retains all 805 prior passing inputs and permits
only the recovered-width multi-stripe geometries `10240×129`, `10240×256`, and
`10240×257`, with `L0=128`.  It adds 28 fixtures: all-zero, all-one,
alternating rows, deterministic LCG random, and first/last-column impulses on
rows 127/128 (all sizes) and 255/256 (height 257).  No other multi-stripe
geometry and no full 6,828-row page is enabled.

Each fixture verifies the complete 20-byte BIH (`DL=0`, `D=0`, `P=1`,
big-endian `XD=10240` and requested `YD`, `L0=128`, `MX=MY=0`, order 0,
options `0x40`), every decoded PBM bit row-by-row, and all emitted stripe
markers.  Expected stripe counts are two for heights 129 and 256 and three
for height 257; every stripe terminates in `FF 03` (SDRST), with protected
`FF 00` retained only as byte stuffing.

The first implementation hypothesis used normal `FF 02` endings and carried
QM/context state.  It failed at `(0,128)` for the 256- and 257-row left-edge
boundary impulses.  The retained Dell single-stripe evidence already uses
`FF 03`, and T.82 Table 12 permits reset-at-stripe-end.  The diagnostic now
uses that supported SDRST path: after every stripe it performs arithmetic
termination, removes redundant trailing arithmetic zero bytes, emits `FF 03`,
then resets arithmetic registers and the 4,096 QM contexts before the next
stripe.  Figure-15 references into earlier stripes are background zero.

The recorded height-257 boundary trace confirms this behavior: rows 127 and
255 have evolved CX-0 state 13/Qe 1, while rows 128 and 256 restart at CX 0,
state 0, MPS 0, Qe `0x5a1d`, `A=0x10000`, `C=0`, and `CT=11`.  Arithmetic
termination for the three stripes is individually recorded in the fixture
trace.  The completed offline run reports **833 pass / 0 fail** (805 previous
regressions plus 28 boundary fixtures); all decoded pixels and markers match.
This remains diagnostic-only: production code, packages, printer queues, and
physical devices were not changed or contacted.

### Retained full-page plane validation

The clean-room diagnostic now accepts packed P4 source data only for the
recovered full-page geometry `10240×6828`; this avoids expanding an 8.7 MB
plane into a multi-gigabyte JavaScript bit array.  The separate offline
runner `scripts/test-clean-room-t82-full-pages.mjs` reads the 56 retained
source planes (Y/M/C/K from 14 full-page captures) at
`/private/tmp/dell-hbpl-lut-study.cEmboe`, encodes each locally, and invokes
only the development-only `jbgtopbm` decoder.

All **56/56** source planes decoded byte-for-byte identically to their source
planes.  For every output, the runner verified BIH `DL=0`, `D=0`, `P=1`,
`XD=10240`, `YD=6828`, `L0=128`, `MX=MY=0`, order 0, and options `0x40`.
It also verified exactly 54 sequential SDRST (`FF 03`) stripe endings: 53
full 128-row stripes plus a final 44-row stripe.  The boundary trace for each
of rows 128 through 6784 confirms the next stripe starts with reset QM state
0/MPS 0, `A=0x10000`, `C=0`, and `CT=11`; no carried-state path is used.

The completed local run took 305,987 ms (about 5.1 minutes) and reached
1,573,245,832 bytes RSS in the Node parent process.  That parent holds the
large source/decoded buffers and trace allocations while its per-plane decoder
children exit before the measurement; it is diagnostic-only memory behavior.
The 833 smaller regressions were re-run afterward and remain **833/833 pass**.
No full-page output was sent anywhere, and no production filter, package,
queue, or printer state changed.

### Clean-room callback-to-JBIG candidate artifacts

`scripts/packed-callback-jbig-diagnostic.mjs` is now an isolated candidate
generator backed by `clean-room-t82-minimal.mjs`; it no longer invokes,
links, copies, or bundles the GPL JBIG-KIT encoder.  JBIG-KIT's locally
installed `jbgtopbm` remains a development-only decoder oracle.  The harness
processes one retained callback segment at a time: it constructs one 5,120-byte
numeric callback frame per row, copies the confirmed segment offset into its
own 1,280-byte plane row, then releases that plane's working buffers before
the next route/capture.

The candidate interface retains only confirmed numeric routing: callback
segments 0/1/2/3 map to JBIG IDs 1/2/3/0 and frame offsets 0/1280/2560/3840.
All 56 retained segments (14 captures × four planes) were encoded by the
clean-room encoder and decoded locally.  Every decoded pixel matches its
source plane, and each candidate has the recovered BIH plus 54 sequential
SDRST (`FF 03`) endings.  The run completed **56/56** in 303,217 ms with a
1,112,615,512-byte Node-parent RSS peak; decoder child processes exit before
the RSS sample.  Artifacts, including 56 `.jbg` files and `report.json`, are
at `/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-packed-callback-clean-Ncppbk`.

This generator intentionally emits **no HBPL stream**.  The tested source
planes establish JBIG candidate validity and numeric callback routing, but do
not settle all page/end record fields or any historical stack-dependent bytes.
The candidate report therefore records HBPL framing as blocked and synthesizes
none of those bytes.  It has no production import, packaging reference,
network code, CUPS backend, or printer interaction.

### HBPL envelope audit: framing remains blocked

The retained original streams establish the complete *structural* envelope for
the supported one-page A4/600 captures.  The static original-filter trace
matches this output order: `_Setup` writes dynamic PJL, then 64-byte JP,
64-byte PS, the four compressor results in Y/M/C/K order, a 64-byte PE object,
and the fixed EOJ trailer.

| Region | Size / offsets | Established rule | Status |
| --- | --- | --- | --- |
| PJL prefix | byte 0 through `@PJL ENTER LANGUAGE=HBPL\r\n` | Job metadata fields vary with host/user/document; language terminator is fixed. | Dynamic metadata; not suitable for hardcoding. |
| JP | 64 bytes, `ESC JP` | Exact tested literal: `1b 4a 50 04 01 00 00 01` then 56 zero bytes. It is invariant across tested media, color, screen, rotation, and toner settings. | Literal observed; field meanings remain unknown. |
| PS | 64 bytes, `ESC PS<` | Device width +4, raster height +8, capacity +12, total payload +16, page/media/color/resolution fields +20..25, then four 24-bit Y/M/C/K lengths +26/+30/+34/+38. | Derived for the documented A4/600 mode; broader setting map remains incomplete. |
| Payload | starts `PS+64`, length PS+16 | Concatenated Y, M, C, K JBIG streams, each length from PS; candidate routing is structurally compatible with this order. | Length/layout verified; candidate compression need not be byte-identical. |
| PE | 64 bytes, `ESC PE<` | Bytes 0..5 have the proven marker/zero path; bytes 40..47 and 60..63 happened to be stable in restricted samples. | **Blocked:** no safe complete record rule. |
| EOJ | 19 bytes | `ESC%-12345X@PJL EOJ\r\n`. | Fixed observed trailer. |

Byte-diff evidence rules out a deterministic PE formula.  The three
byte-identical A4/600/RGB/Plain original runs have identical JP/PS/payload
and PE location (PE=3,300,060), but PE byte 32 is `5b/59/70`, bytes 34..39
are `d28d6c27ba6f` / `dc7af1b0b285` / `8918b08cf79d`, and bytes 57..58 are
`5016` / `a015` / `0021`.  Static analysis explains the difference: the
normal path creates a 64-byte stack object, writes only the known prefix
bytes, then writes all 64 bytes to stdout.  These are uninitialized stack
residue, not settings, lengths, or a recoverable printer field.

Accordingly, the clean-room callback candidate generator remains JBIG-only.
It does not generate PJL, JP, PS, PE, or EOJ, and it never zero-fills, copies,
or otherwise synthesizes the unknown PE bytes.  An offline vendor HBPL
specification or a static path proving a complete deterministic PE
initializer would be required before candidate framing can be implemented or
compared byte-for-byte as a full stream.  Production remains fail-closed.

### PE byte-store audit: only the six-byte prefix has a proven initializer

This pass re-traced the normal end-page write in the retained `dlthm1z`
`_main` lifting (`ev_f75720bc96db8cfb42af933f4e1b1b994303b398dff6a373fbdb336718d34c51`).
Immediately before `fwrite(&var_a0, 0x40, 1, stdout)`, the code stores
`var_a0=0x1b`, `var_9f=0x50`, `var_9e=0x45`, `var_9d=0x3c`,
`var_9c=0`, and `var_9b=0`.  In the decompiler's byte layout these are PE
offsets 0 through 5.  No store to `var_a0+6` through `var_a0+63` is present on
that normal construction path before the 64-byte write.  Thus “uninitialized”
below means *not initialized as part of this PE construction*; bytes may hold
an earlier stack lifetime's contents, which is not a deterministic source.

| PE offsets | Classification | Store/source proved by static trace | Capture result / safe meaning |
| --- | --- | --- | --- |
| 0–3 | constant, initialized | Four byte stores: `1b 50 45 3c` (`ESC PE<`). | Fixed marker; safe only as framing syntax. |
| 4 | constant, initialized | `var_9c = 0` on the successful normal path. | `00` in all successful captures; purpose not recovered. |
| 5 | initialized but variable | `var_9b = 0` on the normal path; the cancellation exits set the corresponding status byte to `1` before their 64-byte write. | `00` in retained successful pages; this is cancellation status, not a page setting. |
| 6–7 | uninitialized at PE construction | No PE-path store before `fwrite`. | Observed zero in the retained successful set, but neither reserved nor ignored. |
| 8–31 | uninitialized at PE construction | No PE-path store before `fwrite`. | Several samples happen to agree; this is not a defined constant. |
| 32 | uninitialized | No PE-path store; repeated identical jobs yield `5b`, `59`, and `70`. | Direct proof that it is not a deterministic job/page field. |
| 33 | uninitialized at PE construction | No PE-path store. | Observed stable only in the narrow repeat; no semantics. |
| 34–39 | uninitialized | No PE-path store; repeated identical jobs yield three unrelated six-byte values. | Direct proof against a record formula. |
| 40–56 | uninitialized at PE construction | No PE-path store. | Observed zeros/stable bytes are inherited-stack observations, not padding evidence. |
| 57–58 | uninitialized | No PE-path store; repeated identical jobs yield `5016`, `a015`, and `0021`. | Direct proof against a deterministic setting or length source. |
| 59 | uninitialized at PE construction | No PE-path store. | Narrowly stable observation only. |
| 60–63 | uninitialized at PE construction | No PE-path store. | The often-observed `02 00 00 00` cannot be promoted to a constant, reserved field, or safe replacement without independent protocol evidence. |

The installed sibling `dltfm1z` and its companion `dltfm1zcl.dylib` were
checked read-only as possible corroboration.  They are x86_64 fax components;
`dltfm1z` does contain `@PJL ENTER LANGUAGE=HBPL` and the same encode-only
JBIG routine family, but the retained static work has no fax PE construction
trace and there is no matching fax capture.  It therefore corroborates only
that the Dell fax path can enter HBPL, not the meaning, ignored status, or
safe replacement value of any C1765 print PE byte.

No retained documentation establishes that a receiving C1765 ignores offsets
6–63, and static analysis establishes the opposite of a complete initializer:
the original deliberately writes all 64 bytes despite only setting the first
six on this path.  To replace the remaining bytes safely, the project needs
either (1) an authoritative HBPL specification that names the reserved/ignored
range and permits a defined value, or (2) a different original-filter path or
source artifact that completely initializes PE and repeatable offline captures
showing that same record accepted as the specified mode.  Until one of those
conditions exists, full-envelope generation remains blocked; the candidate
stays JBIG-only and production remains fail-closed.

### External HBPL comparison: structural agreement, no authority for zero-fill

The complete retained local Dell set was searched read-only: the two CUPS
filters, both colour libraries, four PDE executables, the preserved scanner
binaries, packaged PPD/resources, and all retained print captures.  Only
`dlthm1z` supplies a C1765 **print** PE capture plus a construction path; no
local Dell document names PE bytes 4–63, calls them reserved, or says a
receiver ignores them.  The fax sibling is excluded from a print-field claim
for the reason above.

An independently maintained, widely packaged HBPL implementation,
[OpenPrinting/foo2zjs `foo2hbpl2`](https://sources.debian.org/src/foo2zjs/20200505dfsg0-3/foo2hbpl2.c)
has a C1765 PPD/wrapper and describes the
same record as a packed four-byte `HBPL_HEADER` followed by `DWORD unk[15]`.
Its header is `type[0..2]` plus one-byte `len`; its end-page writer clears the
whole 64-byte local object, writes `ESC`, `P`, `E`, and sets `len` to
`sizeof(PE)-4` (`0x3c`).  This independently supports the following narrow
mapping, but does **not** document the trailing payload fields:

| Original PE bytes | Mapping supported by original stores plus foo2zjs | Evidence class |
| --- | --- | --- |
| 0 | record escape/type byte `ESC` | Original static store; independently matching header definition. |
| 1–2 | record type `PE` | Original static stores; independently matching header definition. |
| 3 | one-byte record payload length `0x3c` (60) | Original static store; independently matching `sizeof(PE)-4`. |
| 4–63 | 15 four-byte slots in foo2zjs, all named `unk[]` | Third-party implementation layout only.  It assigns no semantics or reserved/ignored guarantee. |
| 4–5 in the Dell normal path | explicitly zeroed low bytes of the first unknown slot | Original static stores; value is known, purpose is not. |
| 6–63 in the Dell normal path | no PE-path initializer | Original static trace and repeated-capture variance prove inherited stack contents at least at 32, 34–39, and 57–58. |

foo2zjs is evidence of a separate implementation's chosen **zero-fill
strategy**, not an authoritative Dell specification.  Its own source labels
the 15 words unknown, and the prior local zero-filled experimental candidate
did not produce a page while an original Dell capture did.  Therefore it
cannot establish that the C1765nfw accepts zeroes, ignores the fields, or
allows a complete candidate envelope.  Searches of Dell's publicly available
C1765 material located product and driver documentation but no Dell HBPL wire
format or PE-field specification.  The independently maintained
[HBPL header definition](https://github.com/koenkooi/foo2zjs/blob/master/hbpl.h)
is cited only for its structure and deliberately does not elevate `unk[15]`
to a Dell-defined reserved range.

The precise remaining evidence requirement is unchanged: an authoritative
Dell/Fuji-Xerox HBPL specification defining the 15 words (including any
reserved-value rule), or a fully initialized Dell-producing code path with
multiple matching offline captures and an explicit source-level explanation of
each word.  Neither exists in the local set or the independently maintained
source examined here, so no envelope is generated.

### Zero-filled candidate postmortem: PE was not isolated

The retained test artifact is
`/private/tmp/dell-hbpl-test-candidate.prn` (SHA-256
`7a44cdd3661a7244b671df7c9eac11c08e5462dd520c2336bb911b15bb324a12`).
It is a 514-byte, one-page local file with PJL at 0–142, JP at 143, PS at 207,
a 160-byte **JBIG-KIT** sparse-K payload at 271–430, a fully zero-filled PE at
431–494, and the EOJ trailer at 495.  Its PS declares A4/600/Plain/**Gray**
(`color=0`, Y/M/C lengths 0, K length 160); it is not the input, color mode,
payload size, or encoder output of the 15,183-byte original RGB reference.

The only retained result for the attempted physical send is the user's report:
the experimental candidate connected but produced no page.  There is no
printer status response, socket transcript, CUPS error log, or packet capture
for that attempt.  The successful original-capture send is likewise a reported
outcome, not a retained response trace.  The later
`dell-hbpl-test-candidate-original-pe.prn` hybrid is a local 514-byte artifact
only; its generator proves that exactly 31 bytes changed within PE, but it was
not transmitted.  Therefore **no evidence isolates the earlier no-page result
to PE**.

Other unisolated differences in the attempted candidate include its
development-only JBIG-KIT encoder (not the original Dell encoder), a sparse
monochrome source rather than the original reference's RGB text page, and a
reduced PJL setup that omits the original's recovered render-mode, resolution,
bits-per-pixel, and copies assignments.  The no-page observation consequently
cannot establish either that PE zeroes are rejected or that PE is the first
failing component.

#### Fifteen-word capture comparison

Across 61 retained original-filter PE records, parsing the 15 little-endian
four-byte slots after the header gives the following descriptive result.  This
is a byte-frequency observation, not a field-name assignment: static analysis
still finds no normal-path PE store after byte 5.

| Slot (offset) | Observed pattern | Correlation conclusion |
| --- | --- | --- |
| 0 (4–7) | `00000000` in all 61; only bytes 4–5 are directly stored zero in the normal path. | Constant observation, but not proof that bytes 6–7 are reserved. |
| 1–6 (8–31) | Two mutually exclusive clusters occur: `00004b00/00000000/00000038/00000000/21f6f34f/2c65bf28` in 46 records versus `21f6f34f/2c65bf28/3980b13d/8c36fea6/5cdf1e09/00000002` in 15. | The split does not track page geometry, color flag, media, or plane lengths; it is consistent with different inherited stack layouts, not record fields. |
| 7 (32–35) and 8 (36–39) | 16 distinct values each; repeated identical jobs change them. | Directly disproves a page-setting or length formula. |
| 9–10 (40–47) | The two stack-layout clusters continue (`5cdf1e09/00000002` or `00000000/00000000`). | No semantic correlation; no zero-padding inference. |
| 11–12 (48–55) | 47 distinct values each; 15 records happen to hold zero. | High variation excludes a deterministic supported setting. |
| 13 (56–59) | 59 distinct values across 61 records. | High variation excludes a deterministic supported setting. |
| 14 (60–63) | `00000002` in all 61. | Stable observation only; absent a store or format definition it is not safe to synthesize. |

The `foo2hbpl2` call site writes each plane, then calls `end_page()` exactly
once; that function clears its local `HBPL_PE`, sets only the four-byte header,
and writes 64 bytes.  Its public structure calls the 15 words `unk[15]`, its
decoder/source history found in the retained Debian/OpenPrinting sources adds
no PE-field definitions, and no test or sample record assigns them a meaning.
That independent implementation shows a historical zero-fill choice, not a
Dell acceptance rule.  It must remain outside the candidate generator.

To resolve the failure cause and the record safely requires two separate
artifacts: (1) a recorded printer-side status/packet trace for a controlled
pair where every byte except one documented field is identical, and (2) a
Dell/Fuji-Xerox format specification or a fully initialized Dell code path
that defines the 15 words.  Neither is available here, so full framing stays
blocked and no further candidate is generated or sent.

### Offline PE zeroing review pair (not a print candidate)

`scripts/prepare-hbpl-pe-zeroing-pair.mjs` prepares a review-only pair without
opening CUPS, a backend, a socket, or a printer.  The selected source is the
retained `/private/tmp/dell-c1765-original-reference.prn`: the one-page A4,
600-dpi, Plain/RGB original-filter capture (device geometry 5120×6828; PS
payload 14,588 bytes split Y/M/C/K as 2455/5704/3068/3361).  It is the source
previously reported to have printed when directly sent; that historical result
is provenance for the baseline, not validation of the experiment.

The generated files are deliberately outside the package and explicitly marked
for review:

| Artifact | Bytes / SHA-256 | PE relationship |
| --- | --- | --- |
| `/private/tmp/dell-hbpl-pe-isolation/dell-c1765-original-reference.baseline.prn` | 15,183 / `78d06841bafe4637db5075409be83c98392bfab36ff0f0539b9a592d7f59c54b` | Exact byte-for-byte copy of the retained source. |
| `/private/tmp/dell-hbpl-pe-isolation/dell-c1765-original-reference.pe6-63-zeroed.REVIEW-ONLY.prn` | 15,183 / `3ed1bd5a69d5d34278b77b78be77114c25bb684c25c008f8a2eb2963a4be4921` | Only PE bytes 6–63 were requested to be zeroed. |

The parser verified PS at 448, payload 512–15,099 (14,588 bytes), PE at
15,100–15,163, and the unchanged EOJ at 15,164.  The requested zeroing range
is absolute offsets 15,106–15,163; 27 of those bytes were already zero, so
the full file diff contains exactly 31 changes: PE-relative offsets 8–28, 32,
34–39, 57–58, and 60, each changed from the original nonzero byte to `00`.
There are no differences in PJL, JP, PS, JBIG payload, PE bytes 0–5, or the
trailer.  Neither file was sent to the printer.  Zero-fill remains an
unvalidated experimental condition, not a production framing solution; the
candidate generator remains JBIG-only and the 833/56 validation results remain
recorded baselines.

### One-capture PE-zeroing result and clean-room payload replacement

The user subsequently reported that the review-only zeroed-PE artifact printed
one page successfully when sent directly to the C1765nfw.  This is a
**one-capture observation only**, not a decoding of the 15 PE words or a rule
that they are generally zero-safe: the successful file was
`/private/tmp/dell-hbpl-pe-isolation/dell-c1765-original-reference.pe6-63-zeroed.REVIEW-ONLY.prn`,
15,183 bytes, SHA-256
`3ed1bd5a69d5d34278b77b78be77114c25bb684c25c008f8a2eb2963a4be4921`,
sent as raw bytes to `192.0.2.10:9100`.  The reported physical result was a
page from that captured job.  It does not establish PE field meanings,
printer-wide compatibility, or safety for another job.

`scripts/build-original-reference-clean-room-candidate.mjs` is an offline-only
review builder for this same retained stream.  It extracts the four original
JBIG streams (Y/M/C/K order), decodes them with the development-only
`jbgtopbm` oracle, re-encodes those exact decoded bitmaps using only
`clean-room-t82-minimal.mjs`, decodes the replacements, and requires every
pixel to match.  It preserves the original PJL and JP verbatim, preserves all
PS bytes except the proven total-payload field at PS+16 and the four proven
little-endian 24-bit plane-length fields at PS+26/+30/+34/+38, preserves PE
bytes 0–5 verbatim, sets PE bytes 6–63 to zero as the narrowly validated
one-capture condition, and preserves the EOJ trailer verbatim.  It has no
CUPS, queue, socket, driver, or printer code.

The generated review artifact is
`/private/tmp/dell-hbpl-pe-isolation/dell-c1765-original-reference.clean-room-jbig.pe6-63-zeroed.REVIEW-ONLY.prn`:
15,807 bytes, SHA-256
`df62cb787546f785cf99966b6b774da9a47bbf4affcad7837d34ae3725d145a5`.
Its PS remains at 448, payload at 512, PE at 15,724, and EOJ at 15,788; the
clean-room Y/M/C/K lengths are 2,611/5,860/3,224/3,517 (total 15,212) versus
the original 2,455/5,704/3,068/3,361 (total 14,588).  All four replacement
streams have the recovered 10,240×6,828 BIH, `L0=128`, options `0x40`, and 54
SDRST endings, and decode pixel-for-pixel to their original source planes.
The adjacent `.report.json` records the exact retained spans, the five changed
PS fields, payload replacements, relocated PE zeroing, and the 624-byte file
length increase.  The user subsequently reported a successful page for this
candidate when its unchanged bytes were sent directly to `192.0.2.10:9100`.
That is a single-capture acceptance result only: it does not explain PE bytes
6–63 or generalize their zero value to any other job.  The recorded 833
regression and 56-plane baselines are unchanged.

### Second review-only clean-room candidate: retained blue full-color capture

To exercise a substantially different source from the Gray/sparse-K prototype,
the retained `blue-hold` original-filter stream was selected:
`/private/tmp/dell-hbpl-lut-study.cEmboe/blue-hold.prn` (3,446,589 bytes,
SHA-256 `2dd205ba75139fc9b13bede08346aa1edb3916b6ff018c29604795f21d7befe1`).
Its retained `cupsfilter` log proves the original PPD setting
`ColorModel=RGB PageSize=A4`, with 24-bit RGB CUPS Raster at 600 dpi; this is
the full-color path, not the Gray/sparse-K configuration.  The retained
coverage fixture contains material data in every decoded plane, and the source
JBIG sizes are Y/M/C/K = 695,018/1,309,679/1,084,263/357,045 bytes.

The generalized review builder was run with that retained stream as `--source`.
It produced
`/private/tmp/dell-hbpl-pe-isolation/blue-hold.clean-room-jbig.pe6-63-zeroed.REVIEW-ONLY.prn`:
3,446,799 bytes, SHA-256
`a7e0074e4a062728fe06db23c91d2be261b4da759c4f732c1ff01c40e0aa1280`.
Each clean-room Y/M/C/K stream decodes pixel-for-pixel to the corresponding
original decoded plane; all have the recovered 10,240×6,828 BIH, `L0=128`,
options `0x40`, and 54 SDRST endings.  Their new lengths are
695,052/1,309,725/1,084,296/357,142 bytes (total 3,446,215), so the only PS
bytes changed are the proven little-endian payload-length field at +16
(`f5943400` → `c7953400`) and the four little-endian 24-bit plane-length
fields at +26/+30/+34/+38.  PJL, JP, every other PS setting byte, PE bytes
0–5, and the EOJ trailer are preserved; PE bytes 6–63 are zero only as the
same explicitly experimental, one-capture condition.  The 210-byte total size
increase and exact retained/replaced ranges are recorded beside the artifact in
its `.report.json`.  This second candidate has **not** been sent to a printer
and is awaiting review/approval.

### Reported blue-hold result and color-diagnostic review candidate

The user reported a successful physical print of the blue-hold clean-room
candidate at `192.0.2.10:9100`:
`/private/tmp/dell-hbpl-pe-isolation/blue-hold.clean-room-jbig.pe6-63-zeroed.REVIEW-ONLY.prn`,
3,446,799 bytes, SHA-256
`a7e0074e4a062728fe06db23c91d2be261b4da759c4f732c1ff01c40e0aa1280`.
The reported output was a blue patch grid.  The retained source preview is a
**3-column × 4-row** blue grid with a darkening blue progression; there is no
retained photograph or scan of the paper, so the user’s description of it as a
“4×4” grid cannot be independently reconciled with the source.  This confirms
acceptance for this artifact/capture only, not PE semantics or another page.

`fixtures/color-diagnostic-page.ps` is a deterministic A4 source page with
separate cyan, magenta, yellow, and black patches; six neutral gray patches;
eight mixed-color patches; and .25/.5/1-point horizontal and vertical line
groups plus 6/8/10-point text.  It was rendered offline to a PDF and passed
through the original PPD/filter locally with `ColorModel=RGB PageSize=A4`,
24-bit RGB at 600 dpi.  The original retained stream is
`/private/tmp/dell-color-diagnostic-review/color-diagnostic.original.prn`
(2,123,307 bytes; SHA-256
`5202b8b6c0612ecb86e09e6757cdd69fd36137d97069262e8cb77cd906612595`).

The offline clean-room review candidate is
`/private/tmp/dell-color-diagnostic-review/color-diagnostic.clean-room-jbig.pe6-63-zeroed.REVIEW-ONLY.prn`,
2,123,502 bytes, SHA-256
`ff76b17d1c4fafe2a780398d15cba95969faaea6ffe85faec421df6f3fa59611`.
Every replacement Y/M/C/K stream decodes pixel-for-pixel to its original plane
and has the recovered 10,240×6,828/`L0=128`/54-SDRST profile.  The envelope
keeps PJL, JP, PS settings, PE bytes 0–5, and the trailer verbatim; it changes
only the proven PS payload/plane length fields (+16/+26/+30/+34/+38), replaces
the four JBIG streams, and uses zero at PE +6..+63 as an explicitly
experimental one-capture choice.  Its report records the full envelope:
PS=444, payload=508..2,123,418 (2,122,911 bytes), PE=2,123,419, EOJ=2,123,483.
Its later user-reported physical outcome is recorded in the following section;
this construction record itself does not imply general printer compatibility.

### Reported color-diagnostic result and raster-entry diagnostic boundary

The user reported that the color-diagnostic review chart printed visibly and
was accepted by the C1765nfw when sent to `192.0.2.10:9100`.  The artifact
was
`/private/tmp/dell-color-diagnostic-review/color-diagnostic.clean-room-jbig.pe6-63-zeroed.REVIEW-ONLY.prn`,
2,123,502 bytes, SHA-256
`ff76b17d1c4fafe2a780398d15cba95969faaea6ffe85faec421df6f3fa59611`.
That result is limited to visible rendering and acceptance of this chart; it
does not establish general colour fidelity, PE semantics, PPD-option behavior,
or acceptance of another stream.

`DellCUPSRasterPipelineDiagnostic` is a separate ARM64, test-only executable
with no production-filter, package, CUPS-queue, network, or printer-data path.
It accepts `--input` CUPS Raster, `--reference-dir` containing Y/M/C/K decoded
original-plane PBMs, and `--report`.  It consumes every actual raster row,
checks the reference P4 geometries, and writes a structured report before
returning status 3 deliberately.  It emits no JBIG or HBPL bytes.

The first run consumed the matching retained
`blue-hold.ras`: one page, 4,769×6,828, 24 bits/pixel, 14,307 bytes/line,
6,828 rows, and 97,688,196 bytes (FNV-1a-64 `8d374900088b95cf`).  It
validated the matching post-screen reference planes as 10,240×6,828 P4s with
1,280 bytes per row.  The report is
`/private/tmp/dell-hbpl-pe-isolation/blue-hold-raster-pipeline-diagnostic.json`.

It stops at the first missing evidence boundary: mapping CUPS RGB samples to
the Dell `DEFRGB2CMYK` lane values.  The provisional numeric lane convention
and the recovered downstream screen-buffer → callback-segment → JBIG-ID
crosswalk cannot bridge that boundary: the installed selector, UCR/LUT
interpolation, screening phase, and PPD behavior are not fully recovered.
Consequently there are no generated test planes or JBIG streams to compare;
the available PBMs are decoded original **post-screen** planes, not retained
raw callback captures.  This is an intentional fail-closed result, not a
plane mismatch or a substitute colour transform.  Production remains
unchanged and fail-closed.

### Offline x86_64 reference colour/selector sweep (no ARM64 conversion)

`scripts/original-raster-color-study.mjs` is a small offline-only reference
runner.  It invokes the original x86_64 `/usr/libexec/cups/filter/dlthm1z`
through `cupsfilter -e -p /etc/cups/ppd/Dell_Original_Driver.ppd` with a
retained `application/vnd.cups-raster` input, captures its stdout to a local
temporary `.prn`, and extracts/decodes the four JBIG planes with the existing
development-only `jbgtopbm` tool.  It never invokes a CUPS backend: each run
sets `DEVICE_URI=file:///dev/null`, and the captured filter log contains the
`cupsfilter`/`dlthm1z` filter chain and page progress but no connection,
backend, or socket transcript.  That proves the intended local filter-chain
path and no *observed* printer/network use; a separate kernel-level network
denial audit was unavailable because this host rejects `sandbox-exec` before
it launches (`sandbox_apply: Operation not permitted`).  stdout, stderr,
JBIG, and PBM artifacts were all retained locally under
`/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-original-raster-study-53V1Nu/`.

The 16 runs hold the original PPD and A4/RGB raster path constant while varying
one input family or option: retained RGB-grid and gray-ramp pages; separate
red/green/blue/cyan/magenta/yellow value-step pages; two spatially shifted
patches; and the RGB-grid with `ImageType=Photo`, `ImageType=Graphics`,
`Screen=Standard`, `Screen=Fineness`, `Screen=Gradation`, or
`TonerMode=True`.  The full local machine-readable result, including per-run
filter option strings, hashes, JBIG/PBM coverage, and bitwise comparisons, is
`report.json` in that directory.  Every decoded plane was exactly a
10,240×6,828 P4 bitmap, so the measurements concern decoded printer-plane
bits rather than a parser failure.

| controlled RGB-grid setting | decoded asserted bits in four numeric planes | differing bits versus Standard/Auto/Toner=False |
| --- | ---: | ---: |
| Standard / Auto / False | 11,947,678; 9,696,281; 7,864,856; 3,396,305 | baseline |
| Photo / Auto / False | 13,622,116; 10,102,646; 8,151,132; 2,773,558 | 2,799,612; 2,832,767; 2,064,376; 662,877 |
| Graphics / Auto / False | 13,622,116; 10,102,646; 8,151,132; 2,773,558 | 2,799,612; 2,832,767; 2,064,376; 662,877 |
| Standard / Standard / False | 11,947,678; 9,696,281; 7,864,856; 3,396,305 | 0; 0; 0; 0 |
| Standard / Fineness / False | 12,064,165; 9,299,420; 7,862,685; 3,338,303 | 6,558,811; 6,790,009; 5,961,439; 1,266,402 |
| Standard / Gradation / False | 12,021,117; 10,005,161; 8,235,116; 3,228,886 | 6,556,579; 6,550,480; 5,883,364; 1,198,425 |
| Standard / Auto / True | 6,810,734; 5,469,662; 4,632,808; 2,224,052 | 5,136,944; 4,226,619; 3,232,048; 1,225,829 |

**Observed facts.**  Photo and Graphics produced identical decoded results for
this specific RGB-grid fixture, but both differ materially from Standard.
`Screen=Standard` is byte-for-bit equivalent to `Screen=Auto` for this
fixture; Fineness and Gradation are materially distinct.  Turning TonerMode on
also changes every numeric plane, with lower asserted-bit counts on this
fixture.  The shifted-patch pair has nearly stable per-plane coverage
(3,865,385/3,712,812/4,397,498/4,169,447 versus
3,865,383/3,713,750/4,397,030/4,169,444) while their plane bit positions
differ, directly showing spatial screen-phase behavior.  The primary/CMY
step pages and neutral ramp produce distinct four-plane coverage vectors,
which is retained as input-to-output evidence rather than reduced to a colour
formula.

**Deductions deliberately not promoted to facts.**  Numeric plane indices are
not toner names: the previous 0/1/2/3 = provisional C/M/Y/K convention remains
an assumption.  These captures do not identify `DEFRGB2CMYK` LUT axes,
interpolation, RGB-to-lane mapping, UCR/black-generation rule, or which
library selector branch causes the Photo/Graphics equality.  Nor do they
establish a general screen origin/phase rule beyond the observed phase
sensitivity.  The ARM64 raster diagnostic therefore remains at its deliberate
RGB-to-lane fail-closed boundary; no ARM64 conversion, candidate payload, or
production-filter behavior changed in this study.

### Baseline catalogue and controlled broad-patch follow-up

The preceding 16-capture sweep remains the baseline; it was **not rerun** for
this follow-up.  In the table, coverage is the decoded asserted-bit count in
numeric planes 0/1/2/3, not a toner-name claim.  Source paths are exact.

| run | source raster | ImageType / Screen / TonerMode | coverage 0 / 1 / 2 / 3 |
| --- | --- | --- | ---: |
| rgb-grid Standard Auto False | `/private/tmp/dell-hbpl-color-analysis.Sr8I3t/rgb-grid.ras` | Standard / Auto / False | 11,947,678 / 9,696,281 / 7,864,856 / 3,396,305 |
| gray-ramp | `/private/tmp/dell-hbpl-color-analysis.Sr8I3t/gray-ramp.ras` | Standard / Auto / False | 5,324,559 / 5,394,658 / 5,824,094 / 7,810,361 |
| red-steps | `/private/tmp/dell-hbpl-lut-study.cEmboe/red-train.ras` | Standard / Auto / False | 29,764,342 / 32,856,792 / 8,701,961 / 8,091,883 |
| green-steps | `/private/tmp/dell-hbpl-lut-study.cEmboe/green-train.ras` | Standard / Auto / False | 32,511,134 / 6,982,312 / 23,236,597 / 6,702,749 |
| blue-steps | `/private/tmp/dell-hbpl-lut-study.cEmboe/blue-train.ras` | Standard / Auto / False | 7,549,424 / 24,113,818 / 32,461,908 / 5,499,543 |
| cyan-steps | `/private/tmp/dell-hbpl-lut-study.cEmboe/cyan-train.ras` | Standard / Auto / False | 10,642,865 / 7,412,298 / 29,661,878 / 8,215,702 |
| magenta-steps | `/private/tmp/dell-hbpl-lut-study.cEmboe/magenta-train.ras` | Standard / Auto / False | 7,208,727 / 31,869,552 / 10,310,936 / 6,614,830 |
| yellow-steps | `/private/tmp/dell-hbpl-lut-study.cEmboe/yellow-train.ras` | Standard / Auto / False | 32,873,261 / 8,301,027 / 8,266,142 / 7,337,902 |
| phase-shift-0 | `/private/tmp/dell-hbpl-color-analysis.Sr8I3t/shift-0.ras` | Standard / Auto / False | 3,865,385 / 3,712,812 / 4,397,498 / 4,169,447 |
| phase-shift-1 | `/private/tmp/dell-hbpl-color-analysis.Sr8I3t/shift-1.ras` | Standard / Auto / False | 3,865,383 / 3,713,750 / 4,397,030 / 4,169,444 |
| rgb-grid Photo | `/private/tmp/dell-hbpl-color-analysis.Sr8I3t/rgb-grid.ras` | Photo / Auto / False | 13,622,116 / 10,102,646 / 8,151,132 / 2,773,558 |
| rgb-grid Graphics | same `rgb-grid.ras` | Graphics / Auto / False | 13,622,116 / 10,102,646 / 8,151,132 / 2,773,558 |
| rgb-grid Standard screen | same `rgb-grid.ras` | Standard / Standard / False | 11,947,678 / 9,696,281 / 7,864,856 / 3,396,305 |
| rgb-grid Fineness | same `rgb-grid.ras` | Standard / Fineness / False | 12,064,165 / 9,299,420 / 7,862,685 / 3,338,303 |
| rgb-grid Gradation | same `rgb-grid.ras` | Standard / Gradation / False | 12,021,117 / 10,005,161 / 8,235,116 / 3,228,886 |
| rgb-grid TonerMode | same `rgb-grid.ras` | Standard / Auto / True | 6,810,734 / 5,469,662 / 4,632,808 / 2,224,052 |

Thus seven baseline runs share byte-identical `rgb-grid.ras`; the other nine
runs each use their own retained raster.  This avoids treating selector output
differences as input-page differences.

`scripts/original-raster-controlled-patches.mjs` creates one new deterministic
24-bit A4/600 Raster (`4,769×6,828`, 14,307 bytes/row) by retaining the known
`rgb-grid.ras` CUPS header and replacing only pixels.  The source artifact is
`/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-original-controlled-patches-JLtqSF/controlled-rgb-patches.ras`,
97,689,996 bytes, SHA-256
`65c03e813f9398041abe2f915302df2584b70850cbe9768420fb7b56e8ec32f4`.
It has twenty 1,050×1,200-pixel interior patches: white, black, RGB, CMY,
neutral 192/128/64/32, one-channel-only departures from white at 224 and 192,
and two dark mixed triples (96/64/32 and 32/64/96).  Each output patch is
measured in a known 2,100×1,200 corresponding decoded-plane rectangle, so
the following values are local patch coverage rather than whole-page totals.

| patch RGB | Standard / Auto / False (planes 0/1/2/3) | Photo (Graphics is identical) | Standard / Auto / True |
| --- | ---: | ---: | ---: |
| white 255/255/255 | 0 / 0 / 0 / 0 | 0 / 0 / 0 / 0 | 0 / 0 / 0 / 0 |
| black 0/0/0 | 1,119,999 / 1,260,000 / 1,260,000 / 2,397,501 | 1,137,500 / 1,410,925 / 1,260,000 / 2,275,001 | 711,665 / 774,400 / 682,400 / 1,510,833 |
| red 255/0/0 | 2,100,001 / 2,408,525 / 0 / 0 | 2,520,000 / 1,968,600 / 0 / 0 | 1,137,502 / 1,260,000 / 0 / 0 |
| green 0/255/0 | 1,802,502 / 0 / 1,319,175 / 0 | 2,520,000 / 0 / 1,306,025 / 0 | 1,120,004 / 0 / 840,100 / 0 |
| blue 0/0/255 | 64,167 / 1,260,000 / 2,244,300 / 0 | 0 / 1,890,000 / 2,520,000 / 0 | 40,834 / 715,450 / 1,214,150 / 0 |
| cyan 0/255/255 | 414,168 / 0 / 1,437,225 / 0 | 315,000 / 0 / 1,102,500 / 0 | 274,167 / 0 / 886,050 / 0 |
| magenta 255/0/255 | 0 / 1,883,450 / 0 / 0 | 0 / 1,890,000 / 164,050 / 0 | 0 / 1,043,325 / 0 / 0 |
| yellow 255/255/0 | 2,286,667 / 0 / 0 / 0 | 2,193,333 / 0 / 0 / 0 | 1,160,829 / 0 / 0 / 0 |
| neutral 192/192/192 | 350,000 / 308,450 / 400,175 / 0 | 355,833 / 315,000 / 406,750 / 0 | 245,001 / 210,100 / 275,550 / 0 |
| neutral 128/128/128 | 519,164 / 498,700 / 590,700 / 559,998 | 659,164 / 630,000 / 748,050 / 139,999 | 367,498 / 341,300 / 413,325 / 425,831 |
| neutral 64/64/64 | 618,331 / 630,000 / 636,550 / 1,160,828 | 1,119,999 / 1,030,175 / 1,181,400 / 781,664 | 530,833 / 485,600 / 557,950 / 857,496 |
| neutral 32/32/32 | 828,336 / 774,400 / 826,950 / 1,685,830 | 1,120,002 / 1,213,975 / 1,260,000 / 1,271,663 | 560,001 / 623,425 / 630,000 / 1,119,997 |
| dark mix 96/64/32 | 1,680,000 / 1,260,000 / 630,000 / 560,001 | 2,420,833 / 1,391,200 / 807,225 / 501,668 | 1,119,999 / 695,750 / 538,250 / 501,668 |
| dark mix 32/64/96 | 670,832 / 1,260,000 / 2,191,850 / 385,000 | 699,998 / 1,260,000 / 2,008,200 / 140,000 | 559,999 / 754,750 / 1,194,500 / 268,333 |

**Observed, numeric only.**  For this raster the decoded Photo and Graphics
PBMs are byte-identical in all four numeric planes (not merely equal in
coverage).  Against Standard, their fourth numeric-plane coverage changes at
neutral 128, 64, and 32 and at both dark mixes; standard TonerMode=True also
changes it.  These facts establish selector-dependent four-plane behavior on
controlled RGB inputs, including dark regions.  The source/output logs show
only the local `cupsfilter` filter chain with `DEVICE_URI=file:///dev/null`,
and all four original filters exited without errors; no backend or printer
submission occurred.

**Interpretation boundary.**  The fourth numeric plane's dark-neutral changes
are consistent with a black-generation/UCR-related path, but do **not** prove
that name, its curve, or a lane-to-toner mapping.  The recovered static library
path still only supports that `dlthm1z` selects/initializes the colour library
before its `DEFRGB2CMYK`/`UpdateCMYKUcr`/screen routines; it does not yet bind
these output bits to a complete RGB-to-lane formula.  Existing shifted-patch
captures already establish phase sensitivity, so no duplicate shifted capture
was made here.  The ARM64 raster diagnostic and production filter remain
fail-closed at the unrecovered conversion boundary.

### Controlled-raster complete selector matrix

`scripts/original-raster-controlled-matrix.mjs` completed the requested
matrix, which has **24** cells (`3 ImageType × 4 Screen × 2 TonerMode`).  It
reused the four earlier controlled-raster captures and generated only the 20
missing cells through the explicit-PPD `cupsfilter` chain.  Every new call used
`DEVICE_URI=file:///dev/null`, redirected stdout to a local file, and was
rejected if stderr mentioned a connection, backend, or socket; no queue,
backend, ARM64 conversion, or printer was used.

The complete per-patch record is
`/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-original-controlled-matrix-aGLzEc/report.json`.
Its companion `patch-coverage.tsv` has all 1,920 numeric observations (24
cells × 20 patches × 4 planes): asserted bits, the fixed 2,520,000-bit patch
area, exact fraction, and a cropped packed-bitmap SHA-256.  The hash is the
spatial-pattern record: equal hashes mean the same bit locations, while equal
fractions alone do not.

**Measured facts.**  Photo and Graphics have byte-identical decoded bitmaps
in all four numeric planes for every Screen/TonerMode combination.  Auto and
Standard Screen are likewise byte-identical for every ImageType/TonerMode
combination.  Fineness and Gradation each differ from Auto/Standard in all
tested combinations; changing TonerMode also changes every tested full-plane
bitmap.  Standard differs from the identical Photo/Graphics pair in every
tested Screen/TonerMode combination.

| ImageType / Screen / TonerMode | neutral 128, planes 0/1/2/3 | neutral 64 | neutral 32 | dark 96/64/32 | dark 32/64/96 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Standard / Auto / False | .205595/.197540/.233929/.221799 | .244893/.249524/.252123/.459755 | .328081/.306706/.327500/.667704 | .665398/.499048/.249524/.221799 | .265707/.499048/.868135/.152460 |
| Standard / Fineness / False | .230030/.210328/.235301/.207946 | .249524/.299429/.299429/.447083 | .302158/.299429/.317248/.623810 | .653051/.452719/.299429/.252113 | .255372/.484742/.866181/.124762 |
| Standard / Gradation / False | .166349/.181472/.211718/.166349 | .311905/.300564/.359164/.499048 | .341932/.362944/.362943/.681594 | .718525/.544416/.336477/.210251 | .332698/.544414/.846869/.134021 |
| Standard / Auto / True | .145522/.135159/.163750/.168664 | .210258/.192341/.220933/.339623 | .221798/.246925/.249524/.443598 | .443598/.275516/.213135/.198664 | .221798/.298909/.473056/.106269 |
| Photo/Graphics / Auto / False | .261045/.249524/.296310/.055450 | .443597/.408075/.467857/.309604 | .443597/.480853/.499048/.503663 | .958849/.551032/.319702/.198664 | .277248/.499048/.795357/.055450 |
| Photo/Graphics / Fineness / False | .251473/.299429/.299429/.054583 | .384033/.381439/.417100/.361310 | .426920/.431344/.452719/.483452 | .953259/.577481/.313652/.163750 | .265119/.495471/.787788/.075357 |
| Photo/Graphics / Gradation / False | .332698/.338369/.362945/.041587 | .482890/.451790/.519841/.332698 | .499048/.529293/.544415/.512897 | .956508/.593566/.362943/.166349 | .332698/.544414/.801500/.041587 |
| Photo/Graphics / Auto / True | .219484/.202738/.244325/.048525 | .244893/.249524/.249524/.221799 | .281878/.257321/.272917/.365013 | .475966/.337897/.249524/.143215 | .221798/.301508/.454861/.055450 |

The TSV contains all remaining patch/cell values, including Fineness and
Gradation with TonerMode=True; no omitted row is inferred from this table.
The spatial hashes follow the same factor partition, so these are spatial
screen-pattern changes as well as coverage changes.

**Static correlation and unresolved meaning.**  The result fits the recovered
control path: `fillScreen` gives Auto/Standard descriptor value 0, Fineness
`0x200`, and Gradation `0x300`; `StartLineAlloc` copies this to source `+0x75`
as 0/2/3, and every numeric context receives the parsed TonerMode Boolean in
`UpdateScreenTonerTRC`.  Separately, the code-4 library path loads LUT record
6 and paired record 3 before its `UpdateCMYKUcr` call.  These are confirmed
call/data-flow facts, not a mathematical RGB transform.  The measurements show
that numeric plane 3 changes on dark neutrals and mixed colours, but do not
identify it as K, prove UCR semantics, assign lanes to toners, or recover LUT
interpolation or screen origin.  The ARM64 diagnostic therefore remains
fail-closed and production is unchanged.

### Exact record-6 grid chart and targeted dark-node selectors

`scripts/original-raster-lut-grid-study.mjs` generated a single exact-node
chart for all 4,913 record-6 nodes.  Its RGB values are
`0,16,…,240,255` on each recovered R/G/B axis; at node `(r,g,b)` it reads the
four bytes directly from `dlthm1zlut.dat[0x1cce4 + 1156*r + 68*g + 4*b]`.
Each source patch is 54×54 pixels at source origin `(216,216)`, which becomes
108×54 pixels in the decoded plane: exactly 6×3 complete 18×18 screen periods.
Thus its coverage average is phase-aligned and contains 18 full ordered-screen
cells.  The source chart and decoded artifacts are local only under
`/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-lut-grid-study-kWEH1I/`;
the `report.json` preserves all node bytes, four coverage fractions, and
cropped spatial hashes.

The fixed first run was Standard/Auto/TonerMode=False.  Its raw record-byte to
decoded asserted-bit-fraction Pearson matrix (rows record lanes 0–3, columns
numeric output planes 0–3) was:

| lane \ plane | 0 | 1 | 2 | 3 |
| ---: | ---: | ---: | ---: | ---: |
| 0 | .095 | .109 | **−.884** | −.262 |
| 1 | .153 | **−.926** | .052 | −.251 |
| 2 | **−.904** | .147 | .118 | −.277 |
| 3 | −.249 | −.232 | −.243 | −.078 |

The sign is expected for an *asserted-bit* fraction versus a byte that rises
toward a lighter output under this measured relation; it is not a named toner
interpretation.  The three strong inverse correlations give statistical
evidence for numeric pairings `record lane 2 → plane 0`, `1 → 1`, and `0 → 2`.
No comparably direct record-6 relationship was measured for plane 3.  The
known 18×18 period is accounted for by integral-period averaging, but the
ordinary CUPS capture reaches the null-status branch of
`UpdateScreenTonerTRC`; it does not expose a complete per-plane transfer curve
that would justify converting record bytes into predicted coverages.  This is
why the report retains raw bytes, fractions, and spatial patterns rather than
claiming an exact curve fit.

For a targeted second chart, 15 exact nodes cover neutral 0/32/…/255 and dark
mixed nodes including 96/64/32 and 32/64/96.  Each 108×108 source patch is
also period-aligned.  It was run only under the settings known to differ:
Standard Auto/Fineness/Gradation with TonerMode=False, Standard Auto with
TonerMode=True, and Photo Auto with TonerMode=False/True.  (Graphics was not
duplicated because the complete previous matrix already proved it byte-identical
to Photo.)  Selected measured tuples, in numeric-plane order, include:

| setting | neutral 128 | dark 96/64/32 | dark 32/64/96 |
| --- | ---: | ---: | ---: |
| Standard Auto False | .206019/.197917/.234396/.222222 | .666667/.500000/.250000/.222222 | .266204/.500000/.869813/.152778 |
| Standard Fineness False | .230710/.210820/.235640/.208548 | .654150/.453489/.299940/.252486 | .255873/.485682/.867798/.125000 |
| Standard Gradation False | .166667/.181799/.212406/.166667 | .719907/.545310/.337020/.210648 | .333333/.545482/.848808/.134259 |
| Standard Auto True | .145833/.135417/.164052/.168981 | .444444/.276020/.213520/.199074 | .222222/.299468/.473980/.106481 |
| Photo Auto False | .261574/.250000/.296896/.055556 | .960648/.552083/.320302/.199074 | .277778/.500000/.796854/.055556 |
| Photo Auto True | .219907/.203146/.244770/.048611 | .476852/.338520/.250000/.143519 | .222222/.302083/.455761/.055556 |

**Confirmed versus unresolved.**  The grid confirms the recovered record-6
addressing and measures its statistical relation to later screened planes.
The static code separately confirms record 3 is loaded beside record 6, but
on the ordinary no-setting-file C1765 path `UpdateCMYKUcr` only transfers its
selected endpoint word to object `+0x34`; ordinary interpolation reads record
6.  The selector/TonerMode deltas above therefore do not prove a record-3
contribution, UCR, a toner name, or a direct ARM64 colour formula.  They are
evidence for additional selector-dependent processing after (or around) the
record-6 conversion.  Production and the ARM64 raster diagnostic remain
fail-closed.

### Plane-3 dependency check: record-3 handoff and held-out nodes

The normal RGB static path is now constrained more tightly. `Initial3DLUT`
loads record 6, then record 3 immediately after it; `UpdateCMYKUcr` receives
that paired record. In the normal C1765 no-setting-file branch it selects the
record-3 endpoint according to `headerFlag` and stores it at
`LutTableInfo+0x34` (`0xff000000` for installed data). Normal
`DEFRGB2CMYK` interpolation reads record 6 using the RGB 1156/68/4 strides;
`+0x34` is read only in its special/fallback input case. This proves a
record-3 handoff, but not a normal-pixel record-3 contribution or UCR formula.

The exact 4,913-node capture rules out a single-lane explanation of numeric
plane 3: raw lane-3 versus plane-3 coverage has Pearson `−0.078`, and lane-3
groups have output ranges up to .9513. The other raw lanes are individually
insufficient too (plane-3 correlations −.262, −.251, and −.277). These are
descriptive measurements, not a multivariate formula.

`scripts/original-raster-plane3-heldout.mjs` then created 24 phase-aligned
patches: neutral half-steps 8…248 and eight dark mixed values. Every patch is
108×108 source / 216×108 decoded pixels, or 12×6 complete 18×18 periods. Only
Standard/Auto/False, Standard/Auto/True, and Photo/Auto/False were run
offline. The decoded results and all eight bracketing record-6 bytes are at
`/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-plane3-heldout-XnZh1Z/report.json`.

For held-out neutrals 8/8/8, 24/24/24, 40/40/40, and 56/56/56, all eight
bracketing record-6 lane-3 bytes are zero, yet Standard/Auto/False plane-3
coverage is .944444, .775463, .666667, and .532407. Dark 88/56/24 and
24/56/88 also have all-zero bracketing lane-3 bytes but give .222222 and
.199074. With the same zero-corner inputs, TonerMode=True changes the neutral
sequence to .585648, .500000, .444444, .379630; Photo changes it to .719907,
.594907, .444444, .370370. This rejects record lane 3 alone as sufficient for
output plane 3 and confirms later selector-dependent processing.

It remains unresolved whether plane 3 derives from other record-6 lanes, a
later cross-lane operation, a special conversion branch, or a record-3 path
outside ordinary interpolation. These observations do not discriminate those
possibilities, so no toner/CMYK name, UCR claim, or ARM64 formula is added.
Production and the ARM64 raster diagnostic remain fail-closed.

### `Buffer2Color` caller/return trace: pointer-field correction

A fresh read-only trace of the original dylib corrects an important shorthand
in the earlier notes: `SOURCEINF+0x88`, `+0x90`, and `+0x98` are **pointer
fields** in each `0x1e0` per-source record, not inline buffers. For source
context `s`, `Buffer2Color(s)` at `0x2eb41` executes:

```text
lineBytes = *(u32 *)(SOURCEINF + s*0x1e0 + 0x04)
channels  = *(u8  *)(*(ptr *)(SOURCEINF + s*0x1e0 + 0x108) + 0x00)
memcpy(*(ptr *)(SOURCEINF + s*0x1e0 + 0x90),
       *(ptr *)(SOURCEINF + s*0x1e0 + 0x88), lineBytes * channels)
*(u32 *)(SOURCEINF + s*0x1e0 + 0x14) += 1
```

For the recovered four-channel RGB path this is the same lane-preserving
`4*width` copy, but now with the correct source/destination pointer semantics.
It neither reads `+0x98` nor calls a screen routine before returning.

`StartPixelToLine(s)` at `0x2d740` allocates a 0x28-byte line-allocation
object and stores its pointer at source `+0x108`; it initializes byte `+0x00`
there from `ChannelNumber(source+0x72)`. It selects the conversion callback by
writing a function pointer at
`SOURCEINF + s*0x1e0 + source[+0x1c]*8 + 0x140`. For the recovered RGB
source/destination condition it writes `Buffer2Color`; other selector paths
write `Buffer2Color16`, `Buffer2CMY*`, `Buffer2Key`, or line-conversion
callbacks instead. For wide/16-bit paths it also stores source pointers
`+0x80`, `+0x88`, and `+0x98` into the allocation object at `+0x10`, `+0x20`,
and `+0x18`, respectively. This establishes the selector setup but not the
later caller that invokes the selected pointer.

There are **zero direct callers** of `Buffer2Color` and one address-taken
reference: `StartPixelToLine`. The next invocation is therefore an indirect
call through the `+0x140` function-pointer slot, which the static caller graph
cannot resolve. On return, the only proven side effect is source `+0x14`'s
increment. The first recovered screening routine (`ScreenBit2CMYK`) instead
reads samples rooted at source `+0x98` and thresholds rooted at screen state
`+0x120→+0x18`; no static copy, pointer swap, or direct alias connects the
`+0x90` destination pointer to that sample pointer. This is the exact missing
bridge, across every selector path examined.

The phase-aligned exact-grid captures are consistent with a later transform
because they show selector-dependent screened output after the same setup, but
they cannot identify the indirect callback target, pointer values, or a
`+0x90`→`+0x98` transfer. The least-invasive resolving observation is an
offline-only trace of one original-filter run that records: (1) the selected
`+0x140` function pointer immediately before invocation, (2) the three pointer
values at `+0x88/+0x90/+0x98`, and (3) one fixed pixel's four bytes before and
after the indirect call. Existing Rosetta LLDB, DTrace, and hardened-runtime
interposer attempts cannot make that observation on this host. No ARM64 or
production change is justified; both remain fail-closed.

### Record-6 lane to JBIG trace: exact joins and the remaining gap

The full normal-RGB trace can now be stated without assigning toner names.
For pixel `p`, `DEFRGB2CMYK` reads four bytes from each selected/interpolated
record-6 node and writes the packed result at `SOURCEINF+0x88 + 4*p`:
record lane 0→`+0x88+4*p+0`, lane 1→`+1`, lane 2→`+2`, lane 3→`+3`.
`Buffer2Color` then performs `memcpy(SOURCEINF+0x90, SOURCEINF+0x88,
4*width)`, preserving all four byte offsets. No swap, curve, screen-table
lookup, or selector/TonerMode branch occurs in that copy.

| stage | proven read/write | transform | limit |
| --- | --- | --- | --- |
| Record-6 interpolation | record node offsets 0/1/2/3 → `SOURCEINF+0x88+4*p+0/1/2/3` | fixed-point weighted interpolation, right shift 7 | byte lanes are numeric only |
| Line staging | `+0x88` → `+0x90`, `4*width` bytes | exact `memcpy` | no lane-to-screen-buffer store recovered |
| Screen table/state | per-context state `+0x18` contains four threshold-buffer pointers; its `+0x10` carries bounds | on the non-null-status path only, `UpdateScreenTonerTRC` rewrites buffer `q` from itself through curve `[2,1,0,3][q]`: `clamp(2*v-curve[v])` | ordinary offline CUPS jobs take its null-status return, so this transform is not established as active in the captures |
| Screening callback | `ScreenBit2CMYK` reads sample inputs rooted at `SOURCEINF+0x98` and threshold entries rooted at screen state `+0x18` | compare/pack one-bit output | the writer linking `+0x90` lane offsets to `+0x98` numeric inputs is not recovered |
| Callback packing | line object `+0x28` is cleared; segment pointers are at `+0x30/+0x38/+0x40/+0x48` | numeric buffer/segment index is preserved within this callback | default callback selection is not traced for every RGB setting |
| Filter split | `dupUnlockBuffer*` copies `2B` bytes at offsets `0/2B/4B/6B` | to filter symbols `one_bitbuffC/M/Y/K` | symbols do not prove upstream lane identity |
| JBIG | `one_bitbuffC/M/Y/K` → IDs `1/2/3/0` | each full-page packed buffer is compressed separately | ID is a final routing fact, not a converter-lane name |

If `ScreenBit2CMYK` is the active callback, numeric screen buffer 3 reaches
callback segment 3 and then `one_bitbuffK`/JBIG ID 0. That does **not** prove
record-6 lane 3 reaches numeric buffer 3: the untraced `+0x90`→`+0x98`
bridge is exactly where the original code may preserve, permute, or otherwise
transform lanes. Therefore the static result is neither “lane 3 directly
reaches output plane 3” nor “lane 3 reaches it through a recovered screen
curve”; it is an unresolved earlier bridge.

The exact-grid capture is a supporting cross-check only. Its 54×54 source
patches / 108×54 decoded patches average 18 complete screen periods, yet
record lane 3 versus decoded numeric plane 3 has only −.078 correlation,
while lanes 2/1/0 show strong inverse relationships to decoded planes 0/1/2.
The held-out phase-aligned patches preserve the same negative result. These
density observations support the static boundary but cannot prove a routing
permutation or formula. Toner labels remain provisional; no ARM64 conversion
or production change follows.

### Normal record-3 updater trace versus numeric output plane 3

This pass traced the ordinary code path rather than extending a correlation
model. `Initial3DLUT` calls `UpdateCMYKUcr(object, SOURCEINF+0x3c,
headerFlag)` after loading paired record 3 immediately after record 6.
`UpdateCMYKUcr` at `0xde96` first calls `VerifySettingFile(4)`. In the normal
`VerifySettingFile(4)==0` branch it performs only the following state flow:

```text
record3 = object + object[+0x2c] + object[+0x20]
source  = record3 + (headerFlag ? object[+0x20] - 4 : 0)
object[+0x34] = *(u32le *)source
```

For the installed normal selection this is record 3's final word
`0xff000000`. The updater has no load from record-6 node bytes/lane 0–2, no
load of the PPD Screen/ImageType/TonerMode state, and no per-pixel loop in this
branch. Selector state can choose the table-loading route *before* this call,
but it is not an input read by this normal updater. TonerMode is separately
passed later to `UpdateScreenTonerTRC`; it is not an updater argument or
normal-branch read.

The normal per-pixel converter is distinct: `DEFRGB2CMYK` interpolates record
6 and writes its fourth numeric result byte to `SOURCEINF+0x88 + 4*p + 3`.
`Buffer2Color` copies all four bytes unchanged to `SOURCEINF+0x90`. The
record-3 state word at `+0x34` is read only by the converter's special/fallback
case, not the ordinary interpolation sequence. After that copy, the proof
ends at the later screen/callback boundary: `ScreenBit2CMYK` can route numeric
screen-buffer 3 to callback segment 3 and then the filter's named `K` buffer/
JBIG ID 0, but the selected callback and the join from byte offset 3 to that
screen buffer are not established for every normal RGB job. Thus no statement
that converter byte 3 *is* decoded numeric plane 3 is warranted.

**Paired-capture limit.** Every retained exact-grid, selector, TonerMode, and
held-out run loads the same installed record-3 endpoint under the same normal
no-setting-file path. They therefore provide many pairs that hold record 3
fixed while RGB/record-6 inputs vary (and plane-3 coverage varies), but no
legitimate pair that holds RGB/record-6 inputs fixed while varying record 3.
Creating the latter would require a separately recovered setting-file route or
a second original table selection; neither is present in the retained inputs,
and modifying the installed original artifacts would invalidate this offline
reference experiment. This is the precise reason no extra capture was made.

The static trace proves that the normal record-3 endpoint cannot be the
ordinary updater's per-pixel calculation and that it is constant across the
available captures. The captures measure plane-3 variation despite that
constant state, but cannot prove which later cross-lane/screen path produces
it. No toner name, UCR formula, or ARM64 implementation follows; production
and the raster diagnostic remain fail-closed.

### `Buffer2Color` registration and indirect-dispatch bridge

This pass corrects the earlier caller-graph gap with the actual indirect-call
sites.  All offsets in this section are relative to one `SOURCEINF` record
(`s * 0x1e0`); the analysis is from the installed original
`dlthm1zcl.dylib` (`6756d993…3068ee82b`).

#### Confirmed registration and structure layout

`StartPixelToLine(s)` (`0x2d740`) allocates a `0x28`-byte pixel-to-line
auxiliary object and stores its address at `SOURCEINF[s]+0x108`.  The
per-stage callback slot is **not** in that object.  It is the qword at:

```text
SOURCEINF[s] + 0x140 + 8 * SOURCEINF[s].stage_index(+0x1c)
```

For the recovered ordinary RGB-to-color destination branch, the source code
at `0x2dd26` stores the address of `Buffer2Color` (`0x2eb41`) in that slot.
It stores `Buffer2Color16`, `Buffer2CMY*`, `Buffer2Key`, or a line-conversion
routine only on the distinct source/destination-depth branches.  The callback
signature is one integer, `s`; it receives no row or buffer pointer as an ABI
argument.

The three requested fields are qword pointer fields in the same source record:

| field | allocation / producer proven by code | `Buffer2Color` use |
| --- | --- | --- |
| `+0x88` | `_StartColorConvert` allocates it as `8 * width`; ordinary `DEFRGB2CMYK` writes interleaved four-byte values through it | source pointer for `memcpy` |
| `+0x90` | `_StartLineAlloc` allocates the line staging allocation; it also builds the per-channel pointer table at `+0x98` to address slices within it | destination pointer for `memcpy` |
| `+0x98` | `_StartLineAlloc` allocates a qword table of per-channel pointers into the `+0x90` allocation | not dereferenced by `Buffer2Color`; later screen code reads it |

Thus the actual pointer *values* are runtime heap addresses and cannot be
recovered from disassembly.  `Buffer2Color(s)` loads the qwords at `+0x90`
and `+0x88`, calls `memcpy(dst, src, line_bytes * channel_count)`, then
increments `SOURCEINF[s]+0x14`.  It neither reads nor writes `+0x98`.

#### Every recovered indirect dispatch through the `+0x140` stage slot

The following six call-site families all dispatch the same source-stage slot,
with exactly one explicit callback argument: `EDI = s`.  The slot index is the
current `SOURCEINF[s]+0x14`; a callback such as `Buffer2Color` advances that
index itself.

| caller and call instruction(s) | callback argument / pointer-state available at dispatch | immediately after return |
| --- | --- | --- |
| `_NTDCMS`, `0x2a07d` and `0x2a193` | `EDI=s`; `RAX=SOURCEINF`, `RCX=current +0x14`, then `call [RAX+RCX*8+0x140]`. The three fields remain in the source record and are not passed in registers. | Measures time, rereads `+0x14`, and invokes the next stage while it is `< +0x20`; this is the normal row pipeline. |
| `_NTDCMS_OUT`, `0x2b23a` | `EDI=s`; same stage-slot expression with current `+0x14`. | Measures time and continues stages until the final pending stage; it first records its output argument in line-output object `+0x18`. |
| `CloseNTDCMS`, `0x2a2f0` | `EDI=s`; same stage-slot expression. | Rereads `+0x14` and drains remaining callbacks across each close-status transition. |
| `CloseNTDCMS_OUT`, `0x2b924`, `0x2b99c`, `0x2ba14`, `0x2ba8c`, `0x2bb04`, `0x2bb7a` | `EDI=s`; same expression, reached respectively after CIS, descreen/scale, color-remove, filter, scale-output, and RET close-status transitions. | Each path rereads `+0x14` and either dispatches the next stage or advances its status machine. |

These are generic pipeline dispatchers.  They prove that the `Buffer2Color`
address-taken reference is invoked indirectly when its stage index becomes
current; there are no direct calls to that function.  They do **not** expose
the heap values in `+0x88/+0x90/+0x98`, because the callbacks access global
`SOURCEINF` themselves.

#### Proven downstream boundary

The registration order makes the immediate next consumer mechanically clear:
after `Buffer2Color` increments `+0x14`, `_NTDCMS` rereads that field and
dispatches the next registered stage.  But static analysis cannot prove the
specific next pointer selected for every ordinary RGB job from the available
decompilation alone.  Separately, `ScreenBit2CMYK` is proven to consume
`+0x98` as a per-channel pointer table and write the packed callback segments;
the code examined does not prove which registration sequence joins the
`Buffer2Color` stage to that screen routine for each selector/PPD state.

The smallest decisive offline observation is an instrumented, file-only run
of the original filter that records, for a fixed source index and one row:

1. the `+0x140` target and `+0x14` index immediately before and after each
   indirect dispatch;
2. the runtime pointer values held at `+0x88`, `+0x90`, and `+0x98`; and
3. four bytes at a fixed pixel through the `+0x88` source, `+0x90` staged
   row, the relevant `+0x98` slice, and the callback segment.

That observation must be made in a local stdout-to-file reference run and
would establish the missing screen bridge without touching a printer.  The
available Rosetta/debugger environment has not permitted such instrumentation,
so no ARM64 conversion or production-filter change is justified.

### Updated-Ghidra re-import check (no changed callback interpretation)

Both original x86_64 artifacts were imported into a separate Ghidra 12.2
project at `/private/tmp/dell-c1765-ghidra-12.2-callback-review/CallbackReview`:
`/usr/libexec/cups/filter/dlthm1z` and
`/Library/Printers/Dell/lib/dlthm1zcl.dylib`.  The existing project and its
annotations were not opened or modified.

The updated importer independently identifies both inputs as
`x86:LE:64:default:gcc` Mach-O files and completes its disassembly/reference
analysis.  However, this bundled Ghidra installation lacks the required
decompiler executable (`os/mac_arm_64/decompile`); both imports report that
the decompiler-dependent analyses could not start.  It therefore produced no
new pseudocode, indirect-call target resolution, or data-flow fact capable of
changing the instruction-level result above.

Accordingly, the prior interpretation stands unchanged: `StartPixelToLine`
registers `Buffer2Color` in the dynamic `SOURCEINF + 0x140 + 8*stage_index`
slot, and the generic dispatchers invoke it with source index `s` before
continuing according to the callback-updated `+0x14` index.  The runtime
`+0x88/+0x90/+0x98` pointer values and the selected downstream screen bridge
remain unproven and require the already-described file-only instrumentation;
the ARM64 diagnostic and production filter remain fail-closed.

### x86_64 instruction-only per-source callback-chain audit

This audit uses the original library's x86_64 instruction listing and its
symbol/cross-reference labels only; it does not rely on pseudocode.  A source
record is `SOURCEINF + s*0x1e0`.  Every registered stage occupies the qword
slot `record+0x140 + 8*record[+0x1c]`.  `CreateNTDCMS(s)` calls the following
constructors in this exact instruction order (calls at `0x2954f` through
`0x29612`); each constructor can append zero or more stages depending on its
own branch conditions:

```text
CheckCisInfo → StartDscrnScale → CheckColorRemove → CheckAdjustInput
→ StartGroundSearch → CheckFilter → StartColorConvert → StartPixelToLine
→ CheckAdjustOutput → StartScaleOutput → StartGroundRemove → StartHalftone
→ StartRET → StartLineOutput
```

The dispatchers `_NTDCMS` (`0x2a07d`, `0x2a193`), `_NTDCMS_OUT`
(`0x2b23a`), `CloseNTDCMS` (`0x2a2f0`), and the six close-status sites in
`CloseNTDCMS_OUT` all issue `call qword ptr [SOURCEINF + s*0x1e0 +
8*current_stage + 0x140]` with `EDI=s`.  They pass no row, buffer, or screen
pointer as an ABI argument.  On return they reread `record+0x14`; if it is
below `record+0x20`, they dispatch the newly-current slot.  Thus the
stage-index update is owned by each callback, not by the dispatcher.

| constructor position | registration evidence and possible callback target | pointer/state facts proven by instructions | callback completion fact |
| --- | --- | --- | --- |
| Input/status setup (positions 1–6) | `CheckCisInfo`, `StartDscrnScale`, `CheckColorRemove`, `CheckAdjustInput`, `StartGroundSearch`, and `CheckFilter` each contain stores to the `+0x140 + 8*+0x1c` slot on conditional branches. Their exact target is branch-dependent. | These constructors operate before conversion; this pass does not assign their optional callbacks to a C1765 RGB run without a taken-branch value. | Their append operations advance `+0x1c`, establishing ordering but not a fixed slot number. |
| Color conversion (7) | `StartColorConvert` selects importer code from `record+0x30 & 0xf`; `InportDefFunction` at `0x8221–0x8231` registers `DEFRGB2CMYK` or `DEFRGB2CMYK_Gray` in the current slot. Other input/output format branches register other named `DEF*` routines. | `StartColorConvert` allocates `+0x88`. The ordinary converter writes through that pointer; it increments `+0x14` on completion. | Appends one conversion stage by advancing `+0x1c` at `0x65ea–0x65f1`. |
| Pixel-to-line (8) | `StartPixelToLine` at `0x2dd26–0x2dd73` can register `Buffer2Color` for one non-16-bit RGB/color branch; other branches register the explicitly named `Buffer2*` variants. The retained C1765 capture has not supplied the live selector values needed to prove which branch was registered. | `_StartLineAlloc` allocated `+0x90` and creates the qword slice table at `+0x98`; on its branch, `Buffer2Color` executes `memcpy(*(qword +0x90), *(qword +0x88), line_bytes*channel_count)` and does not access `+0x98`. Direct line-converter alternatives instead write through the `+0x98` qwords. | Each candidate callback increments `record+0x14`; this is the directly proven handoff to the next registered slot. |
| Output-side optional setup (9–11) | `CheckAdjustOutput`, `StartScaleOutput`, and `StartGroundRemove` contain conditional current-slot registrations. | No instruction ties their branch predicates to the retained C1765 RGB captures sufficiently to declare them absent or name their selected callbacks. | If present, they run after `Buffer2Color`, each advancing `+0x14`; if absent, the next slot is the halftone stage. |
| Halftone/screen (12) | `StartHalftone` selects exactly one of `StartDiffusion`, `StartScreen`, or `StartDither` at `0x23ded–0x23e44`. `StartScreen` contains the concrete callback registrations: `ScreenBitN`, `ScreenBit8`, `ScreenPlaneN`, `ScreenCMYK`, `ScreenFixCMYK`, `ScreenObjCMYK`, `ScreenBit2CMYK`, and related shift/key variants. `ScreenBit2CMYK` is stored at `0x37457–0x3745e` under its own branch condition. | `ScreenBit2CMYK` begins by loading `record+0xf8`, `record+0x120`, and **`record+0x98`** (`0x390f6–0x39170`). It loads four qwords from the `+0x98` table at `0x391e5–0x39209`, while screen thresholds come from `*(record+0x120)+0x18`; it clears the callback line buffer at `*(record+0xf8)+0x28`. | It increments `record+0x14` at `0x393e8`. This is a proven screen-input use of `+0x98`, not a proof of which numeric lane feeds which slice. |
| RET and output (13–14) | `StartRET` conditionally stores a callback at `0x2f4c9`; `StartLineOutput` stores `BitToDevice` (or monitor/byte alternatives) at `0x24c85–0x24ce8`. | `BitToDevice` calls callback `record+0x128`, copies from the line-output object, then calls the four-argument callback at `record+0x130`. | `BitToDevice` assigns `record+0x14 = record+0x18` after output. |

**Proven stop and remaining runtime bridge.** The static chain now reaches the
screening family: for the `ScreenBit2CMYK` branch its input is the four-qword
table stored at `record+0x98`, and its threshold state is `record+0x120`.
What the listing does *not* establish is the runtime value of `record+0x98`
at the `Buffer2Color` dispatch, which table entry/slice the selected screen
callback consumes for a particular C1765 RGB selector path, or whether any
conditional stages between the copy and screen callback rewrite it.  No name
or density correlation can bridge that gap.

The smallest adequate offline observation is a local, stdout-to-file original
filter run with an instrumentation breakpoint/log hook on the dynamic
`+0x140` dispatch: record `s`, `+0x14`, target address, and qword values
`+0x88/+0x90/+0x98` before/after each callback, then record the selected
`+0x98` table entry and its first four bytes when the screen callback starts.
That captures the one missing runtime pointer relationship without contacting
the printer.  Until it exists, this remains a static stop; the ARM64 path and
production filter stay fail-closed.

### Offline copied-filter instrumentation feasibility: `SOURCEINF+0x98`

This pass tested the least invasive executable-only route before considering
any code patch: an ad-hoc-signed, temporary copy of `dlthm1z` under
`/private/tmp/dell-sourceinf-offline-probe/filter/dlthm1z-copy`, launched by
the analysis-only wrapper
`scripts/run-original-filter-copy-with-dyld-trace.sh`.  `cupsfilter` resolved
the wrapper through a temporary `CUPS_SERVERBIN`, using the retained
`white.ras`, explicit original PPD, `DEVICE_URI=file:///dev/null`, and local
stdout redirection.  No installed executable, installed library, queue, or
production source was changed.

The wrapper sets `DYLD_INSERT_LIBRARIES` *after* CUPS has sanitized its child
environment.  Its x86_64 trace dylib loads successfully (stderr records
`sourceinf-probe: trace loaded`), whereas the same variable passed directly
to `cupsfilter` is stripped.  This establishes a viable copy-only loader
boundary for ordinary imported calls.  The copied filter emits a 1,524-byte
offline stream and exits successfully.

The temporary trace also interposed `dlopen` and tried to redirect only the
exact original colour-library pathname to an unchanged temporary library copy.
It received no such call, even with `DYLD_FORCE_FLAT_NAMESPACE=1`.  Therefore
the original filter's actual library-loading path does not pass through this
interposable `dlopen` symbol in this run.  The trace cannot obtain a handle to
the colour library, and a direct write/read hook at `ScreenBit2CMYK` is not an
imported call boundary: its `+0x98` load is an internal instruction.  No
runtime `SOURCEINF+0x98` value or post-`Buffer2Color` slice was captured.

The trace run was compared before drawing that conclusion.  The unmodified
installed baseline and copied-filter trace each had 1,524 bytes; their only
nine differing bytes were within the known variable region `ESC PE < + 6..63`
(PE begins at offset 1,441).  Zero-normalizing that region makes the two files
byte-identical, including PJL, JP, PS, JBIG payload, and trailer.  This proves
the wrapper/injected constructor did not otherwise disturb this reference
execution, but it does **not** prove the unused temporary colour-library copy
was loaded.

**Stop condition.** Reaching the requested read needs either (a) a permitted
Rosetta-aware debugger that can stop at the internal `ScreenBit2CMYK+0xa2`
load and read the source record, or (b) a copied-library binary patch/trampoline
at that internal instruction.  The first is unavailable on this host; the
second changes the colour library's instruction path and cannot meet the
requirement to preserve the original execution path merely by inference.  It
was not attempted.  The precise missing values remain the runtime qword at
`SOURCEINF[s]+0x98`, its four qword entries, and the active screen callback's
selected entry for the same `s`/row.  ARM64 and production remain fail-closed.

### `ScreenBit2CMYK` copy-only trampoline assessment

The exact x86_64 instruction sequence in the original colour library was
inspected before any patch attempt.  At library address `0x39170` the bytes
are `48 8b 84 3e 98 00 00 00`:

```asm
movq 0x98(%rsi,%r15), %rax
```

Immediately before it, the function has loaded `RSI` from global `SOURCEINF`
and formed `R15 = s*0x1e0`; therefore this instruction is the direct load of
the requested runtime qword `SOURCEINF[s]+0x98`.  The next instructions are
`movq %r15,-0x88(%rbp)` and `movq 0xf8(%rsi,%r15),%r11`.  The instruction does
not modify flags; on the original path it changes only `RAX` to the pointer
value.

A preservation-correct trampoline would have to capture that pointer, set
`RAX` to the original load result, preserve every other register and flags,
leave the original stack alignment unchanged, and resume at `0x39178`.  A
five-byte relative branch cannot do this in place without overwriting only
part of the eight-byte load; the remaining bytes cannot execute.  A 14-byte
absolute branch would overwrite the next instructions too, requiring exact
replay of both their register/memory effects.  No unused executable code cave
or in-image trampoline section was established in the copied library, and an
injected dylib has an ASLR-relative address that is not guaranteed to fit a
five-byte branch.  A signal-trap workaround would alter the normal exception/
signal control path and has no output-equivalence proof, so it is not an
execution-preserving observation method.

The copied-filter loader route was also checked at instruction level.  The
filter's `InitDllInterface` executes a direct call through its `dlopen` stub
at `0x10000411c` with the hard-coded colour-library pathname, then resolves
`NTDCMS`, `InitNTDCMS`, and related entry points through `dlsym`.  The
temporary injected trace library loads, but its `dlopen` interposer sees no
call even under a flat namespace.  Consequently it cannot redirect the
colour-library copy or install an out-of-library trampoline through this
boundary.  Altering the copied filter's literal pathname and independently
engineering an in-library code cave would be a different, two-binary patch
experiment; neither its control-flow preservation nor its output equivalence
is established here.

**Result:** no library instruction was patched, and no pointer trace was
accepted.  The first safe runtime observation still requires a Rosetta-aware
debugger at `0x39170` (record `RSI`, `R15`, `RAX` after the load, and the four
qwords at `RAX`) or a separately reviewed trampoline design with a provable
code-cave/relocation plan and a normalized-HBPL equivalence test.  Installed
binaries, production, and the ARM64 path remain unchanged and fail-closed.

### Record-6 to decoded-pixel exhaustive bridge test

`scripts/record6-screen-bridge-exhaustive.mjs` is an offline-only measurement
harness.  It reads the retained exact-grid and held-out decoded PBMs; it does
not invoke either filter, CUPS, a queue, or a printer.  Its report is written
to `/private/tmp/dell-record6-screen-bridge-report.json`.

**Tested model (machine-code-supported scope).** The known `record 6` four
bytes were assigned bijectively to numeric output planes in all 24 possible
orders.  For every order, each byte independently retained its value or used
the directly supported complement `255-v` (all 16 masks): 384 candidate
models.  For each candidate plane, an independent monotone threshold was
fitted for every absolute cell of the recovered 18x18 ordered screen from the
4,913 exact-grid patches.  This gives the direct lane-to-screen-buffer model
more freedom than merely comparing coverage: it predicts every output pixel
by absolute phase.  It deliberately excludes unproven cross-lane operations,
the record-3/UCR path, and selector-specific curve processing.

**Measured result.** No candidate exactly reproduced the training pixels. The
best candidate assigned record-6 lanes `[2,1,0,3]` to numeric planes
`[0,1,2,3]`, with transforms `[255-v,255-v,255-v,v]`, but mismatched
1,158,249 of 6,367,248 pixels (18.1907%).  On independent held-out captures
it mismatched 28.7120% for Standard/Auto/TonerMode=False, 26.1721% for
Standard/Auto/TonerMode=True, and 28.9663% for Photo/Auto/TonerMode=False.
The same fixed best model also mismatched the separately retained targeted
settings as follows: Standard/Auto/False 23.7344%, Standard/Fineness/False
25.2183%, Standard/Gradation/False 24.5825%, Standard/Auto/True 23.5631%,
Photo/Auto/False 22.8939%, and Photo/Auto/True 23.1503%.  These are full
pixel-pattern comparisons, not average-density comparisons.

An exact match in this experiment would have been **measured evidence only**
for a compatible bridge, not direct proof that `SOURCEINF+0x98` supplies the
screening pointer.  Since even the per-phase fitted direct model does not
match the source capture, the tested lane-to-screen-buffer bridge is rejected.
This does not identify the omitted operation; it may be an unresolved
cross-lane, record-3/UCR, selector, or callback-stage transformation.  The
runtime pointer bridge remains unresolved, and the ARM64 raster path and
production filter remain fail-closed.

### Record-6 to screen-callback reconstruction after the resolved line producer

The rejected `Buffer2Color` bridge is no longer used by this analysis.  For a
retained 24-bit RGB C1765 job, the now-proven data path through the line stage
is:

```text
record-6 interpolation result[0..3]
  → DEFRGB2CMYK writes R+0x88 + 4*p + 0..3
  → Buffer2LineCMYK writes P[0..3][i] from those same four byte offsets
  → a later, still-unidentified screen callback consumes P
```

Thus, for every exact-grid node, the four callback *input samples before any
post-line mutation* are the four bytes of that node's record-6 entry in
numeric order 0/1/2/3.  For held-out nodes they are the recovered trilinear
interpolation of the eight record-6 corners.  This supersedes the previous
candidate lane-permutation premise.  Numeric indices remain labels only; no
toner-name conclusion is made.

The retained exact-grid comparison uses `ImageType=Standard`, `Screen=Auto`,
and `TonerMode=False`.  `Screen=Auto` gives source `+0x75 = 0`; the static
Normal `ScreenBit2CMYK` candidate uses table sizes 96x6, 96x6, 108x6, and
108x6 and the instruction-level coordinates `row=line mod 6` and
`column=(3*x) mod width`.  The held-out captures are respectively
Standard/Auto/False, Standard/Auto/True, and Photo/Auto/False.  TonerMode is
not an input to `StartPixelToLine`; its later screen-state effect remains
separate.

#### Exact callback operation and why a full-PBM prediction is not yet valid

If (and only if) `ScreenBit2CMYK` is the dynamically registered screen
callback, its exact per-sample comparison is:

```text
v = P[q][x]
t0,t1,t2 = Tq[(line mod Hq)*Wq + ((3*x) mod Wq) + 0..2]
code = 0 / B / A / (A|B) across the three ordered thresholds
```

where `A` and `B` are the two bytes at `screenState+0x20 + 2*(x mod 4)`.
The routine ORs `code` into segment-q byte `floor(x/4)`.  Static initialization
starts those eight bytes as `80 40 20 10 08 04 02 01`; the branch that
registers this callback conditionally rewrites the first pair to `f0 0f`.
That conditional state is material: it changes the packed bits and cannot be
silently reduced to a universal two-bit-per-sample rule.

The retained decoded planes are 10,240 pixels wide and exact-grid patches are
measured at twice their source width.  No retained artifact gives (1) the
active `+0x140` callback target, (2) its runtime screen-state/mask bytes and
line counter, or (3) the source-to-callback `x` coordinate after the earlier
scale/descreen stages.  Applying either the initial masks or the `f0/0f`
branch masks to an assumed `x → 2*x` PBM mapping would substitute exactly the
runtime values that are absent.  It would manufacture a “first mismatch,” not
measure one, so no such value is reported.

As a deliberately weaker negative control, the pre-resolution offline
`record6-screen-bridge-exhaustive.mjs` tried all 24 lane assignments and
`v`/`255-v` choices with independently fitted per-phase thresholds.  Even
that more permissive, non-callback model could not reproduce the captures:
its best exact-grid error was 1,158,249 / 6,367,248 bits (18.1907%), and its
held-out errors were 28.7119% (Standard/Auto/False), 26.1721%
(Standard/Auto/True), and 28.9663% (Photo/Auto/False).  These numbers reject
that *weaker* model; they are not a comparison of the exact callback and must
not be used to tune its thresholds or masks.

The next sufficient offline observation is narrowly defined: log the selected
post-line callback address, `screenState+0/+4/+0x10/+0x18/+0x20..+0x27`, and
one source/callback coordinate mapping for an original stdout-to-file run.
Then record-6 supplies `P[q][x]` exactly and the callback can be compared
pixel-for-pixel, with the first mismatch and all four samples reported
without fitting.  Until that observation exists, ARM64 and production remain
fail-closed.

### `ScreenBit2CMYK`: exact static operation and capture-validation boundary

This pass revisited the selected **static callback candidate** at original
colour-library `0x38f3e`, using instructions rather than a fitted coverage
model.  It does not establish that this callback was the dynamically selected
one for every retained CUPS capture: the missing `+0x140` dispatch target is
still required for that claim.

#### Directly proven reads and writes

For source index `s`, let `R = SOURCEINF + 0x1e0*s`, `L = *(u64 *)(R+0xf8)`,
and `S = *(u64 *)(R+0x120)`.  `ScreenBit2CMYK` performs the following direct
memory flow:

| Item | Instructions | Exact operation |
| --- | --- | --- |
| Runtime sample-table root | `0x390e0` | `P = *(u64 *)(R+0x98)` |
| Four sample slices | `0x39055–0x39079` | `Vq = *(u8 **)(P + 8*q)`, `q=0..3`; the pixel loop reads `Vq[x]` at `0x390f5`, `0x3914a`, `0x39185`, and `0x391c0`. |
| Screen-state roots | `0x38f6e–0x38f7a`, `0x38ff7`, `0x39015–0x3904d` | Threshold bases come from the four qwords at `S+0x18+8*q`; the callback uses state dimensions at `S+0x10+4*q`. |
| Packed destinations | `0x39051`, `0x39080–0x39097` | The contiguous destination at `L+0x28` is zeroed, then four segment pointers from `L+0x30+8*q` are saved and OR-written. |
| Completion | `0x39258–0x39260` | `R+0x14` is incremented and `S+0` advances by `S+4`. |

There is **no input-byte lookup, complement, clamp, or lane swap** between the
`Vq[x]` load and its three comparisons in this callback.  The separately
recovered `TONERSAVECURVE` lookup belongs to `ScreenBit2ShiftCMYK`, not this
function.

The loop makes **two threshold-mask choices per input sample**, correcting the
earlier shorthand that called this a one-bit comparison.  With
`n = *(u32 *)(S+0)`, source pixel `x`, numeric buffer `q`, width `Wq`, height
`Hq`, and threshold table `Tq`:

```text
rowq = n mod Hq
colq = (3*x) mod Wq
t0,t1,t2 = Tq[rowq*Wq + colq + 0..2]
v = Vq[x]
code = 0   if v < t0
       B   if t0 <= v < t1
       A   if t1 <= v < t2
       A|B if v >= t2
```

Here `A = *(u8 *)(S+0x20+2*(x mod 4))` and
`B = *(u8 *)(S+0x21+2*(x mod 4))`; the result is OR-packed into callback
segment `q`, byte `floor(x/4)`.  `StartScreen` first initializes the eight
mask bytes at `S+0x20..+0x27` to `0x80,0x40,0x20,0x10,0x08,0x04,0x02,0x01`
(`0x36e15–0x36e3d`).  However, the static branch that registers
`ScreenBit2CMYK` requires line setting `+0xf == 2` (`0x3702b–0x372d0`) and
has already changed the first two mask bytes to `0xf0,0x0f`
(`0x36e6a–0x36e7d`); the remaining six retain the initialized values.  The
instructions prove these byte masks and OR operations, but they do not give a
safe generic interpretation as two independently packed output bits per
input sample.  The comparison/OR sequences at `0x390db–0x39137`,
`0x39143–0x3917c`, `0x3917e–0x391b7`, and `0x391b9–0x391ef` implement the
four `code` cases above independently for q=0..3.  Each segment pointer is
advanced after four source samples (`0x391f2–0x39220`), so its exact write
stride is one byte per four samples.

For the statically selected Normal table family, the original file contains
these numeric records (extracted by the analysis-only
`scripts/screenbit2cmyk-static-audit.mjs`; hashes cover exactly `W*H` bytes):

| q | static table VM address | W | H | stored phase-offset field | SHA-256 |
| ---: | --- | ---: | ---: | ---: | --- |
| 0 | `0xa36e0` | 96 | 6 | 12 | `827a56ecf449d41a292fac306bad88866d02946b8b502ac1427454753a5953de` |
| 1 | `0xa3920` | 96 | 6 | 20 | `037aa22b35f42e9ab4ef560e771c27dee6252f3bb42919ea3be68a070870d68a` |
| 2 | `0xa3b60` | 108 | 6 | 21 | `96baab83bf6efe3a97c37961666a5b0e0b0fcc4d4d4f6551b8cec113bd343df8` |
| 3 | `0xa3df0` | 108 | 6 | 15 | `f1b020ed82df1c9abcc96a1c64d85bcd9304811915c90b44fb04e5228539c690` |

The callback reads only the width/height pair for its row/column calculation.
The stored phase-offset field is written into later state storage by
`StartScreen`, but no instruction in `ScreenBit2CMYK` reads that field; it is
therefore not included in the formula.  The output line counter begins at
zero in the initialized state and increments by its initialized value one, so
the direct static phase is `rowq = line mod 6` and `colq = 3*x mod Wq` for
this Normal family.

#### Capture check and precise runtime blocker

The audit read all four exact-grid decoded P4 planes (`10240x6828`) and their
fixed patch geometry (`54x54` source to `108x54` decoded); it also read the
held-out geometry (`108x108` source to `216x108` decoded).  The doubled output
width is a measured capture fact only.  It is **not** an attribution to this
callback, a pixel-level execution match, or an identification of the callback
target.

No pixel prediction was attempted.  The retained RGB rasters and decoded
planes do not retain the four runtime `Vq` slices, `P` table qwords, selected
`R+0x140` callback target, selected screen-state/table bases, or starting
line counter.  Supplying record-6 bytes as substitutes, interpolating a
threshold surface from output, or assuming a lane assignment would fit around
exactly the unobserved bridge this work is meant to recover.  The decisive
offline-only observation is one unmodified reference row containing those
values and four sample bytes at a known `x`; together with the actual segment
bytes, it permits direct byte/pixel comparison across both exact-grid and
held-out captures.  Until that observation exists, there is no measured pixel
match to claim, the bridge remains unresolved, and ARM64 and production stay
fail-closed.

### Backward trace of the four `ScreenBit2CMYK` sample pointers

This section supersedes the earlier shorthand that treated the `Buffer2Color`
bulk copy as the established predecessor of the four screen samples.  It is a
raw-instruction audit of the original x86_64 colour library, not a runtime
trace.  Let `R` be the current `SOURCEINF` record and `P = *(u64 *)(R+0x98)`.
The callback reads `Vq = *(u8 **)(P + 8*q)` for `q=0,1,2,3`; the four reads
are at `0x390f5`, `0x3914a`, `0x39185`, and `0x391c0`.

#### Proven pointer allocation and replacement

`StartLineAlloc` constructs the pointer table before the pixel pipeline.  At
`0x24355–0x24405` it allocates backing storage at `R+0x90`, allocates the
qword table at `R+0x98`, then stores:

```text
P[q] = *(u8 **)(R+0x90) + q * (IMAGESET[+0x1c] << R[+0x76])
```

for every `q < ChannelNumber(R+0x72)`.  Therefore each of the four callback
pointer values is **proven** to be a slice of the `+0x90` allocation whenever
this initial table remains installed.  The instructions establish neither
the heap address nor the byte values in a slice.

`StartScaleOutput` is the only recovered post-line stage that replaces this
storage/table relationship.  If `R+0x34 == 0x2710` **and**
`R+0x38 == 0x2710`, it takes the no-scale path at `0x3313d`.  Otherwise,
`0x32871–0x328b6` reallocates the `R+0x90` backing store and writes the
returned pointer back to `R+0x90`; `0x328d2–0x32908` rebuilds every table
entry as `P[q] = base + q*state[+0x0c]`.  Thus a scale path can replace all
four pointer values, but still makes them slices of the replacement `+0x90`
allocation.  Which predicate values and scale callback applied to a retained
C1765 run are not in a capture and remain runtime-only.

#### Where the sample bytes can be created

The static code proves two incompatible producer families; it does not prove
which family was dynamically registered for the retained RGB jobs.

| Producer family | Raw instruction evidence | input pointer / output pointer | condition or limitation |
| --- | --- | --- | --- |
| `DEFRGB2CMYK` | Its stores include `movl %edx,(%r13,%rsi,4)` at `0xb245`, rooted at `R+0x88`. | Four converted bytes per pixel are written to `R+0x88 + 4*p`. | This proves the conversion-buffer layout, not its following pixel-to-line callback. |
| `Buffer2Color` | `0x2e9b1` copies `4*width` bytes from `*(u64 *)(R+0x88)` to `*(u64 *)(R+0x90)`. | `+0x88 → +0x90`; no `+0x98` qword is read or written. | It preserves the source byte order and does not deinterleave the four planes. Its selection is conditional on `R+0x72`, `R+0x71`, and format flags rooted at `R+0x30`; their C1765 runtime values were not captured. |
| Direct line converters | `Buffer2LineColor` at `0x2e3fe` reads `R+0x88` and stores components through the `R+0x98` qword entries; the `Buffer2LineCMY*` / `Buffer2LineCMYK*` variants use the same table family. `Color2LineColor` at `0x2dccf` writes the table slices from `R+0x80`. | Interleaved conversion/input data → individual `Vq[row]` bytes. | These are candidate registrations selected by the same branch family. The listing proves their writes but not their use in a retained capture. |

Consequently, the strongest static conclusion is: the screen callback samples
four `+0x90` slices, but their contents can arrive either through a bulk copy
or a direct planar line writer.  A claim that the decoded planes derive from
the `+0x90` *copy* specifically would require the missing runtime dispatch
target and selector state.

#### Registered stages after pixel-to-line

The dispatcher invokes the qword at `R+0x140 + 8*R[+0x14]`; callbacks advance
`R+0x14` themselves.  The following post-pixel constructors may append a
stage in that order.  All conditions below are instruction facts, but no
retained capture records their branch values.

| Constructor / possible stage | registration condition | pointer input and output | effect on four samples |
| --- | --- | --- | --- |
| `CheckAdjustOutput` → `AdjustBalancePrnt` | `*(u64 *)(R+0xb8)` is non-null and config byte 0 has bit `0x08`; `R+0x30 & 0x70 != 0` selects print mode. | Reads each `Vq` from `R+0x98`; maps `Vq[row]` through the q-specific 256-byte table rooted at `config+0x10`; writes the same `Vq[row]`. | Modifies sample bytes in place; does not replace pointers. |
| `CheckAdjustOutput` → `AdjustBalanceMntr` | Same config test, with `R+0x30 & 0x70 == 0`. | Reads/writes the `R+0x90` backing bytes directly through the same config-table family. | No table-pointer store. It affects samples only through the proven initial/rebuilt `+0x90` slice aliases. |
| `StartScaleOutput` → `UpScale*` / `DownScale*` | Scaling is skipped only for the two `0x2710` fields above; other selection depends on geometry/status fields not recoverable from captures. | Several callbacks read/write `Vq` through `R+0x98`; others use `R+0x90` directly. The setup reallocation/rebuild described above is proven. | Can replace backing storage and all four pointers; the selected transform and resulting bytes remain runtime-only. |
| `StartGroundRemove` → gray/RGB loop | `R+0x31 & 0x10` must be set; it registers only for the recovered one- or three-channel `ChannelNumber(R+0x72)` cases. | Both `GroundRemoveGrayLoop` and `GroundRemoveRGBLoop` read/write `R+0x90` in place; the RGB loop also calls RGB-to-YUV/histogram helpers. | Does not store `R+0x98`; it can alter aliased sample bytes, but whether it is eligible for the four-sample callback path is unresolved. |

#### What still needs offline observation

The unresolved value is not a candidate toner lane or a fitted pixel value.
For one stdout-to-file, `DEVICE_URI=file:///dev/null` reference run, the
smallest observation is: record `R+0x72`, `R+0x71`, `R+0x30`, and each
dynamic `R+0x140` target; before/after every target record `R+0x90`, `P`,
`P[0..3]`, and a fixed sample byte range.  At the selected screen callback,
also retain its line number and output segment bytes.  This would decide
bulk-copy versus direct-planar production, identify any adjust/scale/remove
mutation, and permit a pixel-level check without substituting values.  Until
then, pointer ancestry is statically bounded as above but the runtime
data-flow bridge remains unresolved; the ARM64 diagnostic and production
filter stay fail-closed.

### C1765 RGB pixel-to-line predicate resolution

This raw-instruction pass resolves the producer selection for the retained
24-bit RGB C1765 descriptors and corrects the earlier `Buffer2Color` claim.
It does not use decoded-plane density or conventional CMYK naming.

#### Descriptor-to-source instruction path

The original filter's 24-bit RGB path sets `_OutputColorID=1`.  Its direct
baseline store makes descriptor `HTMethod` (`+0x18`) `0x44`; `ImageType`
Standard/Photo/Graphics leaves that word `0x44`, and the C1765 `dlthm1z`
`HTPath` basename is proven not to override it.  The same filter setup sets
the descriptor input/output color codes to 2/4.  `InitNTDCMS` copies the
descriptor to `IMAGESET`; `StartLineAlloc` then performs these stores:

```text
0x23f00–0x23f04: SOURCEINF[+0x30] = IMAGESET[+0x18]  // HTMethod = 0x44
0x23f49–0x23f4e: SOURCEINF[+0x71] = IMAGESET[+0x38]  // input code = 2
0x23f53–0x23f57: SOURCEINF[+0x72] = IMAGESET[+0x39]  // output code = 4
```

`ChannelNumber(4)` initializes the pixel-to-line auxiliary object's byte 0
to four at `0x2d619–0x2d62e`.  The filter clones the initialized descriptor
for all four contexts before the other three `InitNTDCMS` calls, changing only
the lock/output callback pair.  Thus the same three selector inputs reach all
four per-source registrations.  This establishes descriptors and branches;
it does not assign toner names to numeric indices.

`Screen` is deliberately outside this selection: its PPD value is copied to
`SOURCEINF+0x75`, whereas `StartPixelToLine` reads only `+0x30`, `+0x71`, and
`+0x72`. `TonerMode` is passed by the filter later to
`UpdateScreenTonerTRC`; it is not a field read or written by this registration
routine. Therefore neither setting can choose `Buffer2Color` versus the line
producer for this resolved RGB path.

#### Evaluated registration predicate

The actual library addresses below are from the installed x86_64 Mach-O
(the retained textual listing is displaced by `0x190` in this routine).
`StartPixelToLine` loads `A=R[+0x72]` and `B=R[+0x71]`, then tests
`R[+0x30] & 0x70` at `0x2d891–0x2d89e`.

| Predicate instruction path | Retained RGB value | Result |
| --- | ---: | --- |
| `testb $0x70, R+0x30` | `0x44 & 0x70 = 0x40` | Nonzero: branch to `0x2d8a0`, not the zero-mask branch that can register `Buffer2Color`. |
| `cmp B,A` at `0x2d8a0–0x2d8a2` | `2 != 4` | Continue to the output-code table at `0x2d957`. |
| range/table index | `A-3 = 1`, within `0..6` | Reads signed 32-bit entry 1 from the seven-entry table at `0x2dda8`. |
| table entry 1 | little-endian `0xfffffc90` | `0x2dda8 - 0x370 = 0x2da38`, whose instructions load `Buffer2LineCMYK` and store it in `R+0x140 + 8*R[+0x1c]` (`0x2da38–0x2da48`). |

This is a selection proof, not merely a function-name inference.  It also
shows why the earlier direct-copy conclusion was wrong: the `Buffer2Color`
registration at `0x2dd6c–0x2dd73` belongs to the *other* (`R+0x30 & 0x70 ==
0`) decision tree and is unreachable from this retained RGB state.

#### Proven sample creation after registration

The selected `Buffer2LineCMYK` function begins at `0x2dfff`.  It loads the
interleaved converter row from `R+0x88`, loads the qword table from `R+0x98`,
and, for each pixel offset `i`, executes the four byte stores at
`0x2e06e–0x2e087`:

```text
P[0][i] = input[4*i + 0]
P[1][i] = input[4*i + 1]
P[2][i] = input[4*i + 2]
P[3][i] = input[4*i + 3]
```

It increments `R+0x14` at `0x2e09b`.  Combined with `StartLineAlloc`'s
proven `P[q]` construction, this proves that the four `ScreenBit2CMYK` sample
pointers are `+0x90`-backed slices, but their **pixel data** are created by
this direct `+0x88 → +0x98[q]` deinterleave, not by `Buffer2Color`'s bulk
copy.  Numeric lane 0/1/2/3 is preserved through this one operation; no toner
label follows from that fact.

The only relevant unknown still requiring runtime observation is downstream:
which screen callback family consumes these four slices for each capture and
whether an optional post-line callback mutates them before it does.  It is
not a missing registration field.  The minimal safe observation remains an
offline, stdout-to-file dispatch log that records the post-line callback
targets and a fixed byte range before/after them.  ARM64 conversion and the
production filter remain fail-closed.

### Screen-callback state and coordinate trace

This is an instruction-level trace of `ScreenBit2CMYK` as a static candidate;
the retained captures do not preserve the dynamic `R+0x140` target needed to
establish it as the selected callback for an individual job. Let
`R=SOURCEINF+s*0x1e0`, `L=*(u64 *)(R+0xf8)`, and `S=*(u64 *)(R+0x120)`.

| field | callback use | proven lifecycle |
| --- | --- | --- |
| `L+0x00` | Loaded at `0x38f7d`; loop bound for local `x`. | Each incoming line begins `x=0`; no global X origin is read. |
| `L+0x08`, `L+0x28`, `L+0x30..+0x48` | Clears output then uses four segment pointers. | One segment byte receives four samples. |
| `S+0x00`, `S+0x04` | Loads counter; after a line: `S[0] += S[4]` at `0x3925d–0x39260`. | The only callback Y/row input and increment. Normal setup supplies increment one, but first live counter is unobserved. |
| `S+0x10` | Four signed-16 `(Wq,Hq)` pairs. | Per-index threshold dimensions. |
| `S+0x18` | Four threshold-table bases. | q row base is `Tq + Wq*(counter mod Hq)`. |
| `S+0x20..+0x27` | Pixel-loop mask pairs. | Pairs `(0,1),(2,3),(4,5),(6,7)` advance every x and wrap after 8. |
| `R+0x98` | Loads `P[0..3]`. | Resolved `Buffer2LineCMYK` writes `P[q][x]` from converter byte q at this local x. |

For each q, the code computes `rowq=counter mod Hq`, begins at
`Tq[rowq*Wq]`, compares `P[q][x]` with its next three bytes, then adds three
to that q threshold index and wraps at `Wq`. Therefore
`columnq=(3*x) mod Wq`; no slice stride, lookup, or lane swap intervenes.
The static Normal candidate has `Hq=6`, `Wq=(96,96,108,108)`, but absolute
phase still needs the first live `S+0` and post-scale line geometry.

The initializer writes masks `80 40 20 10 08 04 02 01`. It rewrites them only
when bit `0x08` of **`R+0x31`** is set: line mode `L+0x0f==1` writes `01`,
mode 2 writes `f0,0f`, and mode 4 writes `c0,30,0c,03`
(`0x36e44–0x36ea3`). For resolved RGB, `R+0x30=0x44`, so little-endian
`R+0x31=0`; no rewrite occurs. This corrects the prior `f0/0f` assertion.

`Screen` sets `R+0x75` upstream but is not read here; `TonerMode` reaches
`UpdateScreenTonerTRC`, not this registration or coordinate loop. The exact
runtime blockers are selected `R+0x140`, live `S+0/+4/+0x10/+0x18`, and
post-scale `L+0`; a file-only dispatch trace of them is sufficient. No
coordinate origin is inferred from the two-times decoded patch width; ARM64
and production remain fail-closed.

#### Corrected offline comparison result

The static audit was rerun with RGB's proven initial mask pairs
`80/40,20/10,08/04,02/01`, local-x reset, and per-q `+3` threshold advance
with wrap. It confirms the candidate's Normal-table coordinate mechanics, but
a full decoded-PBM comparison remains **blocked**, not failed: retained
captures do not contain the selected post-line callback, live `S+0` counter,
`S+0x10/+0x18` table state, or post-scale `L+0` line length. Those values set
initial threshold indices and source-to-callback coordinates for every row.

There is therefore no evidence-backed first mismatching pixel to report.
Assuming a static table/counter or an `x→2*x` mapping would substitute missing
parameters. A file-only reference trace must record selected `R+0x140`,
`L+0`, `S+0/+4/+0x10/+0x18/+0x20..+0x27`, and four `P[q][x]` bytes; it would
then permit an untuned first-mismatch report. ARM64 and production remain
fail-closed.

### Retained-capture selector and geometry sufficiency audit

The retained RGB fixtures divide into these PPD groups: the 4,913-node grid
is Standard/Auto/False; its targeted runs are Standard with
Auto/Fineness/Gradation and TonerMode False, Standard/Auto/True, and
Photo/Auto with TonerMode False/True; the held-out set is
Standard/Auto/False, Standard/Auto/True, and Photo/Auto/False. Every one is
the original PPD's 24-bit RGB, A4, 600-dpi raster. Consequently the proven
descriptor path is identical through `StartPixelToLine` for all of them:
`HTMethod=0x44`, input/output codes 2/4, `R+0x31=0`, and the
`Buffer2LineCMYK` registration described above.

`fillScreen` maps only the PPD Screen choice into source `R+0x75`: Auto and
Standard give 0, Fineness gives 2, and Gradation gives 3. TonerMode is not a
screen-callback selector input. Thus the table below is the complete
per-capture result derivable from the saved PPD options and headers alone.

| Retained group | `R+0x75` | Proven callback/table/geometry result |
| --- | ---: | --- |
| all Auto runs (grid, held-out, and targeted Auto) | 0 | No callback target, `S+0x10` dimensions, or `S+0x18` bases follows from this byte alone. |
| targeted Fineness | 2 | Reaches the Fineness table-selection family in `StartScreen`; its final branch also reads library-created mode/state fields not represented in the PPD or raster header. |
| targeted Gradation | 3 | Reaches the Gradation family branch; final table and callback remain conditional on the same unavailable state. |

The relevant `StartScreen` branches do not read CUPS header width, height,
bits/pixel, or the PPD option string directly. They read source/library fields
including `R+0x4c`, `R+0x50`, `R+0x72`, `R+0x75`, line-object `L+0x0f`, and
screen-object state at `S+0x08/+0x0c/+0x10`; the selected callback is then
stored in `R+0x140 + 8*R+0x1c`.  Of these, only `R+0x72=4` and `R+0x75` are
proven for each saved capture.  The callback's counter allocation is
zero-filled, but no retained artifact proves the state at its first actual
invocation or excludes an upstream state mutation, so its initial live value
is not promoted to a capture fact.

Likewise, `StartScaleOutput` skips scaling only when both `R+0x34` and
`R+0x38` equal `0x2710`; otherwise it selects from geometry/state-dependent
callbacks and can rebuild `R+0x90/+0x98`. The saved header and PPD establish
the input raster geometry but do not preserve the required source fields or
the selected scale callback, so they cannot derive post-scale `L+0`.

Therefore no retained capture contains enough information for a valid pixel
simulation. The smallest additional offline observation is one unmodified,
stdout-to-file original-filter row per distinct Screen value: record
`R+0x140` target, `R+0x34/+0x38/+0x4c/+0x50`, `L+0/+0x0f`, and
`S+0/+4/+8/+0xc/+0x10/+0x18/+0x20..+0x27` immediately before the callback.
That resolves selection, exact table contents/bases, initial phase, and
post-scale width without inferring any field from decoded pixels.

### Offline x86_64 harness feasibility gate

The installed `dlthm1zcl.dylib` is x86_64 and Rosetta is available on this
host. Its export table exposes `_InitNTDCMS`, `_CreateNTDCMS`, `_StartNTDCMS`,
`_NTDCMS`, `_EndNTDCMS`, `_StartScreen`, the named screen callbacks, and the
global `_SOURCEINF` / `_IMAGESET` symbols. Therefore a harness can load the
same binary without patching it, but the exports alone are not a documented
or safely reproducible raster-filter ABI.

Raw `_NTDCMS` instructions show five incoming ABI arguments (`EDI`, `RSI`,
`RDX`, `ECX`, `R8D`) and immediately call private `WhiteAllocFunction` and
`LineAllocFunction`, the writable global `WriteDebugInput/WriteDebugOutput`
hooks, dynamic callbacks from `SOURCEINF+0x140`, and filter-provided callback
pointers at `SOURCEINF+0x128/+0x130/+0x138`. The descriptor must also supply
the lock/unlock buffer callbacks and layout fields consumed by those private
allocators. None of those callback signatures, ownership/lifetime rules, or
the exact raster-to-`NTDCMS` argument mapping is exported as a header or
preserved in the retained captures.

Accordingly, an x86_64 executable can be built and launched, but it cannot
yet feed a retained raster and claim equivalent state: recreating these
unknown callback contracts would be an approximation, and a crash-free run
would not validate that it follows the original filter path. The smallest
additional artifact required is the original filter's caller-side ABI trace
for one `NTDCMS` invocation: its five argument values, the three descriptor
callback prototypes/returns, and buffer ownership through one line. With
that, a separate Rosetta harness can compare its normalized HBPL output with
the original filter's file-only output before any state observation is trusted.
Until then no harness run is performed, ARM64 remains fail-closed, and
production is unchanged.

### NTDCMS callback-ABI reconstruction boundary

The original filter's saved call trace proves this exact lifecycle for each
page: it zeroes each 0x50-byte descriptor; installs one of four filter-side
lock/unlock pairs at descriptor `+0x00/+0x08`; initializes four contexts;
copies the shared descriptor fields to contexts 1--3; calls
`StartAdjustJob(job, adjustState)` for all four; calls `CreateNTDCMS(job)`
for all four; and then calls `UpdateScreenThread(job, 4, index)` once per
context before the row-processing threads begin.  These are required setup
calls, not optional convenience functions.

At library entry, `InitNTDCMS` accepts the descriptor pointer in `RDI` under
the x86_64 System V convention and copies its 0x50 bytes into `IMAGESET`.
`CreateNTDCMS` and all dynamically registered stages use the returned job
integer in `EDI`.  `NTDCMS` itself preserves five incoming arguments in
`EDI/RSI/RDX/ECX/R8D`, but the original-filter evidence does not contain the
caller instruction sequence that assigns those registers.  The function then
calls the private `WhiteAllocFunction` and `LineAllocFunction` with addresses
of its saved `RSI/RDX` values and job/context values before dispatching the
`SOURCEINF+0x140` stage slot.

The exact contracts still missing are therefore specific, not generic:

| Required contract | What is proven | What is missing |
| --- | --- | --- |
| Descriptor callbacks `+0x00/+0x08` | Four distinct `LockBuffer*` and `dupUnlockBuffer*` (or duplex `UnlockBuffer*`) addresses are installed before `InitNTDCMS`. | Function prototypes, register/stack arguments, return convention, buffer ownership, and whether lock/unlock may retain a pointer. |
| Descriptor callbacks `+0x10/+0x18` | The library copies the first 0x50 descriptor bytes and later calls callback pointers held through source `+0x128/+0x130/+0x138`. | Which descriptor fields correspond to those source callbacks and their exact prototypes/lifetime. |
| `NTDCMS` five arguments | System V registers and private allocation calls are directly visible. | Meaning, valid sizes, alignment, and ownership of the `RSI/RDX` buffers plus `ECX/R8D` control values. |
| Adjustment/screen setup | Original invokes four `StartAdjustJob`, four `CreateNTDCMS`, and four `UpdateScreenThread(job,4,index)` calls. | `adjustState` layout and the thread/output synchronization contract. |

No mock callback, guessed allocation buffer, or synthetic `NTDCMS` argument
was used. A valid standalone harness remains blocked until one offline trace
of the original filter records the `NTDCMS` caller registers, stack words,
callback entry/return registers, and ownership transitions for a single row.
Only then can harness HBPL be compared with the original's normalized offline
output before any screen-state observation is trusted.

### Filter-side row feeder and callback machine-code trace

The installed original filter's own x86_64 listing supplies additional ABI
facts that were absent from the lifted pseudocode.  The color setup path has
four directly visible registrations before `InitNTDCMS`; its exact stores and
callback entry points are:

| Context | Registration instructions | Lock entry | Unlock entry | Descriptor fields written |
| --- | --- | --- | --- | --- |
| 0 | `0x1000069a1` / `0x1000069af` | `LockBuffer` `0x100003630` | `dupUnlockBuffer` `0x10000e7a0` | `m_ntdColor+0x00/+0x08` |
| 1 | `0x100006c9c` / `0x100006caa` | `LockBuffer1` `0x100003640` | `dupUnlockBuffer1` `0x10000e430` | `m_ntdColor1+0x00/+0x08` |
| 2 | `0x100006d3b` / `0x100006d49` | `LockBuffer2` `0x100003650` | `dupUnlockBuffer2` `0x10000e0e0` | `m_ntdColor2+0x00/+0x08` |
| 3 | `0x100006dda` / `0x100006de8` | `LockBuffer3` `0x100003660` | `dupUnlockBuffer3` `0x10000dda0` | `m_ntdColor3+0x00/+0x08` |

The separate monochrome setup path instead stores `UnlockBuffer*` at
`0x100008f3c/0x100008f4a`, `0x100009237/0x100009245`,
`0x1000092d6/0x1000092e4`, and `0x100009375/0x100009383`; it is not the
color `dupUnlockBuffer*` path traced below.  The library copies the supplied
descriptor before use, but the retained listing does not prove the exact
source-structure offset at which each copied pair is later dispatched.

Each `LockBuffer*` has a complete, directly visible contract: it reads the
corresponding filter global `one_bitlinebuffN`, returns that pointer in `RAX`,
and reads no incoming argument register or stack word.  The matching
`dupUnlockBuffer*` likewise reads no incoming argument before it uses filter
globals.  In color mode it copies four `2*ceil(FWPaperWidthInPixel/8)` byte
segments at offsets `0,2B,4B,6B` from its locked line buffer into the four
full-page destinations, advances those destinations, and returns.  Thus the
filter owns both the line buffer and full-page destinations; the library may
write only between the no-argument lock/unlock calls.  This is machine-code
fact, not a name-derived prototype.

The row feeder appears at `0x100004464`, `0x10000452f`, `0x100004822`, and
`0x1000048e4`, after `UpdateScreenThread` at
`0x100007014/0x10000702c/0x100007045/0x10000705e`.  Each uses the x86_64
System V integer/pointer registers exactly as follows:

```text
EDI = *(u32 *)(threadState + 0x1d8)   // returned library job/context
RSI = raster-row pointer (or a local reversed-row copy)
RDX = *(u64 *)(threadState + 0x1cc)
ECX = 1
R8D = *(u32 *)(threadState + 0x1d4)
call qword ptr [_pfNTDCMS]
```

No stack arguments are prepared at these sites, so all five arguments use
the System V registers above.  The row pointer lifetime is only proven until
the call returns: in the ordinary path it aliases the CUPS line buffer; in
rotation paths it is a filter-owned temporary allocation that is freed
immediately after return.  `RDX` points to a filter-owned thread-state member
but its pointee layout and lifetime contract inside `NTDCMS` are not recovered;
`R8D` is loaded from another thread-state member and its semantic unit is
also unknown.  `ECX=1` is observed but not named by code.

These remaining two unknown argument contracts prevent a faithful standalone
harness: supplying mock `RDX/R8D` values could alter private allocation or
line processing even if lock/unlock callbacks are now exact.  The needed
additional offline observation is narrowly the library's reads/writes through
the passed `RDX` pointer and the branch uses of `R8D` for one original row.
No harness is run until that contract is recovered; production stays unchanged
and ARM64 remains fail-closed.

### `pfNTDCMS` RDX/R8D caller-to-callee trace

This supersedes the earlier, broader harness blocker for the normal retained
RGB paths.  The complete filter listing has four static indirect call sites
through `_pfNTDCMS`, which was resolved by `dlsym("NTDCMS")` at
`0x100004149`:

| Worker entry | Call sites | Raster mode family | Common input-state layout |
| --- | --- | --- | --- |
| `_line_process_function` `0x100004370` | `0x100004464`, `0x10000452f` | color / `dupUnlockBuffer*` | same fields below |
| `_line_process_function_nodup` `0x100004740` | `0x100004822`, `0x1000048e4` | monochrome/uncompressed / `UnlockBuffer*` | same fields below |

The four sites differ only in direct versus rotated source row.  At every
site, the System V fifth argument is a 32-bit load from `threadState+0x1d4`;
the third is the qword value at `threadState+0x1cc`.  There are no stack
arguments.  The worker record is filter-owned main-stack storage passed to
`pthread_create` and retained until its matching `pthread_join`; the relevant
tail is established by stores immediately before each create:

```text
threadState+0x1ac = CUPS Raster row pointer
threadState+0x1b4 = saved filter value (not needed by NTDCMS call)
threadState+0x1bc = saved filter value (not needed by NTDCMS call)
threadState+0x1c4 = saved filter value (used only for rotation bookkeeping)
threadState+0x1cc = 0                  // 8-byte store
threadState+0x1d4 = (workerOrdinal + 3) >> 2
threadState+0x1d8 = NTDCMS job integer
```

The color preparation stores this shape at `0x10000744d..0x1000074a8`,
`0x1000075ba..0x100007621`, `0x100007683..0x1000076de`, and
`0x100007758..0x1000077c0`; the uncompressed preparation repeats it at
`0x10000998e..0x1000099f0`, `0x100009aed..0x100009b4f`,
`0x100009bbc..0x100009c1e`, and `0x100009c95..0x100009cf7`.  Thus the
normal call contract is directly proven, rather than inferred from the
lock/unlock names.

At `_NTDCMS` `0x29f43`, `RDX` is saved unchanged at frame `-0x80`; its first
use is as the address of that saved value (`RSI=&savedRDX`) passed to
`WhiteAllocFunction` at `0x2a02d` or `LineAllocFunction` at `0x2a147`.
`WhiteAllocFunction` does not dereference either supplied pointer.  The
line path forwards the two addresses to the selected `_LineAlloc` routine.
For the normal input, `SelectLineAlloc` reads `*savedRDX`, observes the
proven zero, selects `ImageLineAlloc`, and copies only from `*savedRSI` into
the library-owned `SOURCEINF+0x80` staging allocation.  It does not read,
write, free, or retain the null `RDX` value.  Therefore there is no RDX
buffer allocation, layout, or length in the retained normal color or
uncompressed calls: the required value is exactly a null pointer.

The alternate, unexecuted branch is also bounded by instructions.  If
`*savedRDX != 0`, `SelectLineAlloc` selects `ObjectLineAlloc`; it treats the
value as a pointer to a mutable pointer, copies `SOURCEINF+0x04` bytes from
the pointed-to source into `SOURCEINF+0x78`, and advances only the local
saved pointer by the per-source `LineInAlign` amount.  The library does not
allocate or free that underlying source.  Its producer, full allocation
length, and valid layout beyond the copied prefix are not established.  That
is an unresolved alternate contract, not a requirement for the normal
null-RDX harness profile.

`R8D` is saved at `_NTDCMS+0x11` and first compared as a signed 32-bit value
against `SOURCEINF+0x1c` at `0x29fd0`.  If the difference is positive, the
library compares it with `SOURCEINF+0x0c`: an excessive gap calls the close
stage at `SOURCEINF+0x138`; otherwise it invokes `WhiteAllocFunction` once
per missing unit before running the normal one-unit `LineAllocFunction`
loop.  Finally it adds the separately supplied `ECX` count (one at every
filter call) to `SOURCEINF+0x1c`.  Thus `R8D` is a signed 32-bit sequence or
position value controlling gap/white-allocation and close-stage decisions;
the evidence does not justify calling it a pixel width, byte count, or a
named raster coordinate.  The filter’s exact construction is the expression
above in both color and uncompressed paths.

For a narrowly normal C1765 harness, the former RDX/R8D unknowns are now
sufficiently bounded: pass a null third argument and the observed 32-bit
worker-group expression.  A faithful general harness remains blocked by the
other private callback/state contracts already listed (descriptor callbacks
at `+0x10/+0x18`, setup state, and stage synchronization); it must not
exercise the alternate non-null-RDX route until that source buffer contract
is recovered.  No harness was run for this trace.

### x86_64 retained-RGB harness construction gate

The requested harness was assessed against the actual library instructions,
not built with placeholder descriptor data.  The normal output-pair ABI is
now sufficient: `BitToDevice` calls source `+0x128` with `EDI=sourceIndex`
and uses its `RAX` return as a destination pointer; it then calls source
`+0x130` with four integer registers derived from the library line-output
object.  The installed filter's `LockBuffer*` and `dupUnlockBuffer*` read no
incoming arguments, so those extra System V argument registers are harmless
for the retained color path.  The row call can likewise use the proven
`RSI` raster row, `RDX=NULL`, `ECX=1`, and `(ordinal+3)>>2` in `R8D`.

`InitNTDCMS` provides an exact descriptor *layout*, but not a complete
retained-job value vector.  It copies 0x50 bytes and directly reads:

| Descriptor offset | Direct library evidence | Harness status |
| --- | --- | --- |
| `+0x00/+0x08` | output callback pair | recovered for the four color contexts |
| `+0x18/+0x1c` | `HTMethod`, `HTWidth` | `HTMethod=0x44` is proven for retained RGB; the small-raster width and scaling relation needed for a standalone descriptor are not preserved together |
| `+0x20/+0x24/+0x28/+0x2c/+0x30/+0x34` | scale, media, resolution, and descreen scalar fields | layout is proven, but the exact per-run scalar vector is not retained in a machine-readable fixture |
| `+0x38..+0x40` | input/output color, quality, level, and format fields | layout is proven; the original `fillImgType`/`fillScreen` results for the selected small fixture are not fully captured |
| `+0x48` | path string consumed by `StartLineAlloc` | normal retained captures do not establish a standalone ownership/lifetime value |

The 0x60-byte adjustment objects are cloned to all four contexts before
`StartAdjustJob`; the library receives each object in `RSI`, forwards it as
the third argument to `StartAdjustCurveJob`, and reads flag-controlled fields
within it.  Their full layout and the exact retained job values are not
recovered.  A zero-initialized substitute could take a simpler branch, but
would be a mock setup, not an instruction-proven reproduction.

Consequently no standalone x86_64 executable was created or run: calling the
unmodified library would require inventing the descriptor/adjustment vector
and could not establish output parity with the original filter.  The smallest
safe prerequisite is one offline original-filter record of all 0x50 descriptor
bytes and each 0x60 adjustment object immediately before `InitNTDCMS` and
`StartAdjustJob`, plus the selected source-stage list through `CreateNTDCMS`.
With those values, a Rosetta harness can first compare normalized callback
output against the same original-filter raster; only after parity can it log
screen-stage state.  The non-null-RDX route remains expressly unsupported,
and production/ARM64 remain fail-closed.

### Retained white-RGB setup manifest (harness gate)

The single retained reference selected for this manifest is
`/private/tmp/dell-hbpl-planes.vCL6xl/white.ras` (SHA-256
`a0f1d0c2232177e019b2a528f52b6105ef261ad363bd81ba2cfc269126762616`) and
its local original output `white.prn` (1,524 bytes, SHA-256
`2186dfab9349d0e021576b5c88ae6bf7239b8b1807b357f409992e798bdabae5`).
The retained `white.ras.log` records the offline chain: `cupsfilter -e -p
/etc/cups/ppd/Dell_Original_Driver.ppd`, filter arguments `1 example-user
white.pdf 1 "ColorModel=RGB PageSize=A4 Resolution=600dpi"`, and
`DEVICE_URI=file:///dev/null`; stdout was captured locally.  It records no
backend or printer connection.  Its CUPS Raster header is version 3,
little-endian, 600×600 dpi, 4769×6828 pixels, RGB/chunky, 8 bits per color,
24 bits per pixel, and 14,307 bytes per line.  The explicit options plus PPD
defaults fix `ImageType=Standard`, `Screen=Auto`, `TonerMode=False`, and
`ImageRotation=False` as marked choices.  The helper audit below establishes
the resulting helper stores directly from those choices; it does not use the
decoded page as a substitute for a setup value.

The color setup at `dlthm1z:0x100006983..0x100006c19` first clears all 80
bytes of descriptor 0, then writes the following.  Contexts 1–3 receive a
qword-for-qword clone of descriptor 0 at `0x100006c2c..0x100006dda` before
only their `+0x00/+0x08` callback pair is replaced.  This is the complete
*write manifest*, not a claim that every value is available for a harness.

| Offset | Width | Last writer / value rule | White-run status |
| --- | --- | --- | --- |
| `+0x00` | 8 | `LockBuffer{,1,2,3}` registration | exact per-context address recovered |
| `+0x08` | 8 | `dupUnlockBuffer{,1,2,3}` registration | exact per-context address recovered |
| `+0x10` | 8 | explicit zero after `memset` | zero proven |
| `+0x18` | 4 | RGB baseline `0x44`, OR `fillImgType` second result; special only when its first result is 8 | exact `0x44`: retained `Standard` makes the helper's second output zero |
| `+0x1c` | 4 | `_FWPaperWidthInPixel` | value at this pre-library store was not logged; 10,240 is observed later in decoded output, not proven as this store's source value |
| `+0x20/+0x24` | 4/4 | constants `0x2710/0x2710` | exact |
| `+0x28` | 4 | `fillImgType` first result | exact `0`: retained `Standard` leaves its initialized first output zero |
| `+0x2c` | 4 | zero then OR `fillScreen` result | exact `0`: retained `Auto` explicitly stores zero |
| `+0x30/+0x34` | 4/4 | constants `0x18/0` for the non-8-bit color branch | exact for this RGB header |
| `+0x38..+0x3b` | 1×4 | output-color predicate: `2,4,2,1` when `_OutputColorID==1` | RGB branch is recorded; exact bytes follow by instruction |
| `+0x3c` | 4 | constant `2` in RGB branch | exact |
| `+0x40` | 4 | `2` when `_OutputColorID==1` | exact for RGB branch |
| `+0x44` | 4 | retained `memset` zero; no later store in this setup block | zero proven for this block |
| `+0x48` | 8 | C1765 Product match stores `/Library/Printers/Dell/lib/dlthm1z` | exact static string; its allocation/lifetime is static storage |

The four `StartAdjustJob` call sites are `0x100006f98`, `0x100006fab`,
`0x100006fbe`, and `0x100006fd1`: `EDI` receives the four `InitNTDCMS`
results and `RSI` receives `m_adjuststr{,1,2,3}` at
`0x1000150a0/0x15100/0x15160/0x151c0`. `StartAdjustJob` forwards that pointer
as the third argument to `StartAdjustCurveJob`, whose flag-controlled reads
include offset `+0x00` and subsequently `+0x08/+0x10/+0x18/+0x1c`. The
follow-up static write audit establishes that all four objects are 0x60 zero
bytes for this retained invocation; the detailed proof and its limits are in
the next section.

**Result: harness remains blocked, but not on these helper or adjustment
values.** The remaining descriptor value requiring an offline observation is
the 32-bit `_FWPaperWidthInPixel` read at `dlthm1z:0x1000069bd` and copied to
descriptor `+0x1c` at `0x1000069c3`. The observed 10,240-pixel output width
does not prove that pre-library input. A copy-only trace at that load/store,
plus the still-unrecovered complete source-stage setup, is required before a
standalone harness can call the library faithfully.

### White-RGB helper and adjustment-object closure

This section supersedes the earlier narrow uncertainty for the two
helper-derived descriptor words and the four adjustment objects.  It is based
on the original x86_64 instructions and the retained white invocation, not a
new filter run.

#### Helper-derived descriptor values

`fillImgType` at `dlthm1z:0x1000037f0` receives the option name in `RDI`, an
eight-byte output pair in `RCX`, and the PPD object in `R8`; the `RSI` option
count and `RDX` option-array arguments are not read by this helper. It first
writes zero to both 32-bit outputs, calls
`ppdFindMarkedChoice(R8, RDI)`, and compares the selected choice text with
`TextPhoto`, `Photo`, `Graphics`, `Web`, and `POP`. The matching stores are:

| Marked `ImageType` | output word 0 | output word 1 | Return status |
| --- | ---: | ---: | ---: |
| no marked choice or `Standard` | 0 | 0 | `-1` for no choice; otherwise the function's existing status path |
| `TextPhoto` | 0 | 4 | helper status path unchanged |
| `Photo` | 1 | 4 | helper status path unchanged |
| `Graphics` | 3 | 4 | helper status path unchanged |
| `Web` | 2 | 4 | helper status path unchanged |
| `POP` | 4 | 4 | helper status path unchanged |

The filter call at `0x100006a0e` passes the literal `ImageType`; it copies
word 0 to descriptor `+0x28` at `0x100006a19` and ORs word 1 into `+0x18` at
`0x100006a25`. The retained PPD marks `ImageType=Standard`, so no comparison
branch writes either initialized word. Therefore the retained white RGB
descriptor has `+0x28=0` and `+0x18=0x44` (the independently proven RGB
baseline), uniquely and without a runtime observation.

`fillScreen` at `dlthm1z:0x1000038e0` receives the same relevant `RDI`,
`RCX`, and `R8` contract, calls only `ppdFindMarkedChoice`, and examines the
marked text. It writes `0` for `Auto` and `Standard`, `0x200` for `Fineness`,
and `0x300` for `Gradation`; no marked choice also writes zero. The caller
ORs its output into descriptor `+0x2c`. The retained PPD marks `Screen=Auto`,
which takes the explicit zero store, so descriptor `+0x2c=0` uniquely. These
two helpers do not read the raster, device, network, or a hidden global state
on this path.

#### Adjustment object: storage, writes, and lifetime

`m_adjuststr`, `m_adjuststr1`, `m_adjuststr2`, and `m_adjuststr3` are common
data objects at `0x1000150a0`, `0x100015100`, `0x100015160`, and
`0x1000151c0`. Their 0x60-byte spacing, together with the explicit
`memset(m_adjuststr, 0, 0x60)` at `0x100006388..0x100006396`, proves the
object size used by the filter. They are static filter storage, not heap
allocations; their lifetime covers the filter process and all four
`StartAdjustJob` calls.

For the retained white job, the original code then does all of the following
before cloning the object:

| Object range | Writer and retained-input result | Exact retained bytes |
| --- | --- | --- |
| `+0x00..+0x1f` | `memset`; explicit qword zero stores at `+0x08/+0x10`; later flag calculation | all zero: the twelve density options are marked `0`, and the flag calculation leaves `+0x00=0` |
| `+0x20..+0x4f` | twelve 32-bit stores from the color-balance/brightness/contrast/chroma local results | all zero: each `fillColorBalance` initializes its byte result to zero and the PPD marks every density setting `0`; each `fillBrightness`, `fillContrast`, and `fillChroma` initializes its 32-bit result to zero, and the retained option string contains none of those option names |
| `+0x50..+0x5f` | explicit four 32-bit zero stores when flag bit `0x08` is clear | all zero: no density result is nonzero, so bit `0x08` is clear |

The flag path is instruction-visible: after testing all twelve density bytes,
it selects zero rather than `0x08`; it tentatively ORs `0x04` but the
zero-valued scalar tested at `0x100006870` makes the conditional move restore
zero. Its semantic label is not needed for the byte result and is not asserted
here. Thus this
is not an assumed all-zero default. The filter copies the complete 0x60 bytes
to each of the other three objects at `0x100006e3b..0x100006f84`, then passes
the four identical zero objects in `RSI` at `0x100006f98`, `0x100006fab`,
`0x100006fbe`, and `0x100006fd1`. `StartAdjustJob` itself merely forwards the
pointer to `StartAdjustCurveJob`; any library writes after entry are outside
the value passed to the call.

#### Remaining harness gate

No runtime observation is needed for either helper contribution or for the
white job's adjustment bytes. The harness must nevertheless remain blocked:
the precise unobserved value is `_FWPaperWidthInPixel` immediately before its
load at `0x1000069bd` (and descriptor `m_ntdColor+0x1c` immediately after the
store at `0x1000069c3`). The smallest safe observation is a copy-only
offline trace of those two 32-bit values for `white.ras`, with the existing
`DEVICE_URI=file:///dev/null` and stdout redirected locally. It must also
record the source-stage setup that is still not fully recovered; no default
width or stage list is supplied here. Production and the ARM64 diagnostic
remain fail-closed.

### White-RGB paper width and source-stage manifest

This section supersedes the remaining width uncertainty in the prior white-RGB
harness manifest. It follows the original x86_64 filter and color-library
instructions using only the retained `white.ras` header and its recorded PPD
options; it does not equate the descriptor word with the input raster width.

#### Descriptor `+0x1c`: source, calculation, and observable use

After `cupsRasterReadHeader`, `dlthm1z` looks up the marked `PageSize` (falling
back to `PageRegion` only if it is absent). `A4` takes the branch at
`0x100005e21..0x100005e57`. That branch initially assigns `0x1400`, but the
common calculation immediately following it can replace the value. The
instructions at `0x100005e57..0x100005ea3` calculate:

```text
t = trunc(cupsPageHeader.PageSize[0] / 72.0 * cupsPageHeader.HWResolution[0])
FWPaperWidthInPixel = ceil_to_multiple(t, 512)
```

The saved white header supplies `PageSize[0]=595` points and
`HWResolution[0]=600` dpi. Therefore `t = trunc(595/72*600) = 4,958`, and
the non-multiple branch stores `(4,958+511) & ~511 = 5,120` (`0x1400`) to
`_FWPaperWidthInPixel`. `dlthm1z:0x1000069bd..0x1000069c3` then copies that
exact 32-bit value to descriptor `m_ntdColor+0x1c`. This is an
instruction-proven calculation from retained inputs, not an inference from
the decoded page.

The word is **not** the CUPS Raster `cupsWidth` (which is 4,769 for this
job). Its semantic unit has no recovered name. What the code proves is its
role: the library receives 5,120 at `IMAGESET+0x1c`, uses it as the per-source
line-width scalar, and the filter later passes `2 * _FWPaperWidthInPixel`
(10,240) as the JBIG image width. Thus the retained stream's 10,240-wide
planes corroborate the arithmetic relationship but do not redefine descriptor
`+0x1c` as a raster-pixel width.

#### Initialization through `StartLineAlloc`

For context/source index `s`, the library record base is
`R = SOURCEINF + 0x1e0*s`. `StartLineAlloc(s)` at
`dlthm1zcl.dylib:0x23fa0` grows/clears one 0x1e0-byte record, then copies
descriptor fields and allocates row-processing storage. The four retained
contexts have the same values below except for their filter callback addresses
at `+0x128/+0x130`; the original filter cloned the descriptor before
`InitNTDCMS` and changed only that callback pair.

| `R` field | White-RGB value or formula | Status and source |
| --- | --- | --- |
| `+0x00` | `s` for `s=0,1,2,3` | instruction-proven store by `StartLineAlloc` |
| `+0x04` | `IMAGESET+0x1c = 5,120` | instruction-proven copy; value derived by the A4/header calculation above |
| `+0x18` | `ChannelNumber(R+0x72) = 4` | instruction-proven; `R+0x72=4` below |
| `+0x24/+0x28` | `0` / `R+0x04-1 = 5,119` | instruction-proven initialization |
| `+0x30` | `IMAGESET+0x18 = 0x44` | instruction-proven descriptor copy; retained RGB/Standard result |
| `+0x34/+0x38/+0x3c` | `0x2710/0x2710/0` | instruction-proven copies from the resolved descriptor fields |
| `+0x44/+0x48/+0x4c/+0x50` | `0x18/0/2/2` | instruction-proven copies from descriptor `+0x30/+0x34/+0x3c/+0x40` |
| `+0x60` | pointer to the filter's static C1765 `HTPath` string | instruction-proven descriptor copy; pointer address is process-specific but its target string is recovered |
| `+0x70` | remains zero on this path | record is cleared; the only shown setter derives a nonzero value only for input codes 11 or 12, while retained `R+0x71=2` |
| `+0x71/+0x72/+0x73/+0x74` | `2/4/2/1` | instruction-proven copies of descriptor bytes `+0x38..+0x3b` |
| `+0x75` | `0` | instruction-proven high byte of descriptor `+0x2c`; retained `Screen=Auto` stores zero |
| `+0x76` | `0` | record clear plus the only observed setter's input-code predicate, which is false for retained input code 2 |
| `+0x78` | `calloc(1, R+0x04)` | allocation formula proven; returned heap address and contents are runtime-only |
| `+0x80` | `calloc(1, R+0x10+1)` | allocation formula proven; `R+0x10`'s complete provenance remains outside the retained setup ledger, so address and effective capacity are runtime-only |
| `+0x90` | `calloc(ChannelNumber(R+0x72) * (IMAGESET+0x1c << R+0x76), 8)` | formula is instruction-proven: four 5,120-unit slices for this retained selector; base pointer is runtime-only |
| `+0x98` | `calloc(ChannelNumber(R+0x72), 8)` | formula proven; qword table and its heap address are runtime-only |
| `+0x98[0..3]` | `R+0x90 + q*(5,120 << 0)` | instruction-proven slice setup for `q=0..3`; concrete addresses are runtime-only |
| `+0x128/+0x130/+0x138` | filter-provided output/close callback fields | registration stores are proven; exact callback addresses are recovered for the output pairs, but the complete close callback contract remains an ABI gate |

The library also allocates a 0x190-byte object at `R+0x68` and grows the
global `LineInAlign` vector. These allocations establish ownership/lifetime
inside the unmodified library, but their heap addresses are necessarily
runtime values and are not needed as literal harness constants.

#### `StartColorConvert` and `StartPixelToLine`

The constructor sequence is fixed by `CreateNTDCMS`, but optional constructors
may append stages. For retained white RGB, the following portions are fully
selected by the recovered descriptor fields:

| Constructor / record field | Retained value | What is proven | Status |
| --- | ---: | --- | --- |
| `StartColorConvert` | `R+0x30 & 0xf = 4` | allocates conversion storage at `R+0x88` and registers the code-4 importer path; ordinary `DEFRGB2CMYK` writes four interleaved numeric bytes per pixel there | selector and writes instruction-proven; allocation address runtime-only |
| `StartPixelToLine` | `R+0x30=0x44`, `R+0x71=2`, `R+0x72=4` | raw predicate table selects `Buffer2LineCMYK`, not `Buffer2Color` | instruction-proven |
| `R+0x108` | `calloc(1, 0x28)` | pixel-to-line object; byte `+0x00=4` | allocation/formula proven, heap pointer runtime-only |
| selected line callback | `Buffer2LineCMYK` | copies `R+0x88+4*i+q` to `R+0x98[q][i]` for numeric `q=0..3` and advances `R+0x14` | instruction-proven; numeric lanes remain intentionally unlabeled |
| stage slot | `R+0x140 + 8*R+0x1c` | callback pointer is stored in the current dynamic stage slot | storage formula proven; the current stage index depends on prior optional constructors and is runtime-only |

#### Remaining harness blocker

The paper-width word is now fully determined for the retained white job:
descriptor `+0x1c=5,120`. The source allocation formulas, selectors, channel
count, and direct RGB-to-four-slice line callback are likewise resolved.
The harness still cannot be promoted because the full dynamic stage list is
not: the exact `R+0x1c` slot at each registration/dispatch, every optional
pre/post-line callback selected by `CreateNTDCMS`, and the later screen/output
objects (`R+0xf8`, `R+0x120`, and their live contents) remain runtime-only.
The smallest safe observation is one existing offline `white.ras` run that
logs the stage target and `R+0x14/+0x1c` before/after each dispatch, plus the
screen/output object pointers and fields at its selected callback. No default
stage list, pointer address, or screen state is substituted; production and
the ARM64 path remain fail-closed.

### White-RGB dynamic stage-list and screen/output-state audit

This audit applies only to the retained white-RGB job manifest.  `CreateNTDCMS`
calls its constructors in this fixed order: `CheckCisInfo`, `StartDscrnScale`,
`CheckColorRemove`, `CheckAdjustInput`, `StartGroundSearch`, `CheckFilter`,
`StartColorConvert`, `StartPixelToLine`, `CheckAdjustOutput`,
`StartScaleOutput`, `StartGroundRemove`, `StartHalftone`, `StartRET`, and
`StartLineOutput` (`dlthm1zcl.dylib` `0x2954f` through `0x2a12`).  A constructor
can append a callback stage, so an unknown pointer-gated constructor remains a
blocker even where the later color, line, screen, and output branches resolve.

| Constructor / instruction path | Proven white-job control value | Result for this job |
| --- | --- | --- |
| `StartDscrnScale`, `0x15d4e: testb $0x2,R+0x31` | `R+0x30=0x44`, hence `R+0x31=0` | skipped |
| `CheckAdjustInput`, `0x531c` onward | `R+0xb8` is a zeroed `0x98` adjustment configuration: the retained adjustment object is all zero and the original filter does not invoke its resolved `pfStartColorAdjust` hook | skipped (no bits `0x1`, `0x2`, or `0x14`) |
| `StartGroundSearch`, `0x236a5: testb $0x4,R+0x31` | `R+0x31=0` | skipped |
| `StartColorConvert` | `R+0x30 & 0xf = 4` | selected: allocates `R+0x88` and registers the record-6 `DEFRGB2CMYK` path |
| `StartPixelToLine`, `0x2da38` selection | `R+0x30=0x44`, `R+0x71=2`, `R+0x72=4` | selected: `Buffer2LineCMYK` deinterleaves `R+0x88+4*i+q` into `R+0x98[q][i]` |
| `CheckAdjustOutput` | zero adjustment configuration at `R+0xb8` | skipped (bit `0x8` clear) |
| `StartScaleOutput` | `R+0x34=R+0x38=0x2710` | skipped (no output-scale ratio) |
| `StartGroundRemove`, `0x2302b: testb $0x10,R+0x31` | `R+0x31=0` | skipped |
| `StartHalftone`, `0x239cb` and following | `R+0x30=0x44`: bit `0x70` is nonzero; `(0x44 & 0x10) | 0x20 = 0x20`, not `0x30`; bit `0x20` clear | selected: allocates `R+0xf8` and calls `StartScreen`, not diffusion or ordered dither |
| `StartRET` | high byte of `R+0x30` is zero, so its tested bit `0x8` is clear | skipped |
| `StartLineOutput` | `R+0xf8` exists after halftone and signed byte `R+0x30` is nonnegative | selected: registers `BitToDevice`, not `BitToMonitor` |

`TonerMode=False` is not read by the constructor dispatch above.  The original
filter supplies it later to `UpdateScreenTonerTRC`, after `UpdateScreenThread`;
for this retained job it therefore does not establish a selected or skipped
constructor stage.  Its effect on the table-created screen/TRC state remains
separate from the stage-list result.

#### Values that still block a complete stage-list or screen-state manifest

The record begins zeroed, but that alone is not proof that pointer fields remain
null.  The following constructors read values whose producer has not yet been
traced through the retained invocation:

| Constructor | First unresolved read | Missing fact and smallest non-invasive observation |
| --- | --- | --- |
| `CheckCisInfo` | `R+0xa8`, then `R+0xa0` if `R+0xa8` is null | Record the two pointers immediately before `CreateNTDCMS`, plus the stage index `R+0x1c` after this constructor. |
| `CheckColorRemove` | `R+0xb0` | Record this pointer immediately before `CreateNTDCMS` and the following stage-index change. |
| `CheckFilter` | `R+0xe0` | Record this pointer immediately before `CreateNTDCMS` and the following stage-index change. |
| `StartScreen` | LUT/file-derived contents of its new `R+0x120` state | Its call to `GetColorFileName(R+0x60,R+0x3c,R+0x40,5)` has proven inputs (C1765 path, `0`, `2`, `5`), and `R+0x72=4`, `R+0x75=0` (Auto), and line state derived from `R+0x73=2` are known.  The table-selected callback, counter, masks, and row state are not determined until those file-derived fields are observed. |

Thus the proven white-job list contains record-6 conversion, planar line
splitting, screen construction, and `BitToDevice`, with no descreen scale,
adjustment, output scale, ground search/removal, or RET.  It cannot yet assert
the *complete ordered callback list* or the exact screen callback state: any of
`R+0xa0`, `R+0xa8`, `R+0xb0`, or `R+0xe0` could add an earlier stage, and
`R+0x120` is table-created state.  No harness should supply defaults for those
values; the required next observation is a non-network offline trace of those
four pre-constructor pointers, `R+0x1c` after each constructor, and the
initialized `R+0x120` screen fields for the same retained invocation.

### White-RGB optional-source objects and `StartScreen` LUT loader

This pass traces the four fields which made the previous stage-list audit
incomplete.  They are not anonymous heap values: each has one direct producer
in `dlthm1zcl.dylib`, and each producer is an exported, optional job-setup
entry point.  The retained original-filter call-flow resolves and calls only
`pfStartAdjustJob`; it contains no recovered call to `StartCisInfoJob`,
`StartColorRemoveJob`, or `StartFilterJob`.  That establishes the missing
*producer calls*, not a runtime proof that another caller could not populate
these fields before `CreateNTDCMS`.

| Source field | Only direct allocation/assignment traced | Object size and proven layout | Constructor which consumes it | White-job conclusion |
| --- | --- | --- | --- | --- |
| `R+0xa0` | `StartCisInfoJob` at `0x17a1..0x17be` performs `calloc(1,0x28)` and stores its result here. | 40 bytes; it stores producer arguments at `+0x04/+0x08/+0x0c/+0x10/+0x18`, allocates a 4-byte item at `+0x20`, and later `CheckCisInfo` may reallocate the source row buffer at `R+0x80`. | `CheckCisInfo` falls back to this pointer only when `R+0xa8` is null (`0x21f3`). | Its non-null branch is controlled by an unobserved `StartCisInfoJob` invocation and arguments.  No default value may be supplied to a harness. |
| `R+0xa8` | The same `StartCisInfoJob`, at `0x1876..0x1889`, conditionally performs `calloc(1,0x38)` and stores it here. | 56 bytes; its function pointer is at `+0x30` and selector/configuration words include `+0x00/+0x04/+0x08/+0x0c`.  `CheckCisInfo` chooses the registration loop from that function pointer and appends it at the current `R+0x1c`. | `CheckCisInfo` first tests this field at `0x2003`. | The exact missing runtime state is whether the filter or an earlier library API invoked `StartCisInfoJob`, plus its selector and configuration arguments. |
| `R+0xb0` | `StartColorRemoveJob` at `0x3c647..0x3c656` conditionally performs `calloc(1,0x40)` and stores it here. | 64 bytes; the setup call stores its passed mode/configuration words at `+0x00/+0x04/+0x08/+0x0c`.  If accepted, `CheckColorRemove` allocates a `3*R+0x10` byte work region at object `+0x28` and an `8*(object+0x14)` byte pointer region at `+0x30`. | `CheckColorRemove` tests `R+0xb0` at `0x3c6e0` and only then installs its removal stage. | The missing state is the enable argument and four setup values for `StartColorRemoveJob`; neither comes from the retained PPD/raster manifest. |
| `R+0xe0` | `StartFilterJob` at `0x1e5ec..0x1e5fb` conditionally performs `calloc(1,0x48)` and stores it here. | 72 bytes; it stores supplied values at `+0x04/+0x08/+0x0c/+0x14/+0x18`, selects a filter callback at `+0x40`, and may allocate an auxiliary coefficient/data buffer at `+0x28`. | `CheckFilter` tests `R+0xe0` at `0x200c5`, validates the selected callback, and conditionally registers it. | The missing state is the `StartFilterJob` call and its conditional argument set; it cannot be derived from `HTMethod`, channel count, Screen, or TonerMode. |

The zeroing observed during source-record creation is an initial condition, not
evidence that the external optional setup calls were omitted.  Conversely,
the symbols and allocations above prove that these fields are not products of
record-6 interpolation, `Buffer2LineCMYK`, or `StartScreen`.  A faithful
harness could reproduce the null branch only after an offline caller-side
trace establishes that all four fields are still null immediately before
`CreateNTDCMS`; otherwise it must reproduce the relevant producer call,
including its arguments and owned allocations.

#### `StartScreen`: file selection, allocations, and data that is actually loaded

`StartScreen` (`0x361dc`) is a separate LUT-file consumer.  It does **not**
read the record-6 or record-3 buffers in the `LutTableInfo` conversion object;
those records populate the earlier `DEFRGB2CMYK` state.  The screen loader
instead calls `GetColorFileName(R+0x60,R+0x3c,R+0x40,5)` at
`0x36346..0x36365`.  For the retained C1765 path, the proven inputs are the
static Dell library path, `R+0x3c=0`, `R+0x40=2`, and selector `5`; the
resolver's installed-file fallback is
`/Library/Printers/Dell/lib/dlthm1zlut.dat`.  This is deterministic given the
manifest and installed files, so a harness can use the same file rather than
inventing a screen matrix.

The loader then performs these instruction-proven operations:

| State / file action | Exact source and deterministic rule |
| --- | --- |
| Screen object `S=R+0x120` | `calloc(1,0x28)` at `0x3628f..0x362b2`; the function explicitly zeroes `S+0x08/+0x10/+0x18/+0x20` before writing its initial constant fields. |
| Dimension array | `S+0x10` receives `calloc(1, 2 * 3 * L+0x0c)` at `0x362ef..0x36308`, where `L=R+0xf8` is the existing halftone line object.  The object is a packed sequence of width/height 16-bit pairs populated from the selected file records. |
| Threshold-pointer array | `S+0x18` receives `calloc(1, 8 * (L+0x0c) * S+0x0c)` at `0x36315..0x36339`; each entry later receives a separately allocated threshold payload. |
| File header | The loader seeks to `0x18`, reads a little-endian `u32` count, seeks to `0x18 + 4*count`, then reads four little-endian words at `0x36395..0x3642c`.  This matches the same 12-entry directory framing already recovered for `dlthm1zlut.dat`; the initial post-directory payload offset is therefore `0x4c` for the installed count 12. |
| Per-table records | The table loop reads width and height words, verifies their combined data length against the selected record, stores 16-bit dimensions in `S+0x10`, allocates `width*height` bytes, stores the pointer in `S+0x18`, and `fread`s exactly that payload (`0x36688..0x3677e`). |

The known source values constrain, but do not fully close, the final screen
selection: `R+0x72=4`, `R+0x75=0` (Auto), and the line object created by
`StartHalftone` have known origin; `TonerMode=False` later leaves the
calloc-initialized screen-state enable word unchanged because the ordinary
filter call to `UpdateScreenTonerTRC` passes a null status pointer.  The exact
file-record choice and resulting `S+0/+4/+0x0c`, `S+0x10`, and `S+0x18`
contents still depend on the line-object fields read by the table loop and on
the returned resolver mode.  Those live values are not preserved in the white
job's PPD, CUPS Raster header, or HBPL output.

Accordingly, a deterministic harness loader is feasible only after it records
for this job: `L+0x0c/+0x0f`, `S+0/+4/+0x0c`, the selected file-record
offsets, and the populated width/height pairs and payload pointers.  Without
that observation, it can reproduce the file-open and allocation mechanics but
cannot truthfully choose the screen/output callback or claim equivalent
screen-state contents.  Production and the ARM64 raster path remain
fail-closed.

### White-RGB `StartScreen` resolution: LUT probe and manifest gate

For the retained white job, `Screen=Auto` proves `R+0x75=0`. `StartScreen`
opens `/Library/Printers/Dell/lib/dlthm1zlut.dat` through
`GetColorFileName(R+0x60,R+0x3c,R+0x40,5)`: the inputs are the C1765 library
path, `R+0x3c=0`, `R+0x40=2`, and selector 5. This is a probe, not the source
of the job's active threshold tables.

The loader reads `u32le@0x18=12`, seeks to `0x18 + 4*12 = 0x48`, and reads
the final directory word `0x0003997c`. It then seeks to `0x3997c` and attempts
one more 32-bit read. That value is exactly the 235,900-byte file size, so the
read returns zero and the branch at `0x3642c..0x3684d` takes the compiled-table
fallback. No conversion-record bytes are read as screen thresholds. Therefore
the white job has no valid screen-LUT file-record number to add to the harness
manifest.

The following screen state is deterministic before the fallback selection:

| State | Instruction-derived value |
| --- | --- |
| `S=R+0x120` | `calloc(1,0x28)`; the copied constant yields little-endian `S+0=0`, `S+4=1`, `S+8=0`, and `S+0x0c=1`. |
| `S+0x10` | allocated 16-bit width/height-pair array. |
| `S+0x18` | allocated table-pointer array; each selected compiled descriptor later creates one `width*height` payload and stores its pointer here. |
| `S+0x20..+0x27` | `80 40 20 10 08 04 02 01` at `0x36fa3..0x36fcb`. The alteration branch tests bit `0x8` of `R+0x31`; white RGB has `R+0x30=0x44`, so `R+0x31=0` and these masks remain unchanged. |

The compiled fallback starts with the four-way `R+0x2c-1` jump table at
`0x3689b..0x368b9`. `R+0x2c` is not the PPD Screen word; subsequent branches
consult `R+0x75` only after this family decision. The retained manifest does
not preserve `R+0x2c` or the derived line-object count `L+0x0c`, so it cannot
uniquely select a Normal/Fineness/Gradation descriptor, its dimensions,
threshold bytes, phase fields, or final callback. The known `R+0x72=4`,
`R+0x4c=2`, `R+0x50=2`, and `L+0x0f=2` narrow later callback tests but cannot
bypass that earlier decision.

The optional source objects `R+0xa0`, `R+0xa8`, `R+0xb0`, and `R+0xe0` are not
created or read by this file-probe/fallback sequence. Record 6 and record 3
also remain conversion/UCR state, not screen-threshold data. The harness may
record the fixed probe, EOF result, initial counter fields, and masks, but it
must leave threshold layout, phase table, and callback choice unresolved. The
smallest required offline observation is `R+0x2c` at fallback dispatch plus
`L+0x0c`; those values deterministically select and size the static tables.

### Resolved white-RGB compiled-screen manifest (`R+0x2c` and `L+0x0c`)

Both fields formerly marked runtime-only are determined by the retained white
job's actual setup path.  This result comes from their writers and the
descriptor/path values, not from the absence of an external LUT payload or
from decoded printer pixels.

| Field | Allocation / every relevant writer | White-job evaluation | Value |
| --- | --- | --- | ---: |
| `R+0x2c` | `StartLineAlloc` zeroes the complete 0x1e0-byte source record at `0x2404d..0x24052`.  Its only later writers are the filename-classification stores at `0x24242`, `0x2426e`, `0x2429a`, `0x242c6`, `0x24305`, `0x24349`, `0x24375`, and `0x243b6`. | `R+0x60` is the retained basename `dlthm1z`.  Its seven-byte path reaches the classifier; its fifth byte is `m`, so the `m` comparison at `0x24256..0x24276` executes and writes 3. | 3 |
| `L+0x0c` | `StartHalftone` allocates `L=calloc(1,0x38)` at `0x239d7..0x23e6`, then writes `L+0x0c` at `0x23a49..0x23a60` from `ChannelNumber(R+0x72)`. | The retained descriptor writes `R+0x72=4`. `ChannelNumber` indexes its fixed mapping table with `4-1`; entry 3 is 4. | 4 |

The resolved `StartScreen` fallback is therefore exact:

```text
R+0x2c = 3  →  (R+0x2c - 1) jump-table case 2 → 0x368bb
R+0x73 = 2  →  non-mono branch at 0x368c0
R+0x75 = 0  →  default of its selector at 0x36a53..0x374f6
                → NormalScreenInfo / NormalScreen{Cyan,Magenta,Yellow,Black}
```

`NormalScreenInfo` at `0xa4310` supplies four little-endian triples
`{width,height,phase}`. `StartScreen` copies the width/height pairs into
`S+0x10`, allocates `width*height` bytes for each, copies the corresponding
compiled table into the matching `S+0x18` entry, and stores the phase-derived
coordinate value in the later part of the same dimension state. The exact
white-job table manifest is:

| Numeric table slot | Compiled table symbol/address | `{width,height,phase}` |
| ---: | --- | --- |
| 0 | `NormalScreenCyan` / `0xa36e0` | `{96,6,12}` |
| 1 | `NormalScreenMagenta` / `0xa3920` | `{96,6,20}` |
| 2 | `NormalScreenYellow` / `0xa3b60` | `{108,6,21}` |
| 3 | `NormalScreenBlack` / `0xa3df0` | `{108,6,15}` |

The symbol names identify the compiled data only; numeric slot-to-toner naming
remains outside the harness contract. The descriptor values are active screen
state, unlike the optional `R+0xa0/+0xa8/+0xb0/+0xe0` setup objects, which
this path neither allocates nor reads.

With four nonzero width/height pairs, the later test at `0x3742b..0x37448`
takes the nonzero branch at `0x377ca`, which registers `ScreenBit2ShiftCMYK`
at `0x37800..0x37846` rather than `ScreenBit2CMYK`. The harness manifest may
therefore now include the two resolved fields, the compiled table family and
triples, the standard mask bytes, and this callback selection. The remaining
unobserved boundary is not table selection: it is the runtime four sample
slices rooted at `R+0x98` and the row-feeding/dispatch contract needed to
exercise the selected callback. ARM64 remains fail-closed.

### White RGB `ScreenBit2ShiftCMYK` reconstruction — exact all-white path

`scripts/white-rgb-shiftcmyk-comparison.mjs` is an offline-only replay of the
resolved white-job path. It reads the retained white CUPS Raster, original
library/LUT, and retained decoded original-filter planes; it neither loads a
filter nor contacts CUPS or a printer. The raster is 97,689,996 bytes,
SHA-256 `a0f1d0c2232177e019b2a528f52b6105ef261ad363bd81ba2cfc269126762616`,
and every one of its 6,828 RGB rows is `ff` for all 4,769 source pixels.

The prior comparison incorrectly treated the record-6 `255/255/255` node
`[180,191,164,251]` as the converter output. It is not consumed for this job.
`InportDefFunction` sets `BigEndianWhite` to `0x00ffffff` at `0x7c7c`.
For each input pixel, `DEFRGB2CMYK` at `0xb19c..0xb1ab` loads the 32-bit word
starting at RGB byte `p`, masks it with that value, and takes the all-white
branch when the result is `0x00ffffff`. The retained source satisfies that
predicate at every pixel. Instructions `0xb1ad..0xb1bb` then write `u32(0)`
to `R+0x88+4*p` and clear the matching source-status byte; they bypass the
record-6 interpolation loop entirely.

The complete first-pixel data flow is therefore instruction-backed:

| Stage | First-pixel numeric samples 0/1/2/3 | Evidence |
| --- | --- | --- |
| CUPS Raster | `ff/ff/ff` | retained raster byte scan |
| `DEFRGB2CMYK` conversion buffer `R+0x88+4*p` | `00/00/00/00` | all-white store at `0xb1ad` |
| `Buffer2LineCMYK` slices `P[q][i]`, `P=*(R+0x98)` | `00/00/00/00` | direct loads/stores `0x2e06e..0x2e087`: byte q goes to `P[q]` |
| selected pre-screen stages | unchanged | white descriptor skips `CheckAdjustOutput` (zero config), `StartScaleOutput` (`R+0x34=R+0x38=0x2710`), and `StartGroundRemove` (`R+0x31` bit `0x10` clear) |
| `ScreenBit2ShiftCMYK` samples | `00/00/00/00` | loads from `P[0..3]` at `0x39547..0x39559`; no intervening selected writer |

The callback's `TONERSAVECURVE` branch is definitively **not** taken for the
retained job. `StartScreen` initializes state `S+0/+4/+8/+c` as
`0/1/0/1`; the selected setup has no writer that changes `S+8`; and
`0x395bf..0x395c8` jumps over the loop when `S+8==0`. If it were enabled, the
exact loop at `0x395d3..0x39607` would replace each `P[q][i]` in place with
`TONERSAVECURVE[P[q][i]]` for all four slices. That 256-byte table is at
`0x9d5a0`, SHA-256
`f8480428a1644e3b4535def9d2e1fe02e26684c035f0666d4435faf4cca93c71`; it is
not applied here.

The shift callback clears its output, uses the Normal-table row-zero triples
and transformed masks `80 c1 60 30 18 0c 06 03`, then compares the first
samples as follows. Each zero is below the first threshold, so every selected
code is zero and the packed output remains zero.

| Numeric plane | sample | table values at `(row=0,col=0)` | masks | output code |
| ---: | ---: | --- | --- | ---: |
| 0 | 0 | `72,109,137` | `80,c1` | `00` |
| 1 | 0 | `01,13,28` | `80,c1` | `00` |
| 2 | 0 | `149,169,190` | `80,c1` | `00` |
| 3 | 0 | `01,05,13` | `80,c1` | `00` |

The replay now matches every decoded pixel of all four retained white planes
byte-for-byte (each PBM SHA-256
`1d5ac00339cf6c94f9ca7213401424f310adb491faa38674521fd7b3590e9780`). This
validates only the all-white fast path; it does not establish the generic
record-6 interpolation output or the runtime pointer addresses/row-feeding
ABI for non-white pixels. ARM64 remains fail-closed and production unchanged.

### First ordinary exact-grid node: replay stops at the generated-support-table boundary

`scripts/exact-grid-shiftcmyk-replay.mjs` performs an offline, unfitted replay
of the first retained exact-grid patch that reaches `DEFRGB2CMYK`'s ordinary
interpolation body: node `(r,g,b)=(0,0,1)`, source RGB `00/00/10`, rectangle
`x=270,y=216,w=54,h=54`. Black node `(0,0,0)` is intentionally excluded:
its zero white-mask value selects the converter's endpoint fallback instead.
For `00/00/10`, `BigEndianWhite & RGBword` is nonzero but not
`0x00ffffff`, and the zero-initialized per-pixel status byte is not 1; the
instructions take `0xb1e7` into the four-lane interpolation sequence.

The raw record-6 node at that coordinate is `00/00/14/00`. `DEFRGB2CMYK`
does not load that node directly: it first looks up three generated support
entries from `LutTableInfo+0x38/+0x44`, `+0x3c/+0x48`, and `+0x40/+0x4c`, then
uses their offsets/weights to combine four table locations per lane at
`0xb1f3..0xb3b1`. The current replay deliberately supplied the raw node bytes
as a test input—rather than pretending they are the output of that generated
support-table calculation—then followed the proven direct `Buffer2LineCMYK`
split and `ScreenBit2ShiftCMYK` operation.

At the first source pixel, those **test inputs** and the static screen state
are:

| Numeric lane | raw record-6 byte / replayed split sample | row/column | thresholds | masks | replayed code |
| ---: | ---: | --- | --- | --- | ---: |
| 0 | 0 | `0/78` | `225,238,245` | `18,0c` | 0 |
| 1 | 0 | `0/78` | `155,179,197` | `18,0c` | 0 |
| 2 | 20 | `0/90` | `55,88,112` | `18,0c` | 0 |
| 3 | 0 | `0/90` | `182,202,220` | `18,0c` | 0 |

The callback counter is `216` (`S+0` starts at zero and advances by one per
prior input line), `S+8=0` still skips `TONERSAVECURVE`, and the numeric-
segment to HBPL-payload routing is `0→2`, `1→1`, `2→0`, `3→3`. The replay
does **not** match the phase-aligned decoded patch, so it does not proceed to
the remaining 4,912 grid nodes or held-out captures. Its first difference is
numeric segment 0 / payload plane 2 at decoded `(540,216)` (source `(270,216)`):
the replay produces 0 while the retained decoded bit is 1. At that exact
point the replayed lane-0 sample is 0, thresholds are `225,238,245`, masks
are `18,0c`, and the selected code is 0. Total mismatches are
`5075/4359/2566/3038` for numeric segments 0/1/2/3.

This is a measured rejection of the raw-node-as-converter-output shortcut,
not evidence for tuning thresholds, masks, or plane order. The precise next
static task is to reconstruct the three 256-entry generated support tables
and their four weighted reads for `00/00/10`, then obtain the resulting four
`R+0x88` bytes before retrying this same unchanged screen replay. Until then,
the generic ordinary-RGB sample values remain unknown, the ARM64 path stays
fail-closed, and production is unchanged.

### Exact-grid RGB 0/0/16 TonerMode and curve audit

`scripts/exact-grid-tonermode-curve-audit.mjs` traces the matched capture's
own PPD value rather than borrowing all-white state. Its recorded options are
`TonerMode=False`, `Screen=Auto`, `ImageType=Standard`. The filter compares
the marked choice to `"True"`, yields `_TonerMode=0`, and passes that value in
`ESI` to each `UpdateScreenTonerTRC` call. At `0x35769..0x35790`, only
`ESI==1` writes `S+0x08=1`; false skips that store. `StartScreen` allocated
this exact screen state with `calloc`, so `S+0x08` remains zero. The retained
offline `cupsfilter` capture supplies the regular null status/TRC argument,
which takes the `TRC NULL` return before custom screen-buffer remapping.
Finally, `ScreenBit2ShiftCMYK 0x395bf..0x39609` skips its
`TONERSAVECURVE` loop when this word is zero.

Thus the four source-x=270 samples are unchanged after the selected curve
stage, not merely assumed unchanged:

| Numeric segment | before / after curve | row, column | thresholds | comparison | masks | packed code |
| ---: | --- | --- | --- | --- | --- | --- |
| 0 | 148 / 148 | 0, 78 | `225,238,245` | below | `18,0c` | `00` |
| 1 | 119 / 119 | 0, 78 | `155,179,197` | below | `18,0c` | `00` |
| 2 | 64 / 64 | 0, 90 | `55,88,112` | low–mid | `18,0c` | `0c` |
| 3 | 199 / 199 | 0, 90 | `182,202,220` | low–mid | `18,0c` | `0c` |

For q0, only its `18/0c` pair contains callback-byte bit `0x08`. Its false
curve branch preserves sample 148, which remains below 225 and yields code
zero, so it cannot set the bit. The reconstructed original callback byte from
payload plane 2 is still `2f`, whose `0x08` is set. The exact-grid curve state
and post-curve samples are therefore no longer a blocker; TonerMode/curve
processing cannot reconcile this mismatch. The missing runtime observation is
the original q0 input/state or callback decision before its packed write.
All-white remains a separate fast-path control; ARM64 stays fail-closed and
production unchanged.

### Exact-grid callback-selection and byte-67 write audit

`scripts/exact-grid-callback-byte67-write-audit.mjs` confirms the selected
screen path for the exact-grid job rather than importing it from a differently
configured capture. The exact-grid CUPS Raster header is byte-identical to the
retained white reference (both SHA-256
`69d45860e79ae512e9196db3c49d4eac8e833736b04872d0926f750bd2138926`), and
the exact-grid recorded PPD choices are the same RGB/A4/Standard/Auto/False
marked choices. `StartScreen` selection precedes raster-row processing and
its controlling descriptor/header inputs are therefore identical: input/output
codes 2/4, `HTMethod=0x44`, `R+0x75=0`, and `TonerMode=False`. The direct
nonzero-dimension branch `0x377ca..0x37846` transforms the Normal masks and
stores `ScreenBit2ShiftCMYK` in `SOURCEINF+0x140 + 8*stage`. Its selected
Normal compiled bases are `0xa36e0/0xa3920/0xa3b60/0xa3df0`; initialization
is `S+0/S+4/S+8/S+0x0c = 0/1/0/1`, so at input row 216 the counter is 216.

For callback segment 0 byte 67, the only writes capable of adding `0x08` are
the q0 per-sample stores. The callback first clears the line, which cannot set
the bit. Four q0 source samples share byte 67; q1/q2/q3 use separate saved
`+0x38/+0x40/+0x48` output pointers and cannot write it.

| q0 source x | RGB | masks | Could contain `0x08`? | Evaluated result |
| ---: | --- | --- | --- | --- |
| 268 | `0/0/0` | `80,c1` | no | black endpoint sample remains intentionally unknown, but its masks cannot set this bit |
| 269 | `0/0/0` | `60,30` | no | same limit; cannot set this bit |
| 270 | `0/0/16` | `18,0c` | yes | `0x3967b` compares 148 with threshold 225, takes `jb 0x396c1`, and never executes the q0 `addb` store at `0x396be` |
| 271 | `0/0/16` | `06,03` | no | 148 is below threshold 248; its masks also lack `0x08` |

The code path therefore cannot set q0 byte-67 `0x08`, while the decoded
payload reconstruction gives `2f` with that bit asserted. This leaves the
discrepancy open. The unsupported premise is no longer callback selection,
table family, counter initialization, mask mapping, segment routing, or bit
polarity: it is the unobserved live q0 sample/state at the original callback
invocation. The reconstructed values are instruction-derived but the original
raw callback buffer and its live input/state were not retained. ARM64 remains
fail-closed and production unchanged.

### RGB 0/0/16 reverse sample constraints under the fixed callback model

`scripts/exact-grid-rgb0016-sample-constraints.mjs` reverses the selected
Normal `ScreenBit2ShiftCMYK` model without treating its results as observations
of original runtime samples. It tests each constant byte 0--255 independently
for numeric segments 0--3 against 13 complete four-sample callback-byte groups
(`x=272..323`) over all 54 rows of the matched RGB 0/0/16 patch. The group
covering the preceding black patch is excluded. It uses the actual `addb`
semantics of the callback (high code is `(mask0+mask1) mod 256`), rather than
the previously too-simple bitwise-OR approximation.

| Segment / payload plane | Exact allowable constant sample ranges | Support-table result | Support errors / 702 interior bytes | Best constraint (errors) |
| --- | --- | ---: | ---: | --- |
| 0 / 2 | none | 148 | 702 | every byte 0--255 ties at 702 |
| 1 / 1 | none | 119 | 702 | 136--159 (683) |
| 2 / 0 | none | 64 | 702 | 6--7 (689) |
| 3 / 3 | none | 199 | 702 | 55--58 (697) |

These are **constraints**, not recovered samples: no segment has even one
constant sample byte that reproduces the exact-grid patch interior under the
fixed callback model, so no four-byte vector exists to carry to held-out
captures. Held-out comparison is deliberately blocked rather than used to fit
a value. Re-running the replay with actual `addb` semantics changes its full
patch mismatch counts to `3696/3741/2774/2956`; it does not change the first
q0 difference.

The first premises to revisit are the live callback coordinate relation
(post-scale sample index versus raw raster x), initial counter/phase at the
exact job's callback invocation, and the exact threshold-pointer state used
there. Static segment-0 copy, JBIG ID 1, payload-plane-2 routing, row stride,
and decoded bit polarity remain independently verified, so routing is not the
first unsupported premise. The constant-vector assumption itself also remains
an unobserved property of the live converter state. No callback parameter has
been tuned; ARM64 remains fail-closed and production unchanged.

### q2/q3 store-state investigation and observer-fixture limit (2026-12-15)

Static execution from the accepted one-shot entry snapshot is frozen. For q2
byte 68, `RCX` is `outv[2]+68`; zero-extended byte loads and unsigned
`jb`/`jae` predicates select AL values `00,00,00,03` for samples 272--275.
The cleared destination therefore reconstructs to `03`, not the returned
`3c`. q3 has the same entry-state-versus-return mismatch. The capture fixes
entry samples, table indexes, strides, and masks, but not live AL, RCX, or
EFLAGS immediately before/after each individual `addb` store.

`scripts/q2-addb-observer-fixture.c` was built and run only as a harmless
x86_64 Rosetta fixture: `00 + 03` returned `03`, while saved/restored flags
both read `0x206`. This proves the local record/flag-restoration pattern for
the fixture byte, but not preservation of every live filter register or an
attachment to the internal library instruction. Applying it to the Dell copy
would require an instruction-boundary trampoline or debugger/DBI observer
inside the unmodified dylib; neither is currently proven ABI-neutral. No Dell
binary was patched, no new RGB trace was accepted, and RGB stays fail-closed.

### Rosetta LLDB hardware-breakpoint gate (2026-12-15)

`scripts/q2-addb-observer-fixture.c` was rebuilt as a harmless x86_64 fixture
with the exact instruction form `addb %al,(%rcx)` at file VM address
`0x100000572`.  The requested hardware-breakpoint test was attempted before
any Dell process: `arch -x86_64 /usr/bin/lldb` cannot start because xcrun
cannot load `/Library/Developer/CommandLineTools/usr/lib/libxcrun.dylib`--the
active copy has arm64/arm64e slices only, no x86_64 slice.  Consequently LLDB
never launched the fixture, did not set a breakpoint, and supplied no
pre-instruction registers, flags, or memory observation.  No security setting
or developer-tool installation was changed.

The fixture therefore does not meet the hardware-observer acceptance gate, and
the disposable Dell filter/library was not launched under LLDB or patched.
The q2/q3 instruction-boundary state remains blocked on an x86_64-capable
LLDB/libxcrun pairing (or another ABI-neutral Rosetta instruction observer).
RGB remains fail-closed; Gray is unchanged.

### Private Xcode 26.6 Rosetta hardware-breakpoint retry (2026-12-15)

The private bundle was subsequently available at
`/private/tmp/xcode-26.6-xip-expanded/Xcode.app`.  Its explicitly selected
developer root was `Contents/Developer`; its `lldb`, `libxcrun.dylib`, and
`LLDB.framework/.../debugserver` each contain an x86_64 slice, and the bundled
MacOSX SDK was used to rebuild the harmless fixture.  The fixture retained the
known instruction `addb %al,(%rcx)` at `0x100000572`.

With `DEVELOPER_DIR` and `SDKROOT` both set to that private bundle, x86_64
LLDB accepted a hardware execution breakpoint at that address, but `run`
returned `error: process exited with status -1 (lost connection)` before any
breakpoint stop or register/memory read.  The independently run fixture then
reported `before=00 al=03 after=03 flags=206 restored=206 PASS`.  Thus the
fixture's arithmetic works, but the required *pre-instruction LLDB observer*
does not: no AL, RCX, EFLAGS, or destination-byte pre-state was captured under
the debugger.  No security setting changed and no Dell filter/library was
launched, copied, patched, or debugged.  The q2/q3 capture remains blocked on
a Rosetta-capable debugger connection that can stop before an x86_64
instruction; RGB remains fail-closed and Gray unchanged.

### q2/q3 phase discriminator after the debugger gate (2026-12-15)

No LLDB or Frida retry was made after the failed private-Xcode hardware-
breakpoint gate.  The accepted source-0/group-54 parity-gated callback capture
instead exposed a concrete static replay defect.  The first callback snapshot
was taken at source sample 272, but its diagnostic replay initialized q2/q3's
threshold cursor as though the callback loop also began at 272.  The original
instruction trace establishes a different rule: each q threshold cursor starts
at `Tq[(counter mod Hq)*Wq]`, advances by three for **every** source sample
from x=0, and wraps at `Wq` (`ScreenBit2ShiftCMYK` table-loop path summarized
at `0x39674..0x39787`).  Thus its column is `(3*x) mod Wq`; no live register
observation is needed to evaluate that omitted loop work.

For the accepted RGB `00/00/10` group 272--275, the two deterministic
interpretations predicted these exact bytes before the control run:

| Interpretation | q2/q3 baseline bytes | q2/q3 after only source `(273,216)` becomes white |
| --- | --- | --- |
| Rejected span-reset replay | `03/f0` | `03/f0` |
| Instruction-derived full-loop cursor | `3c/0f` | `0c/0f` |

The control raster was created at
`/private/tmp/dell-q2-phase-control.SQraoO/q2-phase-single-white.ras`
(SHA-256 `19b7871996e15ca4ae32cd13b2b2a52748747e88ff86a84c29c5123f77c8403c`)
from the persistent exact-grid raster
`3c6c31f8df47a3c74ba2b3b07334829d1b27a7d277d8a67a6ff4ab25e334c6f9`.
Its only change is raw CUPS RGB `(273,216): 00/00/10 -> ff/ff/ff`; the
pre-run predictions are retained in that directory's `pre-run.json`.

Three unwrapped disposable-copy runs were stable after PE normalization.  The
wrapped run's four PS length fields and four JBIG payloads were byte-identical
to that control (`24c70349…`, `44520edc…`, `fe021036…`, `bd29d7bf…`); its
stderr contains no `connect`, `socket`, `network`, or `backend` indication.
The bounded trace observed the changed live slices at 273 as `00/00/00/00`
and returned q2/q3 byte 68 as `0c/0f`, selecting the full-loop prediction.
With that same instruction-derived index correction, the original accepted
capture replays all four bytes 68--69 exactly: q0 `fc/ff`, q1 `fd/1f`, q2
`3c/1c`, q3 `0f/0b`; its four JBIG payloads also remain byte-identical to its
unwrapped baseline.

`scripts/offline-ntdcms-pointer-trace.c` now uses `(3*x) % Wq` when its
bounded snapshot begins at a nonzero sample.  This corrects the diagnostic
replay only; it does not change the original library, any installed/production
filter, the validated Gray path, or enable RGB output.  Earlier alternate
claims of an unexplained q2/q3 internal writer or live AL/RCX divergence are
no longer needed to explain these bytes.  The remaining RGB blocker is the
separate converter/replay validation over matched and held-out raster inputs,
not this q2/q3 table-phase join.

### Complete captured-slice RGB screen replay (2026-12-15)

The full-screen replay now uses the accepted disposable callback boundary
rather than inventing a general RGB converter.  For each `ScreenBit2ShiftCMYK`
invocation it records, only when explicitly enabled in the disposable copied
filter, the four bounded 5,120-byte `R+0x98` entry slices and the four bounded
1,280-byte post-callback output segments, with source/call/counter/dimensions/
masks in a fixed 72-byte record header.  The replay verifies `row=4*call+
source`, rejects nonzero curve state or a non-5,120-byte line, applies the
raw callback prologue and loop:

```text
rowBase = (S+0 mod Hq) * Wq
base    = ((trunc(S+0 / Hq) * multiplierq) mod Wq)
column  = (base + 3*x) mod Wq
```

The multiplier is not fitted: `ScreenBit2ShiftCMYK:0x394ad..0x395bb` divides
the counter by each `Hq`, multiplies the quotient by the signed words at
`S+0x20..+0x26` (captured as `252/228/261/279`), divides by `Wq`, and retains
the remainder as each q cursor.  The loop at `0x397b4..0x397c2` then adds
three and the four conditional wraps at `0x39638..0x39656` apply it before
each table read.  This corrected a second diagnostic omission: the earlier
`(3*x) mod Wq` correction had restored the loop work but omitted the prologue
base.  The first complete-baseline failure was consequently q0 row 216 byte
300 (`f8` predicted, `fc` observed); the captured `base=48` produces `fc`
directly from the instruction sequence.

`scripts/replay-cmyk-screen-capture.mjs` independently parses those records,
replays every sample, and joins numeric segments `0/1/2/3` to decoded payload
planes `2/1/0/3`.  The source-only probe continues to be
`scripts/offline-ntdcms-pointer-trace.c`; neither is installed or reachable
from a production or Gray filter.

The fixed baseline and shifted held-out rasters/options/hashes in
`evidence/rgb-exact-grid-v1/manifest.json` were not modified.  For each run,
two unwrapped copied-filter controls were PE-normalization-stable and the
wrapped stream had identical PS lengths and all four JBIG payload byte ranges;
no stderr contained `connect`, `socket`, `network`, or `backend`.  The
temporary analysis artifacts are under
`/private/tmp/dell-rgb-full-screen-replay.8gcCJE/`.

| Capture | Callback comparison | Decoded-plane comparison |
| --- | --- | --- |
| exact-grid baseline (`3c6c31f8…c6f9`, stream `19b01acb…064f`) | 0 mismatches in each numeric segment, each over 8,739,840 bytes | Payload planes 0--3: 0 mismatching bytes; replay hashes exactly `51b9d0ec…e095`, `570f4d9a…01de`, `a3e5ea0…f233`, `d3540658…7499` |
| shifted held-out (`3b46c87b…27ac`, stream `7056a29c…9634`) | 0 mismatches in each numeric segment, each over 8,739,840 bytes | Payload planes 0--3: 0 mismatching bytes; replay hashes exactly `bc0618ad…532d`, `0fc07ab1…eb8`, `6acf53fb…1af`, `54779073…827c` |

This is strong measured validation of the selected RGB screen stage for every
pixel in two matching original-filter runs, including the held-out layout.  It
is **not** an RGB raster-to-plane implementation: its inputs are the original
filter's captured live converter slices.  The converter still lacks a proven
general mapping from a new RGB raster/sample status/support state to those
four slices.  Therefore no review-only RGB raster diagnostic, third-raster
test, or RGB filter output was prepared; doing so would substitute an
unvalidated conversion formula.  Gray remains unchanged and RGB remains
fail-closed pending that separate converter gate.

### Offline RGB record-6 converter replay (2026-12-15)

The converter boundary is now replayed separately from screening by
`scripts/replay-rgb-four-slice.mjs` and
`scripts/compare-rgb-converter-capture.mjs`.  These are diagnostic-only Node
tools; neither is reachable from the installed Gray filter.  The replay is a
literal numeric-lane implementation of the ordinary `DEFRGB2CMYK` record-6
path, with no toner names assigned:

* `LutTableInfo` at `0x3a819..0x3a899` yields inverse 17-point RGB grid
  bases with strides R/G/B `1156/68/4` and 16-step fractions.  Its six-byte
  support construction is equivalently a four-node tetrahedral lookup: sort
  the three `(input & 15)+1` fractions, form weights
  `8*[min, middle-min, max-middle, 16-max]`, then accumulate the selected
  lattice vertices and shift each lane sum right by seven.
* `DEFRGB2CMYK 0xb1e7..0xb3b1` supplies the record-6 reads, four-lane
  accumulation, and packing.  `Buffer2LineCMYK` preserves byte offsets as
  numeric slices 0--3.  This is an instruction-derived lane relation only;
  it does not identify physical toner colors.
* RGB `00/00/00` is a distinct, statically proven branch at
  `0xb1c0..0xb3fd`.  The fresh baseline's live `b4/bf/a4/fb` slices equal the
  record-6 final word exactly, proving its observed `status & 3 == 1`
  endpoint selection; the ordinary tetrahedral calculation would instead
  give `b2/bd/a3/fa`.  All-white remains the separate zero fast path.

Each existing CMRP record is a parity-gated source/call row with four full
5,120-byte pre-screen slices.  The comparison maps `row=4*call+source`, maps
samples 0--4768 to the matching 24-bit CUPS Raster row, and treats samples
4769--5119 as the independently proven white extension.  The results below
compare every numeric lane byte, not halftoned density or a selected patch.

| Capture | Raster / capture evidence | Numeric-lane comparison |
| --- | --- | --- |
| Exact-grid baseline | raster `3c6c31f8…c6f9`; stream `19b01acb…064f`; CMRP `e5ea96fd…0454` | 0 mismatches in each of four lanes over 34,959,360 bytes/lane |
| Shifted held-out | raster `3b46c87b…27ac`; stream `7056a29c…9634`; CMRP `0393fc89…7d2d` | 0 mismatches in each of four lanes over 34,959,360 bytes/lane |
| Independent full-page pattern | raster `/private/tmp/dell-rgb-converter-third.SDOqtg/third.ras`, SHA-256 `7d44ba30…248f`; wrapped stream `e636634a…ba53`; CMRP `262ab9c9…9996` | 0 mismatches in each of four lanes over 34,959,360 bytes/lane |

The third fixture uses all page pixels with the fixed independent pattern
`R=(37*x+13*y+17)&255`, `G=(19*x+29*y+71)&255`, and
`B=(53*x+7*y+131)&255`.  Two copied-filter unwrapped controls were stable
after PE normalization; the wrapped run had exact PS length and JBIG payload
parity in all four planes (payload SHA-256 values `a1ed7c3c…e5fd`,
`d77cd7f8…c26d`, `eaf3151c…6dcc`, and `8f699bcc…0b65`).  Its local stderr and
trace contained no `connect`, `socket`, `network`, or `backend` indication.

This validates the record-6 conversion for the observed
RGB/A4/600dpi/Standard/Auto/TonerMode=False profile, using numeric lanes only.
The diagnostic explicitly models the observed `status&3==1` profile branch;
it does not claim an unobserved alternate status-buffer branch.  RGB remains
disabled in every filter: the next step, if needed, is a separate
review-only RGB diagnostic that combines this converter with the already
validated screen replay and independently validates its complete decoded
planes.  The validated Gray path and production filter are unchanged; no
printer job was sent.

### Combined offline RGB record-6 and screen diagnostic (2026-12-15)

`scripts/replay-rgb-record6-screen-pipeline.mjs` is that separate
review-only diagnostic.  It accepts only the fixed
RGB/A4/600dpi/Standard/Auto/TonerMode=False manifest, reconstructs the four
numeric lanes from each CUPS Raster row with the record-6 replay, then applies
the captured `ScreenBit2ShiftCMYK` dimensions, counters, table multipliers,
thresholds, masks, and numeric-to-payload routing.  It fails closed on any
other option, non-5,120 callback line, curve-enabled state, missing row,
unsupported dimensions, or alternate status branch.  It writes P4 review
planes only; it neither builds JBIG/HBPL nor calls a filter, queue, backend,
or printer.

The review artifact is retained under
`evidence/rgb-record6-screen-diagnostic-v2/` (about 100 MiB).  Its three
JSON integrity reports SHA-256 to `e774e7ea…3bd8` (baseline),
`5e9dd1af…d675` (held-out), and `a332aee1…f845` (independent).  For every
capture, the reconstructed converter first matched all captured pre-screen
lanes, then every reconstructed decoded payload plane matched byte-for-byte:

| Capture | Converter-to-slice mismatch bytes | Plane 0 / 1 / 2 / 3 mismatch bytes |
| --- | ---: | ---: |
| Exact-grid baseline | 0 | 0 / 0 / 0 / 0 (8,739,840 bytes each) |
| Shifted held-out | 0 | 0 / 0 / 0 / 0 (8,739,840 bytes each) |
| Independent full-page pattern | 0 | 0 / 0 / 0 / 0 (8,739,840 bytes each) |

The corresponding predicted/decoded plane SHA-256 values are equal in each
report; the independent planes are respectively
`498a36a9…c339`, `bfdb0c24…f403`, `9e09e928…e915`, and
`f0a9fd77…d830`.  This is measured evidence for the one observed status-1
profile only, not a claim about other PPD settings, alternate status-buffer
branches, toner semantics, or PE-record/framing generalization.  RGB output
is still disabled in all installed and production paths; Gray is unchanged.

### RGB candidate-envelope gate: blocked before HBPL emission (2026-12-15)

The combined diagnostic supplies a validated four-plane bitmap input for a
new mixed-color candidate, but it does **not** authorize a complete HBPL
stream.  The original filter's normal PE construction writes only bytes 0--5
(`ESC PE<` and two zero bytes) before its 64-byte write; static tracing leaves
bytes 6--63 uninitialized.  Reusing those bytes from a new original-filter
stream would copy incidental stack residue, while zeroing them would extend a
value observed only in separately approved capture-specific print tests.

The prior blue-hold and color-diagnostic zero-PE results establish printer
acceptance only for those named captured envelopes; they do not document the
15 trailing words, reserve them, or establish a deterministic rule for a new
mixed-color raster whose four JBIG lengths relocate the PE record.  Therefore
no uninstalled RGB filter, complete HBPL candidate, package, queue, or printer
test was created in this pass.  The safe next evidence is an authoritative
C1765 PE-record definition (including bytes 6--63) or an approved experiment
that isolates those fields for this exact new envelope.  The offline RGB
bitmap artifact remains review-only, and Gray/production are unchanged.

### Zero-filled-PE policy reconciliation: artifact evidence unavailable (2026-12-15)

The recorded history identifies three *capture-specific* zero-filled-PE
outcomes: the 15,183-byte reference review stream with SHA-256
`3ed1bd5a69d5d34278b77b78be77114c25bb684c25c008f8a2eb2963a4be4921`,
the blue-hold color stream with SHA-256
`a7e0074e4a062728fe06db23c91d2be261b4da759c4f732c1ff01c40e0aa1280`,
and the color-diagnostic stream with SHA-256
`ff76b17d1c4fafe2a780398d15cba95969faaea6ffe85faec421df6f3fa59611`.
The historical reports say these retained bytes 0--5, zeroed PE bytes 6--63,
preserved the surrounding PJL/JP/PS/EOJ data, replaced JBIG payloads, and
updated only the proven PS total and four 24-bit little-endian plane lengths.
The two color results were user-reported as accepted prints.

At this review, the recorded artifact directories
`/private/tmp/dell-hbpl-pe-isolation/` and
`/private/tmp/dell-color-diagnostic-review/`, their original-source PRNs, and
their sidecar reports are absent.  Consequently, the stated hashes, PE ranges,
and envelope diffs cannot be independently tied to retained binary artifacts
in this workspace.  Zero-fill therefore remains only a historical,
capture-specific candidate policy: it neither reconstructs the Dell writer nor
establishes a general PE rule.  No new mixed-color HBPL candidate was emitted.
To reopen this gate, restore one cited zero-filled artifact with its source PRN
and report (or provide an authoritative C1765 PE definition), then verify the
hash, exact PE bytes, and full envelope diff before explicitly selecting the
policy for a new review-only candidate.

### Fresh persistent zero-filled-PE reproduction (2026-12-15)

The deterministic `fixtures/color-diagnostic-page.ps` was rendered locally and
converted with the installed original PPD to a true RGB/A4/600dpi/Standard/
Auto/TonerMode=False CUPS Raster.  The complete inputs, command record,
stderr logs, original stream, PE-only pair, clean-room candidate, four original
and four clean decoded PBMs, and JSON reports are retained under
`app/evidence/pe-zero-reproduction/20261215T232648Z/`.  Both subprocesses
used `DEVICE_URI=usb://offline/`; the filter wrote only its captured stdout
file, no queue/backend was invoked, and neither retained log contains a
connect/socket/network/backend message.

The raster SHA-256 is
`53d9e0ba54d313d3eba521435e5e67e54e36bf9837b68749a2df394615dda778`.
The fresh original stream is 2,123,307 bytes with SHA-256
`4aef8e98dae305e934eb258a88eca57514b878745ab67cb51397188b31bf4bf0`.
Its paired zero-PE review file is 2,123,307 bytes with SHA-256
`3f10a3df3fd4d6c9580a33024052ad8f6f6bd2f5d4b3d4b7e910a87266e4be28`;
the pair report proves that its 31 differing bytes are all within PE-relative
offsets 6--63.  The regenerated clean-room candidate is 2,123,502 bytes with
SHA-256
`9bc5f0158f919f9384fceaeff3a63b0061a6f80748773bc0371dccb66b3b3779`.
It updates only PS offsets +16/+26/+30/+34/+38, replaces the four JBIG
payloads, retains PE bytes 0--5 and the surrounding envelope, and zeros PE
bytes 6--63 under the explicit review policy.  Its BIH is
10,240×6,828/L0=128/options=0x40 with 54 SDRST endings per plane; every
replacement plane decodes pixel-for-pixel equal to its fresh original plane.

This restores locally inspectable evidence for the *policy*, not the old
physical-print observation.  Fresh full-stream hashes can differ from other
original-filter captures because the trailing PE bytes are stack-dependent;
offline reproduction cannot recreate printer acceptance or establish a general
Dell PE-record rule.  The files are review-only and were not packaged,
installed, queued, or transmitted.

### Offline RGB fixed-profile review candidate (2026-12-15)

Using the persisted color-diagnostic RGB raster, the separate offline
record-6/screen diagnostic reconstructed all four numeric payload bitmaps for
the fixed RGB/A4/600dpi/Standard/Auto/TonerMode=False, observed-status-1
profile.  It used only the independently parity-gated screen state from the
retained same-profile capture; it deliberately did not claim that another
raster's captured pre-screen slices were live observations.  Every resulting
payload bitmap was byte-identical to the newly decoded original stream plane
(8,739,840 bytes per plane).

`scripts/build-original-reference-clean-room-candidate.mjs` now accepts those
review P4 bitmaps only after requiring each to equal the original decoded
plane pixel-for-pixel.  It built the uninstalled, review-only
`app/evidence/pe-zero-reproduction/20261215T232648Z/rgb-fixed-profile.clean-room-jbig.pe6-63-zeroed.REVIEW-ONLY.prn`:
2,123,502 bytes, SHA-256
`9bc5f0158f919f9384fceaeff3a63b0061a6f80748773bc0371dccb66b3b3779`.
All four output JBIG streams decode to the original pixels and carry the
10,240×6,828/L0=128/options=0x40 BIH and 54 SDRST endings.  The wrapper
preserves PJL/JP/settings/PE bytes 0--5/trailer and changes only the proved PS
payload and four 24-bit plane-length fields; PE bytes 6--63 are zero only by
the explicit experimental policy supported by the named earlier reports.

This does not recover PE semantics, prove general compatibility, enable RGB
in any filter, or authorize package, queue, or printer use.  The candidate is
local review evidence only; alternate status branches and profiles remain
fail-closed.

### Letter RGB clipping investigation: reference retained, candidate blocked (2026-12-15)

The printed RGB review candidate was A4-formatted while the printer held
Letter media; that mismatch is sufficient to explain a bottom-page extent
problem, but the A4 artifact was not changed or resent.  A new deterministic
Letter reference was generated offline at
`app/evidence/rgb-letter-review/20261215T234118Z/` with the original PPD and
filter under `DEVICE_URI=usb://offline/`.  CUPS reports Letter 612×792 points,
an 11/11/600/780-point imaging box, and a 4,911×6,411, 8-bit/24-bit RGB
raster with 14,733 bytes per row.  The original filter emitted a 2,078,187-byte
stream (`ad8ef88c36a6a27b7e4b864d480377eab574004912de8774a83e37d354bfbe5f`)
whose four JBIG planes decode to 10,240×6,411; its PS starts at 451 and has
payload lengths 462,915/921,572/519,331/173,771.

No Letter candidate was emitted.  The proven RGB pipeline is deliberately
A4-only (4,769×6,828 source raster) and has no retained Letter parity-gated
pre-screen slices/state to establish the changed 209-sample extension or
Letter row/counter coverage.  Reusing that state would be an unsupported
geometry assumption.  The reference report records the actual CUPS header and
HBPL page record; Gray and production remain unchanged, and no queue or
printer operation occurred.

### Letter RGB disposable screen-state capture (2026-12-15)

The matched Letter raster/reference pair was run once through an ad-hoc-signed,
disposable copy of the original filter with the existing read-only screen
observer.  The unwrapped and wrapped streams passed the strict parity gate:
all four PS plane lengths and JBIG payload ranges match byte-for-byte; the
parity report is retained at
`app/evidence/rgb-letter-review/20261215T234118Z/letter-wrapper-parity.json`.
The observer captured 6,411 CMRP records (one per decoded output row) in its
private temporary directory, with 5,120 callback samples and four 1,280-byte
output segments per record.  It ran only with `DEVICE_URI=usb://offline/` and
local stdout; no installed binary, queue, or printer was touched.

Candidate emission remains blocked.  The current full RGB replay parser fixes
the A4 4,769×6,828 input and 10,240×6,828 output dimensions, so it refuses
the matched 4,911×6,411/10,240×6,411 Letter data rather than silently use the
A4 geometry.  The next scoped implementation step is a dimension-parameterized
offline replay that consumes this accepted Letter record set, proves the
4911-to-5120 extension and row counter mapping from the capture, and compares
all four 6,411-row planes before any JBIG or HBPL construction.

### Letter RGB replay: exact offline plane match (2026-12-15)

`scripts/replay-rgb-letter-screen.mjs` is a separate Letter-only replay; the
existing A4 implementation is unchanged.  It reads the retained Letter CUPS
header rather than accepting a caller-supplied geometry, requiring 4,911×6,411
8-bit/24-bit rows at 14,733 bytes per line.  It also requires exactly 6,411
parity-approved CMRP records, with the observed mapping
`row = 4*callback-call + source`, `counter == row`, increment 4, and the
captured 5,120-sample/1,280-byte callback allocation.  This directly yields a
209-sample white trailing extension; screen indices use the captured table
dimensions/multipliers and `(base + 3*sample) mod table-width` rule.

The persistent report at
`app/evidence/rgb-letter-review/20261215T234118Z/rgb-letter-replay/report.json`
records zero mismatching bytes for all four 8,206,080-byte 10,240×6,411
planes.  This validates the offline raster-to-bitmap replay for the one
observed Letter profile/status branch only.  It does not authorize candidate
emission, JBIG/HBPL construction, another PPD option, or any printer path.

### Letter review-candidate encoder gate (2026-12-15)

The review builder accepted the parity-validated Letter source and exact
reconstructed P4 planes, but the clean-room encoder correctly rejected
10,240×6,411 at its explicit supported-geometry guard.  The validated
full-page scope remains 10,240×6,828; its final 11-row Letter stripe is not
yet independently validated.  No Letter JBIG/HBPL candidate was emitted.
Any extension must first prove the 6,411 BIH and all 51 stripe endings with an
independent decoder; package, queue, and printer paths remain untouched.

### Letter T.82 partial-stripe validation (2026-12-15)

The encoder now admits only the additional packed 10,240×6,411 Letter
diagnostic geometry; its A4 guard and all other rejected sizes remain intact.
`app/evidence/rgb-letter-review/20261215T234118Z/letter-t82-validation.json`
records four independent-decoder passes.  Each stream has a matching BIH,
51 SDRST endings (50 full 128-row stripes plus an 11-row final stripe), and a
pixel-for-pixel match to its original Letter plane.  At row 6,400 each plane
records the required reset state `A=65536,C=0,CT=11`; row 6,401 resumes normal
coding.  This validates T.82 plane encoding only; no HBPL Letter candidate,
package, queue, or printer action was created.

### Letter RGB review candidate (offline only, 2026-12-15)

The matched Letter stream and four exact replay planes produced
`app/evidence/rgb-letter-review/20261215T234118Z/rgb-letter.clean-room-jbig.pe6-63-zeroed.REVIEW-ONLY.prn`:
2,078,387 bytes, SHA-256
`f400cc61be6eb1abb8a0a89aaf43d5f4df27a7211723a3f1b34bc674b8e1f92f`.
Its persistent components and report show four independent decoder passes,
each with 10,240×6,411/L0=128/options=0x40 and 51 SDRST endings, pixel-for-
pixel equal to the corresponding original Letter plane.  The original Letter
envelope is retained except for the proven PS fields +16/+26/+30/+34/+38 and
the four payload ranges; PJL/JP/settings/PE bytes 0--5/trailer are preserved.
PE bytes 6--63 are zero only under the explicit experimental review policy;
their meaning and general safety remain unresolved.  This local artifact was
not packaged, installed, queued, or printed.

### Native Letter chart rebuild (2026-12-16)

`fixtures/color-diagnostic-letter-page.ps` is a separate 612×792-point Letter
chart with all artwork inside the original PPD's 11/11/600/780-point imageable
box.  Its generated PDF records `/MediaBox [0 0 612 792]`; cupsfilter reports
the matching Letter 4,911×6,411, 8-bit/24-bit, 14,733-byte-row raster.  The
fresh original and replay/candidate evidence are retained at
`app/evidence/rgb-letter-native/20261216T002546Z/`.  All four replayed and
candidate-decoded planes match the new original reference pixel-for-pixel.
The separate review-only candidate SHA-256 is
`c9727e9629e97a4af30e10b666fe8003a6c96b8e3a3c5fa49ef34e22bc565ad5`;
it was not installed, queued, or printed.

### Letter margin diagnostic (2026-12-16)

Separate marked Letter and safe-area fixtures are retained under
`app/evidence/letter-margin-diagnostic/20261216T125126Z/`.  The original PPD
reports the 11/11/600/780-point imageable box.  The mixed 8/10/12/18/36-point
fixture reaches raster edges (left/right/top/bottom margins 0/3/3/0 pixels),
so marks below the PPD 11.34-point margin are clipped by rasterization.  The
18/36-point safe version has 53 pixels on every raster edge, and its original
filter stream was decoded into four retained planes.  This supports the prior
finding that the native chart's top-edge content is a raster-stage issue;
neither fixture changed a driver, queue, candidate, or printer path.

For the retained safe-area Letter reference, every decoded plane's last
asserted row is 6,357 of 6,411. With the retained
`cupsImagingBBox=[11.34,11.34,600.66,780.66]`, a 600-dpi row is 0.12 point and
the lower edge of that five-row mark is at `11.34 + 53*0.12 = 17.70` points
above the physical bottom. That is the expected rasterized position of the
18-point bottom mark (within a 0.30-point quantization band), so the safe chart
is not clipped in its CUPS Raster or original decoded planes. The retained page
record identifies Letter geometry but does not provide a proven physical
placement/cutoff rule; no physical safe-area print is retained.

`fixtures/letter-margin-ladder.ps` adds a separate 18/24/30/36/42/48-point
labeled margin ladder. Its offline-only capture is retained under
`app/evidence/letter-margin-ladder/20261216T074632Z/`: it rasterizes to the
same 4,911x6,411 8-bit/24-bit Letter RGB geometry and its horizontal marks
appear at rows 53/103/153/203/253/303 and 6,353/6,303/6,253/6,203/6,153/6,103,
the expected 0.12-point sampling positions. The clean-room review candidate
there decodes pixel-for-pixel equal to the original four planes, but remains
unprinted; it is evidence for raster-stage margins only, not printer cutoff or
page-placement semantics.

### Letter margin investigation closed (2026-12-16)

The matched original x86 Letter reference and its clean-room replacement have
identical decoded plane pixels, including the same safe-area bottom extent.
That clipping/extent is therefore inherited behavior for these test pages, not
an offset or scaling defect introduced by the clean-room payload replacement.
No page-origin adjustment, scaling change, or further margin fixture is
authorized without separate physical-placement evidence.

### Uninstalled fixed-profile ARM64 RGB experiment (2026-12-16)

`Sources/DellCUPSRGBExperimentalFilter/main.c` is a separate, uninstalled
native CUPS Raster filter. It accepts only 8-bit/24-bit RGB, 600-dpi,
`ImageType=Standard`, `Screen=Auto`, `TonerMode=False` CUPS Raster jobs at the
two observed geometries: A4 `4769x6828`/`14307` bytes per row and Letter
`4911x6411`/`14733` bytes per row. It literalizes the validated status&3==1
record-6 converter, white and black endpoint paths, captured Normal screen
tables/index progression/masks, and the native clean-room T.82 encoder.
It requires explicit absolute paths to the read-only Dell LUT, screen-table
bytes, and a matching retained envelope template; missing support, any other
state, or any other option fails before stdout. The envelope preserves all
unproved fields and applies PE bytes 6--63 zero only as the existing explicit
experimental policy.

Offline direct CUPS-Raster-path runs decoded byte-for-byte equal to the four
matching original planes for the retained A4 color diagnostic and Letter
native chart; their BIHs are `10240x6828`/54 stripes and `10240x6411`/51
stripes respectively. A Gray-option rejection returned status 1 with zero
stdout. This does not package, install, enable RGB in either existing filter,
or establish other status branches, options, toner names, PE semantics, or
general printer compatibility.

### Native RGB envelope serialization audit (2026-12-16)

The RGB experimental filter no longer reads `DELL_C1765_EXPERIMENTAL_RGB_A4_TEMPLATE`
or `...LETTER_TEMPLATE`, and it does not read any HBPL reference stream at
runtime. The retained A4 and Letter references classify the envelope as follows:
PJL framing and fixed print settings are fixed; `HOST`, `USER`, and `DOCU` are
derived from `gethostname(3)` and the CUPS filter arguments; JP is the observed
64-byte invariant literal; PS+4 is fixed device width 5120, PS+8 is CUPS Raster
height, PS+12 is `height*5120`, PS+16 and PS+26/30/34/38 are encoded-payload
lengths, PS+20 is the observed A4/Letter page code 1/4, PS+21/22 are fixed
Plain/RGB flags, PS+24/25 are 600 dpi, and the otherwise unassigned PS+23 and
PS+41..63 are the observed fixed zero values for this narrow profile.

PE+0..5 is the framing/zero prefix and PE+6..63 remains the explicit
experimental zero-fill policy, not recovered Dell semantics. Supplying the
same `offline` user and document titles as the retained captures produced
byte-identical complete A4 and Letter review streams, including geometry,
payload lengths, BIHs, and 54/51 stripe layouts; decoded Y/M/C/K pixels remain
equal to the matched original references. Different job user/title metadata
changes only the corresponding derived PJL bytes. This serializer is still
fail-closed outside the observed two-page-size RGB profile and does not
authorize packaging, installation, queues, or printing.

### Experimental Gray profile printer acceptance (user-reported, 2026-12-15)

The experimental Gray-only profile was accepted by the CUPS loopback path and
then manually transmitted as the unchanged captured HBPL stream to the Dell.
The capture SHA-256 is
`4bf152ee1bfd0b18d549b40a1072866d19f8fa3a3d3a400505f2f57b3c4819cc`.
The user reports that the printed chart looked good. This is acceptance evidence
only for the fixed Gray/A4/600dpi/Standard/Auto/TonerMode=False profile; it
does not establish any RGB/color conversion behavior or make the production
filter eligible for replacement.

### RGB baseline remains blocked at the converter-to-screen boundary

The baseline is `RGB/A4/600dpi/Standard/Auto/TonerMode=False`.  The installed
original filter is available at `/usr/libexec/cups/filter/dlthm1z`: it is
x86_64 and SHA-256
`135d4b7e4124dd62048a9013153f18c75d614696236818438e8214d6b082f2b3`.
The original PPD, color library, LUT, and development-only `jbgtopbm` decoder
are also present.  The older retained exact-grid raster, PRN, and decoded
planes were absent; their historical files were not recovered or treated as
current evidence.

### Fresh persistent RGB baseline and held-out replay (2026-12-15)

`scripts/regenerate-rgb-exact-grid-evidence.mjs` made a fresh CUPS Raster
template from the installed original PPD with the fixed RGB options, then
overwrote only its pixels to create a 4,913-node exact grid and a separate,
shifted held-out page.  The direct original-filter invocations used
`DEVICE_URI=usb://offline/`, local stdout, and no queue or backend.  The
template and both filter logs contain no `connect`, `socket:`, `network`, or
`backend` transcript.  All artifacts and a hash manifest are persistently
stored outside the source-only checkpoint at
`evidence/rgb-exact-grid-v1/manifest.json` (manifest SHA-256
`a24b2e8b7823b7ef2c386d8e489bbdb3fb96251a4c6c32de49df0cf5c0a81b22`).

This newly generated grid raster happens to hash to
`3c6c31f8df47a3c74ba2b3b07334829d1b27a7d277d8a67a6ff4ab25e334c6f9`; that is
a reproducibility result of the fresh generator, not recovery of the missing
old file.  Its new original-filter PRN SHA-256 is
`fe49323178b544a9963d52ee309b8375659fb10766b80e7fe238df493b5684ed`; decoded
plane hashes, filter/PPD/library/LUT hashes, and every JBIG hash are recorded
in the manifest.  The four decoded planes are each `10240×6828` (8,739,840
payload bytes).  The shifted held-out raster SHA-256 is
`3b46c87bd5554066ccacbdd80881d6476c986753a533a36d8802e216454c27ac`, with
new PRN SHA-256
`103a30af6c899d62531e0bff71b35f7cd084156ad92bdc84b909f406857a329e`.

The candidate replay is unchanged and unfitted: it uses only the earlier
measured `00/00/10` vector `f7/e6/94/a1`, fixed Normal tables, and literal
screen comparison/mask arithmetic.  On the exact grid it tested 702 complete
callback bytes per numeric plane and mismatched `702/662/686/702`; the first
is numeric plane 0 / decoded payload plane 2 at printer `(544,216)`, expected
byte `fd` versus actual `fc`.  The held-out page was not used to alter the
candidate: it mismatched `702/630/686/702`, first at `(1624,540)`, expected
`6d` versus actual `ff`.  These results reject this candidate screen join.
The remaining color blocker is the unobserved callback invocation state and
sample-to-coordinate relation; no RGB diagnostic is enabled, Gray remains
unchanged, and production remains fail-closed.

### Four-plane pixel audit of the fresh RGB baseline (2026-12-15)

The persistent manifest now records an explicit pixel audit for the only
region the current candidate is entitled to model: complete four-sample groups
strictly inside the generated RGB `00/00/10` patch.  It does **not** claim a
full-page replay: no observed converter vector exists for the other 4,912
grid colors, and extrapolating the one vector would be fitting by assumption.
For both source rasters, the verified CUPS Raster geometry is 4769x6828,
8-bit RGB/24 bpp, 14,307 bytes per line and a 1,800-byte header; the direct
original-filter option string is exactly
`ColorModel=RGB PageSize=A4 Resolution=600dpi ImageType=Standard Screen=Auto TonerMode=False`.

| Capture / plane | Decoded payload plane | Compared pixels | Differing bytes / pixels | First differing raster pixel (RGB) | First differing printer pixel |
|---|---:|---:|---:|---|---|
| exact grid, numeric 0 | 2 | 5,616 | 702 / 1,536 | `(275,216)`, `00/00/10` | `(551,216)`, expected bit 1 / actual 0 |
| exact grid, numeric 1 | 1 | 5,616 | 662 / 2,153 | `(272,216)`, `00/00/10` | `(544,216)`, expected 0 / actual 1 |
| exact grid, numeric 2 | 0 | 5,616 | 686 / 2,580 | `(273,216)`, `00/00/10` | `(546,216)`, expected 0 / actual 1 |
| exact grid, numeric 3 | 3 | 5,616 | 702 / 2,893 | `(272,216)`, `00/00/10` | `(545,216)`, expected 1 / actual 0 |
| shifted held-out, numeric 0 | 2 | 5,616 | 702 / 1,525 | `(812,540)`, `00/00/10` | `(1624,540)`, expected 0 / actual 1 |
| shifted held-out, numeric 1 | 1 | 5,616 | 630 / 2,097 | `(812,540)`, `00/00/10` | `(1625,540)`, expected 1 / actual 0 |
| shifted held-out, numeric 2 | 0 | 5,616 | 686 / 2,576 | `(813,540)`, `00/00/10` | `(1626,540)`, expected 0 / actual 1 |
| shifted held-out, numeric 3 | 3 | 5,616 | 702 / 2,884 | `(812,540)`, `00/00/10` | `(1625,540)`, expected 1 / actual 0 |

The complete per-plane decoded/JBIG hashes are in the manifest.  The baseline
raster hash is `3c6c31f8df47a3c74ba2b3b07334829d1b27a7d277d8a67a6ff4ab25e334c6f9`,
its original stream hash is
`fe49323178b544a9963d52ee309b8375659fb10766b80e7fe238df493b5684ed`; the
held-out raster and stream hashes are respectively
`3b46c87bd5554066ccacbdd80881d6476c986753a533a36d8802e216454c27ac` and
`103a30af6c899d62531e0bff71b35f7cd084156ad92bdc84b909f406857a329e`.

At the earliest baseline mismatch, the raw raster group is known to be
`00/00/10`.  The only directly observed converter values were for the prior
same-configuration group at indices 270--271 (`f7/e6/94/a1`); applying that
constant vector to unobserved group 272--275 creates candidate byte `fd`,
while decoded payload plane 2 contains `fc`.  The raw-to-`R+0x88` converter
write, Buffer2LineCMYK split, UnlockBuffer copy, JBIG ID route, and payload
bit mapping are proven, but the runtime converter samples and selected screen
callback state for this exact group are not.  Thus the first unsupported
premise is before the splitter, not a demonstrated screen arithmetic defect.
The smallest safe next observation is a disposable offline wrapper at the
already selected screen-callback dispatch that captures its invocation-bound
`R+0x88`/`R+0x98` group 272--275, counter/table pointers, and packed output;
that wrapper still requires its exact ABI/ownership contract to be recovered
before it can be used.  No replay value was changed.

### Rejected screen-dispatch wrapper attempt at the first RGB mismatch (2026-12-15)

The raster-to-callback mapping was checked before selecting a capture point.
The existing disposable filter hook copied a bounded, instruction-proven range
of the source-0/call-54 conversion line.  Its edge sequence was white through
sample 215, black (`00/00/00`) from 216 through 269, RGB `00/00/10` from 270
through 323, then `00/00/20` at 324.  This is consistent with the freshly
generated raster's same row and patch boundaries, but it is **not promoted to
accepted runtime evidence** because the screen-dispatch wrapper failed its
output-equivalence gate below.

The wrapper did recover the intended raw contract: it found
`ScreenBit2ShiftCMYK` at stage 2 for source 0, recorded invocation ID 216 /
call 54 / counter 216 / increment 4, and bounded screen inputs 272--279.
It also forwarded only the proven integer source argument and captured the
callback's own table pointers, masks, thresholds, output pointer, and packed
bytes.  However, comparing its copied-filter output against the same copied
filter with no probe, after normalizing only PE bytes 6--63, left three
differences: PJL `BITSPERPIXEL=2` versus `1` at offset 301 and two JBIG BIH
bytes at 386--387 (`00/00` versus `01/01`).  This is an observable stream
change, not known PE variability; the wrapper therefore has not demonstrated
semantics preservation for this capture.  Its trace and callback-replay
results are discarded and are not used to change the RGB model or interpret
the decoded planes.

The precise remaining observation limit is that the current pointer wrapper
replaces the selected callback for every line before filtering by call number,
so it can perturb the threaded screen path even when it logs only one call.
The smallest next experiment is a disposable **one-shot** dispatch hook that
arms only immediately before source 0/group 54, records one invocation,
forwards the exact original target, restores the slot before any subsequent
screen call, and first proves PE-normalized byte identity against an unhooked
copy.  Until that parity gate is zero, the mapping and captured operands stay
unresolved; Gray and production are unchanged and RGB remains fail-closed.

### Screen-wrapper parity classification before another capture (2026-12-15)

`scripts/audit-screen-wrapper-parity.mjs` compared three independent,
unwrapped runs of the same disposable copied filter, raster, option string,
and `usb://offline/` environment with the earlier wrapped run.  After
normalizing only PE bytes 6--63, both unwrapped repeats have **zero** changes
relative to the first.  The wrapper alone changes exactly three stable
offsets:

| Offset | Unwrapped → wrapped | Classification | Relation to callback output |
|---:|---|---|---|
| 301 | PJL `BITSPERPIXEL=1` → `=2` | PJL header | before JP/PS; not a plane length or JBIG byte |
| 386--387 | `01 01` → `00 00` | JP record / other HBPL envelope | before PS and all plane streams |

The JP record begins at 378, PS at 442, and the four JBIG streams begin at
506.  Their lengths and every byte of each payload are identical between the
unwrapped and wrapped streams: lengths `1049653/1169184/735097/180706`, with
the four payload hashes exactly matching the fresh baseline manifest.  Thus
the header changes are causally associated with the broad wrapper but their
writer/meaning is unresolved; they are not unwrapped variability and are not
silently normalized away.

The accepted **callback-output parity** gate is now explicit: (1) two
unwrapped runs must match after PE-only normalization, and (2) the wrapped
run must have identical PS length fields and byte-for-byte identical four
JBIG payload ranges.  The current broad wrapper passes that limited gate,
which proves its observed screen path preserved the resulting plane data but
not the entire envelope.  Its previously rejected operands remain unused.
A future one-shot hook must meet the same payload gate before its new
invocation-bound operands can be accepted; RGB remains disabled pending that
fresh capture.

### Accepted one-shot RGB screen capture, baseline group 54 (2026-12-15)

The disposable hook was changed to arm only when `NTDCMS` receives source 0,
group 54, and to restore `R+0x140` immediately after the one original
`ScreenBit2ShiftCMYK` return.  The same run's bounded converter scan proves
the relevant map rather than assuming it: callback samples 216--269 contain
the preceding `00/00/00` patch, 270--323 contain `00/00/10`, and 324 begins
`00/00/20`.  Thus the first replay group 272--275 belongs to the intended
baseline patch; source 0/group 54 maps to output row 216.

The accepted invocation is ID 0 / source 0 / callback call 0 (the one-shot
ordinal starts when armed), stage 2, counter 216, increment 4, thread
`0x24aea8`.  At samples 272--275, the observed raw input is `00/00/10`; the
converter output and four splitter slices are `f7/e6/94/a1` for each sample.
Masks are `80/40`, `20/10`, `08/04`, `02/01`; the captured per-slot threshold
triples are recorded in the disposable trace.  For the first group, the four
actual packed bytes are numeric slots 0--3 = `fc/fd/3c/0f`.

The one-shot stream passed the explicit observer gate: two unwrapped controls
are PE-normalized identical, all four PS lengths and JBIG payload byte ranges
equal the unwrapped baseline, and only PJL offset 301 plus JP offsets 386--387
differ.  The baseline raster, stream, and decoded-plane hashes remain the
persistent manifest values in `evidence/rgb-exact-grid-v1/manifest.json`.
The literal instruction replay now has its first accepted result: slots 0 and
1 reproduce bytes `fc/ff` and `fd/1f`, while slot 2 predicts `03/c1` versus
actual `3c/1c` (slot 3 also differs, predicted `f0/f0` versus `0f/0b`).
No parameter was fitted: the next blocker is the missing instruction-level
state/write explanation for slots 2 and 3, not converter input, split slices,
or callback selection.  RGB remains fail-closed.

#### Frozen one-shot slot-2/slot-3 instruction audit (samples 272--275)

The accepted one-shot shifts the audited packed group to byte 68 (and the
next group to byte 69): q2 is `outv[2]+68`, q3 is `outv[3]+68`; this follows
directly from the unchanged `floor(sample/4)` pointer advance.  The first
slot-2 byte is therefore the observed `3c`, not the earlier byte-66 value.
The q2 machine-code path remains `0x3970f..0x39717` (zero-extended sample
load), `0x3971a..0x3973b` (three unsigned table-byte loads using the saved
index), `0x39742` (reload packed output pointer into RCX), and `0x39749`
(`addb %al,(%rcx)`, 8-bit truncating addition).  There is no signed compare:
the `jb`/`jae` predicates are unsigned byte tests.

| Sample | q2 thresholds | unsigned path | AL | cumulative reconstructed byte |
|---:|---|---|---:|---:|
| 272 | `149/169/190` | below T0 | `00` | `00` |
| 273 | `250/252/254` | below T0 | `00` | `00` |
| 274 | `194/213/227` | below T0 | `00` | `00` |
| 275 | `57/89/114` | at/above T2 | `03` | `03` |

The captured entry pointer/table/stride state therefore determines the literal
slot-2 replay byte `03`, but the original callback returns `3c`; byte 69 is
likewise `c1` reconstructed versus `1c` observed.  Slot 3 starts `f0` versus
observed `0f` at byte 68 (and `f0` versus `0b` at 69).  These are not output
mapping errors: accepted payload parity proves the packed segment reaches the
same JBIG bytes.

The exact missing value is the live machine state at or between the individual
`addb` stores--specifically RCX's effective destination byte and AL/EFLAGS
after each comparison/store.  Callback-entry snapshots cannot establish that
internal state.  The smallest next observation is a parity-gated, disposable
instruction-boundary hook that records those registers and the byte before/
after `0x39749` for only this one-shot invocation; no replay coefficient or
table value may be adjusted without it.

## Experimental Gray filter: first CUPS and printer acceptance

On 2026-12-15, the installed review-only Gray filter completed a real CUPS
job through the `DellC1765GrayLoopbackCapture` queue, whose device URI was
`socket://127.0.0.1:19100`. The generated CUPS Raster was A4 at 600 dpi,
4769x6828, 8 bits per pixel, one Gray component. The captured HBPL stream is
`/private/tmp/dell-gray-cups-loopback.prn`, 537,787 bytes, SHA-256
`4bf152ee1bfd0b18d549b40a1072866d19f8fa3a3d3a400505f2f57b3c4819cc`.

An offline audit parsed the envelope and extracted its sole K JBIG stream
(537,179 bytes). The BIH is 10240x6828, L0=128, options `0x40`; JBIG-KIT's
diagnostic decoder produced 8,739,840 bitmap bytes. Those decoded pixels
matched byte-for-byte an independent replay of the same PDF through the
experimental PPD's CUPS Raster pipeline and the validated Gray screen
diagnostic. PE bytes 6--63 are zero, following the same narrow experimental
framing used by this review filter.

After verifying the capture SHA-256, the user sent that exact stream to
`192.0.2.10:9100`. The printer produced the Gray chart, which the user
reported looked good. This is the first end-to-end printer acceptance evidence
for the CUPS-generated stream in the fixed profile: Gray/A4/600 dpi/
Standard/Auto/TonerMode=False. The loopback queue itself did not contact the
printer; the separate raw TCP submission did.

This result does not validate color, other media sizes, other resolutions or
screen options, or general PE-record semantics. The experimental filter and
package remain review-only and restricted to the profile above; the successful
page is evidence for this captured job, not a general release claim.

### Native T.82 diagnostic differential gates (2026-12-14)

The temporary native-helper mode remains unintegrated. After correcting the
diagnostic runner's row-relative PBM packing, it and the JavaScript reference
matched all `833/833` existing regression streams byte-for-byte. For the
available retained true-Gray K fixtures, streams also match byte-for-byte:
phase-aligned training (571638 bytes), shifted held-out (886333 bytes), and
mixed gray (352566 bytes). The development decoder round-trip was directly
checked for held-out and mixed gray; both match all 8,739,840 source bytes.

The 56-plane full-page gate is blocked by missing retained source data: the
expected full-page capture root has zero readable plane files and only empty
capture directories. Counts are therefore 833/833 regressions, 3/3 available
Gray stream comparisons, 2/2 directly decoded Gray comparisons, and 0/56
full-page planes. No integration, package, queue, or printer operation was
performed; restore the full-plane corpus before continuing.

### Native T.82 first-stripe trace correction (2026-12-14)

The temporary `DELL_T82_TRACE=1` read-only native trace was compared with the
JavaScript encoder's `outputEvents` for an all-zero 10240x128 plane. The six
BYTEOUT states agree: the first occurs at `(x=4935,y=0)` with `CX=0`,
`A=65532`, `C=39727104`, `CT=0`, state `11`, MPS `0`, `BUFFER=-1`, `SC=0`,
and selects normal `t=75`; the following events select `t=198,0,0,0,0`.
FLUSH sees `A=54044`, `C=0`, `CT=7`, `BUFFER=0`, `SC=0`, raw offset 5. There
was no stacked-`ff` divergence and no `BUFFER=-1` special case after the first
deferred normal BYTEOUT.

The first difference was the C translation's FLUSH trailing-zero trim boundary.
JavaScript records `outputStart=out.length` at `finishStripe` entry, trimming
only zero bytes emitted by that FLUSH. The native attempt passed the stripe
start and removed the three already-emitted raw zero bytes. The one correction
passes `raw.n` to each `finish` call and keeps stripe offsets only for the
protection pass. Native and JavaScript streams are now byte-identical for
all-zero `10240x128` (27 bytes) and `10240x6828` (395 bytes; 54 `ff03`
markers). The 833-case, 56-plane, and true-Gray gates remain unrun, so
integration and CUPS testing remain blocked.

### 1x2 native differential correction (2026-12-14)

The apparent native `1x2-01` byte-20 mismatch was traced with the requested
controls. For `1x1` zero/one, `1x2-00`, and `1x2-01`, both encoders receive
the same row-relative packed source bits and agree after every pixel on
`CX=0`, QM state/MPS, `A`, `C`, `CT`, `BUFFER=-1`, `SC=0`, with no BYTEOUT.
For `1x2-01`, the second pixel is LPS conditional exchange and both reach
`A=38796,C=0,CT=10,state=1,MPS=1`; FLUSH emits no raw byte and `ff03`.

The defect was in the new native differential runner's input packing: it used
the global bit index for every row, putting row-two's x=0 bit at `0x40` rather
than `0x80`. Correcting that diagnostic-only row-relative packing makes all
`833/833` existing native-vs-JavaScript streams byte-identical; the existing
JavaScript decoder checks also pass their BIH, stripe-marker, pixel, and
padding assertions. No encoder arithmetic was changed. Per the gate order,
the 56-plane and Gray fixture runs have not yet been started, and integration
and CUPS remain blocked.

### Native T.82 broader differential gate — stopped (2026-12-14)

The regression runner was given a development-only native-helper comparison
mode. It packs the same source bits, invokes the unintegrated helper, compares
the entire JBIG stream before decoder validation, and retains the existing JS
BIH/marker/pixel/padding checks. The JavaScript reference completed all
`833/833` existing cases. The native comparison's first failure is `1x2-01`:
the first differing encoded byte is stream offset `20`, native `0x80` versus
JavaScript `0xff`. This precedes the requested 56 retained planes and true
Gray fixtures, so those gates were deliberately not run. The all-zero
10240-wide checks remain useful targeted evidence only; they do not validate
the general native helper. No CUPS integration, package, queue, or device
operation was performed.

### Native T.82 translation gate — blocked (2026-12-14)

`Sources/DellCUPSGrayExperimentalFilter/native_t82.c` is a separate,
unintegrated C translation attempt of the already-validated clean-room
`scripts/clean-room-t82-minimal.mjs` arithmetic/BIH/SDRST path.  It is exposed
only through the filter binary's development-only `--native-t82` raw-plane
mode; the normal experimental CUPS path still uses its previous review-only
builder and has **not** been changed to call it.

The first required byte-level differential did not pass, so integration,
package rebuilding, and the temporary local-backend CUPS queue test are
blocked.  For an all-zero 10240x6828 source plane, both streams have the same
20-byte BIH (`00000100`, width 10240, height 6828, L0 128, options `00000040`),
but byte 22 differs at the first stripe: JavaScript emits
`4b c6 00 00 00 ff 03`, while the native attempt emits `4b c6 ff 03`.
The resulting files are 395 and 236 bytes respectively.  This is specifically
a FLUSH/stacked-`0xff` protected-data discrepancy, not evidence of printer
compatibility.  Node was used only as a development reference with
`traceMode:"edges"`; no installed filter invoked Node or `jbgtopbm` in this
check.  The next step is to reconcile the native `SC`/BYTEOUT state with the
JavaScript reference on this first stripe, then repeat the 833-case, 56-plane,
and true-Gray differential gates before changing the CUPS path.

### Isolated ARM64 experimental Gray filter

DellCUPSGrayExperimentalFilter is a separate debug product named
dell-c1765-gray-experimental-filter. It is not packaged, installed, or
referenced by the production filter or any queue. It accepts only a one-page
8-bit, one-component CUPS Raster with 4769x6828 pixels, 4769 bytes/line, and
600x600 hardware resolution, and only this complete options string:

    ColorModel=Gray PageSize=A4 ImageType=Standard Screen=Auto TonerMode=False

Every missing, duplicate, unknown, or different option, raster geometry, or
missing explicit diagnostic dependency fails before any printer bytes are
written. The target requires all of the following absolute local paths at
runtime: the recovered 648-byte Gray screen table, a retained known-good
one-K-plane envelope, the ARM64 Node executable, and
scripts/build-gray-key-review-candidate.mjs. It reproduces the validated Gray
operation (sample complement, 351 zero samples of right-side extension, the
6x108 Normal screen table, and the proven counter progression), then delegates
only the clean-room T.82 encoding and review-only envelope assembly to that
local builder. The child builder's status stdout is discarded so the filter
stdout contains HBPL bytes only.

Offline validation on the all-values phase-aligned fixture produced
/private/tmp/dell-gray-experimental-filter-review.nlGtIX/experimental.prn,
572246 bytes, SHA-256
e2c5c1b6a5dd284e4a84d0d0d26fe14ea4875e08176e7043e11d71c822f01265.
It is byte-identical to the existing review candidate. Its decoded K plane
and the freshly regenerated original x86 K plane are byte-identical,
SHA-256 80d3cd7d2d225c2a1ace645380e38b7ba2163edb9921933ba96e497c3cba518c
(10240x6828, including padding). The experiment preserves the tested PJL/JP/PS
framing and updates the proven payload lengths; PE bytes 6--63 are zero only
under the earlier empirical single-capture result, not a recovered general PE
rule. A rejected ImageType=Photo invocation returned exit 1 and emitted zero
stdout bytes. This is review-only evidence: no queue, package, production
filter, or printer was changed or used.

### Mixed grayscale PDF regression and rejection gates

scripts/generate-mixed-gray-pdf.mjs creates a local one-page A4 PDF fixture
with text, fine 0.20/0.35/0.50-point lines, a continuous gradient, a
deterministic photo-like tonal texture, neutral patches, and an intentionally
blank lower page area. It was rasterized through the same explicit-PPD,
offline CUPS path into a true 8-bit Gray A4/600 CUPS Raster, then sent only to
the original x86 filter with stdout captured locally and to the isolated ARM64
experimental filter.

The decoded K PBMs in
/private/tmp/dell-gray-mixed-pdf.fPzDGB/original-x86-K.pbm and
/private/tmp/dell-gray-mixed-pdf.fPzDGB/experimental-arm64-K.pbm are
byte-identical: P4 10240 6828, 8,739,840 packed pixel bytes, SHA-256
eed099575e911f2e09d7b46b1210fbec491b06e981b7446c9c5bdb3d39cc52d5.
Both streams have one PS and one PE record followed by the 19-byte EOJ:
original PS/PE offsets 442/352991, experimental offsets 461/353091 (the
different payload coding length and dynamic PJL length account for the
offsets). No transport or printer endpoint was used.

Fail-closed checks all emitted zero stdout bytes: a retained RGB raster passed
with the otherwise fixed Gray option set failed its one-component header gate;
the same raster with ColorModel=RGB failed option validation; PageSize=Letter
and an added Duplex option failed option validation. The Dell PPD exposes only
600dpi, so a local test-only copy helper,
scripts/mutate-cups-raster-resolution.c, changed only the raster header's
HWResolution from 600x600 to 300x300; that input failed the geometry/resolution
gate with zero stdout. The helper never invokes a filter, backend, queue,
network, or printer.

### Review-only Gray experimental package

scripts/package-gray-experimental-review.sh builds a separate package without
installing it or creating a queue. The current reviewed artifact is
app/dist/Dell-C1765-Gray-Experimental-Review-20261213155226.pkg, SHA-256
5931b6aec0231512b9fe5061c7f937b58d392879e6d00fb986c462a1b044795f.
Its payload contains only the ARM64 experimental filter, its separate
one-profile PPD, and a separate support directory with the 648-byte table,
retained framing template, clean-room encoder files, and a review README. It
contains neither the production filter nor any Apple Silicon production PPD,
does not include JBIG-KIT, and does not contain an installer script that could
create, edit, or remove a queue.

The distinct PPD exposes only A4, Gray, 600dpi, Standard, Auto, and
TonerMode=False and targets dell-c1765-gray-experimental-filter. The filter
also independently rejects any alternate or extra option/raster before stdout.
The package README records the offline parity/rejection evidence, the required
local /opt/homebrew/bin/node runtime, the unresolved PE bytes 6--63
zeroing limitation, and manual isolated queue/install/rollback instructions.
Those instructions name DellC1765-Gray-Experimental and explicitly leave all
existing Dell and production queues/filter paths unchanged.

The experimental PPD supplies its five fixed defaults, and CUPS passes an
empty options string when only defaults are selected. The filter now accepts
that empty string only as the PPD-default profile; explicit options remain
strictly allowlisted. A restricted-environment empty-options invocation
reproduced the same 353174-byte mixed-fixture review stream as the explicit
five-option invocation. This closes the PPD/default-option handoff without
relaxing Gray, A4, 600dpi, Standard, Auto, or TonerMode=False checks.

### Gray/Standard screen candidate: blind shifted-tone rejection

`scripts/gray-standard-screen-heldout.mjs` reads only the two retained Gray
PBMs in the Gray study directory; it runs no filter and does not use PE bytes.
It first searched the aligned training patch pixels for a fixed common phase
period.  The recovered RGB-derived `18x18` base does **not** describe this
Gray output: 18, 36, and 54 pixels have repeated-cell disagreements (first at
Gray 64, phase `12,0`), while `72x72` is the first tested common period with
zero repeated-cell disagreements.  This is a measured candidate phase for
these patches, not a claim about every Gray setting or geometry.

The candidate tone rule was fixed from training tones
`0,32,64,96,128,160,192,224,255` only: at each of the 5,184 phase positions,
emit an asserted bit at or below the largest observed training tone that was
asserted.  The training itself contradicts that simple monotone rule at 516
phase/tone observations; its complete-pixel reconstruction misses 34,830
pixels (18,060 patch-edge and 16,770 patch-interior).  The shifted held-out
tones `16,48,80,112,144,176,208,240` were then applied once without altering
the phase or thresholds.  It misses **291,600** of the decoded K pixels,
including 151,200 patch-edge and 140,400 patch-interior pixels; by held-out
tone the errors are `25,920/66,420/16,200/63,990/11,340/61,560/22,680/23,490`.
The first mismatch is output `(444,217)`, held-out tone 16, phase `(12,1)`,
candidate 0 versus decoded 1.

This separates bitmap prediction from the independently observed PE tail
variation: no PE byte participates in the model.  Because the fixed
training-only candidate cannot reproduce even all training pixels and fails
the blind held-out bitmap exactly, no Gray CUPS-Raster prototype may be
enabled; the ARM64/production filter remains fail-closed.

### Gray per-tone tile periodicity without a tone rule

`scripts/gray-standard-tone-tile-analysis.mjs` separately audits each uniform
tone patch in the same two retained Gray captures. It writes the extracted
`72x72` P4 tile for every training and held-out tone plus a JSON report under
the retained capture directory; it reads PBMs only and executes no filter.
For all nine training tones (`0,32,...,255`), the tile repeats across **every
pixel** of its patch: zero exceptions in the first/last 72 output pixels at
each edge, zero patch-interior exceptions, and no first mismatch. Each
training patch starts at global phase `(0,0)`.

All eight shifted held-out patches also repeat exactly as fixed `72x72` tiles
through their edges and interiors, but start at the independently specified
global phase `(2,1)` because their input layout is shifted by one source pixel.
They were compared at that fixed global coordinate system to every
training-derived tile, without choosing or shifting any training tile: no
held-out tile exactly equals a training tile. Their smallest fixed-phase
Hamming distances to any training tile are, by held-out tone
`16,48,80,112,144,176,208,240`, respectively:
`432,552,444,576,336,384,336,324` bits out of 5,184.

This proves per-tone spatial periodicity and a common global phase coordinate,
but it does not provide the missing input-tone-to-tile selection rule. The
held-out tones are neither interpolated nor used to change a rule; the earlier
monotone threshold candidate remains a separate rejected claim. A Gray
prototype remains blocked pending a recovered converter/screen-state rule that
selects the correct 72x72 tile for an arbitrary 8-bit Gray value.

### Gray/Standard training-tile nestedness and loader boundary

`scripts/gray-standard-tile-monotonic-audit.mjs` reads the already extracted
nine training `72x72` P4 tiles in input-tone order
`0,32,64,96,128,160,192,224,255`.  It does not invoke the original filter or
use the shifted capture to derive a rule.  The complete, machine-readable
cell audit is retained at
`/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-original-gray-standard-xWTP4j/gray-tone-tile-monotonic-audit.json`;
each record gives the phase cell, all nine asserted-bit values, and every
adjacent-tone transition.

The result **contradicts nested monotonic tiles**.  Every one of the 5,184
phase positions changes at least once over the dark-to-light sequence.  There
are 5,700 asserted-to-deasserted events and **516 deasserted-to-asserted
turn-back-on events**, at 516 distinct phase cells.  The first ordered cell is
phase `(9,0)`: `1,1,1,1,1,0,1,0,0`; it turns off at `128→160`, turns back on
at `160→192`, and turns off again at `192→224`.  Thus a cell-wise single
threshold, or any rule that says an asserted bit can only turn off as input
becomes lighter, is disproved by the training data itself.  The JSON artifact
identifies **every** normal off and turn-back-on event rather than reducing
them to coverage fractions.

Only after that training-only audit, the script descriptively compares each
shifted held-out tile to all fixed-phase training tiles.  It does not select,
interpolate, phase-shift, or fit a training tile.  Consequently the shifted
tones remain blind validation evidence, not a source of a replacement rule.

The static Gray route is established only to the following boundary:

```text
8-bit CUPS Gray sample
  → filter: _OutputColorID=0; descriptor +0x39 = 9
  → InitNTDCMS / StartLineAlloc: SOURCEINF+0x72 = 9
  → ChannelNumber(9) = 1
  → selector-8 StartColorConvert → InportSpcFunction
  → InportColorTable(1, source) → GetColorFileName → Initial3DLUT
  → unrecovered special Gray converter / unrecovered screen-state selection
  → observed 72×72 K bitmap tile
```

`ChannelNumber(9)=1` is the only exact lookup result recovered for this Gray
loader selection.  It sends this path to `Initial3DLUT`; the installed C1765
fallback file path is `dlthm1zlut.dat`.  The `UpdateCMYKUcr` call is statically
guarded by `SOURCEINF+0x72 == 4`, so it is not reached for code 9.  These are
instruction-proven route facts, not a claim that the code-9 input is RGB
despite the library branch label.

What remained unrecovered at this earlier boundary was the exact code-9
`Initial3DLUT` record selection and parsed table contents, the selected
`SPCGray2*` converter entry and its
8-bit sample indexing/rounding, and the `StartScreen` table base, initial
counters, and input-to-`72x72` phase index.  The recovered RGB record-6 and
record-3 interpretation must not be substituted for those missing code-9
values.  This missing converter-plus-screen-state lookup is the specific
blocker: without it, the original input tone cannot be mapped to a chosen
tile, and the held-out Gray bitmap cannot be predicted without fitting.  Gray
prototyping and the ARM64 production path remain fail-closed.

### Gray code-9 static trace: record 0 is exact; converter and screen state are not

This pass rechecked the installed original library (`SHA-256
`6756d993c902979381d875cf92a18b1f4e1d2947d4e1c7f2422239f3068ee82b`) and
its C1765 data file (`dlthm1zlut.dat`, SHA-256
`80d9af2bf6f0937492ff58f80bd4d5f05f729e53048726c4c854cf058bdeac03`).  It
uses instruction/data-file facts only; it does not derive a replacement rule
from either Gray tile capture.

| Stage | Instruction/data evidence | Established result | Boundary still not crossed |
| --- | --- | --- | --- |
| Filter input classification | Filter descriptor stores and `ChannelNumber(9)` | 8-bit CUPS Gray uses `SOURCEINF+0x72 = 9`; `ChannelNumber(9) = 1`. | None for this classification. |
| `Initial3DLUT` | `Initial3DLUT` at library `0xd360`; LUT directory count at file `0x18`, first endpoint at `0x1c` | The code-9 call receives resolver value zero and loads table 0: `[0x4c,0x4d10)`, exactly `0x4cc4` bytes, into the per-source conversion object at `+0x08`.  The first 64 table bytes begin `00 00 00 00 00 00 16 00 …`; their meaning is not named by the instructions. | The table's parser and its particular per-sample lookup path are not yet tied to a registered converter. |
| UCR path | `Initial3DLUT: 0xd3a5..0xd40a` checks `SOURCEINF+0x72 == 4` | Code 9 bypasses `UpdateCMYKUcr`; no RGB record-3/UCR behavior may be imported into Gray. | This does not establish that no other Gray adjustment exists. |
| Special-converter registration | `InportSpcFunction: 0x78a1..0x7a07` tests the code and predicate registers before storing a function pointer at `SOURCEINF + 0x140 + 8*(source stage)` | One code-9 candidate is `SPCGray2Key` (`0x7933..0x796a`); it is selected only when the preceding `r9b` predicate is true.  Its own loop would read an input byte and table data, but that is a candidate branch, not the proven job branch. | The retained Gray invocation does not preserve `SOURCEINF+0x71` or the predicates that become `r9b`/`r10b`.  Therefore the actual `SPCGray2*` entry, its byte indexing, and the resulting screening sample remain unknown. |
| Screen registration | `StartScreen: 0x3604e` allocates screen state at `SOURCEINF+0x120`; code-9 dispatch includes `ScreenBit2ShiftKey` at `0x372f5..0x37363` and `ScreenBit2Key` at `0x378a4..0x378d4` | `Screen=Auto` supplies the known source Screen byte `0`; `StartScreen` can use either file-derived screen state or compiled tables.  The named code-9 callbacks are real alternatives, not aliases. | The required live line-state fields (`L+0x0c`, `L+0x0f`) and loaded screen dimensions/state (`S+0x10` and counters) are absent from the retained job evidence.  Static code therefore cannot choose the callback, table base, initial counter, or bit index. |

The instruction-level consequence is deliberately narrow: table 0 is the
active **conversion-file record**, while the active sample-producing converter
and the active screen table/counter are not recovered.  The file-loaded table
and `StartScreen`'s screen-table consumer are separate state objects; table-0
bytes must not be treated as a 72×72 threshold matrix.

Accordingly no nine-tile prediction was generated and the shifted tiles were
not consulted as a fitting source or as a purported blind pass.  The smallest
additional evidence that can unblock the operation is an offline observation
for one retained Gray row that records (1) the source record's `+0x71` and
the predicate inputs at `InportSpcFunction` registration, then (2) the chosen
function pointer at `+0x140`, `S+0x10` table dimensions/base, and the initial
screen counters immediately before its first callback.  Until those values
are observed or otherwise recovered from instructions, the Gray prototype and
ARM64 conversion path remain fail-closed.

### Gray code-9 setup, registration, and single-slice screen path

This section supersedes the earlier statement that the code-9 converter and
screen callback were unknown.  It uses the current installed
`dlthm1zcl.dylib` instruction listing (not a tile-derived rule) and one
disposable copied-filter run of the retained
`gray-standard-train.ras`.  The copied filter used `cupsfilter -e` with the
original PPD, `DEVICE_URI=file:///dev/null`, local stdout, and no backend.
It installed only the already validated forwarding `pfNTDCMS` pointer wrapper;
the installed filter/library and the production ARM64 filter were untouched.
The 63,227-byte captured output differs from the retained 63,227-byte
baseline only at nine bytes inside `ESC PE< +6..63`; after zeroing exactly
that known nondeterministic range, the streams are byte-identical (normalized
SHA-256 `2ce7ecbc59d1077847b0e181d6b6f43c0ce49ca645087b00db7355e0d38280bc`).

#### Observed source setup and selected stage slots

At source 0's first row boundary, the bounded setup snapshot observed:

| Source field | Observed value | Role established by instructions |
| --- | ---: | --- |
| `R+0x30` | `0x48` | HTMethod copied from the Gray descriptor. |
| `R+0x40` | `1` | Mode tested by `InportSpcFunction`'s early dispatch. |
| `R+0x71` | `1` | Input-form byte used by the special-importer dispatch. |
| `R+0x72` | `9` | Code-9 output/format selector. |
| `R+0x73` | `2` | Line-form selector consumed by line/screen setup. |
| `R+0x75` | `0` | Auto Screen selector. |
| `R+0x1c`, `R+0x20` | `0`, `4` | Current stage index and registered-stage count. |
| `R+0x140[0..3]` | `SPCGray2Key`, `Buffer2LineKey`, `ScreenBit2ShiftKey`, `BitToDevice` | Resolved from the live pointers using the installed image base and `atos`; these are the actual four stage functions, in execution order. |

The relevant actual-image instruction addresses are: `InportSpcFunction`
`0x7a3e..0x7a86` stores `SPCGray2Key` to
`R+0x140 + 8*(R+0x1c)` when `R+0x72 == 9` and its live `r9b` predicate is
one; `SPCGray2Key` is `0xcda6`; `Buffer2LineKey` is `0x2deee`; and
`BitToDevice` is `0x24d91`.  For this job the observed `R+0x71=1` follows the
`bl=1, r9b=1` route through `InportSpcFunction`'s `0x76b6..0x76bd`,
`0x7303..0x7308`, and the code-9 test at `0x7a3e..0x7a49`; the live pointer
removes the remaining ambiguity in that control-flow reconstruction.

#### Converter: table 0 is loaded, but the active Gray map is generated

`Initial3DLUT` still loads file record 0 into conversion state `C0+0x08`.
The selected `SPCGray2Key` does **not** read that field.  Its instructions at
`0xce08..0xce30` load `C0+0x48`, read input byte `I`, and use the low byte at
`map + 8*I`; they write zero to `R+0x88 + 4*i + {0,1,2}` and that mapped byte
to `R+0x88 + 4*i + 3`.

For the observed code-9 setup, `InportSpcFunction` allocates the 1,024-entry
two-byte map (`0x7723`, then `0x78d4..0x78f2`) and stores entry `j` as
`u16(255 - floor(j/4))`.  Because `SPCGray2Key` addresses byte offset `8*I`,
it selects word `j=4*I`, so the active screening sample is exactly:

```text
sample(i) = 255 - input(i)       // 8-bit arithmetic result, before screening
```

`Buffer2LineKey` (`0x2deee..0x2df50`) copies exactly byte 3 of each
interleaved converter word to `*(R+0x98)[i]`, the sole slice consumed by the
selected screen callback.  The first bounded live sample confirms the
instruction rule without using output tiles: `input[0]=0xff`,
`map[8*0xff]=0x00`, converter word `00/00/00/00`, and screen slice bytes
`00/00/00/00`.

#### Active screen callback and its consumed state

The line object has bytes `L+0x0c..+0x0f = 01 00 01 02`, so its decisive
`L+0x0f` value is 2.  `StartScreen`'s code-9 two-bit branch at
`0x372e7..0x374f1` checks that byte, `R+0x72==9`, and a nonzero screen word at
`S+0x10+4`, then registers `ScreenBit2ShiftKey` at `R+0x140 + 8*(R+0x1c)`.
The live source slot resolves to `ScreenBit2ShiftKey` at `0x39e21`, confirming
the selection result rather than inferring it from the bitmap.

The observed callback state at its first row is `S+0=0` (counter), `S+4=4`
(increment), `S+8=0` (the `TONERSAVECURVE` loop is skipped), `S+0xc=1`,
`S+0x10={108,6,279,…}`, `S+0x18[0]` equal to one dynamically allocated
threshold-table pointer, and masks at `S+0x20..+0x27` equal
`80 40 20 10 08 04 02 01`.  The remaining table-pointer slots are null.

`ScreenBit2ShiftKey` reads exactly those fields at `0x39e63..0x39ebf`: it
zeroes `L+0x28` for `L+0x08` bytes, uses width 108 and height 6 to split the
counter into a row/quotient, obtains the selected output byte pointer through
`L+0x20/L+0x30`, reads the one `R+0x98` sample slice, and compares each sample
against three consecutive table bytes.  Its comparison branches
`0x39f1a..0x39f58` add either neither mask, `S+0x21+maskIndex`,
`S+0x20+maskIndex`, or their sum; `maskIndex` progresses `0,2,4,6,0` and the
table index advances by 3 per sample.  At return it increments `R+0x14` and
adds `S+4` to `S+0` (`0x39f89..0x39f99`).  These are the recovered counter,
mask, table, and output-byte rules for this fixed Gray setup.

### Gray code-9 compiled table and phase — callback-entry observation

The former `S+0x10+4` discrepancy is resolved by the writer chain, not by
fitting a tile. A disposable copied-filter wrapper replaced only the observed
`ScreenBit2ShiftKey` stage slot, made bounded callback-entry snapshots, and
forwarded the original unchanged. Training and shifted fixtures ran through
`cupsfilter -e` with `DEVICE_URI=file:///dev/null` and local stdout; each
normalized HBPL output matched its retained baseline, with differences only in
the known variable `ESC PE< +6..63` range.

The compiled-table loop at `0x36e6a..0x36f9a` forces code 9 to local entry 3
at `0x36e85..0x36e8f`. Its 648-byte allocation at `S+0x18[0]` has FNV-1a
`fdb7cea5`, exactly matching `_NormalScreenBlack` at `0xa3df0` in the
installed image. This is a symbol/byte identity, not a toner-name claim. Its
paired `_NormalScreenInfo` entry 3 at `0xa4334` is
`{width=108,height=6,phase=15}`. The loader writes `width - phase = 93` at
`S+0x14` (`0x36ef7..0x36f25`); the code-9 dispatch then triples it to the
live `279` (`0x37493..0x374a3`), resolving the observed
`S+0x10={108,6,279}` state.

For this fixed job, `ScreenBit2ShiftKey` consumes `S+0` counter, `S+4`
increment, `S+8` curve flag, `S+0x18[0]`, `{108,6,279}`, masks
`S+0x20..+0x27`, and `*(R+0x98)[0]`. The entry snapshot proves
`counter=0`, `increment=4`, `curve=0`, and masks
`80 40 20 10 08 04 02 01`. The literal instruction replay uses table base
`(counter mod height)*width`, initial horizontal index
`floor(279*floor(counter/height)/width)`, zeroes that index before a
comparison when it reaches width, advances it three positions per sample,
packs four samples using mask indices `0,2,4,6`, and adds four to the counter
at return (`0x39e8b..0x39f99`).

This is not yet a valid training/held-out tile predictor. The replay matches
1,529 of 1,707 captured source-0 callback lines on training, first differing
at callback 54/packed byte 216; it matches 1,535 of 1,707 on shifted
held-out, first differing at callback 55/byte 54. No state or table values
were tuned. The remaining boundary is the value/lifetime of `*(R+0x98)[0]` at
the original callback's `0x39f13` load on content-bearing calls: the wrapper
can safely copy it at entry but cannot prove that copy is what the later
multithreaded body reads. A semantics-preserving pre-load observation at that
instruction is needed before this replay can be joined to downstream 1-bit
decoded tiles. Gray prototyping and production remain fail-closed.

### Gray Key ownership and mutation audit

The disposable callback wrapper now records monotonic entry/return timestamps,
thread ID, source/call/invocation ID, entry and return `R+0x98[0]` pointers,
and the exact output range.  It copies the proven 5,120-byte input before and
after the original callback, and tracks active callback intervals against the
same 1,280-byte output range.  The training run's normalized HBPL remained
identical to the retained original outside the variable PE range.

Across all 1,707 paired source-0 calls—including every one of the 178 replay
mismatches—the input pointer was unchanged, zero input bytes changed during
the original call, every output pointer remained the entry pointer, and no
active callback interval overlapped the same output range.  Invocation 216 is
representative: its input stayed `0x7f96e8008000`, its output stayed
`0x7f96e380fc00`, and its 16-microsecond measured wrapper interval had no
range overlap, yet byte 216 remained `fc` predicted versus `f3` observed.
The buffers are consequently stable and uniquely owned at this observation
boundary.  The instruction-level store discrepancy remains unresolved; no
callback model, table, phase, or production code was changed.

### Gray Key disposable-wrapper ABI audit

This audit checks the diagnostic boundary itself before treating the remaining
byte-216 difference as an original callback issue.  The original library
dispatcher at `0x29ee2..0x29ef9` loads the active stage from `R+0x14`, forms
the slot address `R+0x140 + 8*stage`, restores the saved source index into
`EDI`, and performs `call *slot`.  It does not supply a row pointer, state
pointer, or stack arguments to `ScreenBit2ShiftKey`.  The selected callback's
own prologue derives `R = *SOURCEINF + 0x1e0*EDI`, then loads its line and
screen state from `R+0xf8` and `R+0x120`; the relevant sample state comes from
`R+0x98`.  Thus those pointers are callback-owned global-record lookups, not
an undocumented dispatcher-register ABI.

The disposable probe was compiled for x86_64 and its generated assembly was
reviewed, rather than assuming the C typedef controlled the call.  At
`_screen_probe` entry it saves incoming `EDI` in callee-saved `EBX`.  At the
forwarding site its generated instructions load
`original_screen[source]` into `RAX`, restore `EDI` from that saved `EBX`, and
execute `callq *%rax`.  The compiler saves/restores `RBX`, `R12`, `R13`,
`R14`, `R15`, and `RBP`; it realigns `RSP` to the System V required 16-byte
call-site alignment before the indirect call.  Flags and caller-saved
registers are intentionally not preserved, because the original dispatcher
does not promise them across a normal function call.  The probe's only TLS
field is its private log recursion guard; static inspection of this selected
callback shows its screen/line/sample state is obtained through `SOURCEINF`,
not through that probe TLS field.  The wrapper's captured `source=0` and the
same `R`, `S`, and `L` pointers are therefore the exact inputs by which the
original callback re-derives its state.

The wrapped and unwrapped runs used the identical retained Gray/Standard
training raster and options.  Both output files are 63,227 bytes.  Raw `cmp`
reported only nine one-based offsets `63193`, `63195..63200`, and
`63202..63203`; with `ESC PE<` at zero-based offset 63,144, these are exactly
the known variable PE offsets `+48`, `+50..+55`, and `+57..+58`.  No PJL, page
record, JBIG, callback-derived, or trailer byte differed.  This is a
behavior-neutral result for the tested retained job after the documented PE
normalization; it cannot establish arbitrary timing behavior beyond that run.

Accordingly, the byte-216 investigation stays at the exact original
`ScreenBit2ShiftKey` disassembly: the wrapper boundary does not introduce a
different source argument, state-pointer ABI, stack alignment, or observable
output change.  The `fc` static versus `f3` observed difference remains an
unresolved live instruction/state issue inside or concurrent with the
original callback, and no replay parameter has been changed.

### Gray Key byte-216 raw-instruction audit and correction

The preceding byte-216 mismatch was re-audited from the installed original
`dlthm1zcl.dylib` **instruction bytes**, not decompiler output or a fitted
screen model.  The relevant function begins at file/`__TEXT` address
`0x39e21`; direct byte extraction confirmed the loop sequence below.  For the
frozen `source=0`, call 54, `counter=216` invocation, the bounded entry
snapshot establishes `S+0x10={108,6,279}`, `S+0=216`, `L+0=5120`, output slot
0, input `0x7f7cf0008000`, output `0x7f7cff018600`, and the 648-byte compiled
table with FNV-1a `fdb7cea5`.

| Bytes / address | Machine operation and resulting frozen state |
| --- | --- |
| `45 0f bf 01; 8b 01; 45 0f bf 51 02; 99; 41 f7 fa` at `0x39e8b..0x39e99` | Sign-extend width `108`, load counter `216`, sign-extend height `6`, then signed divide: `EAX=36`, `EDX=0`. |
| `41 0f af d0; 4c 63 d2` at `0x39e9a..0x39ea0` | `EDX *= width`, making the table-row byte offset `0`; that offset is added to table base. |
| `41 0f bf 51 04; 0f af c2; 99; ...; 41 f7 f8` at `0x39eaf..0x39ec1` | Load multiplier `279`; calculate `EAX=36*279=10044`; signed divide by width. Critically, **`EAX=93` is the quotient and `EDX=0` is the remainder.** The later loop consumes `EDX`, not `EAX`. |
| `44 39 c2; 41 0f 4d d1; 41 8a 0c 03` at `0x39f0c..0x39f16` | Compare signed index `EDX` with width and conditionally reset it to zero, then load `CL = input[EAX]`. No shift or implicit phase adjustment occurs. |
| `41 3a 0c 32; 72 3c; 41 3a 4c 32 02; 73 11; 41 3a 4c 32 01; 73 1c` at `0x39f1a..0x39f2d` | Three unsigned byte comparisons. `jb` means sample below T0, and `jae` means sample at/above T2 or T1; signed byte ordering is not used. |
| `41 8a 4d 00; 02 0e; 41 88 4d 00` at `0x39f52..0x39f5b` | Load the packed byte, `addb` its selected mask contribution, and store one byte. There is no `adc`: carry is discarded modulo 256. |
| `48 ff c0; 83 fb 06; 4c 0f 44 e9; 8d 4b 02; 41 0f 44 c9; 83 c2 03` at `0x39f5c..0x39f73` | Advance sample offset, advance the output byte only after mask pair 6, wrap mask index to zero, and add 3 to `EDX`; the next iteration performs the width reset before its load. |

Thus byte 216 covers samples 864--867 with actual threshold indices
`0/3/6/9`, rather than the prior erroneous `93/96/99/102` quotient-derived
indices.  Direct table bytes from `_NormalScreenBlack` at `0xa3df0` are
`01 05 0d 6c 85 97 e5 ec f1 b4 c9 db`.  With all four observed samples equal
to 223 and masks `80/40`, `20/10`, `08/04`, `02/01`, the literal branches and
stores are:

| Sample | Index / thresholds | Unsigned branch | Added byte | Packed byte after `addb` |
| ---: | --- | --- | ---: | ---: |
| 864 | `0`: `1/5/13` | `>=T2` | `c0` | `c0` |
| 865 | `3`: `108/133/151` | `>=T2` | `30` | `f0` |
| 866 | `6`: `229/236/241` | `<T0` | `00` | `f0` |
| 867 | `9`: `180/201/219` | `>=T2` | `03` | `f3` |

The result is the bounded original callback byte `f3`.  The diagnostic replay
was corrected only to retain the second `idivl` remainder in `EDX`; it still
uses the same observed samples, pointers, table, masks, and branch rules.
No phase, threshold, mask, or input was tuned.

An offline disposable-copy rerun on the retained Gray/Standard training
raster accepted all **1,707** paired source-0 calls: **1,707 match, 0
mismatching calls, and 0 differing packed bytes**.  The old classification
was 1,529 matches and 178 mismatches (51,030 bytes); those calls clustered in
content-bearing ranges and are now fully explained by the discarded-quotient
error.  The rerun's wrapped 63,227-byte HBPL stream again differed from the
unwrapped retained stream only at the nine known variable PE bytes.  There is
therefore no remaining unestablished machine-state value for this fixed,
curve-disabled Gray Key replay.  This validates neither other screen modes
nor the color/CMYK path; production remains fail-closed and unchanged.

### Full Gray K-plane reconstruction: training and blind shifted raster

The corrected replay was extended only in the disposable x86_64 diagnostic.
`offline-ntdcms-pointer-trace.c` now writes an analysis-only 32-byte record
header plus its 1,280-byte predicted line after a callback matches its actual
output.  Each header contains source, per-source call ordinal, live counter,
and global invocation ID.  The output writer is mutex-protected, but the
validator deliberately does **not** trust completion/append order: it derives
the output row as `4*call + source`, checks the recorded counter against that
row, rejects duplicate IDs/rows, and sorts by this explicit row key.

The retained training raster was used to fix the corrected instruction-derived
replay.  Its callback capture then contained exactly 6,828 records: 1,707 for
each source 0--3, no missing or duplicate rows, zero counter mismatches, and
zero duplicate invocation IDs.  The sorted 10,240-by-6,828 reconstruction
(`8,739,840` bytes, SHA-256
`b04cb53fb3ced85759cbff39d6b50a52a69d79d1187c446184679554131d6836`)
is byte-for-byte equal to the independently JBIG-decoded retained K PBM of
the same hash.  This comparison includes every patch edge, marker, and every
right-side padding bit; it is not a coverage-only comparison.

Without changing the replay, table, phase, or capture rule, the shifted
held-out raster was then processed through the same local disposable filter
path and tagged reconstruction.  It independently had 6,828 records with
the same complete `1707 × 4` source coverage and no duplicate/missing rows or
counter/ID failures.  Its reconstructed bytes and retained decoded K PBM both
SHA-256 to
`9afa72090b72e770fcf223847eed347ee4fca95023afd41e8376f0e6db9dbe8f`;
the byte-difference count is zero, so there is no first mismatch row, column,
tone, or callback state to report.  For a future failure, the validator would
report decoded row/column/bit, callback sample `floor(column/2)`, raw Gray
tone for samples 0--4,768, and the proven white-padding classification for
samples 4,769--5,119.

This closes the fixed **Gray/Standard/Auto/TonerMode=False** conversion plus
screening replay for these two A4 fixtures, including held-out spatial layout.
Remaining release gates are scope gates: other ImageType/Screen/TonerMode
choices, untested Gray values/geometries, the wrapped HBPL PE record outside
the one validated capture class, ARM64 integration, and a separately approved
physical test.  The production filter remains fail-closed and unchanged.

### Exhaustive 0--255 Gray fixtures and ARM64 K-bitmap diagnostic

`scripts/gray-all-values-fixtures.mjs` now generates two true 8-bit CUPS
Gray A4 rasters at the retained `4769 × 6828` geometry.  Both contain every
input value 0--255 in 256 broad `252 × 240` patches.  The training chart
begins at `(216,216)`, aligned to the recovered 36-sample horizontal and
6-row vertical periods.  The held-out chart begins at `(234,219)` (half-period
horizontal/vertical shift) and permutes values by `(index*73+19) mod 256`.
The second chart was generated before its original-filter run and the replay
was not changed after seeing it.

Both were passed only through the disposable original-filter copy using
`cupsfilter -e`, the original explicit PPD, `DEVICE_URI=file:///dev/null`, and
local redirected stdout.  Each stream had exactly one Gray K JBIG payload;
JBIG-KIT decoded it locally.  The unchanged tagged replay captured all 6,828
rows (1,707 from each of four sources), with no missing/duplicate rows,
counter mismatches, or duplicate invocation IDs.  Complete byte comparisons,
including all patch boundaries, page edges, and padding, are:

| Fixture | Reconstructed / decoded K SHA-256 | Differing bytes |
| --- | --- | ---: |
| phase-aligned values 0--255 | `f1290e4d22cf8abddfe90b8448683a1cf4e1a8e80796dfa903f6f6b8839b578b` | 0 |
| shifted/permuted held-out values 0--255 | `b619ff1844794e047dd450912eaa10dae10c41e242817f444c44c360ae3d1917` | 0 |

Because neither comparison has a differing byte, no first mismatch coordinate,
tone, or callback state exists to report.  Together with the prior two
fixtures, this validates the recovered path across all 256 8-bit input values
for **A4, Gray, Standard, Auto, TonerMode=False**, at the retained 600-dpi
geometry and known 351-sample white extension.  It does not validate any
other selector, media, geometry, color path, HBPL envelope, or printer
acceptance.

After those passes, a new separately packaged-out test target,
`dell-c1765-gray-key-diagnostic`, was added.  It accepts only a CUPS Gray
fixture with that exact geometry, an explicitly supplied local 648-byte
screen-table input, and output/report paths.  It has no stdout printer-data
path, no network/backend/queue code, no production-filter linkage, and no
embedded Dell table payload.  Its ARM64 algorithm applies the instruction
proven `SPCGray2Key` complement (`255 - input`), converts the known 351
raw-white extension samples to zero after that conversion, then uses the
recovered `y%6`, `((y/6)*279)%108`, three unsigned thresholds, mask pairs,
and `+3` wrap.  Supplying a locally extracted `NormalScreenBlack` table only
for this analysis produced byte-identical output for both exhaustive fixtures
against the corresponding x86 replay/decode hashes above.  This target writes
only a local 1-bit bitmap; it does not encode JBIG or HBPL and is not a
candidate production filter.

### Review-only ARM64 Gray HBPL candidate (validated profile only)

`scripts/build-gray-key-review-candidate.mjs` is an offline-only assembler for
the preceding ARM64 diagnostic bitmap.  It accepts an explicitly retained
original **one-K-plane** envelope and an 8,739,840-byte local ARM64 K bitmap;
it invokes only the clean-room T.82 encoder and the development-only
`jbgtopbm` decoder.  It has no CUPS, backend, socket, queue, or printer path.
The builder rejects any template whose Y/M/C PS length fields are nonzero,
whose K field is zero, or whose PS/PE/trailer placement is not the retained
one-page form.

For the exhaustive phase-aligned Gray raster, the retained original one-plane
stream was `/private/tmp/dell-gray-all-values.IeWf88/train.original.prn`
(572,178 bytes; SHA-256
`cff8a51da8269cfa88c8ee5693ba228f5f44880500c66dee1aadfd4e10eae2f2`).
Its original plane lengths were `0/0/0/571570`.  The resulting review artifact
is:

`/private/tmp/dell-gray-all-values.IeWf88/gray-all-values-phase-aligned.arm64-clean-room.pe6-63-zeroed.REVIEW-ONLY.prn`

It is 572,246 bytes, SHA-256
`e2c5c1b6a5dd284e4a84d0d0d26fe14ea4875e08176e7043e11d71c822f01265`.
Its PS/payload/PE offsets are `461/525/572163`; its one K stream is 571,638
bytes.  The builder verifies the recovered BIH exactly (`10240×6828`, one
plane, `L0=128`, options `0x40`) and 54 SDRST stripe endings, decodes both the
standalone and candidate-extracted K stream, and compares every decoded byte
with the ARM64 source bitmap
`f1290e4d22cf8abddfe90b8448683a1cf4e1a8e80796dfa903f6f6b8839b578b`.
Both comparisons are exact.

The only mutated framing fields are the proved total payload u32le at PS+16
and the four PS u24le length fields at +26/+30/+34/+38 (`0/0/0/571638`).  PJL,
JP, all other PS bytes, PE bytes 0--5, and the EOJ trailer are copied from
the retained same-profile original.  PE bytes 6--63 are zero solely under the
earlier successful-review-capture observation; this is an explicitly narrow
experimental choice, **not** a recovered PE definition or a generally safe
rule.  No candidate was transmitted.  The candidate remains review-only and
the production filter remains fail-closed.

### Frozen Gray callback 216, packed byte 216

The paired training trace freezes invocation ID 216 (`source=0`, call 54,
thread `0x304567000`) at `counter=216`, with the established
`width=108`, `height=6`, phase multiplier `279`, masks
`80 40 20 10 08 04 02 01`, and a 5,120-byte entry copy.  The direct
instruction calculation for packed byte 216 is:

| Source offset / `RAX` | `EDX` table index | Sample | Threshold bytes | `EBX` masks | Compare/add result | Accumulator after store |
| ---: | ---: | ---: | --- | --- | --- | --- |
| 864 | 93 | 223 | `51/75/99` | `80/40` | `>= T2`, add `c0` | `c0` |
| 865 | 96 | 223 | `40/68/90` | `20/10` | `>= T2`, add `30` | `f0` |
| 866 | 99 | 223 | `170/191/210` | `08/04` | `>= T2`, add `0c` | `fc` |
| 867 | 102 | 223 | `245/249/253` | `02/01` | `< T0`, add `00` | `fc` |

`counter / height = 36`, `counter mod height = 0`, so the instructions at
`0x39e97..0x39ebf` produce initial index
`floor(279*36/108)=93`.  Each iteration follows `0x39f0c` (clamp),
`0x39f13` (sample load), `0x39f1a..0x39f58` (three comparisons and add/store),
then `0x39f60..0x39f74` (mask/index advance).  The saved same-invocation
output copy is `f3`, so the first disagreement is after the replay's first
unobservable per-store state: the static inputs and branches predict all four
stores through `fc`; the wrapper can only safely copy the completed byte.
No cause inside the original loop is proven yet, so nothing was adjusted.

The unchanged replay was run across all 1,707 paired source-0 callbacks:
1,529 calls match; 178 calls differ, totaling 51,030 differing packed bytes.
The next required evidence is a semantics-preserving observation of the
individual `0x39f58` stores (including the live accumulator/output byte), not
a different table, phase, or formula. Production remains fail-closed.

### Gray Key callback invocation-pair audit

The disposable wrapper now assigns an atomic global invocation ID and records
the source index, per-source call ordinal, `pthread_self()` value, counter,
input pointer, and output pointer at every `ScreenBit2ShiftKey` entry.  It
copies exactly 5,120 input bytes before forwarding: this is the proven
`L+0x00` pixel count and `R+0x04` line length for the code-9 allocation, not a
guessed buffer extent.  After the original callback returns, it accepts output
only if the same source line's `L+0x30[*(u8*)L+0x20]` still equals the pointer
captured at entry, then copies the proven 1,280-byte `L+0x08` output before
replay.  Every accepted comparison is therefore bound to one wrapper entry,
thread, input snapshot, and output snapshot; it does not read a later live
buffer during replay.

The training run accepted all 1,707 source-0 invocations with zero pairing or
bounds rejections.  The first mismatch is now a paired observation, not a
cross-thread log correlation: invocation ID 216, thread `0x304567000`, source
0/call 54, counter 216, input pointer `0x7ff638008000`, output pointer
`0x7ff63500f800`, packed byte 216, predicted `fc`, observed `f3`.  The four
entry-copied samples for that byte are all 223 at indices 93/96/99/102, with
threshold triples `51/75/99`, `40/68/90`, `170/191/210`, and `245/249/253`.
This establishes that input bounds and callback/output pairing are not the
remaining gap.  The unresolved issue is now an instruction-model discrepancy
inside the selected callback path; no table, phase, mask, or input value has
been tuned, and production remains fail-closed.

### Gray/Standard CUPS Raster coverage study (offline original filter)

`scripts/original-gray-standard-study.mjs` generated and retained two true
8-bit CUPS Gray A4 rasters from the known Gray header: `4769 x 6828`, one byte
per pixel, `cupsBytesPerLine=4769`.  It ran the original x86_64 `dlthm1z`
only through `cupsfilter -e -p /etc/cups/ppd/Dell_Original_Driver.ppd -i
application/vnd.cups-raster -m printer/foo`, with fixed
`ColorModel=Gray PageSize=A4 ImageType=Standard Screen=Auto TonerMode=False`,
`DEVICE_URI=file:///dev/null`, stdout captured locally, and no backend.  All
three logs show `dlthm1z` starting and exiting normally and contain no
connection/backend/socket transcript.  Artifacts are under
`/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-original-gray-standard-xWTP4j/`.

The training raster has nine broad phase-aligned patches at input levels
`0,32,...,255`, a black top marker, and black left/right edge markers.  The
held-out raster uses levels `16,48,...,240` and shifts the layout by one input
pixel in both axes.  Each decoded result contains exactly one K JBIG stream
(Y/M/C lengths all zero), which decodes to a `10240 x 6828` P4 bitmap with
1,280 bytes/row.  Train coverages from black to white were
`1.0000, .7685, .6667, .5093, .4375, .3009, .2222, .1296, 0`; held-out
coverages were `.8519, .6667, .5949, .4444, .3657, .2269, .1944, .0671`.
The dark top marker appears only in decoded top rows (162,000 asserted bits,
versus zero in the bottom control), both side markers appear at their measured
locations (121,608 each), and the full trailing output region
`x=9538..10239` has zero asserted bits.  These are measured Gray-specific
evidence for asserted-bit polarity, top-to-bottom row order, the tested 2x
horizontal coordinate relation, and trailing padding; they are not a general
screen/curve model.

Repeating the training raster produced identical bytes outside PE and the same
K JBIG (`7fb88ce1…345db84`) and decoded-PBM (`b04cb53f…31d6836`) SHA-256
values.  The nine stream-byte changes are all in PE offsets `48`, `50..55`,
and `57..58` (i.e. PE +6..+63): `48:71→70`, `50:58→f6`, `51:00→fc`,
`52:5c→98`, `53:26→9f`, `54:b0→34`, `55:a9→36`, `57:d0→30`, and
`58:15→2b`; PE bytes 0..5 match.  This confirms Gray jobs exhibit the same
unresolved stack-residue behavior and does not license deterministic PE
synthesis.  The two pages provide held-out tone measurements and a one-pixel
shifted layout, but no replay has yet predicted their pixels from a recovered
Gray converter/screen state; production and the ARM64 path therefore remain
fail-closed.

### Direct `R+0x140` screen-dispatch observation (exact-grid, offline)

This pass closes the missing *invocation* link without changing the installed
filter, library, production filter, queue, or printer. Raw instructions show
that `StartScreen` stores `ScreenBit2ShiftCMYK` at
`R+0x140 + 8*R+0x1c` (`0x37809..0x37810`), and the dispatcher calls that slot
with `EDI=source`. The callback prologue (`0x3941f..0x3943c`) uses that sole
argument to form `SOURCEINF + source*0x1e0`, loads `R+0xf8` (line object) and
`R+0x120` (screen object), then loads `R+0x98` (the four sample slices). Its
tail (`0x397ce..0x397ef`) increments `R+0x14` first and adds `S+0x04` to
`S+0x00` second; it returns without a dispatcher-used result. The callback
clears the `line+0x28` output extent of `line+0x08` bytes and writes through
the four-pointer vector at `line+0x30`.

The disposable copied-filter probe scans live stage slots and replaces one
only when it already equals the original library's exported
`ScreenBit2ShiftCMYK`; it forwards `void callback(int source)` unchanged. It
observed that exact function in stage 2 for all four sources. The white
control remained structurally identical after normalizing only `ESC PE< +6..63`.

For the retained Standard/Auto/TonerMode=False exact-grid capture, one direct
source-0/call-54 invocation recorded:

| Boundary | Observed value |
| --- | --- |
| entry | `source=0`, `stage=2`, `S+0=216`, `S+4=4` |
| `R+0x98` indices 268--271 | `b4/bf/a4/fb`, `b4/bf/a4/fb`, `f7/e6/94/a1`, `f7/e6/94/a1` |
| callback output-vector byte 67 | `00/00/00/00` before; `2f/0f/b0/bf` after |
| exit | `stage=3`, `S+0=220` |
| later `UnlockBuffer` call | same source/call and byte-67 vector `2f/0f/b0/bf` |

The independent unlock/JBIG validator again reported **27,312 checked
row/segment samples, zero failures**, joining those callback bytes to decoded
planes `2/1/0/3` only through the verified unlock/JBIG route. The 3,135,227
byte probe stream differed from the retained baseline in 46 raw bytes, all
inside `ESC PE< +6..63`; normalizing only those bytes made it identical.

This proves that the samples, selected callback, counter update, packed
output, unlock record, and decoded-plane route belong to one invocation. It
does not establish a raw-raster coordinate origin or justify tuning the screen
model; ARM64 remains fail-closed and production unchanged.

### Direct callback replay: captured state and first divergence

The disposable `R+0x140` wrapper now snapshots values *before* the proven
stage-2 `ScreenBit2ShiftCMYK` call: an eight-sample span (264--271) of all four
sample slices, four threshold-table pointers and the actual threshold triples,
twelve signed screen dimension/stride words, masks, counter/increment/curve
flag, and the four callback output addresses. Its offline replay is a literal
transcription of the callback's three comparisons and wrapping `addb` mask
accumulation; it assigns no coordinate origin.

For exact-grid source 0/call 54, entry was stage 2, counter/increment/curve
`216/4/0`, with 5,120-byte line output, dimensions `96/6,96/6,108/6,108/6`,
stride words `252/228/261/279`, and masks `80 40 20 10 08 04 02 01`.
Slots 0 and 1 replayed output bytes 66/67 exactly (`d0/2f` and `f8/0f`).

The first divergence is slot 2 byte 66: at samples 264--267, all captured
samples were `164`; captured triples were `149/169/190`, `250/252/254`,
`194/213/227`, and `57/89/114`, with masks `80/40`, `20/10`, `08/04`, and
`02/01`. The literal replay predicted `43`, but the callback wrote `f0`;
byte 67 similarly predicted `c1` versus actual `b0`. Slot 3 also diverged
(`ff/f0` predicted, `ff/bf` actual). The immediate UnlockBuffer record
contained those actual bytes, and the decoded-payload route remains verified.
Nothing was adjusted to fit: this is the first evidence that the current
direct transcription still misses a proven slots-2/3 callback detail. ARM64
and production remain fail-closed/unchanged.

#### Slot-2 byte-66 effective-address audit

The q2 byte mapping is now direct rather than inferred. In
`ScreenBit2ShiftCMYK`, the q2 output base is copied from the third qword of
the `line+0x30` vector into the stack slot later read at `0x39742`; the q2
store is `addb %al,(%rcx)` at `0x39749`. The inner loop advances that qword
only after four samples (`0x39795..0x397a7`), so source samples 264--267
write the exact effective address `outv[2]+66`.

The final bounded trace captured that address as `0x7f828982b442` (the
particular heap address is run-local) and its post-callback byte as `f0`.
The static register/flag reconstruction from the *captured* operands is:

| sample | q2 table address/index | thresholds | compare outcomes | `AL` add | reconstructed byte |
| ---: | --- | --- | --- | ---: | ---: |
| 264 | `table2+0` | `149/169/190` | not below T0; below T2; below T1 | `40` | `40` |
| 265 | `table2+3` | `250/252/254` | below T0 | `00` | `40` |
| 266 | `table2+6` | `194/213/227` | below T0 | `00` | `40` |
| 267 | `table2+9` | `57/89/114` | not below T0; at/above T2 | `03` | `43` |

Thus the address/byte boundary is proven and the reconstructed sequence still
ends at `43`, not the raw byte `f0`. The current wrapper surrounds the
callback and can observe entry/return memory, but cannot observe the CPU flags
or the byte after each individual `0x39749` store without an instruction-level
breakpoint or a semantics-preserving instrumentation point inside a disposable
library copy. That is the exact remaining observation boundary; no constants,
slots, or coordinate model were changed.

#### Slot-2 byte-66 operand audit

This follow-up restricts itself to that first mismatch. The direct snapshot
records `S+0x08=0`, so `ScreenBit2ShiftCMYK` takes the `je 0x39609` path at
`0x395bf..0x395c3`; its `TONERSAVECURVE` loop is not entered and there is no
curve lookup result to supply. The captured slot-2 input slice, threshold
table pointer, table triples, masks, counter, dimensions, and stride word are
therefore the exact pre-call operands used by the relevant instructions.

For packed byte 66, the q2 instructions load `P[2][x]` at `0x3970f..0x39717`,
use the saved q2 index in `EDI` to read the q2 table at `0x3971a..0x3973b`,
and add the selected mask to the q2 output pointer at `0x39742..0x39749`.
The four observed comparisons are: `164` versus `149/169/190`, then `164`
versus `250`, then `164` versus `194`, then `164` versus `57/89/114`.
With the observed masks, that instruction transcription yields `40 + 00 + 00
+ 03 = 43`. The actual callback-owned byte immediately after return is `f0`.

Thus no captured operand or curve branch explains the mismatch: the first
unresolved element is not a missing curve input, but a still-unproven detail
of the q2 live instruction/data interpretation (or an unobserved write to the
same callback-owned byte). The bounded wrapper already surrounds the callback
and validates its output vector; resolving this requires an instruction-level
observation of the q2 write itself, not fitted constants or a coordinate
assumption. No production behavior changed.

#### Bounded static backward/forward slice: q2 byte 66

This slice is intentionally limited to the `ScreenBit2ShiftCMYK` instruction
at file address `0x39749`, `addb %al,(%rcx)`, on the already observed
source-0/call-54 path.  It uses the retained instruction listing and the
bounded entry/exit and UnlockBuffer captures; it does **not** treat
reconstructed registers or flags as a debugger observation.

| Slice item | Instruction/data-flow fact | Status |
| --- | --- | --- |
| Destination `RCX` | The q2 output-base begins as qword 2 of the `line+0x30` output-vector. The function spills that pointer, reloads it at `0x39742`, and uses the reloaded value as `RCX` for `0x39749`. The loop advances this qword only at `0x39795..0x397a7`, after four samples. | Proven by listing and the bounded effective-address capture. |
| Byte/index relation | For input sample `x`, the packed q2 destination is `outv[2] + floor(x/4)`. Hence samples 264--267 target `outv[2]+66`; the observed effective address was `0x7f828982b442` in that run. | Proven; heap address is run-specific. |
| Sample/table inputs | `0x3970f..0x39717` reads q2 sample `P[2][x]`; `EDI` holds the saved q2 threshold index, and `0x3971a..0x3973b` reads its three consecutive threshold bytes. For this group the retained entry snapshot gives sample `164` at each `x=264..267` and indices `0,3,6,9`. | Proven boundary inputs; not live instruction-register captures. |
| `AL` definition | The q2 comparison chain selects an addend: `00` if `sample < T0`; mask1 if `T0 <= sample < T1`; mask0 if `T1 <= sample < T2`; or `mask0+mask1` if `sample >= T2`. The selected byte becomes `AL` before `addb`. With masks `80/40`, `20/10`, `08/04`, `02/01`, the static addends are `40,00,00,03`. | Proven control/data expression from instructions and captured operands. |
| Relevant flags/predicates | The first `cmpb T0,sample` branches on unsigned-below (`CF=1`); otherwise `cmpb T2,sample` branches on unsigned-at-or-above (`CF=0`); the middle path uses `cmpb T1,sample` and unsigned-below. The four derived outcomes are respectively middle, below-T0, below-T0, and at/above-T2. | Predicate meanings proven; actual EFLAGS at each instruction unobserved. |
| Store effect | `0x39749` performs 8-bit modular addition, so the literal static sequence from a cleared byte is `00 + 40 + 00 + 00 + 03 = 43`. | Proven arithmetic *conditional on* the reconstructed per-store path and no other writer. |

The destination has an independently verified forward route: q2's packed
segment is handed unchanged to the proven `UnlockBuffer*` copy, which copies
segment 2 literally; that segment maps to JBIG ID 3 and retained decoded
payload plane 0.  The exact-grid validator checked this segment/plane mapping
for all 6,828 rows (27,312 segment-byte comparisons total) without a mismatch;
there is no bit-order, polarity, or later-copy transformation that could turn
`43` into `f0`.

For the selected group, the observed callback byte after return is `f0` at
`outv[2]+66`, and the corresponding retained decoded plane-0 byte is also
`f0`; the replay's `43` is therefore a real pre-output discrepancy, not a
payload-routing discrepancy.  The remaining unknown is narrowly bounded to
the live state at/before the q2 stores: either an instruction/register/flag
detail omitted or misread by the current static transcription, or another
writer to that same byte between the reconstructed stores and callback return.
The retained evidence cannot distinguish those alternatives because it has
only callback entry/return memory, not per-instruction registers, EFLAGS, or
memory; no sample value, table, mask, coordinate, or packing parameter was
adjusted.

#### q2 byte-66 write-set audit

The following is a static write-set for the exact `outv[2]+66` address during
one selected `ScreenBit2ShiftCMYK` invocation.  It separates allocation history
from writes that can reach the byte after the callback's own line clear.

| Possible writer | Address/range relation | Result for q2 byte 66 |
| --- | --- | --- |
| Line-object allocation/initialization | `StartHalftone` allocates the line object; its allocation state can precede the callback. | Does not determine the byte at the q2 store: the callback overwrites the entire active packed extent before any q loop. |
| Callback line clear | The selected callback clears `L+0x28` for `L+0x08` bytes before loading/saving `L+0x30..+0x48` and entering its sample loops. The observed invocation's extent is 5,120 bytes. | **Proven zeroing writer.** `outv[2]+66` lies in this extent (segment 2, byte 66), so it is zero after this instruction-proven clear. |
| q0/q1/q3 sample loops | The four qword entries in `L+0x30..+0x48` designate the four disjoint packed segments of that same 5,120-byte object. Their byte-66 locations are segment 0/1/3, not segment 2. | No alias to q2 byte 66 on the proven C1765 line-object layout. |
| q2 groups before 264 | q2 advances its destination only after four samples. Groups 0--65 target byte offsets 0--65. | Cannot write byte 66. |
| q2 group 264--267 | All four `addb` operations target byte 66. With the captured operands, their adds are `40,00,00,03`. | Starting from the proven clear, the known sequence is `00 → 40 → 40 → 40 → 43`; immediately before sample-267's store it is `40`, not `ad`. |
| `TONERSAVECURVE` | If enabled it rewrites `P[q][x]` sample slices at `0x395d3..0x39607`; it does not write the packed line. In this observed path `S+0x08=0`, and `je 0x39609` skips it. | Cannot write q2 byte 66 here. |
| Helpers/other callback stages | The static body of the selected screen callback has no recovered call between its line clear and `0x39749`. `BitToDevice`, LockBuffer, and UnlockBuffer occur only after the screen callback returns and copy the completed line. | No proven in-callback helper write. A separately scheduled stage or a data race targeting this allocation is not established by retained instructions/captures. |

`ad + 43 = f0 (mod 256)`, so an initial `ad` would algebraically explain the
retained byte.  The write-set rules it out for the proven single-invocation
path: the full line clear precedes the q2 group and the only statically
reachable q2 writes before its final `03` add yield `40`.  Conversely, no
known later writer can turn `43` into `f0`: the validated UnlockBuffer and
JBIG path only copy/encode it.  What remains unresolved is not an assumed
uncleared destination; it is either a fault in the recovered instruction-level
q2 path or a runtime write/alias/concurrency condition absent from the retained
static listing and bounded captures.  No such condition is promoted to fact.

#### Independent q2 identity, address, and ordering audit

An independent read-only audit checked that the static source, the recorded
callback, and the retained decoded byte are not being joined across different
library builds or unrelated source invocations.

| Check | Evidence and result |
| --- | --- |
| Library identity | The installed original `dlthm1zcl.dylib` hashes to `6756d993c902979381d875cf92a18b1f4e1d2947d4e1c7f2422239f3068ee82b`, matching every saved screen-disassembly evidence record; its Mach-O UUID is `A341718A-8421-317C-B2C4-5E076C168B9C`. Thus the saved static instructions and the observed disposable-copy library derive from the same file hash. |
| File/address mapping | Its `__TEXT` segment has `vmaddr=0`, `fileoff=0`; therefore the retained file address `0x39749` is also the `__TEXT` relative address used by the runtime-address calculation. The direct byte check at that address is `00 01` (`addb %al,(%rcx)`), followed by `48 8b 75 a0` at `0x3974b`. |
| Line clear | The independently re-read callback prologue at `0x3944f..0x39457` loads `L+0x28` into `RDI`, sign-extends `L+0x08` into `RSI`, and calls `bzero`. For the captured invocation `L+0x08=5120`; this independently confirms that q2 byte 66 is cleared before the q2 loop. |
| Source/callback identity | The screen wrapper's ordinal is an atomic per-source entry ordinal, so `source=0, call=54` identifies the 55th observed source-0 callback, not a guessed global thread sequence. The paired UnlockBuffer wrapper independently uses per-source ordinal 54; its observed byte vector agrees with the callback result. Across the full run the validator joined `row=4*call+source`, segments `0/1/2/3`, and payload planes `2/1/0/3` for 27,312 bytes with zero mismatches. |
| Worker ordering limit | Raw filter worker group 54 supplies the input row at source row 216, but worker scheduling is not assumed to be screen order: retained group-67 evidence shows sources on different rows concurrently. The q2 conclusion rests on the observed per-source callback/unlock sequence and complete output mapping, not on a global worker-thread order. |
| Post-callback path and aliases | `ScreenBit2ShiftCMYK` writes the cleared `L+0x28` object through the four distinct vector entries `L+0x30..+0x48`. After return, `BitToDevice` only copies the completed object to the filter buffer, and UnlockBuffer only copies fixed segment ranges before JBIG receives them. No static path in this selected stage chain writes the q2 segment again before UnlockBuffer. |

The identities, mapping, and selected stage chain therefore agree; there is no
remaining static alias or downstream writer that explains `43 → f0`.  The q2
mismatch is now classified as unresolved live instruction state/path behavior,
requiring a Rosetta-capable pre-instruction observer (or equally
semantics-preserving internal observation) before any encoder model is
changed.  Production remains fail-closed.

#### Review-only Rosetta/Frida proof-of-capability fixture

The isolated fixtures `scripts/frida-rossetta-poc.S`,
`frida-rossetta-poc-main.c`, `frida-rossetta-poc-agent.js`, and
`run-frida-rossetta-poc.zsh` define the smallest spawn-mode acceptance test: a
new x86_64 `/private/tmp` binary sets
`RAX=0x1122334455667788`, `RCX=&frida_probe_cell`, then executes the known
two-byte instruction `00 01` (`addb %al,(%rcx)`).  The agent hooks the exact
instruction and its next instruction, requiring exactly one pre-event with
`AL=0x88`, `RCX` equal to the cell, and cell byte `0x10`, followed by one
post-event with cell byte `0x98`.

Frida's current official API permits probes at arbitrary instructions and
exposes x64 register context, but its current macOS guidance requires
`task_for_pid` authorization.  The review runner deliberately has no install,
`sudo`, `security authorizationdb`, SIP, or policy-changing command: an
existing taskgate approval for this disposable child is the only acceptable
path.  If attach/spawn reports a signing or `task_for_pid` failure, it stops;
the test does **not** establish Frida/Rosetta capability until the exact two
events are observed without weakening macOS security.  This fixture never
references a Dell binary, and production stays fail-closed.

##### Spawn-mode dyld failure and bounded PID-attach alternative

The following setup notes were written before the tests ran; their status is
superseded by the final acceptance outcome below.

The retained spawn attempt from the externally supplied Frida 17.31.1
environment failed before the fixture ran with `Failed to attach: unexpected
error while probing dyld of target process`.  That is a Frida injector/loader
failure, not evidence about the fixture instruction or a `task_for_pid`
denial.  It occurred on the spawn-and-immediately-attach route, where the
newly created target may not yet have stable dyld image data.  Frida 17.31.1's
release notes specifically mention a Darwin fix for cleared dyld image-info
records, but do not claim Rosetta spawn support or that PID attach bypasses
all dyld probing.

`scripts/frida-rossetta-attach-main.c`,
`frida-rossetta-pid-attach.py`, and
`run-frida-rossetta-pid-attach-poc.zsh` are an unexecuted, review-only test of
that narrow alternative.  The disposable `arch -x86_64` fixture starts first,
reports its PID, and waits inertly on `SIGUSR1`; the Python controller then
performs `frida.attach(pid)`, loads the unchanged agent, requires its `armed`
event, and only then signals the fixture to execute `00 01`.  It accepts only
one `armed`, `before`, and `after` event and verifies the dynamic before/after
PCs, `RAX=0x1122334455667788`, `AL=0x88`, `RCX=&cell`, and `0x10 -> 0x98`,
followed by the child's `probe-cell=98` exit.

This is a test of **whether** an already-running Rosetta process avoids the
spawn-time fault, not a conclusion that it will.  Attach still requires
Frida's normal `task_for_pid` authorization and may still probe dyld; any
attach error is a failed proof, with no retry using SIP, `sudo`, taskport, or
authorization-policy changes.  The procedure neither invokes nor references
any Dell filter, queue, printer, or production component.

##### Final Frida acceptance outcome — 2026-12-12

Frida 17.31.1 was installed only in the temporary Python environment
/private/tmp/frida-rosetta-venv for a harmless proof-of-capability. No SIP,
task_for_pid, taskport, or authorization policy was changed.

The first spawn attempt did not launch the fixture because the runner used
the removed Frida 17 --no-pause option. After removing it, Frida stopped with
"Failed to attach: unexpected error while probing dyld of target process";
the agent emitted no events.

The bounded PID-attach alternative then reached its inert SIGUSR1 gate, but
frida.attach(pid) failed with "unable to read from process memory." The
controller did not load the agent or release the gate; shell cleanup stopped
the fixture. No armed, before, or after event was captured. This does not
distinguish an OS memory-authorization failure from a Frida/Rosetta
compatibility limitation, but it fails the required acceptance test.

The Frida track is closed for this host unless a materially different,
supported observer becomes available. No retry using sudo, SIP, taskport, or
authorization-policy changes is planned. Neither test involved a Dell filter,
queue, printer, or production component.

#### Debugger feasibility check for the q2 store

An offline debugger attempt targeted only the disposable x86_64
`dlthm1z-copy`, with `PPD` set to the original PPD, `DEVICE_URI=file:///dev/null`,
and the retained exact-grid raster as its file argument.  It placed a pending
symbol breakpoint on `ScreenBit2ShiftCMYK` before launch; the library symbol
was not yet loaded, as expected.  Native LLDB then reported
`process exited with status -1 (lost connection)` at Rosetta-child launch, so
it never reached the q2 store and supplied no runtime registers, flags, or
memory values.

Running the universal LLDB itself as x86_64 is also unavailable on this host:
its `xcrun` bootstrap cannot load the Command Line Tools `libxcrun.dylib`
because that file has only arm64/arm64e slices.  Therefore neither debugger
route can observe instructions `0x3970f..0x39749` reliably. The earlier
q2 flags remain instruction-derived from captured operands, **not** runtime
debugger evidence. The direct callback wrapper's entry/return byte capture is
the strongest validated observation available here; no binary was patched and
no production component was changed.

#### Installed dynamic-instrumentation inventory

Status update, 2026-12-12: Frida 17.31.1 is available only in the temporary
/private/tmp/frida-rosetta-venv. Its spawn and PID-attach acceptance attempts
failed before the agent observed the test instruction. The following inventory
line records the earlier system-wide inventory and is historical with respect
to this temporary environment.

The host has no installed `frida`, `frida-trace`, `frida-ps`, `drrun`,
`drconfig`, DynamoRIO, `qemu-x86_64`, Valgrind, Intel PIN, `rr`, or Python/
Node Frida binding. The only potentially relevant already-installed tool is
`/usr/sbin/dtrace`, but even a read-only provider listing fails before probe
creation with `failed to initialize dtrace: Operation not permitted` while
System Integrity Protection is enabled. No system protection was changed.

There is therefore no installed, non-invasive runtime observation path for q2
registers, flags, or per-store memory in the disposable Rosetta process. The
q2 discrepancy remains unresolved; reconstructed flags and arithmetic remain
static derivations from the bounded entry snapshot, not runtime evidence.
Production remains unchanged.

### Live converter branch correction for RGB 0/0/16

The earlier `lut-support-probe.c` result `[148,119,64,199]` was not the live
converter result: that helper initialized the source status byte to zero. A
read-only trace in the disposable x86_64 filter copy observed, at callback row
216 and source sample 270, `status[270]=1`, `ImageObjectByteFlag=0x01000000`,
`BigEndianWhite=0x00ffffff`, selector `0x44`, and RGB input `00/00/10`. The live
converter wrote `f7/e6/94/a1`. Its `LutTableInfo` metadata was
`17/4/68/1156/19652/16/4/30776`; the generated support entries for R=0, G=0,
and B=16 matched the entries listed above.

The instruction trace explains the discrepancy. With `status & 3 != 1`, the
old helper branches to the alternate interpolation body at `0xb407`. With
`status & 3 == 1`, the converter checks the white-byte flag; for this non-white
RGB sample and `ImageObjectByteFlag=0x01000000`, it enters the generated
support-table interpolation body at `0xb1e7`. A separate offline helper,
`scripts/lut-support-status1-probe.c`, reproduces only that proven status/flag
setup and returns `f7/e6/94/a1`, byte-for-byte matching the live trace.

This resolves the earlier converter-result mismatch for this one sample and
validates the selected support entries and branch gate. It does not establish
the complete descriptor, every sample's status value, callback coordinates,
screen phase, or the remaining pipeline; the grid replay and ARM64 conversion
therefore remain blocked. The original status-zero probe is retained as a
different-branch diagnostic, not a reference for this live job. No production
component or printer queue was changed.

### Converter-value provenance and rejected support-helper equivalence

The exact live converter word for the retained grid's `RGB 00/00/10` node is
**`f7 e6 94 a1`** (decimal `247,230,148,161`). It was observed at
`R+0x88 + 4*270` in `/private/tmp/dell-converter3-grid.2YV7b2/trace.log`,
source 0/call 54, callback row 216. The same invocation observed
`R+0x80 + 3*270 = 00 00 10`. The CUPS Raster provenance is exact:
`record6-grid.ras` (SHA-256 `3c6c31f8...c6f9`), 1,800-byte header, row 216,
x=270, byte offset `1800 + 216*14307 + 270*3 = 3,092,922`; the original
`pfNTDCMS` wrapper recorded source 0, group 54 and live offset 810 as
`00 00 10`. `DEFRGB2CMYK` advances its input by three bytes and writes an
interleaved four-byte result at `4*i`, so these are instruction-level input
and output coordinates. Measured destination advancement maps source-0 call
54 to decoded row 216; no toner label is assigned.

The same bounded capture recorded neighboring measured converter values:
`i=216`, input `00/00/00` → `b4/bf/a4/fb`; `i=270`, input `00/00/10` →
`f7/e6/94/a1`; `i=324`, input `00/00/20` → `fe/ea/80/74`. White and exact-grid
copied-filter runs retained normalized HBPL parity.

The earlier `lut-support-probe.c` output `94/77/40/c7` is reproducible but is
**not** the same runtime setup. It calls original `DEFRGB2CMYK` with a zeroed
synthetic source record and 16-byte state, manually loads LUT ranges and sets
only selected `+0x24/+0x28/+0x78/+0x80/+0x88/+0xc0` fields plus
`BigEndianWhite`. It does not run original descriptor setup, `InitNTDCMS`,
`CreateNTDCMS`, `Initial3DLUT`, or source-stage registration; descriptor and
selector fields, status state, paired-record object layout, and globals such
as `ImageObjectByteFlag` are therefore unverified. Its status-zero/non-white
ordinary branch is statically the path at `0xb19c..0xb5e0` (three-byte input,
support-table indices/weights, four weighted reads per lane, `>>7` packing),
but that does not establish live branch equivalence.

The minimal same-job offline probe resolves the value directly: live `R+0x88`
and live pre-screen slices match across all 54 observed rows, so the first
measured disagreement is the old helper `94/77/40/c7` versus live
`f7/e6/94/a1` at index 270. No fully reproducible standalone interpolation
model exists yet, so no neighboring node is claimed as its first mismatch;
production remains unchanged and fail-closed.

### Adjacent status-aware converter samples

The disposable copied-filter trace was extended for the small measured window
at callback indices 268--271 on source 0/call 54 (decoded row 216). All four
samples have observed `status & 3 == 1`, `ImageObjectByteFlag=0x01000000`,
and the live LUT object has fallback words `LUT+0x30=0xfba4bfb4` and
`LUT+0x34=0xff000000`. The observations and status-aware helper results are:

| Indices | observed RGB | observed live `R+0x88` | helper result using observed status/flag/fallback words |
| --- | --- | --- | --- |
| 268, 269 | `00/00/00` | `b4/bf/a4/fb` | `b4/bf/a4/fb` |
| 270, 271 | `00/00/10` | `f7/e6/94/a1` | `f7/e6/94/a1` |

The black pair uses the converter's status-one fallback path; the non-black
pair uses its generated-support interpolation path. The generic helper now
requires explicit measured RGB, status, flag, and (when that fallback is
needed) the two measured LUT words. This validates only these repeated
adjacent branch states. The source-to-callback coordinate identity and screen
phase remain unresolved and no conclusion is generalized beyond this window.

### Bounded live screen-state observation and remaining dispatch blocker

The same disposable unlock-boundary probe safely observed the live screen
object for source 0/call 54 after validating its allocation contract. Its
observed state was `counterAfter=220`, `increment=4`, hence the immediately
preceding counter value is 216; dimensions were `96x6,96x6,108x6,108x6`, and
masks were `80 40 20 10 08 04 02 01`. Using the instruction-proven threshold
index formula `(floor(counter/H)+3*x) mod W`, the live triples for x=268--271
were captured. At x=270 they are numeric slots 0--3:
`225/238/245`, `155/179/197`, `55/88/112`, and `182/202/220`, with mask
`08/04`; live converter slices there are `f7/e6/94/a1`. The completed packed
callback-byte vector at byte 67 was independently captured as
`2f/0f/b0/bf`, and the verified unlock/JBIG route maps those segments to
retained decoded planes `2/1/0/3` at row 216, byte 67.

This is a useful bounded observation, but it does **not** yet complete the
screen-stage join. Applying the static `ScreenBit2ShiftCMYK` comparison logic
to the co-resident samples, thresholds, and masks does not reconstruct that
packed vector. The probe runs at `UnlockBuffer*`, after the screen dispatcher
has run; it proves neither which `R+0x140` callback target consumed the
samples nor that the observed `R+0x98`/`R+0x120` values belong to that exact
invocation rather than its worker-group successor. The observed increment of
four makes this distinction material.

The precise safe next observation is a semantics-preserving wrapper at the
actually selected `R+0x140` slot, but that callback's complete register/stack
ABI, return behavior, and ownership contract have not been recovered. The
validated unlock wrapper cannot be repurposed for it without guessing. No
screen parameter was fitted, no coordinate/phase conclusion was made, and
the ARM64 path remains fail-closed.

### Proven screen-output callback boundary: disposable unlock probe

This pass corrects an important boundary distinction.  The validated
`pfNTDCMS` wrapper returns at the library dispatcher; it is **not** a
post-screen observation.  The first observed callback after the selected
screen routine is the per-source output pair used by library `BitToDevice`
at `dlthm1zcl.dylib:0x24d91`:

| Step | Raw instruction evidence | Proven contract / allocation |
| --- | --- | --- |
| Register lock | `InitNTDCMS:0x240df..0x240f0` copies descriptor `+0x00` to `SOURCEINF+0x128` and descriptor `+0x08/+0x10` to `+0x130/+0x138`. | The source record is 0x1e0 bytes.  The runtime slot at `+0x130` is the unlock callback slot. |
| Receive packed line | `BitToDevice:0x24dac` calls `*(SOURCEINF+0x128)` with `EDI=source`; `0x24dbe..0x24dc9` copies `line-object+0x28` for `line-object+0x08` bytes to its returned pointer. | The lock callback returns the destination in `RAX`; this is the library's immediate completed-line copy. |
| Advance/copy | `BitToDevice:0x24dd1..0x24de3` loads four 32-bit values from line-object `+0x08/+0x0c` into `EDI/ESI/EDX/ECX`, then calls `*(SOURCEINF+0x130)`. | The observed C1765 calls are `(0,5120,0,5120)`.  The callback return value is unused. |
| Persist segments | `dlthm1z:UnlockBuffer:0x10000f3af..0x10000f4a8` (and context siblings) copies from `one_bitlinebuff0` at `0`, `2B`, `4B`, and `6B` to its advancing C/M/Y/K destination pointers, where `B=ceil(FWPaperWidthInPixel/8)`. | In this retained mode, width is 5,120, `B=640`, and every segment is exactly 1,280 bytes.  There is no byte/bit/polarity transform in these four `memcpy` calls. |

The setup listing has similarly named `dupUnlockBuffer*` registrations, but
the live `SOURCEINF+0x130` slots in the copied filter were **not** those
addresses: they held `UnlockBuffer`, `UnlockBuffer1`, `UnlockBuffer2`, and
`UnlockBuffer3` (`0x10000f390/0xf0a0/0xedb0/0xead0`).  The probe therefore
did not overwrite a guessed `dupUnlockBuffer*` slot.  It atomically replaced
only a live slot after verifying that exact expected `UnlockBuffer*` target,
logged bounded bytes before the original routine, and forwarded all four
instruction-proven integer arguments to the saved original.  If the live
target differed, it logged and left the slot untouched.

`scripts/offline-ntdcms-pointer-trace.c` is the disposable-copy-only probe;
it is neither linked nor loaded by the production filter.  Its white control
ran with `DEVICE_URI=file:///dev/null`, a temporary `CUPS_SERVERBIN` filter
directory, and stdout redirected to a local file.  The 1,524-byte result is
byte-identical to the retained white control after normalizing the PJL
document name and the known nondeterministic `ESC PE<` bytes 6--63.  This
establishes that the wrapper preserved the tested output path.

For the provenance-matched retained `record6-grid.ras`
(`3c6c31f8...c6f9`, RGB/A4/Standard/Auto/TonerMode=False), the copied filter
also produced a normalized-byte-identical 3,135,227-byte stream versus
`record6-grid-standard-auto-false.prn`.  At callback source 0/call 54, the
bounded pre-copy bytes at offset 67 were `2f/0f/b0/bf` for segments 0--3.
The four retained decoded payload bytes at row 216, offset 67 were respectively
payload planes `2/1/0/3 = 2f/0f/b0/bf`.

The generalized offline validator
`scripts/validate-unlock-probe.mjs TRACE PBM_DIRECTORY PREFIX` checks this
instruction-proven mapping for every logged callback line: source `s`, call
`n` maps to row `4*n+s`, and segments `0/1/2/3` map to payload planes
`2/1/0/3`.  Against the exact-grid probe it checked **27,312** sampled bytes
(6,828 rows × four segments at byte 67) with **zero** mismatches.  This is a
runtime observation of the packed screen-output buffer and its literal route
to decoded payload bytes, not an inference from density.  It still does not
identify the live post-scale sample coordinate or prove the upstream converter
state that generated those bytes; ARM64 remains fail-closed and production is
unchanged.

### Exact-grid live pre-screen samples: first measured replay mismatch

The callback probe was extended only in its disposable copied-filter dylib.
For a requested callback-row range, it reads `R+0x98[0..3]` only after all of
the following instruction-proven bounds checks succeed: `R+0x72 == 4`,
`R+0x90` is non-null, and the four table entries are exactly
`R+0x90 + q*5120`.  It then reads the four numeric samples at indices
268--271, because `ScreenBit2ShiftCMYK` packs those four samples into packed
callback byte 67.  The wrapper captures them immediately before the original
`UnlockBuffer*` copy and forwards that original untouched.

For `record6-grid.ras`, the measured source-0/call-54 entry has callback row
216 and a packed byte-67 vector `2f/0f/b0/bf`.  The existing literal-copy/JBIG
route independently maps it to retained decoded payload planes `2/1/0/3` at
row 216, byte 67, which contain the same bytes.  The live upstream samples
were:

| Callback sample index | Live `R+0x98[0..3]` | Live interleaved `R+0x88` |
| ---: | --- | --- |
| 268 | `b4/bf/a4/fb` | `b4/bf/a4/fb` |
| 269 | `b4/bf/a4/fb` | `b4/bf/a4/fb` |
| 270 | `f7/e6/94/a1` | `f7/e6/94/a1` |
| 271 | `f7/e6/94/a1` | `f7/e6/94/a1` |

The source-0 input dispatcher entry for group 54 separately observed raw
bytes `00/00/10` at its pre-call row offset 810, while the callback source-0
call ordinal 54 maps by measured destination advancement to output row 216.
Those facts locate the chart region without assuming a raw-raster-x to
callback-x transform.  They do **not** prove that callback index 270 is raw
raster x=270, so no such identity is claimed.

The retained isolated ordinary-converter replay for RGB `00/00/10` produced
`94/77/40/c7`; it differs from the live converter-buffer bytes at callback
index 270 (`f7/e6/94/a1`) in all four numeric lanes.  This is the first
measured mismatch with that candidate replay: the live `R+0x88` value and the
live pre-screen slice agree for all 54 bounded observations, so neither the
direct `Buffer2LineCMYK` deinterleave nor the screen/output routing is the
source of this particular discrepancy.  The remaining boundary is upstream
of the observed `R+0x88` conversion result—its live converter state/table
selection or the unpaired raw-input-to-callback sample position—not a value
to fit.

`scripts/validate-prescreen-probe.mjs` confirmed all 54 requested rows had
identical `R+0x88` and `R+0x98` four-byte groups (zero failures), while
`validate-unlock-probe.mjs` again confirmed all 27,312 sampled packed bytes
against retained decoded PBMs (zero failures).  White and exact-grid copied
filter runs both retained normalized HBPL parity.  Production is unchanged
and fail-closed; no queue or printer was used.

### Disposable `dlsym`/`NTDCMS` caller-boundary probe — blocked

The normal direct-row `pfNTDCMS` call remains instruction-proven at filter
addresses `0x100004445..0x100004464`: `EDI` and `R8D` come from the thread
state, `ECX=1`, `RDX` is the retained null branch, and `RSI` is the direct
CUPS Raster row pointer. The recovered entry ABI is therefore
`int NTDCMS(int, const unsigned char *, void *, int, int)` under the x86_64
SysV convention. A development-only x86_64 interposer,
`scripts/offline-ntdcms-dlsym-trace.c`, was built into a disposable,
ad-hoc-signed copied-filter environment. It was deliberately restricted to
returning an `NTDCMS` wrapper only for the literal `dlsym("NTDCMS")` request;
all other lookups would have been forwarded unchanged. The wrapper would have
logged only the five live arguments and a bounded, read-only `RSI` sample
(`[0..2]` and the proven RGB-270 byte triple `[810..812]`) before calling the
saved original entry unchanged.

The white retained Raster control completed offline with `DEVICE_URI` set to
`file:///dev/null`, emitted 1,524 bytes, and its output normalized by
excluding only `ESC PE` bytes 6--63 was byte-identical to the retained white
baseline: both have the PE record at offset 1,441 and no other difference
from offset 384 through the trailer. This is an output-equivalence check for
the copied run, **not** proof that the wrapper executed. Its sole trace line
was `ntdcms-dlsym-trace loaded real_dlsym=0x0`; there was no intercepted
`dlsym("NTDCMS")`, saved original target, or row-argument record. Thus the
filter's original `dlsym` import is already bound in a way the injected
interposer cannot forward via `RTLD_NEXT`, exactly as the earlier
`cupsRasterReadPixels` interposition did. Returning a guessed loader entry or
fabricating a forwarding path would change lookup semantics, so it was not
attempted.

The exact-grid run was intentionally not started: the white gate did not
establish wrapper installation or semantics preservation. The smallest
remaining offline observation is a validated call-site trampoline on the
disposable filter that preserves the live register/stack state and calls the
known original `pfNTDCMS` target, or a Rosetta debugger that can stop at
`0x100004464` and read the five registers. Neither the installed filter,
original library, production source, queues, nor printer was modified;
ARM64 remains fail-closed.

### Corrected `dlsym` result and validated copied-filter pointer hook

The earlier `dlsym` result was a **mechanism failure**, not evidence that a
runtime observation was impossible. Static listing now fixes the binding and
assignment sequence precisely: `InitDllInterface` calls the executable's
already-bound `_dlsym` stub at `0x100004144` with the opened Dell-library
handle and literal `"NTDCMS"`, then stores `RAX` directly to writable
`_pfNTDCMS` at `0x100004149` (unslid address `0x1000158b8`). The injected
`dlsym` interposer could not obtain a forwarding `RTLD_NEXT` target and was
therefore bypassed before this assignment; it did not show that the original
assignment was cleared or that an entry wrapper was impossible.

`scripts/offline-ntdcms-pointer-trace.c` is a replacement, development-only
x86_64 probe for the disposable ad-hoc-signed copy. Its constructor starts a
short-lived helper which waits for a non-null value in precisely that writable
slot, compare/exchanges the pointer to an ABI-compatible wrapper, and retains
the resolved original pointer. The wrapper is compiled for the recovered
five-register SysV signature
`int(int, const unsigned char *, void *, int, int)`, reads only two bounded
three-byte samples from `RSI` (`0..2` and `810..812`), calls the original
pointer with the unmodified arguments, and returns its unmodified result.
It touches neither the installed filter nor either Dell library.

The white control installed the pointer hook (saved target
`0x108785f43` in that run) and completed successfully: it made 6,828 calls
and emitted 1,524 bytes. Normalizing only `ESC PE < + 6..63`, its output was
byte-identical to the retained baseline (PE offset 1,441; no other difference
from offset 384 through the trailer). This validates the hook's observable
call/return behavior for that control; it does not validate any unlogged
internal-library interpretation.

Only after that parity gate passed, the retained exact-grid Raster was run
offline with `DEVICE_URI=file:///dev/null` and local stdout. It also completed
with 6,828 calls. The group-54 live observations were:

| Invocation ordinal | `EDI` source | `R8D` group | `RDX` | `ECX` | `RSI[0..2]` | `RSI[810..812]` |
| ---: | ---: | ---: | --- | ---: | --- | --- |
| 216 | 0 | 54 | null | 1 | `ff ff ff` | `00 00 10` |
| 217 | 1 | 54 | null | 1 | `ff ff ff` | `00 00 10` |
| 218 | 2 | 54 | null | 1 | `ff ff ff` | `00 00 10` |
| 219 | 3 | 54 | null | 1 | `ff ff ff` | `00 00 10` |

This is a direct observation that all four live input buffers contain the
retained grid's raw RGB `0/0/16` at byte offset 810 for group 54. It does
**not** identify a post-scale coordinate, callback coordinate, margin side,
or screen row.

The wrapper then resolved only the original library's exported `SOURCEINF`
storage through the original filter's already-open handle and logged metadata
at instruction-proven record offsets, without dereferencing any of the
buffer-pointer fields. For every exact-grid call, source records had
`+0x04=5120`, `+0x10=15360`, `+0x14=4`, and original `NTDCMS` returned 1.
At group 54 the four record addresses were `SOURCEINF + {0,0x1e0,0x3c0,0x5a0}`;
their `+0x80/+0x88/+0x90/+0x98` qwords were observed as populated pointers
but intentionally not read. The live `RSI` addresses for those four sources
are exactly `0x3c00` (15,360) bytes apart. Together with the retained CUPS
header's 14,307-byte/4,769-pixel RGB rows, this **proves an upstream padded or
expanded 15,360-byte/5,120-sample handoff exists before `NTDCMS`**. It does
not prove whether its extra 351 samples are left/right margins, padding, or
the result of a transformation; no coordinate rule is inferred.

Post-call conversion/source slices remain deliberately blocked. The next
safe increment would first need a source-level proof of the lifetime and
content contract for `+0x80`, `+0x88`, `+0x90`, and the four entries behind
`+0x98`; the pointer-only observation is insufficient to read them. ARM64 and
production remain fail-closed, with no queue or printer contact.

### Full pre-call-row comparison: exact padding rule for the retained grid

The disposable pointer wrapper was extended only for selected worker groups.
Before forwarding, it resolves the original library's `SOURCEINF` storage,
uses the instruction-proven current source record `+0x10` as the permitted
copy extent, and refuses any value other than the previously observed 15,360.
It copied those bytes to separate local artifacts before the original call;
the white control, with capture disabled, again remained normalized-byte
identical to the 1,524-byte baseline. No installed file, original dylib,
production source, queue, or printer was touched.

For the retained exact-grid Raster (header 1,800, 14,307-byte RGB rows), the
full source-0 captures establish this relation for the tested boundary groups:

```text
live[0 .. 14306]     == CUPS_Raster_row[4 * workerGroup][0 .. 14306]
live[14307 .. 15359] == 0xff (1,053 bytes)
```

| Group | compared CUPS row | live SHA-256 | CUPS-prefix SHA-256 | prefix / tail result |
| ---: | ---: | --- | --- | --- |
| 0 | 0 | `be0e0779…24cc0631` | `376be0d2…005b1ea1` | exact / 1,053 `ff` |
| 53 | 212 | `be0e0779…24cc0631` | `376be0d2…005b1ea1` | exact / 1,053 `ff` |
| 54 | 216 | `2fd7e36c…aaa4aac4` | `f22a1c71…31937811` | exact / 1,053 `ff` |
| 55 | 220 | `2fd7e36c…aaa4aac4` | `f22a1c71…31937811` | exact / 1,053 `ff` |
| 67 | 268 | `2fd7e36c…aaa4aac4` | `f22a1c71…31937811` | exact / 1,053 `ff` |
| 68 | 272 | `25b6999a…c98f2d51` | `f98e6426…c9248a1e` | exact / 1,053 `ff` |

Groups 53→54 and 67→68 straddle distinct retained chart rows, so the evidence
uniquely rejects left padding, horizontal replication, resampling, and a
horizontal offset for these captures: the 4,769 RGB pixels begin at live byte
zero, and the 351 extra 24-bit positions are trailing white (`ff ff ff`). The
observed `00 00 10` at live bytes `810..812` is consequently the same raw
CUPS x=270 input byte position for these pre-call buffers. The capture also
showed scheduling overlap at group 67: sources 0/1 still held the row-268
content while sources 2/3 already held row-270 content. Thus `R8D` remains a
worker/group sequence, not a standalone proof of callback y; the source-0
mapping is a tested input-buffer relation, not a general screen-coordinate
rule.

### Why post-`NTDCMS` output slices are still not read

Static instructions establish enough to classify the candidate pointers but
not enough to dereference them at the outer-wrapper return. `NTDCMS` saves the
five incoming arguments, calls `LineAllocFunction` with addresses of the
saved `RSI`/`RDX`, then dispatches callbacks through
`SOURCEINF[s]+0x140+8*SOURCEINF[s].stage`. `ImageLineAlloc` copies the
15,360-byte input into the allocation referenced by `+0x80` for the proven
normal null-`RDX` branch. Separately, ordinary conversion allocates `+0x88`,
`Buffer2Color` copies it to `+0x90`, and `StartLineAlloc` constructs the
per-channel pointer table at `+0x98` within that staging allocation.

At the hook return, the live records report stage 4, but that alone does not
prove which dynamic callback last ran, whether the particular `+0x98` table
has reached `ScreenBit2ShiftCMYK`, or the allocation lifetime/extent of each
table entry through the concurrent worker schedule. The outer wrapper
therefore surrounds an `NTDCMS` line dispatcher, **not** a proven screen
callback boundary. Pointer values were logged but none of `+0x80/+0x88/+0x90`
or the `+0x98` entries were read. The next safe observation must instrument
the proven dynamic dispatch immediately before/after the selected screen
callback and log its source/stage plus bounded allocation metadata; absent
that, no converted slice or callback output may be attributed to RGB 0/0/16.

### Caller-side `pfNTDCMS` boundary: static trace and disposable-copy probe

The exact normal caller was recovered from `dlthm1z` instructions, rather
than inferred from the output. `_line_process_function` starts at `0x4370`;
it loads the thread-record raster pointer into `r15` from `+0x1ac` at
`0x43b5`. For the retained one-page, non-rotated job, the direct path at
`0x4445..0x4464` prepares the System V call exactly as follows:

```text
EDI = u32(threadState+0x1d8)       // NTDCMS context/job
RSI = r15 = threadState+0x1ac      // direct CUPS Raster row pointer
RDX = qword(threadState+0x1cc)     // statically initialized to NULL
ECX = 1
R8D = u32(threadState+0x1d4)       // (workerOrdinal+3)>>2
call *pfNTDCMS
```

The alternate calls at `0x452f` and later receive `r13`, a filter-owned
rotation/duplex buffer. They do not establish the normal direct-row call.
At raw ordinal 216 the known worker-group argument is 54, but the library
only uses this sequence value for line-allocation/gap decisions; it is not
proven to be a screen y coordinate.

The library's `SelectLineAlloc` sees the null third argument and selects
`ImageLineAlloc` (`0x24842`). That routine clears `SOURCEINF+0x78` for
`SOURCEINF+0x04` bytes and then copies from the direct `RSI` row pointer into
`SOURCEINF+0x80` for `SOURCEINF+0x10` bytes (`0x24890..0x248ae`). Thus the
filter does pass the original CUPS row pointer across the boundary. It does
not establish the runtime value of `+0x10` or the later RGB-byte-to-callback
sample mapping, so it cannot prove what occupies the 351 extra paper-width
positions.

An analysis-only x86_64 `DYLD_INSERT_LIBRARIES` interposer was built at
`scripts/offline-caller-boundary-trace.c` and used only with an ad-hoc-signed
copy under `/private/tmp/dell-caller-boundary-probe/`. It tried to intercept
`cupsRasterReadPixels` and then log a bounded `memcpy` whose source was that
row pointer. Its white-Raster equivalence control succeeded: both streams
were 1,524 bytes, and, after excluding dynamic PJL and the known `ESC PE<`
bytes 6–63, the HBPL records, payload, and trailer were byte-identical.
However, the trace's `RTLD_NEXT` lookup for `cupsRasterReadPixels` was null
and no row/copy event was recorded; the successful filter run proves the
filter remained bound to its original import, not to the interposer. Therefore
the probe has **no accepted data observation** and was not applied to the
exact-grid capture.

The exact blocker is an interception point that runs immediately before
`0x4464` while preserving the five argument registers, flags, stack alignment,
and indirect-call target. The six-byte `call *pfNTDCMS` has no established
adjacent code cave/trampoline, and the available injected library cannot hook
the already-bound CUPS import. A Rosetta-aware debugger at this call, or a
separately reviewed copy-only trampoline with normalized-output equivalence,
is required before the width bridge can be observed. No original binary or
production component was patched, no printer was contacted, and ARM64 remains
fail-closed.

### RGB 0/0/16 premise-by-premise contradiction audit

`scripts/exact-grid-premise-contradiction-audit.mjs` performs the requested
offline audit without trying alternate sample values. It SHA-verifies the
retained raster and original-filter output, scans all 2,916 source pixels in
the selected 54×54 patch, reads the original compiled table payloads, and
parses the four retained decoded planes. It reports the following separation
of facts from premises:

| Premise | Independent evidence | Result |
| --- | --- | --- |
| Source content and source-to-output coordinate | Every source pixel at `(270..323,216..269)` is `00/00/10`; the raster hash is `3c6c…c6f9`. The chart metadata and PBMs establish the two geometries. | **Mixed.** Constant source content is proven. The raw-raster `x=270` → post-scale callback index 270 → printer x 540 relation was not captured at runtime. |
| Callback/table selection | The recorded RGB/A4/Standard/Auto/False choices plus the byte-identical retained setup header follow the recovered `HTMethod=0x44`, output-code 4, `R+0x75=0`, `R+0x2c=3`, `L+0x0c=4` branch to `ScreenBit2ShiftCMYK` and Normal compiled descriptors. | **Static setup proven; live dispatch unobserved.** No retained artifact records `R+0x140` at the exact job's row feed. |
| Tables, comparison, masks, phase | The original-library Normal payloads are directly read at `0xa36e0/0xa3920/0xa3b60/0xa3df0`; instructions establish threshold triples, mask pairs, `addb`, x reset, and `S+4` increment. | **Mixed.** Transcription is proven. Applying `counter=raw y` and the chosen initial threshold origin to this job is inferred because the live counter and post-scale input index were not captured. |
| Segment to decoded payload bit | q0 segment 0 is literally copied to `one_bitbuffC`, JBIG ID 1, then payload plane 2; the decoded PBM is asserted/MSB-first with 1,280-byte rows. | **Proven.** At printer `(540,216)`, parsed numeric-segment bits are `1,1,0,1` for payload planes `2,1,0,3`; no downstream swap or polarity transform explains the mismatch. |
| Probe samples `[148,119,64,199]` are the live samples | The isolated original-library ordinary conversion call uses original record-6/record-3 data and `00/00/10`; static `Buffer2LineCMYK` preserves lanes. | **Inferred only.** The helper reconstructs source/status/state objects and is not an observation of the original filter's live post-scale sample at this coordinate. |

The inverse constraint failure therefore does not contradict source RGB,
compiled table bytes, or segment routing. The **earliest unsupported premise**
is the raw-raster-to-post-scale-callback coordinate relation; live counter and
threshold origin, then the application of the support-probe result to that
live sample, remain dependent downstream gaps. The callback-byte audit was
also corrected to model its actual `addb` operation rather than bitwise OR.

The smallest resolving experiment is an unmodified original-filter,
stdout-to-local-file run under a Rosetta-aware debugger, recording the active
`R+0x140` target, post-scale `L+0`, `S+0/+4/+0x10/+0x18/+0x20..+0x27`, source
index, and `P[0..3]` for one RGB 0/0/16 row. It requires no printer or queue.
It is blocked on this host: LLDB loses the x86_64 process, DTrace is
SIP-denied, and hardened-runtime injection cannot reach the internal library
instruction. No safe live observation is currently available, so the ARM64
path remains fail-closed and production unchanged.

### Exact-grid Raster-to-screen boundary audit

`scripts/exact-grid-raster-to-screen-boundary-audit.mjs` traces the geometry
and row handoff without deriving a coordinate from decoded pixels. The
retained exact-grid Raster has a verified 1,800-byte header followed by
6,828 rows of 14,307 bytes (`4,769 × RGB24`). Its raw RGB 0/0/16 patch pixel
at `(270,216)` is directly read as `00/00/10` at file offset `3,092,922`
(line offset `3,092,112` plus `810`). The retained white capture has a
byte-identical header, independently confirming this setup geometry, not a
callback coordinate.

The original filter's A4 calculation is fully recoverable:

```text
ceil(trunc(595 points / 72 × 600 dpi) / 512) × 512 = 5,120
```

It copies that result to descriptor `+0x1c`; the selected output geometry is
therefore 5,120 callback samples, four 1,280-byte packed segments, and
10,240 JBIG pixels per line. `ScreenBit2ShiftCMYK` makes post-scale sample
270 contribute to segment 0 byte 67, including output mask `0x08` for its
two-bit expansion. The filter also supplies the raw CUPS row pointer to the
normal worker, with `RDX=NULL`, `ECX=1`, and worker grouping
`(ordinal+3)>>2` (raw ordinal 216 produces 54). The selected descriptor
values take `StartScaleOutput`'s no-scale branch (`R+0x34=R+0x38=0x2710`).

These facts do **not** join raw `(270,216)` to post-scale callback sample 270
or to the callback line serialized as decoded row 216. The normal path stages
a 5,120-unit library line from a 4,769-pixel/14,307-byte RGB Raster row, and
the retained artifacts do not preserve the component/index mapping, callback
invocation order, live `SOURCEINF+0x1c`, or screen `S+0` counter. Thus the
prior `raw x=270 → callback x=270 → printer x=540` shorthand is superseded by
an explicit unresolved boundary; it must not be used as a pixel comparison
premise. The smallest safe resolving observation remains an unmodified,
offline original-filter callback trace recording raw row ordinal/pointer,
post-line `L+0`, `SOURCEINF+0x1c`, `S+0/+4`, and `P[0..3]` around callback
sample 270. Existing host tracing routes cannot capture it, so production and
ARM64 remain fail-closed.

### RGB 0/0/16: generated support entries and fixed converter result

The prior raw-node trial above is retained as a rejected shortcut.  A separate
offline x86_64 helper, `scripts/lut-support-probe.c`, now calls only the
original library's exported `LutTableInfo(17,1,1,1)` constructor and
`DEFRGB2CMYK(0)`.  It does not load the filter, CUPS, a backend, or networking
code.  The helper loads the instruction-proven record-6 range
`dlthm1zlut.dat[0x1cce4..0x219a8)` into object `+0x7838` and the paired
record-3 range `[0xe698..0x1335c)` into `+0xc4fc`, exactly as `Initial3DLUT`
does.  The input source record supplies only the fields read by this one-pixel
ordinary (`status & 3 != 1`) path: range `0..0`, status byte zero, RGB bytes
`00/00/10`, `R+0x88` output, and conversion object at `R+0xc0`.

**Instruction-proven support-object layout.** `LutTableInfo` allocates the
object as four-byte units and sets: side `+0=17`, node stride `+4=4`, axis
stride `+8=68`, plane stride `+0x10=1156`, record length `+0x20=0x4cc4`,
quantum `+0x24=16`, shift `+0x28=4`, record-6 offset `+0x2c=0x7838`.  Its
support area starts at `+0x38`; each of its 256 entries is six little-endian
32-bit words (24 bytes).  For this `headerFlag=1` call, the constructor at
`0x3a819..0x3a895` uses `d=255-i`, `n=(255-i)>>4`, and
`f=(16+255)&d` (all integer operations). It stores
`[1156*n, 68*n, 4*n, 0x1838+6*(f<<8), 6*(f<<4), 6*f]`.  Thus table selection
uses a reversed 17-cell axis and a four-bit fraction; this constructor has no
floating-point conversion or nearest-value rounding.  The observed generated
entries are:

| input byte | words 0..5 |
| ---: | --- |
| 0 | `17340, 1020, 60, 29240, 1440, 90` |
| 16 | `16184, 952, 56, 29240, 1440, 90` |

For RGB `0/0/16`, `DEFRGB2CMYK` reads word 0 from the red entry, word 1 from
the green entry, and word 2 from the blue entry at `0xb413..0xb447`, giving
the record-relative base `17340 + 1020 + 56 = 18416`.  It reads words 3/4/5
as the three coefficient-table offsets (`29240 + 1440 + 90 = 30770`) and
uses the six bytes there to select four byte sources.  At
`0xb49b..0xb5b0`, each output lane is the four selected source bytes multiplied
by those coefficients.  The pack at `0xb5a2..0xb5e0` applies the fixed
`>>7` extraction/masking layout; there is no separate generic clamp branch on
this status-zero path.  These are instruction facts; names for the four lanes
remain provisional.

With those tables fixed, the original routine writes the little-endian packed
`R+0x88` word as bytes **`[148, 119, 64, 199]`**.  The direct
`Buffer2LineCMYK` split therefore produces samples `148/119/64/199` for
numeric buffers `0/1/2/3`, respectively.  This replaces the rejected raw
record-6 node `[0,0,20,0]`; it does not reuse the all-white endpoint path.

`scripts/exact-grid-shiftcmyk-replay.mjs` was then rerun without changing the
Normal callback tables, counter, masks, phase, or payload routing.  At the
patch origin it has thresholds `225,238,245` / `155,179,197` /
`55,88,112` / `182,202,220` and mask pair `18/0c`; all four computed codes are
zero.  The retained pixels still do **not** match: mismatch counts are
`3236/3423/2451/2932` for numeric segments 0..3 (of 23,328 compared bits),
with the first at numeric segment 0 / payload plane 2, printer `(540,216)`,
where computed bit 0 differs from retained bit 1.  The first mismatch uses
sample 148, counter 216, row 0, column 78, thresholds `225/238/245`, and
mask pair `18/0c`.

Thus the converter support result is no longer a runtime blocker for this
node; the remaining blocker is a screen-stage state/input discrepancy after
the proven split.  The all-white fast-path exact match remains a separate
regression.  This failed ordinary node is deliberately the stopping point:
the replay has not been extended to the rest of the grid, the ARM64 raster
path remains fail-closed, and no production component changed.

### Fixed ordinary samples through the retained white-job Normal callback state

`scripts/white-job-fixed-sample-first-pixel.mjs` is a deliberately narrow,
offline state trace. It holds the ordinary RGB `00/00/10` converter result
`[148,119,64,199]` fixed, then applies it to the **retained white job's**
already recovered Normal callback state. It neither invokes a filter nor
changes a sample, counter, table, phase, or mask. It does **not** compare the
result to the white decoded planes, because those planes belong to a different
raster whose all-white fast path supplies `[0,0,0,0]`.
The callback starts `S+0/S+4/S+8 = 0/1/0`: counter zero, line increment one,
and TONERSAVECURVE disabled. At input `x=0`, its instruction-derived coordinate
rule yields `row = counter % height = 0` and
`column = (floor(counter / height) + 3*x) % width = 0`. The stored phase fields
remain `12/20/21/15`; they are recorded table state and are not added to this
first callback coordinate by the selected callback instructions.

| Numeric segment | Normal base / entry | sample | thresholds | comparison | masks | hypothetical packed callback byte 0 | payload plane |
| ---: | --- | ---: | --- | --- | --- | --- | --- |
| 0 | `0xa36e0 / 0xa36e0` | 148 | `72,109,137` | `>= 137` | `80,c1` | `c1` | 2 |
| 1 | `0xa3920 / 0xa3920` | 119 | `1,13,28` | `>= 28` | `80,c1` | `c1` | 1 |
| 2 | `0xa3b60 / 0xa3b60` | 64 | `149,169,190` | `< 149` | `80,c1` | `00` | 0 |
| 3 | `0xa3df0 / 0xa3df0` | 199 | `1,5,13` | `>= 13` | `80,c1` | `c1` | 3 |

The packed callback position is byte zero for source sample zero; the
established segment-to-payload mapping is `0→2`, `1→1`, `2→0`, `3→3`. This
state trace has no decoded-output comparison and no “first divergence.” The
all-white `[0,0,0,0]` replay remains the separate exact fast-path control.

The valid ordinary-RGB comparison is `scripts/exact-grid-shiftcmyk-replay.mjs`.
It now verifies before comparing that the recorded exact-grid raster SHA-256 is
`3c6c31f8df47a3c74ba2b3b07334829d1b27a7d277d8a67a6ff4ab25e334c6f9`, that
every input pixel of the selected 54×54 patch at `(270,216)` is `00/00/10`,
and that the capture is the paired original-filter output with
`ColorModel=RGB`, `PageSize=A4`, `ImageType=Standard`, `Screen=Auto`, and
`TonerMode=False` (HBPL SHA-256
`15b9ec3bde106ca105aedc185ddd3870a8abd942df8bd3793fa635dcb1b3c2c8`).
Those options instruction-select input/output codes `2/4`, `HTMethod=0x44`,
source Screen byte `R+0x75=0`, Normal compiled tables, and
`ScreenBit2ShiftCMYK` state `S+0/S+4/S+8=0/1/0` for this C1765 RGB path.

For this like-for-like pair, patch origin `(270,216)` maps to q0/q1 row 0,
column 78 and q2/q3 row 0, column 90. Fixed samples `[148,119,64,199]`
therefore produce callback bytes `00/00/0c/0c`; the first actual mismatch is
q0 → payload plane 2 at printer pixel `(540,216)`: predicted bit 0, decoded
bit 1. The full patch mismatch counts are `3236/3423/2451/2932` across numeric
segments 0..3. This is a valid same-raster/same-job failure of the presently
reconstructed screen replay, not a basis to tune callback parameters. ARM64
remains fail-closed and production unchanged.

### RGB 0/0/16 boundary audit: printer pixels 539 and 540

`scripts/exact-grid-rgb0016-boundary-audit.mjs` performs a separate offline
boundary check before interpreting the first replay difference. It verifies
the exact-grid raster/capture provenance already stated above and reads both
the source RGB row and decoded payloads directly. The chart generator defines
the selected RGB 0/0/16 patch as source `x=270..323`, `y=216..269`, with
each 54-source-pixel patch occupying 108 decoded printer pixels. Consequently
printer `x=539` maps to source `(269,216)`, RGB `0/0/0`, while printer
`x=540` maps to `(270,216)`, RGB `0/0/16`. They share payload-plane-2 byte
offset 276547 (`2f`), but are distinct bits in it.

The callback counter is 216 for the row and the fixed coordinate rule is
`row=counter%height`, `column=(floor(counter/height)+3*fullLineSourceX)%width`.
The input-line index is the full source-line coordinate; it does not restart
at a chart patch. Thus q0/q1 columns advance `75→78` and q2/q3 `87→90` over
source `269→270`; masks change from `60/30` to `18/0c`. This proves the
boundary is the chart-patch edge and the two-printer-pixels-per-source-sample
mapping, not an 18-pixel screen reset merely because 540 is divisible by 18.

| printer x | source RGB | q0 threshold entry / masks | q0 converter sample | q0 predicted code | q0 decoded payload-2 pair |
| ---: | --- | --- | --- | --- | --- |
| 539 | `0/0/0` at source x=269 | col 75: `168,188,208`; `60,30` | **unknown endpoint fallback** | not computed | `1,0` at printer 538,539 |
| 540 | `0/0/16` at source x=270 | col 78: `225,238,245`; `18,0c` | 148 | `00` (`148 < 225`) | `1,1` at printer 540,541 |

At RGB 0/0/16, the remaining segment facts are: q1 sample 119, col 78,
thresholds `155,179,197`, code `00`, decoded pair `1,1`; q2 sample 64, col
90, thresholds `55,88,112`, code `0c`, decoded pair `0,0`; q3 sample 199,
col 90, thresholds `182,202,220`, code `0c`, decoded pair `1,1`. The four
fixed samples are intentionally **not** applied at x=539: that neighboring
black input takes `DEFRGB2CMYK`'s endpoint fallback and its four result bytes
have not been recovered here.

The first valid ordinary-node difference remains q0/payload 2 at printer
`(540,216)`: predicted bit 0, decoded bit 1. Because the reconstructed q0
code is zero and the callback clears the line buffer before OR-style packed
writes, output packing cannot turn that zero code into the asserted bit. The
observed difference is therefore upstream of that q0 packed write—either the
ordinary sample handoff or unobserved callback coordinate/state—not a
consequence of the neighboring black patch or a demonstrated packing error.
No state was changed to obtain this result; all-white remains a separate
fast-path control, and ARM64/production stay fail-closed/unchanged.

### q0 downstream audit for the RGB 0/0/16 first difference

`scripts/exact-grid-q0-downstream-audit.mjs` traces the complete **proven
downstream** path for the first ordinary-node bit. Coordinate terminology
matters: the prior difference is at **decoded printer** `(540,216)`, which
the chart's verified two-output-pixels-per-source-pixel geometry maps to
source `(270,216)`, RGB `0/0/16`. A literal source `(540,216)` is a different
chart node, RGB `0/0/96`, and is not substituted into this audit.

For q0 at source `(270,216)`, the fixed converter sample is 148; callback
state is counter 216, row 0, column 78, thresholds `225/238/245`, masks
`18/0c`. The `148 < 225` comparison selects code zero. In
`ScreenBit2ShiftCMYK` (`0x3967b..0x396c1`), q0's destination is the pointer
saved from line-object `+0x30`, i.e. packed callback segment 0. Source index
270 uses byte `floor(270/4)=67` within that segment; code zero performs no
`addb` mask write, so it contributes zero to the bit for printer x=540.

The downstream path is now instruction-checked rather than assumed:

| Boundary | q0=0 meaning | Proven transform / route |
| --- | --- | --- |
| Screen callback output | No q0 mask bit is added at segment 0 byte 67. | The line buffer was cleared before pixel writes; q0 writes through the `+0x30` vector entry. |
| `dupUnlockBuffer*` | Same segment-0 byte/bit. | `dlthm1z 0xe7d9..0xe8d2` copies segment 0 from offset 0, length 1280 bytes, literally to `one_bitbuffC`; no polarity or bit-order transform. |
| `JBIGThreadC` / `JBIGCompress` | Raw one-bit input is zero at that bit. | Wrapper passes `one_bitbuffC` to JBIG encoder ID 1 (`0x3ca7..0x3cbd`); JBIG is entropy coding, not a color/polarity conversion. |
| HBPL payload / decoder | ID 1 is serialized as payload plane 2. | Fixed order is Y(ID3), M(ID2), C(ID1), K(ID0); independent JBIG-KIT decoding uses the previously verified asserted-bit polarity. |

The retained payload-plane-2 byte at row 216, offset 276547 is `2f`; its bit
at printer x=540 is 1. Thus the replay's q0 zero and the retained decoded
bit differ. No raw callback segment, unlock destination, or pre-JBIG bitmap
from this particular original job was retained, so the exact earliest
**runtime-observed** divergence is the decoded payload bit. However, the
static callback/copy/ID/payload trace rules out a downstream segment swap or
polarity inversion as an explanation for q0 code zero. The unresolved
boundary is therefore whether the original callback actually received the
replayed q0 input/state and produced the reconstructed q0 code—not output
packing, unlock copying, JBIG routing, or decode polarity. Pixel 539 remains
the separate neighboring black-endpoint path. ARM64 remains fail-closed and
production unchanged.

### Reconstructed q0 callback byte around printer x=540

The q0 downstream audit now reconstructs the relevant original callback byte
from decoded payload plane 2, but does not invent the black-patch samples. The
row mapping is instruction-checked: `ScreenBit2ShiftCMYK` advances all four
packed output pointers after four input samples (`0x3978a..0x397ae`), so source
index 270 belongs to callback segment-0 byte `floor(270/4)=67`. The segment is
1280 bytes per row (`2*ceil(5120/8)`), exactly the decoded plane row stride.
The literal unlock copy and asserted-bit JBIG decode preserve the byte;
decoded plane-2 row 216 byte 67 is `2f`. PBM/JBIG bits are MSB-first, so its
`0x08` bit is printer x=540 and is asserted.

The four q0 source samples sharing callback byte 67 are:

| Source x | RGB | table column / thresholds | masks | q0 sample / replay code | Can set output bit x=540? |
| ---: | --- | --- | --- | --- | --- |
| 268 | `0/0/0` | 72 / `73,109,137` | `80,c1` | endpoint fallback, not inferred | no |
| 269 | `0/0/0` | 75 / `168,188,208` | `60,30` | endpoint fallback, not inferred | no |
| 270 | `0/0/16` | 78 / `225,238,245` | `18,0c` | 148 / `00` | **yes** (`0x08`) |
| 271 | `0/0/16` | 81 / `248,251,254` | `06,03` | 148 / `00` | no |

Only source x=270 has a q0 mask containing `0x08`; x=268/269 cannot supply
the bit despite their unknown black endpoint values, and x=271 cannot supply
it either. Therefore the reconstructed replay's zero q0 code at source 270
predicts callback-byte bit `0x08=0`, while the recovered original byte `2f`
has that bit set. This validates byte offset, row stride, bit order, segment
routing, unlock copying, JBIG input routing, and decoder polarity for this
specific bit. It does **not** expose the original raw callback buffer, so the
first runtime boundary at which the original differs is still unobserved; the
open question is restricted to the q0 sample/state/callback decision before
that packed write. The neighboring black patch remains separate, ARM64 stays
fail-closed, and production is unchanged.

### RGB 0/0/16 reverse sample constraints under the fixed callback model

`scripts/exact-grid-rgb0016-sample-constraints.mjs` reverses the selected
Normal `ScreenBit2ShiftCMYK` model without treating its results as observations
of original runtime samples. It tests each constant byte 0--255 independently
for numeric segments 0--3 against 13 complete four-sample callback-byte groups
(`x=272..323`) over all 54 rows of the matched RGB 0/0/16 patch. The group
covering the preceding black patch is excluded. It uses the actual `addb`
semantics of the callback (high code is `(mask0+mask1) mod 256`), rather than
the previously too-simple bitwise-OR approximation.

| Segment / payload plane | Exact allowable constant sample ranges | Support-table result | Support errors / 702 interior bytes | Best constraint (errors) |
| --- | --- | ---: | ---: | --- |
| 0 / 2 | none | 148 | 702 | every byte 0--255 ties at 702 |
| 1 / 1 | none | 119 | 702 | 136--159 (683) |
| 2 / 0 | none | 64 | 702 | 6--7 (689) |
| 3 / 3 | none | 199 | 702 | 55--58 (697) |

These are **constraints**, not recovered samples: no segment has even one
constant sample byte that reproduces the exact-grid patch interior under the
fixed callback model, so no four-byte vector exists to carry to held-out
captures. Held-out comparison is deliberately blocked rather than used to fit
a value. Re-running the replay with actual `addb` semantics changes its full
patch mismatch counts to `3696/3741/2774/2956`; it does not change the first
q0 difference.

The first premises to revisit are the live callback coordinate relation
(post-scale sample index versus raw raster x), initial counter/phase at the
exact job's callback invocation, and the exact threshold-pointer state used
there. Static segment-0 copy, JBIG ID 1, payload-plane-2 routing, row stride,
and decoded bit polarity remain independently verified, so routing is not the
first unsupported premise. The constant-vector assumption itself also remains
an unobserved property of the live converter state. No callback parameter has
been tuned; ARM64 remains fail-closed and production unchanged.


### Persistent archive of Letter and RGB callback captures (2026-12-16)

The raw A4 and Letter callback captures previously referenced under `/private/tmp`
were copied into the project evidence tree so the replay inputs survive temporary
directory cleanup. `app/evidence/TEMP_CAPTURE_ARCHIVE_MANIFEST_20261216.json` maps
each original path to its archived copy and records byte size and SHA-256.

* A4 capture: `app/evidence/pe-zero-reproduction/20261215T232648Z/rgb-raster-to-four-plane/callback-capture/`
  (22 files, including `third.records` and `third.ras`).
* Letter capture: `app/evidence/rgb-letter-native/20261216T002546Z/replay/callback-capture/`
  (10 files, including `letter.records`, callback trace, wrapper, and parity streams).

Existing reports retain the original temporary paths as provenance; use the
archive manifest to locate persistent copies. This was a byte-verified copy only;
no filter, queue, or printer was run.

### PE acceptance contradiction and deterministic-serializer gate (2026-12-16)

The user reported a paired physical result for the retained Letter artifacts:
`rgb-letter-native.clean-room-jbig.original-pe.REVIEW-ONLY.prn` printed, while
the otherwise byte-identical
`rgb-letter-native.clean-room.REVIEW-ONLY.prn` with PE offsets 6--63 zeroed did
not. The retained pair has equal 2,104,147-byte length and differs in exactly
33 bytes, all within the `ESC PE<` record (PE-relative offsets
`9,16,24..44,48,50..55,57,58,60`); its payloads, PS lengths, PJL, JP, and
trailer are identical. This is evidence that PE content matters for that
specific Letter candidate. It does not establish which byte has meaning or
make the matched original capture's PE a reusable rule.

The accompanying retained-evidence audit is
`app/evidence/pe-determinism-audit/20261216T151800Z/report.md`. It compares
the hybrid with eleven retained original-filter streams. PE 0--5 are the only
instruction-proven initialized bytes (`ESC PE<`, then successful-status zeros;
the cancellation path changes byte 5). The original's 64-byte `fwrite` has no
normal-path stores to PE 6--63. The capture corpus independently shows
unrelated variation at offsets 32, 34--39, 48, 50--55, 57, and 58, while
agreement at other uninitialized offsets remains incidental stack-state
evidence. No deterministic PE serialization rule exists.

Consequently the RGB serializer is deliberately unchanged; its zero-fill
remains an explicitly experimental, now contradicted candidate policy, not
recovered Dell behavior. The RGB package is **not ready** for a printer or
queue test. This milestone does not pursue page-margin clipping; Gray and
production remain unchanged.

### Word-scoped PE isolation artifacts (2026-12-16)

`scripts/generate-pe-word-variants.mjs` generated review-only variants from
the user-reported successful original-PE Letter hybrid, never from a new
serializer. Each variant zeroes only the paired-diff bytes within one 4-byte
PE word; all non-PE envelope bytes and each JBIG stream remain byte-identical.
The 12 word-scoped files, their hashes, their extracted components, and local
decoded-PBM equality checks are under
`app/evidence/pe-word-variants/20261216T152300Z/`. `validation.txt` confirms
that all 13 artifacts (including the known all-zero negative control) retain
identical payloads and decoded planes. `SEQUENTIAL_TEST_PLAN.md` is a
one-job-at-a-time, approval-gated plan with hash-bound stop conditions; none
was sent. A failed isolated word establishes printer relevance only for that
word, not a deterministic serialization rule.

### Reported PE-word results and two-group follow-up (2026-12-16)

The user reported that all twelve individual word-scoped PE variants in
`app/evidence/pe-word-variants/20261216T152300Z/` printed, while the known
all-zero paired-difference control did not. This does **not** establish that
any field is generally ignorable: for this exact hybrid it only demonstrates
that no single 4-byte grouping is sufficient to reproduce the all-zero
failure.

Two new review-only half-group artifacts are stored in
`app/evidence/pe-word-variants/20261216T153000Z/`.
`pe-groups-01-06-zeroed.REVIEW-ONLY.prn` has SHA-256
`b4a71b6e5e0d72b1cd8b6064f0d66bb8c0e71c4e3ff18ae3b6e31959a5a940a3` and
changes only PE offsets `9,16,24..39`; `pe-groups-07-12-zeroed.REVIEW-ONLY.prn`
has SHA-256
`5b6bb54b884ea16a9c2942d0c6743f49bf6bafd8ab040f1c77284ddd7f0803e1` and
changes only offsets `40..44,48,50..55,57,58,60`. Both retain the hybrid's
JBIG streams and decode pixel-identically in all four planes. The saved
`GROUP_TEST_PLAN.md` requires approval and feedback after one job before the
other; neither was sent. The serializer and RGB package remain unchanged.

### Reported half-group results and cross-half follow-up (2026-12-16)

The user reported that both half-group variants (`groups 01--06` and
`07--12`) printed, while the all-zero control still did not. This remains
capture-specific interaction evidence only. Four review-only cross-half
variants were generated under
`app/evidence/pe-word-variants/20261216T153700Z/`; each changes only its
documented paired-difference PE offsets and has payload- and decoded-plane
equality checks. Their one-at-a-time, approval-gated hashes and stop rules are
in `CROSS_HALF_TEST_PLAN.md`. No artifact was sent, and no serializer or
package change follows from these reported results.

### Reported cross-half successes and one-survivor follow-up (2026-12-16)

The user reported that all four cross-half variants printed. This confirms
only that the prior all-zero failure is not reproduced by those tested
cross-half combinations in the accepted hybrid; it does not assign a meaning
to any PE field or authorize zero-fill elsewhere. Twelve review-only
one-survivor artifacts are in
`app/evidence/pe-word-variants/20261216T154300Z/`: each retains one original
hybrid group and zeroes every other paired-difference offset. Their payload,
decoded-plane, hash, and byte-diff checks are recorded locally, and
`SURVIVOR_TEST_PLAN.md` requires a separately approved one-at-a-time test.
Nothing was sent; the serializer and package remain unchanged.

### Reported one-survivor successes: no deterministic PE rule (2026-12-16)

The user reported that all twelve one-survivor variants printed. The retained
analysis at `app/evidence/pe-word-variants/20261216T154300Z/ACCEPTANCE_ANALYSIS.md`
compares that acceptance set, the failed all-zero control, and ten independent
original-filter captures. Successful survivors share no paired-difference PE
offset: each preserves a disjoint original-hybrid group, while PE 0--5 are
common to both successful variants and the failed control. Every changed
offset except the coincidentally stable PE+60 varies across the capture set;
PE+60 remains uninitialized by the proven original path, so its observed `02`
is not a serializer value.

No field meaning or deterministic rule follows. The smallest proposed next
test is a single review-only full-zero control with only PE+9 changed to a
third value (`01`), which distinguishes the accepted hybrid's `4b` from zero
without copying another capture. It is proposed only; nothing was generated,
sent, or changed in the serializer/package.

### PE+9 literal control prepared (2026-12-16)

The proposed third-state test is now a review-only artifact at
`app/evidence/pe-byte-control/20261216T155100Z/pe-all-zero-plus-offset-09-01.REVIEW-ONLY.prn`.
Its SHA-256 is
`14153692d24ed66650c39dc420b8aa08614b23efae2bf08183181210d117166b` and
its size is 2,104,147 bytes. Relative to the failed all-zero control it differs
only at absolute offset 2,104,073 (PE+9), changing `00` to `01`; its JBIG
components and decoded PBMs equal the immutable successful hybrid. It remains
unsent and cannot establish a field meaning or serializer rule.

### Reported PE+9=01 acceptance and independent-envelope control (2026-12-16)

The user reported the first all-zero-derived PE+9=`01` control printed. This
is capture-specific acceptance evidence; it does not change the static finding
that the original writer leaves PE 6--63 uninitialized. A second review-only
candidate now tests the same literal against an independently generated fresh
Letter original-filter envelope:
`app/evidence/pe-byte9-independent/20261216T155700Z/letter-independent.clean-room-pe9-01.REVIEW-ONLY.prn`.
It has SHA-256
`91dc0a798eee7132c081fd5c03c5c1472809cef06b6248c026724485bbe23b0e`,
PE prefix `1b50453c0000`, PE+9=`01`, and every other PE byte 6--63 zero.
The fresh envelope retains PJL/JP/PS settings/PE 0--5/trailer, changes only
the proved PS payload lengths and clean-room JBIG payloads, and passes all
four decoded-plane, BIH, and stripe checks offline. It is unsent; no serializer
or package change follows.

### Empirical RGB PE+9 policy staged in the review package (2026-12-16)

After the reported A4 PE+9=`01` success, the **experimental RGB serializer
only** now emits the six-byte PE prefix, zeros PE bytes 6--63, then sets
PE+9=`01`. This is an empirically validated policy restricted to the fixed
A4/Letter RGB Standard/Auto/TonerMode=False profile; it does not recover field
meaning or generalize to Gray, production, or other settings. The rebuilt,
uninstalled package is
`app/dist/Dell-C1765-RGB-Experimental-Review-20261216181942.pkg` with SHA-256
`447b7a8dcc4d91d6a1066db2531f3e8751b92a0a0399acaebc09e0a04ef99cb4`.

Its expanded BOM contains only the RGB experimental filter and PPD. Staged A4
and Letter CUPS Raster inputs match their retained inputs; all eight decoded
planes match the corresponding original references. The staged streams carry
PE prefix `1b50453c0000`, PE+9=`01`, and no other nonzero byte in PE 6--63.
Unsupported `ImageType=Photo` exits 1 with zero stdout; the package contains
no runtime Node, decoder, JBIG-KIT, or template-stream dependency. Nothing was
installed, queued, or printed; Gray and production remain unchanged.

### Reported second Letter result and independent A4 PE+9 control (2026-12-16)

The user reported that the second, independently enveloped Letter PE+9=`01`
candidate printed. It remains capture-specific acceptance evidence only. The
matched independent A4 review candidate is now at
`app/evidence/pe-byte9-independent-a4/20261216T160300Z/a4-independent.clean-room-pe9-01.REVIEW-ONLY.prn`,
with SHA-256
`e563ffdb2a9e704bf53f89a2f4c58200a78f9529c8a92baa5ba68a7f1e0c5070` and
size 2,123,499 bytes. It derives its envelope from fresh A4 original
`789e86286530e8755de404e48408245536435eb3783de6dfe49680990a24075b`, retains
all proved fields, sets only PE+9=`01` among PE 6--63, and uses clean-room
payloads with only established PS length updates. The exact-diff report and
four pixel-identical decoded-plane checks are retained beside it. It is unsent;
no serializer/package change follows.

### RGB scheduler stdin stream fix (2026-12-17)

The failed local scheduler job had a valid A4 header (4769×6828, 8-bit
components, 24-bit pixels, 14307 bytes/line, 600 dpi). The failure was caused
by consuming the scheduler's non-seekable CUPS Raster stream twice: the filter
read its header, then tried to reopen stdin while building planes. The RGB
filter now passes the already-open `cups_raster_t` into the plane builder and
continues from the current stream position.

Offline pipe tests now pass for both retained A4 and Letter rasters: all four
decoded planes match their original references byte-for-byte; the unsupported
Photo profile exits with status 1 and zero stdout. Evidence and hashes are in
`app/evidence/rgb-stdin-stream-fix/20261217T021000Z/REPORT.md`. The rebuilt
review package is `app/dist/Dell-C1765-RGB-Experimental-Review-20261217020807.pkg`
(SHA-256 `53ccda0ec56cb27d4d98e682b04ffb17901ee707df9b1f969de54ec47c5079ee`);
its filter binary matches the offline-tested build exactly. The user
subsequently ran the package as local CUPS job 157; the listener captured the
A4 stream from `127.0.0.1`, and all four decoded planes matched. The run script
then failed only in its PBM geometry assertion, which incorrectly expected
width and height on one header line. The assertion now accepts the tokens
across separate lines. The queue and listener were absent on a later status
check; no physical printer was contacted.

The follow-up `letter-only` run completed as CUPS job 158. The loopback capture
received 2,104,139 bytes from `127.0.0.1`; PE+9 and all four decoded Letter
planes passed, and unsupported Photo again failed with zero output. The capture
and hashes are retained in
`app/evidence/rgb-package-cups-test/run-ZYuRYyVo/`. The RGB A4/Letter review
filter now passes the local scheduler capture path for both validated page
profiles; the CUPS deprecation notice did not prevent this legacy PPD test.
# Combined native fixed-profile package and multi-page framing (2026-12-17)

The original x86 filter was run offline through `cupsfilter` against a retained
two-page RGB PDF, and then against the same PDF converted to Gray using the
original PPD. No queue, backend, printer, or routable URI was used. The
two-page original HBPL captures are retained under
`evidence/multipage-reference/20261217T/`.

Observed original framing is one PJL `ENTER LANGUAGE=HBPL`, one 64-byte JP
record, then a repeated sequence of 64-byte PS header + four JBIG plane spans
+ 64-byte PE record for each page, followed by one PJL EOJ. The two-page
captured streams each contain exactly one JP and EOJ and two PS and PE records.

The native RGB and Gray filters now loop over CUPS Raster page headers, check
each page against the selected fixed profile, encode each page in its own PS/
JBIG/PE record, and write one document envelope. Both filters spool the entire
HBPL document via `cupsTempFd` before copying to stdout, so short raster data on
a later page cannot leave a partial printer stream. A two-page RGB and Gray
run were compared to the original x86 capture; every decoded plane on both
pages matched. The combined PPD's Gray PDF raster also matched the original
PPD raster byte-for-byte after restoring its custom sRGB color-matching PPD
attributes.

The new combined PPD/filter package is
`dist/Dell-C1765nfw-Experimental-Review-20261217T121321Z.pkg`, SHA-256
`59ec8fc204ae1bab33465dad97d3e255f24bdab82509cf819b8962be333cc40d`. It
contains one Gray/Color PPD, the native dispatcher, Gray and RGB renderers,
and three compact data resources. The table files are checked at runtime by
SHA-256. The package build and staged CUPS test are in
`scripts/package-native-experimental-review.zsh`; it does not install, create
a queue, or print.

Staged package acceptance on this host:

- Two-page A4 RGB: all eight decoded page/plane bitmaps match original x86.
- Two-page A4 Gray: both decoded K bitmaps match original x86.
- One-page RGB Letter: all four decoded planes match original x86.
- Unsupported Photo, Gray Letter, malformed/truncated multi-page raster,
  same-size altered RGB lookup resource, and multiple copies: rejected with
  zero stdout. The document spool is capped at 512 MiB; truncated later pages
  emit no partial printer stream.
- Combined PPD passes `cupstestppd`; its CUPS-to-filter chain was run with a
  temporary `CUPS_SERVERBIN` and `DEVICE_URI=usb://offline/` only.

These results complete the offline implementation and package gates for the
fixed profile, but do not prove that the combined package has been installed
and printed through the Mac scheduler on the physical C1765nfw. That final
host/device acceptance remains with Craft or the user. Gray's all-zero PE
policy and RGB's PE+9 value remain empirically accepted only in their stated
profile scope; they are not general semantic reconstructions.

### CUPS default ColorModel dispatch correction (2026-12-17)

The first combined-package physical scheduler attempt used the default color
choice from Mail. Job 159's `argv[5]` included `PageSize=Letter` and the Apple
color-space metadata, but no `ColorModel=` token. The dispatcher rejected the
job before invoking either renderer with `explicit ColorModel is required`.
The job therefore identified a host option-plumbing assumption, not a raster
or printer failure.

The dispatcher now securely spools the incoming CUPS Raster stream (bounded
to 512 MiB), reads its first page header, and selects Gray for an 8-bit,
one-component `CUPS_CSPACE_W` raster or RGB for an 8-bit, three-component
RGB/sRGB raster. It adds the inferred `ColorModel` only when the scheduler
omitted it. An explicit `ColorModel` that disagrees with the raster header is
rejected before the renderer runs. The spool is rewound and handed to the
renderer through stdin; no source document or captured HBPL template is read.

The updated package is
`dist/Dell-C1765nfw-Experimental-Review-20261217T121321Z.pkg`, SHA-256
`59ec8fc204ae1bab33465dad97d3e255f24bdab82509cf819b8962be333cc40d`.
Validation includes default RGB with no `ColorModel` option, Gray raster with
no `ColorModel` option, the normal explicit Gray/RGB profiles, and a
Gray-option/RGB-raster mismatch rejected with zero stdout. All successful
captures decode identically to the retained original references. These remain
offline tests; the corrected combined package still needs a Mac scheduler and
physical test.

Job 160's full `argv[5]` was then captured and placed in the package regression.
It includes the empty `AP_D_InputSlot=`, bare `com.apple.print.*` boolean
tokens, escaped multiword Mail metadata, dynamic `DestinationPrinterID`,
`media=Letter`, and the scheduler's omitted one-choice PPD defaults. The
updated tokenizer ignores only the recognized metadata families and decodes
escaped spaces for those tokens; the RGB parser accepts absent Standard, Auto,
toner-save-off, 600-dpi, and Plain defaults while still rejecting explicit
unsupported values. This exact option string now passes the offline Letter
replay and matches all four reference planes. Job 160 itself remains a failed
pre-render attempt; no automatic retry was made.

### RGB PJL owner metadata correction (2026-12-17)

The same-raster Letter comparison for the malformed physical Mail print found
that the native RGB serializer hard-coded `OWNR:offline`, while the matching
CUPS job user was `example-user`. The serializer now writes the already-sanitized
CUPS user value into `OWNR`, matching the Gray serializer's metadata behavior.
The regression `scripts/test-rgb-owner-pjl.zsh` runs the rebuilt ARM64 filter
against the retained Letter diagnostic raster with `DEVICE_URI=usb://offline/`
and asserts the output contains `OWNR:example-user` and no hard-coded offline owner.

The native build and that offline regression passed. No scheduler, queue,
printer connection, or package installation was used. This removes one known
PJL metadata difference; it does not establish a fix for the zoomed/cropped
physical page. The clean-room JBIG compressed bodies still differ from the
original filter despite exact decoded-pixel and BIH parity, and the original
PE bytes 6--63 remain uninitialized stack data while the native serializer
uses its experimental policy. Keep RGB not release-ready and do not infer a
scaling correction from the physical photo. A future compatibility test must
isolate the JBIG body from PE behavior before changing the renderer.

### RGB original-JBIG body control candidate (2026-12-17)

To isolate clean-room JBIG byte compatibility from the empirical PE policy,
`scripts/build-rgb-original-jbig-body-control.py` builds a review-only Letter
control from the retained non-private color chart. It takes the original
filter's `evidence/rgb-letter-native/20261216T002546Z/original.prn` JBIG bodies
and splices them into the newly rebuilt native stream. The candidate preserves
the native PJL/JP/PS non-length fields, native PE+9 policy, and EOJ; it changes
only the four BIE bodies and the PS total/per-plane lengths derived from those
bodies.

The candidate is
`evidence/rgb-jbig-body-control/20261217T131930Z/letter-original-jbig-native-pe9.REVIEW-ONLY.prn`
(2,103,817 bytes, SHA-256
`e35d0a78cad5e74d4ffebc9d8519a87fc4771cbb8b8abd7b876fb26d7480afee`). All
four inserted BIE bodies are byte-identical to the retained original-filter
bodies, and all four independently decoded PBMs match the retained Letter
reference planes. A byte audit confirms everything outside the BIE bodies and
their derived PS length fields is identical to the native reference stream.
The user reported a wake-up without a sheet and a timeout. The earlier
claim that zero bytes were sent is withdrawn. In the posted Python block
line 13 was sendall, so partial transmission is possible. This result
remains inconclusive.

### Letter control and job setup (2026-12-18)

The native-JBIG/original-PE control (8063f376…2c22d0ab) sent 2,104,147
bytes and printed. The user reported the same class of layout defect.
Restoring this original PE did not correct it. The two chart controls
are different jobs from Mail 161. No transmitted copy of 161 is available.

The installed queue called Dell_Original_Driver points at a modified PPD.
Using the stock Dell C1765nfw v1.085 PPD from the compressed system
resource and the installed combined PPD separately, the one-page Mail PDF
produced identical Letter rasters (SHA-256
079aa549744c35f492bb8651d93c61f9b60c049204abf900cec3cb0b0c6e97c0).
The raster preview is correctly composed. Private inputs and previews are
excluded from project artifacts.

The earlier references conflated pixel parity and device mode. The stock
x86 filter, given the same non-private Letter chart raster and stock PPD,
emitted two distinct job headers. The cupsfilter launch used BPP 1 and
JP[8:10] = 01 01. A direct offline launch using a short private temporary
directory used BPP 2 and 00 00. The PS and all four compressed streams
were identical (combined SHA-256
7b8238266889115456a9f24205dd9ea41edf676d3a20a0cc71774594afb2e183).
The three changed bytes before PE were at offsets 292, 377 and 378.
PJL metadata length affects absolute offsets.

Dell _Setup reads IsSWIFT at 0x10000511e, takes the BPP 2 branch for
zero and emits JP+8 from BarcodeMode and JP+9 from ImageEnhancement
gated by IsSWIFT. These globals start at zero. Temporary file handling
in the legacy executable makes the observed setup sensitive to the launch
environment. Avoid relying on any single unqualified original capture.
Direct stock A4 color and Letter Gray also selected BPP 2 and 00 00.
The renderer packs four two-bit samples per byte. At one bit per sample
the same row could be interpreted at twice the intended width. Physical
confirmation is required and these three fields have not been isolated
individually.

The revised RGB serializer selects the stock two-bit setup. Relative to
evidence/rgb-jbig-body-control/20261217T131930Z/native-reference.prn,
only bytes 300, 385 and 386 differ. The native Letter chart at
evidence/letter-2bit/20261218/letter-color.prn is 2,104,147 bytes,
SHA-256 8a6c9cff63e55d9b622f219fa8bd90cd2332ea9fea9dee7dda11804c5934060a.
The native PE+9 policy is unchanged. All decoded planes match Dell.
Look for five gray squares, two rows of four colored rectangles and
three 7.5-inch rules. The artwork itself extends beyond the top of the
sheet (720 + 100 > 792 pt). Ignore the upper swatch edges and title.

## December 18, 2026 — Letter Gray review

Added a 4911×6411, 600-dpi Gray path with Letter page code 4. Its staged single-page result decodes identically to the original Dell reference `evidence/letter-2bit/20261218/stock-gray.prn`. The A4 template-based interface remains A4-only. The serialized path supports both fixed geometries and rejects mismatched paper options, color spaces and page geometry. Package evidence is `evidence/native-combined-package/20261218T204154Z/`. This is offline evidence and does not establish physical Letter Gray output.

## Physical comparison update — December 29, 2026

The corrected two-bit Letter RGB chart printed with continuous horizontal
rules and separated swatches. The user reported that the stock Dell chart
looked exactly the same. Both appeared to lack magenta; the December 29
photo of the built-in Dell Color Test Page also lacked visibly distinct
magenta/red. Treat printer-side magenta delivery as the leading hypothesis,
without claiming an identified hardware defect. No renderer or serializer
changes are justified by this comparison. Repeat the color check after the
printer supply/maintenance diagnosis.
