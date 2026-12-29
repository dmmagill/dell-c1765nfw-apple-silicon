# Dell C1765 fixed-profile renderer resources

These compact binary tables are a snapshot of the source material used to
recover the supported 600 dpi Standard/Auto, toner-save-off paths. They are
not complete ICC profiles or a complete Dell driver replacement.

Source files on the reference Mac:

- `/Library/Printers/Dell/lib/dlthm1zlut.dat`, SHA-256
  `80d9af2bf6f0937492ff58f80bd4d5f05f729e53048726c4c854cf058bdeac03`.
- `/Library/Printers/Dell/lib/dlthm1zcl.dylib`, SHA-256
  `6756d993c902979381d875cf92a18b1f4e1d2947d4e1c7f2422239f3068ee82b`.

Extracted data:

- `rgb-record6.bin`: LUT offset `0x1cce4`, length `0x4cc4`.
- `rgb-normal-screen-tables.bin`: four consecutive static table slices from
  the original library at `(0xa36e0, 576)`, `(0xa3920, 576)`,
  `(0xa3b60, 648)`, and `(0xa3df0, 648)`; total length 2,448 bytes.
- `gray-normal-screen-black.bin`: the 648-byte compiled `NormalScreenBlack`
  array at `0xa3df0`.

Pinned asset hashes:

- `rgb-record6.bin`: `ca6d939d623afd1c8d9253f7f5efc9e76aff9ac7d2c081a2b7da0318d1a2bb02`.
- `rgb-normal-screen-tables.bin`: `cbb6ae0a026af5ea7d45116de2d53318bdeeb3fa7f897b05d1c935208497e942`.
- `gray-normal-screen-black.bin`: `f1b020ed82df1c9abcc96a1c64d85bcd9304811915c90b44fb04e5228539c690`.

The ARM64 filters validate exact resource sizes and fail closed if a file is
missing or truncated. Release packaging must also pin and verify the hashes of
the three binary files. The resources are used only for the fixed profiles
documented in `DRIVER_COMPLETION_PLAN.md`.

Public source distribution omits these vendor-derived binary files. To generate
them from your own matching local Dell files, run
`python3 scripts/extract-dell-resources.py` from the repository root.
