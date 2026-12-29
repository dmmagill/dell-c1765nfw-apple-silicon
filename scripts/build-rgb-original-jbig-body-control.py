#!/usr/bin/env python3
"""Build a review-only stream with original JBIG bodies and native envelope."""
from __future__ import annotations

import hashlib
import json
import sys
from pathlib import Path

PS = b"\x1bPS<"
PE = b"\x1bPE<"
EOJ = b"\x1b%-12345X@PJL EOJ\r\n"
BIH_SIZE = 20
LENGTH_OFFSETS = (26, 30, 34, 38)


def u24le(data: bytes, offset: int) -> int:
    return data[offset] | data[offset + 1] << 8 | data[offset + 2] << 16


def put24le(data: bytearray, offset: int, value: int) -> None:
    if not 0 <= value <= 0xFFFFFF:
        raise ValueError(f"JBIG length does not fit PS field: {value}")
    data[offset : offset + 3] = value.to_bytes(3, "little")


def parse_one_page(path: Path) -> dict:
    data = path.read_bytes()
    ps_at = data.find(PS)
    pe_at = data.find(PE)
    if ps_at < 0 or pe_at < 0 or data.find(PS, ps_at + 1) >= 0 or data.find(PE, pe_at + 1) >= 0:
        raise ValueError(f"{path}: expected exactly one PS and one PE record")
    if pe_at < ps_at + 64 or data[pe_at : pe_at + 4] != PE:
        raise ValueError(f"{path}: malformed page-record order")
    lengths = [u24le(data, ps_at + off) for off in LENGTH_OFFSETS]
    total = int.from_bytes(data[ps_at + 16 : ps_at + 20], "little")
    if sum(lengths) != total or ps_at + 64 + total != pe_at:
        raise ValueError(f"{path}: PS lengths do not delimit the four JBIG bodies")
    if data[-len(EOJ) :] != EOJ:
        raise ValueError(f"{path}: expected PJL EOJ trailer")
    bodies = []
    cursor = ps_at + 64
    for length in lengths:
        body = data[cursor : cursor + length]
        if len(body) != length or length < BIH_SIZE:
            raise ValueError(f"{path}: truncated/short JBIG body")
        bodies.append(body)
        cursor += length
    return {"data": data, "ps_at": ps_at, "pe_at": pe_at, "lengths": lengths, "total": total, "bodies": bodies}


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def main() -> int:
    if len(sys.argv) != 4:
        raise SystemExit("usage: build-rgb-original-jbig-body-control.py ORIGINAL.prn NATIVE.prn OUTPUT.prn")
    original_path, native_path, output_path = map(Path, sys.argv[1:])
    original = parse_one_page(original_path)
    native = parse_one_page(native_path)

    if original["ps_at"] != native["ps_at"]:
        raise ValueError("PJL/JP prefix lengths differ; refusing an ambiguous splice")
    original_ps = bytearray(original["data"][original["ps_at"] : original["ps_at"] + 64])
    native_ps = bytearray(native["data"][native["ps_at"] : native["ps_at"] + 64])
    for offset in (16, 26, 30, 34, 38):
        for index in range(offset, offset + (4 if offset == 16 else 3)):
            original_ps[index] = 0
            native_ps[index] = 0
    if original_ps != native_ps:
        raise ValueError("non-length PS fields differ; refusing to build control")
    for index, (source, target) in enumerate(zip(original["bodies"], native["bodies"])):
        if source[:BIH_SIZE] != target[:BIH_SIZE]:
            raise ValueError(f"plane {index}: JBIG BIH differs; refusing to splice")

    page = bytearray(native["data"][native["ps_at"] : native["ps_at"] + 64])
    total = sum(map(len, original["bodies"]))
    page[16:20] = total.to_bytes(4, "little")
    for offset, body in zip(LENGTH_OFFSETS, original["bodies"]):
        put24le(page, offset, len(body))
    candidate = (
        native["data"][: native["ps_at"]]
        + bytes(page)
        + b"".join(original["bodies"])
        + native["data"][native["pe_at"] :]
    )
    if output_path.exists():
        raise FileExistsError(f"refusing to overwrite {output_path}")
    output_path.parent.mkdir(parents=True, exist_ok=True)
    output_path.write_bytes(candidate)

    report = {
        "control": "native PJL/JP/PS/PE/trailer with original-filter JBIG bodies",
        "original_filter_stream": str(original_path),
        "native_stream": str(native_path),
        "candidate": str(output_path),
        "candidate_bytes": len(candidate),
        "candidate_sha256": sha256(candidate),
        "original_body_lengths": original["lengths"],
        "native_body_lengths": native["lengths"],
        "BIH_equal_by_plane": [True] * 4,
        "only_substituted_fields": ["four JBIG bodies", "PS total BIE length", "four PS per-plane BIE lengths"],
        "native_PE_preserved": True,
    }
    print(json.dumps(report, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
