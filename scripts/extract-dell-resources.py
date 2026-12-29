#!/usr/bin/env python3
"""Extract only hash-pinned, locally supplied Dell runtime table data."""
import argparse
import hashlib
from pathlib import Path

def digest(data): return hashlib.sha256(data).hexdigest()

def checked(path, expected):
    data = path.read_bytes()
    if digest(data) != expected:
        raise SystemExit(f"Unsupported file revision: {path.name} ({digest(data)})")
    return data

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--lib-dir", type=Path, default=Path("/Library/Printers/Dell/lib"))
p.add_argument("--output", type=Path, default=Path(__file__).resolve().parents[1] / "Assets/Dell-C1765-Experimental-Support")
a = p.parse_args()
lut = checked(a.lib_dir / "dlthm1zlut.dat", "80d9af2bf6f0937492ff58f80bd4d5f05f729e53048726c4c854cf058bdeac03")
lib = checked(a.lib_dir / "dlthm1zcl.dylib", "6756d993c902979381d875cf92a18b1f4e1d2947d4e1c7f2422239f3068ee82b")
slices = [(0xa36e0, 576), (0xa3920, 576), (0xa3b60, 648), (0xa3df0, 648)]
files = {
  "rgb-record6.bin": (lut[0x1cce4:0x1cce4+0x4cc4], "ca6d939d623afd1c8d9253f7f5efc9e76aff9ac7d2c081a2b7da0318d1a2bb02"),
  "rgb-normal-screen-tables.bin": (b"".join(lib[o:o+n] for o,n in slices), "cbb6ae0a026af5ea7d45116de2d53318bdeeb3fa7f897b05d1c935208497e942"),
  "gray-normal-screen-black.bin": (lib[0xa3df0:0xa3df0+648], "f1b020ed82df1c9abcc96a1c64d85bcd9304811915c90b44fb04e5228539c690"),
}
for name,(data,expected) in files.items():
    if digest(data) != expected: raise SystemExit(f"Resource hash mismatch: {name}")
a.output.mkdir(parents=True, exist_ok=True)
for name,(data,expected) in files.items():
    (a.output/name).write_bytes(data)
    print(f"{name}: {len(data)} bytes, SHA-256 {expected}")
