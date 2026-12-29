#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// OFFLINE REVIEW ONLY.  This tool neither imports production code nor opens a
// socket, CUPS backend, queue, or printer.  It rebuilds the four JBIG payloads
// of one retained Dell stream with the clean-room diagnostic encoder.
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, resolve } from "node:path";
import { tmpdir } from "node:os";
import { encodeMinimalT82 } from "./clean-room-t82-minimal.mjs";

const DEFAULT_SOURCE = "/private/tmp/dell-c1765-original-reference.prn";
const DEFAULT_OUTPUT = "/private/tmp/dell-hbpl-pe-isolation/dell-c1765-original-reference.clean-room-jbig.pe6-63-zeroed.REVIEW-ONLY.prn";
const DECODER = process.env.JBIG_JBGTOPBM || "/opt/homebrew/bin/jbgtopbm";
const WIDTH = 10240, STRIDE = 1280;
const PS_MAGIC = Buffer.from([0x1b, 0x50, 0x53, 0x3c]);
const PE_MAGIC = Buffer.from([0x1b, 0x50, 0x45, 0x3c]);
const EOJ = Buffer.from("\x1b%-12345X@PJL EOJ\r\n", "ascii");
const PLANES = ["Y", "M", "C", "K"];

function die(message) { process.stderr.write(`ERROR: ${message}\n`); process.exit(2); }
function sha256(bytes) { return createHash("sha256").update(bytes).digest("hex"); }
function readLE24(bytes, at) { return bytes[at] | (bytes[at + 1] << 8) | (bytes[at + 2] << 16); }
function writeLE24(bytes, at, value) {
  if (!Number.isInteger(value) || value < 0 || value > 0xffffff) die(`24-bit length outside supported range: ${value}`);
  bytes[at] = value & 0xff; bytes[at + 1] = (value >>> 8) & 0xff; bytes[at + 2] = (value >>> 16) & 0xff;
}
function p4Pixels(bytes, label) {
  let at = 0;
  const token = () => {
    while (at < bytes.length && bytes[at] <= 0x20) at++;
    const start = at;
    while (at < bytes.length && bytes[at] > 0x20) at++;
    return bytes.subarray(start, at).toString("ascii");
  };
  if (token() !== "P4" || Number(token()) !== WIDTH) die(`${label}: unexpected decoded PBM header`);
  const height = Number(token());
  if (!Number.isInteger(height) || height <= 0 || at >= bytes.length || bytes[at] > 0x20) die(`${label}: unexpected decoded PBM height`);
  const pixels = bytes.subarray(at + 1);
  if (pixels.length !== STRIDE * height) die(`${label}: unexpected decoded PBM payload length ${pixels.length}`);
  return { pixels, height };
}
function firstPixelDifference(actual, expected) {
  for (let i = 0; i < expected.length; i++) if (actual[i] !== expected[i]) {
    const xor = actual[i] ^ expected[i];
    const bit = 7 - Math.floor(Math.log2(xor));
    return { x: (i % STRIDE) * 8 + bit, y: Math.floor(i / STRIDE), expected: (expected[i] >> bit) & 1, actual: (actual[i] >> bit) & 1 };
  }
  return null;
}
function verifyBihAndStripes(stream, label, height) {
  if (stream.length < 20 || stream[0] !== 0 || stream[1] !== 0 || stream[2] !== 1 || stream[3] !== 0 || stream.readUInt32BE(4) !== WIDTH || stream.readUInt32BE(8) !== height || stream.readUInt32BE(12) !== 128 || stream[16] !== 0 || stream[17] !== 0 || stream[18] !== 0 || stream[19] !== 0x40) die(`${label}: unexpected clean-room BIH`);
  let endings = 0;
  for (let at = 20; at < stream.length; at++) if (stream[at] === 0xff) {
    const next = stream[++at];
    if (next === 0) continue;
    if (next !== 3) die(`${label}: non-SDRST protected marker ff${next?.toString(16)}`);
    endings++;
  }
  const expected = Math.ceil(height / 128);
  if (endings !== expected) die(`${label}: expected ${expected} SDRST endings, found ${endings}`);
}
function parseOriginal(bytes) {
  const psAt = bytes.indexOf(PS_MAGIC);
  if (psAt < 64 || psAt + 64 > bytes.length) die("source: PS record missing");
  const ps = bytes.subarray(psAt, psAt + 64);
  const payloadLength = ps.readUInt32LE(16);
  const lengths = [26, 30, 34, 38].map(at => readLE24(ps, at));
  if (lengths.reduce((a, b) => a + b, 0) !== payloadLength) die("source: PS plane lengths do not sum to payload length");
  const payloadAt = psAt + 64, peAt = payloadAt + payloadLength;
  if (!bytes.subarray(peAt, peAt + 4).equals(PE_MAGIC) || !bytes.subarray(peAt + 64).equals(EOJ)) die("source: PE/trailer placement is not the retained one-page envelope");
  const planes = [];
  let at = payloadAt;
  for (let index = 0; index < PLANES.length; index++) { planes.push(bytes.subarray(at, at + lengths[index])); at += lengths[index]; }
  return { psAt, ps, payloadAt, payloadLength, peAt, lengths, planes, pjlAndJp: bytes.subarray(0, psAt), trailer: bytes.subarray(peAt + 64) };
}

