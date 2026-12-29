#!/usr/bin/env node
// TEST ONLY — creates a local file; never contacts CUPS, a backend, or a printer.
// Replaces exactly one candidate ESC PE< record with the PE record from an original capture.

import { readFileSync, writeFileSync } from "node:fs";
import { resolve } from "node:path";

const ESC = 0x1b;
const psMagic = Buffer.from([ESC, 0x50, 0x53, 0x3c]);
const peMagic = Buffer.from([ESC, 0x50, 0x45, 0x3c]);
const trailer = Buffer.from("\x1b%-12345X@PJL EOJ\r\n", "ascii");

function die(message) { process.stderr.write(`ERROR: ${message}\n`); process.exit(2); }
function onlyMarker(buffer, marker, label) {
  const first = buffer.indexOf(marker);
  if (first < 0) die(`${label}: marker missing`);
  if (buffer.indexOf(marker, first + 1) >= 0) die(`${label}: expected one marker, found multiple`);
  return first;
}
function parseCandidate(buffer) {
  const psAt = onlyMarker(buffer, psMagic, "candidate PS");
  if (psAt + 64 > buffer.length) die("candidate PS truncated");
  const ps = buffer.subarray(psAt, psAt + 64);
  const payloadLength = ps.readUInt32LE(16);
  const y = ps[26] | (ps[27] << 8) | (ps[28] << 16);
  const m = ps[30] | (ps[31] << 8) | (ps[32] << 16);
  const c = ps[34] | (ps[35] << 8) | (ps[36] << 16);
  const k = ps[38] | (ps[39] << 8) | (ps[40] << 16);
  if (payloadLength !== y + m + c + k || k === 0) die("candidate PS payload lengths invalid");
  const payloadStart = psAt + 64;
  const payloadEnd = payloadStart + payloadLength;
  if (payloadEnd + 64 > buffer.length) die("candidate payload truncated");
  const peAt = onlyMarker(buffer, peMagic, "candidate PE");
  if (peAt !== payloadEnd) die("candidate PE does not immediately follow payload");
  if (!buffer.subarray(peAt + 64).equals(trailer)) die("candidate trailer differs from verified test trailer");
  return { psAt, payloadStart, payloadEnd, peAt, payloadLength, y, m, c, k };
}

const args = process.argv.slice(2);
if (args.length !== 6 || args[0] !== "--candidate" || args[2] !== "--original" || args[4] !== "--output") {
  die("usage: build-hbpl-original-pe-hybrid.mjs --candidate /path/candidate.prn --original /path/original.prn --output /absolute/path/hybrid.prn");
}
const candidatePath = resolve(args[1]);
const originalPath = resolve(args[3]);
const outputPath = resolve(args[5]);
const candidate = readFileSync(candidatePath);
const original = readFileSync(originalPath);
const candidateInfo = parseCandidate(candidate);
const originalPEAt = onlyMarker(original, peMagic, "original PE");
if (originalPEAt + 64 > original.length) die("original PE truncated");
const originalPE = original.subarray(originalPEAt, originalPEAt + 64);
const hybrid = Buffer.concat([candidate.subarray(0, candidateInfo.peAt), originalPE, candidate.subarray(candidateInfo.peAt + 64)]);
const hybridInfo = parseCandidate(hybrid);
if (hybridInfo.psAt !== candidateInfo.psAt || hybridInfo.payloadStart !== candidateInfo.payloadStart || hybridInfo.payloadEnd !== candidateInfo.payloadEnd || hybridInfo.peAt !== candidateInfo.peAt || hybridInfo.payloadLength !== candidateInfo.payloadLength) die("hybrid changed candidate layout");
const differing = [];
for (let i = 0; i < candidate.length; i++) if (candidate[i] !== hybrid[i]) differing.push(i);
if (candidate.length !== hybrid.length || differing.some(offset => offset < candidateInfo.peAt || offset >= candidateInfo.peAt + 64)) die("hybrid differs outside PE record");
writeFileSync(outputPath, hybrid);
const peDiff = differing.map(offset => `${offset - candidateInfo.peAt}:${candidate[offset].toString(16).padStart(2, "0")}→${hybrid[offset].toString(16).padStart(2, "0")}`);
process.stdout.write(`Wrote ${outputPath}\n`);
process.stdout.write(`Candidate offsets: PS=${candidateInfo.psAt}, payload=${candidateInfo.payloadStart}..${candidateInfo.payloadEnd - 1} (${candidateInfo.payloadLength} bytes), PE=${candidateInfo.peAt}, trailer=${candidateInfo.peAt + 64}.\n`);
process.stdout.write(`Original PE offset: ${originalPEAt}; hybrid PE is 64 bytes. Byte diff is confined to PE (${differing.length} changed bytes): ${peDiff.join(" ") || "none"}.\n`);
