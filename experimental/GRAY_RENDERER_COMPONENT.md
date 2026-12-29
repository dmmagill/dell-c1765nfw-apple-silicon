# Fixed-profile Gray renderer extraction

## Scope and dependency inventory

`Sources/DellCUPSGrayExperimentalFilter/gray_renderer.c` is the extracted
native renderer.  It has no CUPS, IPP, queue, socket, process-launch, or
temporary-file API dependency.  It accepts rows through a callback and writes
the complete HBPL stream through a callback only after every input row,
resource check, screen operation, and JBIG encoding step has succeeded.

The current CUPS adapter (`main.c`) retains the dependencies that belong at
the CUPS boundary:

| Dependency | Owner | Status |
| --- | --- | --- |
| CUPS Raster open/header/read | adapter | Required only to turn CUPS Raster into rows; validates the fixed profile before core output. |
| CUPS filter option parsing | adapter | Required to preserve `Gray/A4/600dpi/Standard/Auto/TonerMode=False` fail-closed behavior. |
| Screen table, 648 bytes | adapter loads; core consumes bytes | Required recovered `NormalScreenBlack` data. |
| One-plane envelope template | adapter loads; core consumes bytes | Required retained framing; still a material non-portable Gray dependency. |
| Native T.82 encoder | core | `dell_t82_encode_10240`, already native and shared. |
| Temporary bitmap | neither after extraction | The former adapter used `cupsTempFd`; the core now holds the 8,739,840-byte packed K bitmap privately and does not create a file. |
| PE policy | core | Existing narrow policy: preserve bytes 0–5, zero bytes 6–63. It remains experimental, not a recovered general rule. |

No PPD, package script, installed filter, support file, queue, or production
source was changed by this extraction.

## Stable interface

```c
int dell_gray_fixed_raster_to_hbpl(
    const dell_gray_raster_profile_t *profile,
    const dell_gray_renderer_resources_t *resources,
    dell_gray_read_row_fn read_row, void *read_context,
    dell_gray_write_fn write_bytes, void *write_context);
```

The renderer accepts only 4769x6828, 4769 bytes/row, 8-bit/8-bit,
one-component, 600x600-dpi Gray.  `resources` supplies exactly the 648-byte
screen table and the retained envelope bytes; both remain caller-owned for the
whole call.  Any mismatch, short row, invalid resource, or encoder failure
returns zero before invoking the output sink.

A future PAPPL front end needs only to validate its incoming raster to that
profile, provide `read_row`, load the same two read-only resources, and make
`write_bytes` append to its intended local/device destination.  It must retain
the current fail-closed profile gate; PAPPL itself is not a dependency of this
component.

## Offline equivalence check

The retained CUPS Gray raster `/private/tmp/dell-gray-cups-test.ras`
(SHA-256 `8a77a286ddbc981f93b322c668c362a16c71a82d16159d0bafec66af3391ac52`)
was run once through the pre-extraction executable and once through the
adapter/core split.  Both outputs, and the retained local loopback capture,
were byte-identical at 537,787 bytes with SHA-256
`4bf152ee1bfd0b18d549b40a1072866d19f8fa3a3d3a400505f2f57b3c4819cc`.
This preserves the previously independently decoded K bitmap evidence.  An
`ImageType=Photo` control returned status 1 and wrote zero stdout bytes.

The component is therefore a stable input/output boundary for the validated
profile, but not yet a template-free PAPPL replacement: Gray framing still
depends on the retained template and its experimentally bounded PE policy.

## Standalone ARM64 harness

`scripts/gray-core-harness.c` and `scripts/build-gray-core-harness.zsh` build
an uninstalled ARM64 executable from only `gray_renderer.c` and
`native_t82.c`.  It uses a row source over the retained fixed-layout CUPS
Raster fixture (the known 1,800-byte header followed by exactly 6,828 rows of
4,769 bytes); it does not parse the CUPS header and does not link `libcups` or
the CUPS adapter.  The test writes only a new local file sink.

The harness output was byte-identical to the retained reference (537,787
bytes, SHA-256 `4bf152ee1bfd0b18d549b40a1072866d19f8fa3a3d3a400505f2f57b3c4819cc`).
`otool -L` lists only `/usr/lib/libSystem.B.dylib`, confirming no CUPS
dependency.  Thus the core has no remaining CUPS type/function boundary.  The
smallest future-front-end change is not in the core: a PAPPL adapter must map
its validated raster header to `dell_gray_raster_profile_t` and provide its
own `read_row`; the retained-template envelope remains the separate portability
blocker.

## Template-free fixed-Gray harness envelope

The standalone harness now calls
`dell_gray_fixed_raster_to_hbpl_serialized`, which does **not** open an HBPL
reference/template. The serializer is limited to the validated A4 Gray
profile and writes only fields the retained fixed-profile capture establishes:
fixed PJL commands, caller-supplied HOST/USER/DOCU/OWNR metadata, the 64-byte
JP literal, PS width `5120`, height `6828`, packed-K size at PS+12
(`1280*6828`), generated JBIG length at PS+16/+38, Gray page/mode and 600-dpi
bytes, zero fixed PS remainder, and the EOJ literal.

The original Gray captures are not a deterministic PE definition: repeated
original-filter runs changed only bytes within PE+6..63, consistent with the
documented unresolved residue. The selected PE record is therefore not
derived from those bytes: it is the already retained, end-to-end
printer-accepted experimental Gray policy—six-byte prefix followed by zeroes—
whose loopback capture is `4bf152ee…819cc`. No captured residue is copied.

With retained metadata supplied explicitly for comparison, the template-free
harness generated a complete stream byte-for-byte equal to that capture
(537,787 bytes; SHA-256
`4bf152ee1bfd0b18d549b40a1072866d19f8fa3a3d3a400505f2f57b3c4819cc`).
Development-only `jbgtopbm` decoding then found byte-for-byte equal K pixels.
This is narrow empirical framing validation for the exact profile, not a
recovered or general PE rule. The CUPS adapter remains on its template path;
only the standalone harness uses the new serializer.
