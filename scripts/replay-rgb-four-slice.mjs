#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline, diagnostic-only literal replay of DEFRGB2CMYK's ordinary
// record-6 path for the recovered C1765 RGB profile.  It neither calls the
// Dell converter nor assigns physical toner names to its four numeric bytes.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";
import { pathToFileURL } from "node:url";

const LUT = "/Library/Printers/Dell/lib/dlthm1zlut.dat";
const RECORD6 = 0x1cce4, RECORD_BYTES = 0x4cc4;
const STRIDE = [1156, 68, 4]; // R/G/B: DEFRGB2CMYK 0xb1f3..0xb222.
const sha = b => createHash("sha256").update(b).digest("hex");
const lutBytes = readFileSync(LUT);
const record = lutBytes.subarray(RECORD6, RECORD6 + RECORD_BYTES);
if (record.length !== RECORD_BYTES) throw Error("record-6 read is truncated");

// LutTableInfo(17,1,1,1), 0x3a819..0x3a899, produces an inverse axis index
// and the six-byte support record.  Its 0x1838 table is the 16^3
// tetrahedral-weight table.  The loops below are the compact, algebraically
// equivalent construction for its only live dimensions on this profile.
function support(value, stride) {
  if (!Number.isInteger(value) || value < 0 || value > 255) throw Error(`not an input byte: ${value}`);
  return { base: (15 - (value >>> 4)) * stride, fraction: (value & 15) + 1 };
}
function orderAxes(fractions) {
  // Tie ordering changes only a zero coefficient; retain the constructor's
  // observed G/B/R ordering for full ties, then stable G/R/B for other ties.
  // The chosen order cannot change the weighted result when values tie.
  return [1, 2, 0].sort((a, b) => fractions[a] - fractions[b] || a - b);
}
export function convertOrdinaryRecord6(rgb) {
  if (!Array.isArray(rgb) || rgb.length !== 3) throw Error("RGB triple required");
  const axes = rgb.map((value, axis) => support(value, STRIDE[axis]));
  const order = orderAxes(axes.map(axis => axis.fraction));
  const values = order.map(axis => axes[axis].fraction);
  const weights = [8 * values[0], 8 * (values[1] - values[0]), 8 * (values[2] - values[1]), 8 * (16 - values[2])];
  const lower = axes[0].base + axes[1].base + axes[2].base;
  const node = [lower];
  node.push(node[0] + STRIDE[order[0]]);
  node.push(node[1] + STRIDE[order[1]]);
  node.push(node[2] + STRIDE[order[2]]);
  const output = [0, 0, 0, 0];
  for (let lane = 0; lane !== 4; ++lane) {
    let total = 0;
    for (let corner = 0; corner !== 4; ++corner) total += weights[corner] * record[node[corner] + lane];
    output[lane] = total >>> 7; // DEFRGB2CMYK 0xb36e..0xb3b1.
  }
  return { output, axes, order, weights, node };
}

// The outer branches are copied from DEFRGB2CMYK 0xb19c..0xb1e1 and
// 0xb3bb..0xb3fd.  Status is explicit: callers must not silently treat a
// different live status map as equivalent.  The profile comparison has direct
// slice evidence for status&3==1 at its black nodes (record-6 endpoint).
export function convertRecord6Profile(rgb, status) {
  if (!Number.isInteger(status) || status < 0 || status > 255) throw Error(`not a status byte: ${status}`);
  if (rgb[0] === 255 && rgb[1] === 255 && rgb[2] === 255)
    return { output:[0,0,0,0], branch:"all-white", ordinary:null };
  if (rgb[0] === 0 && rgb[1] === 0 && rgb[2] === 0) {
    const offset = (status & 3) === 1 ? RECORD_BYTES - 4 : RECORD_BYTES; // record-6/+0x30 or record-3/+0x34
    if (RECORD6 + offset + 4 > lutBytes.length) throw Error("paired record-3 endpoint unavailable");
    return { output:Array.from(lutBytes.subarray(RECORD6 + offset, RECORD6 + offset + 4)), branch:(status & 3) === 1 ? "zero-record6-endpoint" : "zero-record3-endpoint", ordinary:null };
  }
  const ordinary = convertOrdinaryRecord6(rgb);
  return { output:ordinary.output, branch:"ordinary-record6", ordinary };
}

function usage() {
  throw Error("usage: replay-rgb-four-slice.mjs R G B [OUTPUT.json]");
}
if (process.argv[1] && pathToFileURL(process.argv[1]).href === import.meta.url) {
  const args = process.argv.slice(2);
  if (args.length !== 3 && args.length !== 4) usage();
  const rgb = args.slice(0, 3).map(v => Number(v));
  const result = {
    scope: "offline diagnostic ordinary record-6 converter only; no Dell converter call, no screening, no printer path",
    profile: "RGB/A4/600dpi/Standard/Auto/TonerMode=False; HTMethod=0x44; numeric lanes only",
    record6: { path: LUT, offset: RECORD6, bytes: RECORD_BYTES, sha256: sha(record) },
    input: { rgb },
    result: convertRecord6Profile(rgb, 1),
    instructionEvidence: {
      support: "LutTableInfo 0x3a819..0x3a899",
      axes: "DEFRGB2CMYK 0xb1e7..0xb222",
      weightedLoads: "DEFRGB2CMYK 0xb234..0xb36a",
      packing: "DEFRGB2CMYK 0xb36e..0xb3b1"
    }
  };
  const text = JSON.stringify(result, null, 2) + "\n";
  if (args[3]) writeFileSync(args[3], text); else process.stdout.write(text);
}
