#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline geometry/provenance audit. It does not execute the original filter.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";

const grid = "/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-lut-grid-study-kWEH1I";
const white = "/private/tmp/dell-hbpl-planes.vCL6xl/white.ras";
const out = process.argv[2] || "/private/tmp/dell-exact-grid-raster-to-screen-boundary-audit.json";
const HEADER = 1800, CUPS_WIDTH = 4769, HEIGHT = 6828, CUPS_BPL = 14307;
const PAPER_WIDTH = 5120, CALLBACK_FRAME_BYTES = 5120, SEGMENT_BYTES = 1280;
const sha = b => createHash("sha256").update(b).digest("hex");
const report = JSON.parse(readFileSync(`${grid}/report.json`));
const raster = readFileSync(report.allGrid.raster.path);
const node = report.allGrid.run.patches.find(p => p.r === 0 && p.g === 0 && p.b === 1);
if (!node || sha(raster) !== report.allGrid.raster.sha256 || raster.length !== HEADER + CUPS_BPL * HEIGHT) throw new Error("exact-grid provenance/geometry mismatch");
const raw = { x: 270, y: 216 }, at = HEADER + raw.y * CUPS_BPL + raw.x * 3;
const rawPixel = [...raster.subarray(at, at + 3)];
if (rawPixel.join() !== "0,0,16") throw new Error(`unexpected source pixel ${rawPixel}`);
const paperCalc = Math.ceil(Math.trunc(595 / 72 * 600) / 512) * 512;
if (paperCalc !== PAPER_WIDTH) throw new Error("A4 width derivation mismatch");
const whiteHeaderMatches = (() => { try { const b = readFileSync(white); return b.subarray(0, HEADER).equals(raster.subarray(0, HEADER)); } catch { return null; } })();
const callback = { segment: 0, byte: 67, contributingPostScaleSamples: [268, 269, 270, 271], targetPostScaleSample: 270, targetOutputBit: 540, outputMask: "0x08", frameBytes: CALLBACK_FRAME_BYTES, segmentBytes: SEGMENT_BYTES };
const result = {
  scope: "offline source-to-screen boundary audit; no filter execution, printer connection, queue, or production component used",
  exactGrid: {
    raster: { path: report.allGrid.raster.path, sha256: sha(raster), headerBytes: HEADER, bytes: raster.length, cups: { width: CUPS_WIDTH, height: HEIGHT, bytesPerLine: CUPS_BPL, bitsPerPixel: 24 } },
    options: report.allGrid.run.options,
    rgb0016Patch: { x: node.x, y: node.y, width: node.w, height: node.h, rawPixel, fileOffset: at, lineOffset: HEADER + raw.y * CUPS_BPL, pixelOffsetInLine: raw.x * 3 },
    independentGeometryCheck: { retainedWhiteHeaderByteIdentical: whiteHeaderMatches, note: "This confirms shared CUPS setup only; it does not observe a callback coordinate." }
  },
  provenStaticPath: {
    paperWidth: { expression: "ceil(trunc(PageSize[0]/72 * HWResolution[0])/512)*512", retainedInputs: { pageWidthPoints: 595, xDpi: 600 }, result: PAPER_WIDTH, evidence: "dlthm1z 0x100005e57..0x100005ea3; descriptor +0x1c receives this value at 0x1000069bd..0x1000069c3" },
    outputGeometry: { callbackSamplesPerLine: PAPER_WIDTH, packedSegments: 4, bytesPerSegment: SEGMENT_BYTES, decodedJbigWidth: PAPER_WIDTH * 2, evidence: "ScreenBit2ShiftCMYK packs two output bits per callback sample; filter passes 2*FWPaperWidthInPixel to JBIGCompress" },
    rawRowFeeding: { cupsRead: "cupsRasterReadPixels(raster, rowPointer, cupsBytesPerLine)", byteCount: CUPS_BPL, workerRecord: { rasterPointer: "threadState+0x1ac", rdx: "threadState+0x1cc = NULL", ecx: 1, r8d: "(workerOrdinal+3)>>2" }, evidence: "dlthm1z main row scheduling; _line_process_function call sites 0x100004464/0x10000452f" },
    noOutputScale: { predicate: "R+0x34 == 0x2710 && R+0x38 == 0x2710", retainedValues: [10000, 10000], result: "StartScaleOutput no-scale path", evidence: "dlthm1zcl.dylib 0x3313d" },
    screenPacking: callback
  },
  requestedMapping: {
    payload: "Decoded printer x=540 is segment-0 byte 67 mask 0x08 only if it is the callback output line under examination. Its four source positions in that callback line are post-scale indices 268..271; index 270 supplies mask 0x08.",
    raw: "The retained CUPS byte at raw raster (270,216) is independently verified as 00/00/10 at file offset 3092922.",
    status: "not joined: static code proves the CUPS row pointer, paper width, callback line width, and no StartScaleOutput stage. It does not prove raw RGB pixel x=270 becomes post-scale callback sample index 270, or raw row 216 becomes the callback line whose packed data is serialized as decoded row 216."
  },
  lineGroupingAndPhase: {
    observedWorkerGroupForRawOrdinal216: (216 + 3) >> 2,
    meaning: "NTDCMS compares R8D with SOURCEINF+0x1c to allocate missing white units and then increments SOURCEINF+0x1c by ECX=1. The instructions do not identify R8D as a screen y coordinate.",
    unresolved: ["live SOURCEINF+0x1c before the call", "live screen S+0 counter at ScreenBit2ShiftCMYK", "the actual callback invocation order across worker records", "the component/layout mapping from the 14,307-byte RGB row to the 5,120 callback samples"]
  },
  conclusion: {
    resolved: "The A4 job uses a 5,120-sample device line, produces 10,240 decoded pixels per plane, has no selected StartScaleOutput transform, and has a fixed packed segment/byte relation after callback input is known.",
    blocker: "The raw-to-callback coordinate cannot be recovered from static width arithmetic: the normal line allocation copies/stages a 5,120-unit line while the CUPS input is 4,769 RGB pixels / 14,307 bytes. The missing fact is the live conversion/staging index/layout at the selected callback plus S+0 for the same row.",
    safestOfflineObservation: "Use an unmodified original filter with stdout redirected locally and a Rosetta-aware debugger at the selected callback to record raw row ordinal/pointer, post-line L+0, SOURCEINF+0x1c, S+0/+4, and P[0..3] around callback sample 270. Existing LLDB/DTrace/injection routes cannot make that observation on this host."
  }
};
writeFileSync(out, JSON.stringify(result, null, 2) + "\n");
console.log(JSON.stringify({ out, raw, rawPixel, rawFileOffset: at, workerGroup: result.lineGroupingAndPhase.observedWorkerGroupForRawOrdinal216, blocker: result.conclusion.blocker }));