let source = DEFAULT_SOURCE, output = DEFAULT_OUTPUT, bitmapsDir = null, peByte9 = 0;
for (let i = 2; i < process.argv.length; i++) {
  if (process.argv[i] === "--source") source = resolve(process.argv[++i] ?? "");
  else if (process.argv[i] === "--output") output = resolve(process.argv[++i] ?? "");
  else if (process.argv[i] === "--bitmaps-dir") bitmapsDir = resolve(process.argv[++i] ?? "");
  else if (process.argv[i] === "--pe-byte9") {
    const text = process.argv[++i] ?? "";
    if (!/^(?:0x)?[0-9a-fA-F]{1,2}$/.test(text)) die("--pe-byte9 must be one byte in hexadecimal");
    peByte9 = Number.parseInt(text, 16);
  } else die("usage: build-original-reference-clean-room-candidate.mjs [--source retained.prn] [--output absolute-path] [--bitmaps-dir diagnostic-P4-directory] [--pe-byte9 00..ff]");
}
if (!source.startsWith("/") || !output.startsWith("/") || (bitmapsDir !== null && !bitmapsDir.startsWith("/"))) die("source, output, and bitmap directory must be absolute paths");
mkdirSync(dirname(output), { recursive: true });

const original = readFileSync(source);
const parsed = parseOriginal(original);
const componentDir = `${output}.components`;
mkdirSync(componentDir, { recursive: true });
const cleanPlanes = [], planeReport = []; let height = null;
for (let index = 0; index < PLANES.length; index++) {
  const label = PLANES[index];
  const sourceJbig = parsed.planes[index];
  const sourcePbm = `${componentDir}/${label}.original-decoded.pbm`;
  const decodedClean = `${componentDir}/${label}.clean-decoded.pbm`;
  const cleanJbig = `${componentDir}/${label}.clean-room.jbg`;
  writeFileSync(`${componentDir}/${label}.original.jbg`, sourceJbig);
  execFileSync(DECODER, [`${componentDir}/${label}.original.jbg`, sourcePbm], { stdio: "pipe" });
  const sourceDecoded = p4Pixels(readFileSync(sourcePbm), `${label} original`);
  if (height === null) height = sourceDecoded.height; else if (height !== sourceDecoded.height) die(`${label}: original plane height differs`);
  const pipelineDecoded = bitmapsDir === null ? sourceDecoded : p4Pixels(readFileSync(`${bitmapsDir}/numeric-payload-${index}.p4`), `${label} diagnostic bitmap`);
  if (pipelineDecoded.height !== height) die(`${label}: diagnostic plane height differs`);
  const sourcePixels = sourceDecoded.pixels, pipelinePixels = pipelineDecoded.pixels;
  const pipelineDifference = firstPixelDifference(pipelinePixels, sourcePixels);
  if (pipelineDifference) die(`${label}: diagnostic bitmap differs from original at (${pipelineDifference.x},${pipelineDifference.y})`);
  const encoded = encodeMinimalT82({ bits: pipelinePixels, width: WIDTH, height, traceMode: "edges" });
  verifyBihAndStripes(encoded.stream, `${label} clean-room`, height);
  writeFileSync(cleanJbig, encoded.stream);
  execFileSync(DECODER, [cleanJbig, decodedClean], { stdio: "pipe" });
  const difference = firstPixelDifference(p4Pixels(readFileSync(decodedClean), `${label} clean decoded`).pixels, sourcePixels);
  if (difference) die(`${label}: clean-room decode differs at (${difference.x},${difference.y})`);
  cleanPlanes.push(encoded.stream);
  planeReport.push({ plane: label, originalLength: sourceJbig.length, cleanRoomLength: encoded.stream.length, cleanRoomSha256: sha256(encoded.stream), input: bitmapsDir === null ? "original decoded bitmap" : "validated raster-to-four-plane diagnostic bitmap", decodedPixels: "identical", bih: { dl: 0, d: 0, planes: 1, width: WIDTH, height, l0: 128, mx: 0, my: 0, order: 0, options: 64 }, sdrstEndings: Math.ceil(height / 128) });
}

