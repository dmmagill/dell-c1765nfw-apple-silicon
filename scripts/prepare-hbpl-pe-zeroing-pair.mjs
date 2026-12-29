#!/usr/bin/env node
// OFFLINE REVIEW TOOL ONLY. It never opens a network socket, CUPS backend, or printer.
// Produces an exact baseline copy and a PE-only zeroing experiment from one retained stream.

import { createHash } from "node:crypto";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, resolve } from "node:path";

const peMagic = Buffer.from([0x1b, 0x50, 0x45, 0x3c]);
const psMagic = Buffer.from([0x1b, 0x50, 0x53, 0x3c]);
const trailer = Buffer.from("\x1b%-12345X@PJL EOJ\r\n", "ascii");

function fail(message) {
  process.stderr.write(`ERROR: ${message}\n`);
  process.exit(2);
}

function sha256(data) {
  return createHash("sha256").update(data).digest("hex");
}

const args = process.argv.slice(2);
if (args.length !== 6 || args[0] !== "--source" || args[2] !== "--baseline" || args[4] !== "--experimental") {
  fail("usage: prepare-hbpl-pe-zeroing-pair.mjs --source /absolute/source.prn --baseline /absolute/baseline.prn --experimental /absolute/experimental.prn");
}
const sourcePath = resolve(args[1]);
const baselinePath = resolve(args[3]);
const experimentalPath = resolve(args[5]);
if (![sourcePath, baselinePath, experimentalPath].every(path => path.startsWith("/"))) fail("all paths must be absolute");
if (new Set([sourcePath, baselinePath, experimentalPath]).size !== 3) fail("source, baseline, and experimental paths must differ");

const source = readFileSync(sourcePath);
const peAt = source.indexOf(peMagic);
if (peAt < 0 || source.indexOf(peMagic, peAt + 1) !== -1) fail("source must contain exactly one complete PE record");
if (peAt + 64 + trailer.length !== source.length || !source.subarray(peAt + 64).equals(trailer)) fail("source must end with PE followed by the known EOJ trailer");
const psAt = source.indexOf(psMagic);
if (psAt < 0 || psAt + 64 > source.length) fail("source PS record missing or truncated");
const ps = source.subarray(psAt, psAt + 64);
const totalPayload = ps.readUInt32LE(16);
const payloadStart = psAt + 64;
if (payloadStart + totalPayload !== peAt) fail("PS payload length does not land at PE");

const baseline = Buffer.from(source);
const experimental = Buffer.from(source);
experimental.fill(0, peAt + 6, peAt + 64);
const differences = [];
for (let offset = 0; offset < source.length; offset++) {
  if (baseline[offset] !== experimental[offset]) differences.push({
    absolute: offset,
    peRelative: offset - peAt,
    from: baseline[offset].toString(16).padStart(2, "0"),
    to: experimental[offset].toString(16).padStart(2, "0"),
  });
}
if (differences.some(diff => diff.peRelative < 6 || diff.peRelative > 63)) fail("internal error: diff escaped PE trailing range");
mkdirSync(dirname(baselinePath), { recursive: true });
mkdirSync(dirname(experimentalPath), { recursive: true });
writeFileSync(baselinePath, baseline);
writeFileSync(experimentalPath, experimental);
const report = {
  purpose: "offline review pair only; never send either artifact to a printer",
  source: sourcePath,
  baseline: { path: baselinePath, bytes: baseline.length, sha256: sha256(baseline) },
  experimental: { path: experimentalPath, bytes: experimental.length, sha256: sha256(experimental) },
  records: { psAt, payloadStart, payloadBytes: totalPayload, peAt, peBytes: 64, trailerAt: peAt + 64 },
  requestedZeroedRange: { peRelativeStart: 6, peRelativeEnd: 63, absoluteStart: peAt + 6, absoluteEnd: peAt + 63 },
  actualDifferentBytes: differences,
};
process.stdout.write(`${JSON.stringify(report, null, 2)}\n`);
