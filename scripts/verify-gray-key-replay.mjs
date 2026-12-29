#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline-only validator for the tagged Gray ScreenBit2ShiftKey replay file.
// It never invokes a filter, queue, backend, or network endpoint.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";

const [recordsPath, pbmPath, rasterPath, outputPath] = process.argv.slice(2);
if (!recordsPath || !pbmPath || !rasterPath || !outputPath) {
  throw new Error("usage: verify-gray-key-replay.mjs RECORDS PBM RASTER OUTPUT");
}

const WIDTH = 10240, HEIGHT = 6828, BPL = 1280, RECORD_BYTES = 32, MAGIC = 0x50524b47;
const RASTER_HEADER = 1800, RASTER_WIDTH = 4769, RASTER_BPL = 4769;
const sha256 = bytes => createHash("sha256").update(bytes).digest("hex");
const die = message => { throw new Error(message); };

function parsePbm(data) {
  let at = 0;
  const token = () => {
    while (at < data.length) {
      while (at < data.length && data[at] <= 0x20) ++at;
      if (data[at] !== 0x23) break;
      while (at < data.length && data[at++] !== 0x0a) {}
    }
    const start = at;
    while (at < data.length && data[at] > 0x20) ++at;
    return data.subarray(start, at).toString("ascii");
  };
  if (token() !== "P4" || Number(token()) !== WIDTH || Number(token()) !== HEIGHT) die("unexpected PBM header");
  // After the final binary-PBM token, consume only its delimiter.  Scanning
  // arbitrary whitespace here would corrupt a valid leading pixel byte such
  // as 0x00 or 0x0a.
  if (data[at] === 0x0d && data[at + 1] === 0x0a) at += 2;
  else if (data[at] <= 0x20) ++at;
  const pixels = data.subarray(at);
  if (pixels.length !== BPL * HEIGHT) die(`unexpected PBM pixels: ${pixels.length}`);
  return pixels;
}

const records = readFileSync(recordsPath);
const expectedLength = HEIGHT * (RECORD_BYTES + BPL);
if (records.length !== expectedLength) die(`record length ${records.length}, expected ${expectedLength}`);
const rows = Array(HEIGHT);
const coverage = { sources: [0, 0, 0, 0], duplicateRows: 0, badCounters: 0, duplicateInvocations: 0 };
const invocationIds = new Set();
for (let at = 0; at < records.length; at += RECORD_BYTES + BPL) {
  if (records.readUInt32LE(at) !== MAGIC) die(`bad record magic at ${at}`);
  const source = records.readUInt32LE(at + 4), call = records.readUInt32LE(at + 8);
  const counter = records.readUInt32LE(at + 12), bytes = records.readUInt32LE(at + 16);
  const invocation = records.readBigUInt64LE(at + 24);
  if (source > 3 || bytes !== BPL) die(`invalid record at ${at}: source=${source} bytes=${bytes}`);
  const row = 4 * call + source;
  if (counter !== row) ++coverage.badCounters;
  if (invocationIds.has(invocation.toString())) ++coverage.duplicateInvocations;
  invocationIds.add(invocation.toString());
  if (row >= HEIGHT) die(`row out of range: ${row}`);
  if (rows[row]) ++coverage.duplicateRows;
  else { rows[row] = records.subarray(at + RECORD_BYTES, at + RECORD_BYTES + BPL); ++coverage.sources[source]; }
}
const missingRows = [];
for (let row = 0; row < HEIGHT; ++row) if (!rows[row]) missingRows.push(row);
if (coverage.duplicateRows || coverage.badCounters || coverage.duplicateInvocations || missingRows.length) {
  die(`coverage failure duplicates=${coverage.duplicateRows} counters=${coverage.badCounters} invocationIds=${coverage.duplicateInvocations} missing=${missingRows.length}`);
}
const replay = Buffer.concat(rows);
const original = parsePbm(readFileSync(pbmPath));
const raster = readFileSync(rasterPath);
if (raster.length !== RASTER_HEADER + RASTER_BPL * HEIGHT) die("unexpected retained raster geometry");
let first = null, differingBytes = 0;
for (let i = 0; i < original.length; ++i) if (original[i] !== replay[i]) {
  ++differingBytes;
  if (!first) {
    const xor = original[i] ^ replay[i];
    let bit = 0; while ((xor & (0x80 >>> bit)) === 0) ++bit;
    const row = Math.floor(i / BPL), byte = i % BPL, column = byte * 8 + bit;
    const callbackSample = Math.floor(column / 2);
    const inputTone = callbackSample < RASTER_WIDTH ? raster[RASTER_HEADER + row * RASTER_BPL + callbackSample] : 255;
    first = { row, column, byte, bit, callbackSample, inputTone, replayByte: replay[i], originalByte: original[i] };
  }
}
writeFileSync(outputPath, replay);
const result = {
  scope: "offline tagged callback replay validator; no filter/backend/network/printer operation",
  geometry: { width: WIDTH, height: HEIGHT, bytesPerRow: BPL },
  coverage: { records: HEIGHT, rows: HEIGHT, sources: coverage.sources, duplicateRows: coverage.duplicateRows, missingRows: missingRows.length, counterMismatches: coverage.badCounters, duplicateInvocationIds: coverage.duplicateInvocations, rowRule: "row = 4*call + source; records are explicitly sorted by row, never append order" },
  replay: { path: outputPath, sha256: sha256(replay), bytes: replay.length },
  original: { path: pbmPath, sha256: sha256(original), bytes: original.length },
  comparison: { equal: differingBytes === 0, differingBytes, firstMismatch: first },
  mappingIfMismatch: "decoded column maps to callback sample floor(column/2); samples 0..4768 map to retained CUPS Gray row bytes, and samples 4769..5119 are proven white padding"
};
console.log(JSON.stringify(result, null, 2));
