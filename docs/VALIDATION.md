# Validation and remaining work

The original offline development evidence established exact decoded bitmap
parity for supported Gray and RGB profiles at A4 and Letter, 833 small/stripe
JBIG regression cases, and 56 full-size original-reference planes. Two-page A4
Gray and RGB passed offline; protected job spooling rejects unsupported
profiles, corrupted support data and truncated jobs without emitting partial
printer output. The complete original captures are retained privately, not
distributed. These are historical results, not new tests on every Mac.

Physical A4 Gray output and Letter RGB output were observed. After the original
RGB packed-sample framing was corrected to two bits per sample, a Letter chart
had acceptable line placement. The original filter's chart and the
device-generated test also lacked visibly distinct magenta. This strongly
suggests a device-side color issue, without proving its exact cause. The
project was paused rather than changing color mapping to compensate. Physical
Letter Gray, general application print output with the corrected package,
multipage printing, and all scanner modes still require fresh testing.

The page-end PE initialization policies are empirical: Gray trailing bytes
zero and RGB trailing bytes zero except PE+9=1. They are restricted to the
documented profiles; the original stack residue was not a general format
specification. Other media, resolution, screen settings, toner modes, duplex,
copies and fax are not supported. Do not bypass the runtime guards.

## Reproducible local checks

- Compile with `zsh scripts/build-native-experimental.zsh`.
- Build and inspect the local packages described in the README.
- With Node and the independent development-only JBIG decoder `jbgtopbm`
  installed, run the synthetic encoder suite:

```sh
zsh scripts/build-gray-core-harness.zsh "$PWD/.build/gray-core-harness"
DELL_NATIVE_T82_HELPER="$PWD/.build/gray-core-harness" \
  JBIG_JBGTOPBM="$(command -v jbgtopbm)" node scripts/test-clean-room-t82-minimal.mjs
```

The test produces many temporary files and can take several minutes. The
decoder is not part of the installed filter. Historical differential scripts
require the private corpus or freshly generated, authorized original-filter
references. Do not use an original filter with a hostless URI or a real printer
destination for offline tests. The previously tested original-filter URI was
`usb://offline/` with no Dell connected by USB, local stdout/stderr, and
side-channel descriptors closed. It can still enumerate USB devices.
Prefer synthetic tests and native renderers. Never run old direct socket,
scheduler, debugger or instrumentation scripts blindly.