const lengths = cleanPlanes.map(bytes => bytes.length);
const payload = Buffer.concat(cleanPlanes);
const ps = Buffer.from(parsed.ps); // All non-length PS bytes are retained verbatim.
ps.writeUInt32LE(payload.length, 16); // Proved total-payload field.
[26, 30, 34, 38].forEach((at, index) => writeLE24(ps, at, lengths[index])); // Proved per-plane fields.
const pe = Buffer.alloc(64, 0);
original.copy(pe, 0, parsed.peAt, parsed.peAt + 6);
pe[9] = peByte9; // Explicit review-only control; not a recovered Dell field.
const candidate = Buffer.concat([parsed.pjlAndJp, ps, payload, pe, parsed.trailer]);
const candidatePeAt = parsed.psAt + 64 + payload.length;
if (!candidate.subarray(candidatePeAt, candidatePeAt + 6).equals(original.subarray(parsed.peAt, parsed.peAt + 6)) || candidate[candidatePeAt + 9] !== peByte9 || candidate.subarray(candidatePeAt + 6, candidatePeAt + 64).some((value, index) => index === 3 ? false : Boolean(value))) die("candidate: PE prefix/control invariant failed");
if (!candidate.subarray(candidatePeAt + 64).equals(parsed.trailer)) die("candidate: trailer changed");
writeFileSync(output, candidate);
const report = {
  scope: "offline review-only; no CUPS, socket, queue, driver, or printer interaction",
  original: { path: source, bytes: original.length, sha256: sha256(original), psAt: parsed.psAt, payloadAt: parsed.payloadAt, payloadLength: parsed.payloadLength, peAt: parsed.peAt, planeLengths: parsed.lengths },
  candidate: { path: output, bytes: candidate.length, sha256: sha256(candidate), psAt: parsed.psAt, payloadAt: parsed.psAt + 64, payloadLength: payload.length, peAt: candidatePeAt, planeLengths: lengths, pjlAndJp: "verbatim", psChangedFields: [16, 26, 30, 34, 38], pe: { originalBytes0to5: "verbatim", explicitByte9: peByte9, otherBytes6to63: "zero", policy: "review-only control; not recovered Dell behavior" }, trailer: "verbatim" },
  pixelValidation: planeReport,
  rasterPipelineInput: bitmapsDir === null ? null : { path: bitmapsDir, requirement: "each diagnostic bitmap was first required to match the fresh original decoded plane pixel-for-pixel" },
  exactDiffFromOriginal: {
    unchanged: [
      { original: [0, parsed.psAt + 15], candidate: [0, parsed.psAt + 15], bytes: parsed.psAt + 16, description: "PJL, JP, PS bytes 0..15" },
      { original: [parsed.psAt + 20, parsed.psAt + 25], candidate: [parsed.psAt + 20, parsed.psAt + 25], bytes: 6, description: "PS settings bytes 20..25" },
      { original: [parsed.peAt, parsed.peAt + 5], candidate: [candidatePeAt, candidatePeAt + 5], bytes: 6, description: "PE prefix" },
      { original: [parsed.peAt + 64, original.length - 1], candidate: [candidatePeAt + 64, candidate.length - 1], bytes: parsed.trailer.length, description: "EOJ trailer" }
    ],
    psLengthFieldReplacements: [16, 26, 30, 34, 38].map(at => ({ psOffset: at, absoluteOffset: parsed.psAt + at, originalHex: parsed.ps.subarray(at, at + (at === 16 ? 4 : 3)).toString("hex"), candidateHex: ps.subarray(at, at + (at === 16 ? 4 : 3)).toString("hex") })),
    payloadReplacement: { original: [parsed.payloadAt, parsed.peAt - 1], candidate: [parsed.psAt + 64, candidatePeAt - 1], originalBytes: parsed.payloadLength, candidateBytes: payload.length, description: "four clean-room streams replace the four original JBIG streams" },
    peZeroing: { original: [parsed.peAt + 6, parsed.peAt + 63], candidate: [candidatePeAt + 6, candidatePeAt + 63], originalBytes: original.subarray(parsed.peAt + 6, parsed.peAt + 64).toString("hex"), candidateBytes: Buffer.from(pe.subarray(6)).toString("hex"), description: "one-capture experimental zeroing with an explicit PE+9 review control only" },
    lengthDelta: candidate.length - original.length
  }
};
writeFileSync(`${output}.report.json`, `${JSON.stringify(report, null, 2)}\n`);
process.stdout.write(`review candidate: ${output}\nbytes=${candidate.length} sha256=${sha256(candidate)} payload=${payload.length} plane-lengths=${lengths.join(",")}\nreport=${output}.report.json\n`);
