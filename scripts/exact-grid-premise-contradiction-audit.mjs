#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline only. This separates directly observed exact-grid facts from the
// runtime premises required to replay the original screen callback. It does
// not fit values, invoke a filter, or open a device.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";

const grid = "/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-lut-grid-study-kWEH1I";
const libPath = "/Library/Printers/Dell/lib/dlthm1zcl.dylib";
const out = process.argv[2] || "/private/tmp/dell-exact-grid-premise-contradiction-audit.json";
const HEADER = 1800, SOURCE_BPL = 14307, PBM_BPL = 1280;
const sha = b => createHash("sha256").update(b).digest("hex");
function p4(path) {
  const b = readFileSync(path); let o = 0;
  const word = () => { while (b[o] <= 32) o++; const s = o; while (b[o] > 32) o++; return b.subarray(s, o).toString(); };
  if (word() !== "P4" || +word() !== 10240 || +word() !== 6828 || b[o] > 32) throw new Error(`bad P4 ${path}`);
  return b.subarray(o + 1);
}
function bit(row, x) { return (row[x >> 3] >> (7 - (x & 7))) & 1; }

const report = JSON.parse(readFileSync(`${grid}/report.json`));
const node = report.allGrid.run.patches.find(p => p.r === 0 && p.g === 0 && p.b === 1);
if (!node) throw new Error("RGB 0/0/16 node missing");
const raster = readFileSync(report.allGrid.raster.path), lib = readFileSync(libPath);
if (sha(raster) !== report.allGrid.raster.sha256) throw new Error("raster hash mismatch");
const sourceRgb = [];
for (let y = node.y; y < node.y + node.h; y++) for (let x = node.x; x < node.x + node.w; x++) {
  const at = HEADER + y * SOURCE_BPL + x * 3;
  const rgb = [...raster.subarray(at, at + 3)];
  if (rgb[0] !== 0 || rgb[1] !== 0 || rgb[2] !== 16) sourceRgb.push({ x, y, rgb });
}
const planes = [0, 1, 2, 3].map(q => p4(`${grid}/record6-grid-standard-auto-false-${q}.pbm`));
const targetPrinter = { x: 540, y: 216 }, payloadPlaneForSegment = [2, 1, 0, 3];
const decodedBits = payloadPlaneForSegment.map(p => bit(planes[p].subarray(targetPrinter.y * PBM_BPL), targetPrinter.x));
const normal = [[0xa36e0, 96, 6], [0xa3920, 96, 6], [0xa3b60, 108, 6], [0xa3df0, 108, 6]].map(([base, width, height], q) => ({
  numericSegment: q, base: `0x${base.toString(16)}`, width, height,
  firstThree: [...lib.subarray(base, base + 3)], sha256: sha(lib.subarray(base, base + width * height))
}));
const result = {
  scope: "offline contradiction audit; no filter process, printer connection, queue, or production component used",
  provenance: {
    raster: { path: report.allGrid.raster.path, sha256: sha(raster), bytes: raster.length },
    originalOutput: { path: report.allGrid.run.prn, sha256: report.allGrid.run.prnSha256 },
    options: report.allGrid.run.options,
    patch: { rgb: node.rgb, x: node.x, y: node.y, width: node.w, height: node.h, checkedPixels: node.w * node.h, differingSourcePixels: sourceRgb },
    decodedTarget: { printer: targetPrinter, numericSegmentToPayloadPlane: payloadPlaneForSegment, assertedBits: decodedBits }
  },
  premises: [
    {
      id: 1, title: "Constant source RGB and exact source-to-output coordinate mapping", status: "mixed: source content proven; callback/output coordinate mapping unsupported",
      independentEvidence: [
        `SHA-256 verifies the retained raster; direct scan of all ${node.w * node.h} source pixels at (${node.x},${node.y}) found ${sourceRgb.length} values other than 00/00/10.`,
        "The chart record describes this source patch as 54x54 and the decoded plane is directly parsed as 10240x6828.",
        "ScreenBit2ShiftCMYK statically packs four callback samples into one byte and the decoded PBM is MSB-first, but no retained run records which post-scale callback sample index corresponds to raw raster x=270 or its first callback line."
      ],
      conclusion: "The raster is constant RGB 0/0/16. The replay's raw-source x=270 -> callback x=270 -> decoded printer x=540 relation is not a captured runtime fact; post-scale geometry/indexing remains unobserved."
    },
    {
      id: 2, title: "Exact-grid callback and compiled Normal-table selection", status: "proven for static setup; runtime dispatch itself unobserved",
      independentEvidence: [
        "Recorded PPD options are RGB/A4/Standard/Auto/TonerMode=False and the grid header matches the retained white setup header.",
        "The recovered descriptor branch is HTMethod=0x44, input/output 2/4, R+0x75=0, R+0x2c=3 and L+0x0c=4; StartScreen's nonzero branch registers ScreenBit2ShiftCMYK and Normal compiled descriptors.",
        "No retained artifact contains the original process's dynamic R+0x140 dispatch pointer at the time the target patch is fed."
      ],
      conclusion: "There is no contrary evidence for the selected static branch. It cannot by itself establish that no later dispatch or scale stage changes the live callback path."
    },
    {
      id: 3, title: "Table bytes, index progression, comparisons, and masks", status: "mixed: bytes/instructions proven; phase and coordinate application inferred",
      independentEvidence: [
        `The four compiled table payloads read directly from the original library have bases/dimensions/hashes ${normal.map(x => `${x.base}/${x.width}x${x.height}/${x.sha256.slice(0,12)}`).join("; ")}.`,
        "Static instructions establish 3-byte threshold groups, the four mask pairs, addb accumulation, per-line x reset, and counter increment by S+4.",
        "The replay's counter=raw raster y, initial S+0, and threshold start position are not captured from the original runtime; therefore its exact table row/column at RGB 0/0/16 is an inference, not an independent fact."
      ],
      conclusion: "No table transcription conflict was found. The fixed phase/counter premise required for the inverse audit is unsupported."
    },
    {
      id: 4, title: "Decoded payload bits route from the callback segment", status: "proven for the selected segment route",
      independentEvidence: [
        "The q0 callback store targets segment 0; dlthm1z copies that segment literally to one_bitbuffC; JBIGCompress uses ID 1; serialized ID 1 is payload plane 2.",
        "Decoded PBM is asserted-bit, MSB-first with a 1280-byte row stride; the direct parser reads the retained plane-2 target bit as 1."
      ],
      conclusion: "No segment swap, downstream polarity conversion, or row-stride discrepancy has been found in this route. This premise is not the first contradiction."
    },
    {
      id: 5, title: "Support-probe samples [148,119,64,199] apply to the live exact pixels", status: "inferred, not proven",
      independentEvidence: [
        "The isolated x86_64 helper loads the original record-6 and paired record-3 ranges and calls the original DEFRGB2CMYK ordinary path with RGB 00/00/10, yielding [148,119,64,199].",
        "Buffer2LineCMYK statically deinterleaves R+0x88 lane q into P[q][i] without a lane swap.",
        "The helper reconstructs its own source/status/state object; no original-filter runtime capture proves that the live source record and the post-scale callback sample at the compared coordinate are that helper's invocation."
      ],
      conclusion: "These are reproducible library-call results, but their application to the live callback sample is unsupported rather than an observation of it."
    }
  ],
  contradiction: {
    measured: "No constant per-segment vector can reproduce the 702 unambiguous interior bytes of the RGB 0/0/16 patch under the replayed callback state.",
    earliestUnsupportedPremise: "Premise 1's raw-raster-to-post-scale-callback coordinate relation. Premise 3's live counter/threshold origin and premise 5's live-sample applicability remain co-dependent downstream consequences.",
    notClaimed: "The result does not contradict the source RGB contents, static table bytes, or segment-to-payload routing, and it does not identify a live sample value.",
    smallestSafeExperiment: "An unmodified original-filter stdout-to-local-file run observed by a Rosetta-aware debugger at the selected screen callback: record R+0x140 target, post-scale L+0, S+0/+4/+0x10/+0x18/+0x20..+0x27, source index, and P[0..3] for one RGB 0/0/16 row. This would distinguish coordinate/state/sample alternatives without patching or network I/O.",
    currentBlocker: "This host's LLDB x86_64 target exits with lost connection; DTrace is SIP-denied; hardened-runtime injection cannot hook the internal library instruction. No safe live observation is presently available."
  }
};
writeFileSync(out, JSON.stringify(result, null, 2) + "\n");
console.log(JSON.stringify({ out, sourceDifferingPixels: sourceRgb.length, decodedBits, earliestUnsupportedPremise: result.contradiction.earliestUnsupportedPremise }));
