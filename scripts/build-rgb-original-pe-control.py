#!/usr/bin/env python3
"""Build a one-off PE isolation control; never use its captured PE as policy."""
from __future__ import annotations

import hashlib
import json
import sys
from pathlib import Path

PS = b"\x1bPS<"
PE = b"\x1bPE<"
EOJ = b"\x1b%-12345X@PJL EOJ\r\n"
LENGTH_OFFSETS = (26, 30, 34, 38)


def parse_one_page(path: Path) -> dict:
    data = path.read_bytes()
    ps_at = data.find(PS)
    pe_at = data.find(PE)
    if ps_at < 0 or pe_at < 0 or data.find(PS, ps_at + 1) >= 0 or data.find(PE, pe_at + 1) >= 0:
        raise ValueError(f"{path}: expected exactly one PS and one PE record")
    if data[-len(EOJ) :] != EOJ or pe_at + 64 > len(data) - len(EOJ):
        raise ValueError(f"{path}: malformed PE/EOJ suffix")
    lengths = [data[ps_at + o] | data[ps_at + o + 1] << 8 | data[ps_at + o + 2] << 16 for o in LENGTH_OFFSETS]
    total = int.from_bytes(data[ps_at + 16 : ps_at + 20], "little")
    if sum(lengths) != total or ps_at + 64 + total != pe_at:
        raise ValueError(f"{path}: PS lengths do not delimit the four JBIG bodies")
    return {"data": data, "ps_at": ps_at, "pe_at": pe_at, "lengths": lengths}


def main() -> int:
    if len(sys.argv) != 4:
        raise SystemExit("usage: build-rgb-original-pe-control.py ORIGINAL.prn NATIVE.prn OUTPUT.prn")
    original_path, native_path, output_path = map(Path, sys.argv[1:])
    original = parse_one_page(original_path)
    native = parse_one_page(native_path)
    if original["ps_at"] != native["ps_at"]:
        raise ValueError("PJL/JP prefix lengths differ; refusing an ambiguous splice")
    original_ps = bytearray(original["data"][original["ps_at"] : original["ps_at"] + 64])
    native_ps = bytearray(native["data"][native["ps_at"] : native["ps_at"] + 64])
    for offset, width in ((16, 4), (26, 3), (30, 3), (34, 3), (38, 3)):
        original_ps[offset : offset + width] = bytes(width)
        native_ps[offset : offset + width] = bytes(width)
    if original_ps != native_ps:
        raise ValueError("non-length PS fields differ; refusing to build control")
    candidate = native["data"][: native["pe_at"]] + original["data"][original["pe_at"] : original["pe_at"] + 64] + native["data"][native["pe_at"] + 64 :]
    if output_path.exists():
        raise FileExistsError(f"refusing to overwrite {output_path}")
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_bytes(candidate)
    original_pe = original["data"][original["pe_at"] : original["pe_at"] + 64]
    report = {
        "control": "native stream with only this capture's original-filter PE record substituted",
        "warning": "PE bytes 6..63 include uninitialized original-filter stack data; diagnostic one-off only, not a serializer rule",
        "original_filter_stream": str(original_path),
        "native_stream": str(native_path),
        "candidate": str(output_path),
        "candidate_bytes": len(candidate),
        "candidate_sha256": hashlib.sha256(candidate).hexdigest(),
        "original_PE_sha256": hashlib.sha256(original_pe).hexdigest(),
        "native_PE_sha256": hashlib.sha256(native["data"][native["pe_at"] : native["pe_at"] + 64]).hexdigest(),
        "native_BIE_bodies_preserved": True,
        "all_non_PE_bytes_preserved_from_native": True,
        "physical_tested": False,
    }
    print(json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
