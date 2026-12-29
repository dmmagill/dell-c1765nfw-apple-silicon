# PAPPL Gray proof-of-concept assessment (uninstalled)

## Host prerequisite result

The local prerequisite probe is deliberately read-only: it opens no listener,
advertises nothing, starts no IPP service, and does not inspect or alter CUPS
queues.  On 2026-12-16 this host has neither a discoverable `pappl.pc` nor
PAPPL headers/library in the standard Homebrew or `/usr/local` locations.
`zsh app/scripts/check-pappl-local-poc.zsh` therefore exits `77` with
`PAPPL_UNAVAILABLE`.

Consequently, an actual PAPPL application cannot be compiled or run here
without adding a new dependency.  Adding it would be an installation outside
this proof-of-concept's authorization, so no IPP listener, temporary printer,
or capture file was created.

## Smallest renderer boundary

The renderer must not take CUPS filter arguments, read `stdin`, or write
`stdout` as its stable boundary.  It needs a fixed-profile request, a
row-reader, and a byte sink:

```c
typedef ssize_t (*dell_read_row_fn)(void *context, uint8_t *row, size_t bytes);
typedef int (*dell_write_fn)(void *context, const uint8_t *data, size_t bytes);

typedef struct {
  unsigned width, height, bytes_per_line;
  unsigned bits_per_color, bits_per_pixel, num_colors;
  unsigned xdpi, ydpi;
  enum { DELL_GRAY_STANDARD_AUTO_FALSE } profile;
} dell_raster_profile_t;

int dell_gray_fixed_raster_to_hbpl(const dell_raster_profile_t *profile,
    dell_read_row_fn read_row, void *read_context,
    dell_write_fn write_bytes, void *write_context);
```

For the currently validated Gray profile the only accepted values are A4,
4769x6828, 4769 bytes/row, one 8-bit component, 600x600 dpi, `Standard`,
`Auto`, and `TonerMode=False`.  Every other profile must return failure before
the sink receives bytes.  A PAPPL adapter would decode the job's raster into
that row callback and make the sink append to a new local capture file only;
it must not open a Dell or CUPS backend URI.

## Current code and changes still required

`Sources/DellCUPSGrayExperimentalFilter/gray_renderer.c` now contains the
proven row-to-K implementation and the shared native T.82 encoder's stable
`dell_t82_encode_10240` interface. Its template-free fixed-Gray serializer is
validated only against the retained printer-accepted all-zero-PE policy; the
installed CUPS adapter deliberately remains on its retained-template path.
The remaining PAPPL work is adapter work: map a PAPPL raster header and rows
to the fixed core interface, and decide whether the narrow empirical envelope
policy is appropriate for that separate integration.

`Sources/DellCUPSRGBExperimentalFilter/main.c` has the analogous CUPS filter
coupling but already uses a template-free native serializer.  Its native
envelope policy is still explicitly empirical for its fixed A4/Letter RGB
profile, so that policy is not a general PAPPL device contract.

The existing decode and byte-for-byte pixel comparisons remain the validation
oracle after this refactor: feed a retained fixed-profile raster through the
adapter, capture HBPL locally, decode it only in development, and require its
K bitmap to equal the retained Gray reference.  This PoC does not claim that
test because PAPPL is unavailable on this host.

## Replacement assessment

PAPPL is a plausible future integration layer once a pinned PAPPL version is
made an explicit project dependency. It is not presently a replacement for
the PPD-based experimental integration because there is no local PAPPL
build/runtime and the envelope policy remains narrow empirical evidence. The
existing installed Gray filter, experimental RGB filter/package, production
filter, and all queues remain unchanged.
