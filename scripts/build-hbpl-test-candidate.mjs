#!/usr/bin/env node
// TEST ONLY — not linked into SwiftPM, installers, or the production CUPS filter.
// Requires a local ARM64 JBIG-KIT pbmtojbg/jbgtopbm installation (GPL-2.0-or-later).
// It writes an HBPL candidate file only; it never opens a CUPS backend or a network socket.

import { execFileSync } from "node:child_process";
import { basename, resolve } from "node:path";
import { hostname, userInfo } from "node:os";
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";

const WIDTH = 10240;
const HEIGHT = 6828;
const DPI = 600;
const CAPACITY = HEIGHT * 8 * Math.ceil(WIDTH / 8);
const ESC = 0x1b;

function die(message) {
  process.stderr.write(`ERROR: ${message}\n`);
  process.exit(2);
}

const args = process.argv.slice(2);
if (args.length !== 2 || args[0] !== "--output") {
  die("usage: build-hbpl-test-candidate.mjs --output /absolute/path/candidate.prn");
}
const output = resolve(args[1]);
if (!output.startsWith("/")) die("output must be an absolute path");
const encoder = process.env.JBIG_PBMTOJBG ?? "/opt/homebrew/bin/pbmtojbg";
const decoder = process.env.JBIG_JBGTOPBM ?? "/opt/homebrew/bin/jbgtopbm";

function run(command, commandArgs) {
  try {
    return execFileSync(command, commandArgs, { encoding: "utf8", stdio: ["ignore", "pipe", "pipe"] });
  } catch (error) {
    const detail = error.stderr?.toString().trim() || error.message;
    die(`${command} failed: ${detail}`);
  }
}

function le24(value) {
  if (!Number.isInteger(value) || value < 0 || value > 0xffffff) die(`24-bit length out of range: ${value}`);
  return Buffer.from([value & 0xff, (value >>> 8) & 0xff, (value >>> 16) & 0xff]);
}

function putLE(record, offset, value) {
  record.writeUInt32LE(value, offset);
}

// P4 PBM: one sparse, low-ink K-plane mark in an otherwise all-zero 10240×6828 image.
// The full width is deliberate: it validates both leading/trailing padded regions.
function sparsePBM() {
  const rowBytes = WIDTH / 8;
  const pixels = Buffer.alloc(rowBytes * HEIGHT, 0);
  // Five short 1-bit horizontal bars; 14,400 asserted bits (0.0206% coverage).
  for (let line = 0; line < 5; line++) {
    const y = 900 + line * 22;
    for (let x = 1600; x < 4480; x++) {
      pixels[y * rowBytes + (x >>> 3)] |= 0x80 >>> (x & 7);
    }
  }
  return Buffer.concat([Buffer.from(`P4\n${WIDTH} ${HEIGHT}\n`, "ascii"), pixels]);
}

function pbmPixels(pbm) {
  let offset = 0;
  const token = () => {
    while (offset < pbm.length && pbm[offset] <= 0x20) offset++;
    if (pbm[offset] === 0x23) { while (offset < pbm.length && pbm[offset++] !== 0x0a); return token(); }
    const start = offset;
    while (offset < pbm.length && pbm[offset] > 0x20) offset++;
    return pbm.subarray(start, offset).toString("ascii");
  };
  if (token() !== "P4" || Number(token()) !== WIDTH || Number(token()) !== HEIGHT) die("parser: decoded PBM geometry invalid");
  // P4 has exactly one header separator before binary pixels; do not skip zero-valued pixels.
  if (offset >= pbm.length || pbm[offset] > 0x20) die("parser: malformed PBM separator");
  offset++;
  const pixels = pbm.subarray(offset);
  if (pixels.length !== (WIDTH / 8) * HEIGHT) die("parser: decoded PBM payload size invalid");
  return pixels;
}

function parseAndValidate(stream, sourcePBM, workDir) {
  const jp = Buffer.from([ESC, 0x4a, 0x50]);
  const psMagic = Buffer.from([ESC, 0x50, 0x53, 0x3c]);
  const peMagic = Buffer.from([ESC, 0x50, 0x45, 0x3c]);
  const jpAt = stream.indexOf(jp);
  const psAt = stream.indexOf(psMagic, jpAt + 64);
  if (jpAt < 0 || psAt !== jpAt + 64) die("parser: JP/PS placement invalid");
  const jpRecord = stream.subarray(jpAt, jpAt + 64);
  const expectedJP = Buffer.alloc(64); Buffer.from([ESC, 0x4a, 0x50, 0x04, 0x01, 0x00, 0x00, 0x01]).copy(expectedJP);
  if (!jpRecord.equals(expectedJP)) die("parser: JP differs from verified narrow-mode literal");

  const ps = stream.subarray(psAt, psAt + 64);
  if (ps.length !== 64 || !ps.subarray(0, 4).equals(psMagic)) die("parser: PS record invalid");
  if (ps.readUInt32LE(4) !== 5120 || ps.readUInt32LE(8) !== HEIGHT || ps.readUInt32LE(12) !== CAPACITY) die("parser: PS geometry invalid");
  if (ps[20] !== 1 || ps[21] !== 1 || ps[22] !== 0 || ps[23] !== 0 || ps.readUInt16LE(24) !== DPI) die("parser: PS narrow-mode fields invalid");
  if (ps.subarray(26, 38).some(Boolean)) die("parser: mono candidate has nonzero Y/M/C lengths");
  const kLength = ps[38] | (ps[39] << 8) | (ps[40] << 16);
  if (ps.readUInt32LE(16) !== kLength || kLength === 0) die("parser: PS payload lengths invalid");
  const payloadStart = psAt + 64;
  const payloadEnd = payloadStart + kLength;
  const peAt = stream.indexOf(peMagic, payloadEnd);
  if (peAt !== payloadEnd || peAt + 64 > stream.length) die("parser: K boundary or PE placement invalid");
  const pe = stream.subarray(peAt, peAt + 64);
  const expectedPE = Buffer.alloc(64); Buffer.from(peMagic).copy(expectedPE);
  // Test hypothesis only: unexplained PE bytes are deterministic zero, not recovered Dell semantics.
  if (!pe.equals(expectedPE)) die("parser: PE no longer matches deterministic test hypothesis");
  const trailer = Buffer.from("\x1b%-12345X@PJL EOJ\r\n", "ascii");
  if (!stream.subarray(peAt + 64).equals(trailer)) die("parser: trailer invalid");

  const encoded = `${workDir}/candidate-k.jbg`;
  const decoded = `${workDir}/candidate-k.pbm`;
  writeFileSync(encoded, stream.subarray(payloadStart, payloadEnd));
  // jbgtopbm's diagnostic mode reports the BIH but deliberately does not emit a PBM.
  const diagnostic = run(decoder, ["-d", encoded]);
  if (!/XD = 10240/.test(diagnostic) || !/YD = 6828/.test(diagnostic) || !/L0 = 128/.test(diagnostic) || !/MX = 0/.test(diagnostic) || !/order\s+= 0/.test(diagnostic) || !/options = 64\s+LRLTWO/.test(diagnostic)) die("parser: JBIG header parameters invalid");
  run(decoder, [encoded, decoded]);
  if (!pbmPixels(readFileSync(decoded)).equals(pbmPixels(sourcePBM))) die("parser: decoded K bitmap differs from source, including padding");
  return { kLength, jpAt, psAt, peAt };
}

const workDir = mkdtempSync(`${tmpdir()}/dell-hbpl-test-candidate-`);
try {
  const sourcePBM = sparsePBM();
  const sourcePath = `${workDir}/sparse-k.pbm`;
  const jbigPath = `${workDir}/sparse-k.jbg`;
  writeFileSync(sourcePath, sourcePBM);
  // These parameters are the tested Dell BIH values, not an assertion of printer acceptance.
  run(encoder, ["-q", "-d", "0", "-s", "128", "-m", "0", "-o", "0", "-p", "64", sourcePath, jbigPath]);
  const kPayload = readFileSync(jbigPath);
  const ps = Buffer.alloc(64);
  Buffer.from([ESC, 0x50, 0x53, 0x3c]).copy(ps);
  putLE(ps, 4, 5120); putLE(ps, 8, HEIGHT); putLE(ps, 12, CAPACITY); putLE(ps, 16, kPayload.length);
  ps[20] = 1; ps[21] = 1; ps[22] = 0; ps[23] = 0; ps.writeUInt16LE(DPI, 24);
  le24(kPayload.length).copy(ps, 38);
  const jp = Buffer.alloc(64); Buffer.from([ESC, 0x4a, 0x50, 0x04, 0x01, 0x00, 0x00, 0x01]).copy(jp);
  const safe = value => String(value).replace(/[\r\n"]/g, "_");
  const header = Buffer.from(`\x1b%-12345X@PJL JOB NAME="ARM64 HBPL test candidate"\r\n@PJL SET USERNAME="${safe(process.env.USER ?? userInfo().username)}"\r\n@PJL SET HOSTNAME="${safe(hostname())}"\r\n@PJL ENTER LANGUAGE=HBPL\r\n`, "ascii");
  const pe = Buffer.alloc(64); Buffer.from([ESC, 0x50, 0x45, 0x3c]).copy(pe);
  const trailer = Buffer.from("\x1b%-12345X@PJL EOJ\r\n", "ascii");
  const stream = Buffer.concat([header, jp, ps, kPayload, pe, trailer]);
  const report = parseAndValidate(stream, sourcePBM, workDir);
  writeFileSync(output, stream);
  process.stdout.write(`Wrote local test-only candidate ${output} (${stream.length} bytes; K JBIG ${report.kLength} bytes).\n`);
  process.stdout.write("Validated JP/PS/PE sizes, boundaries, trailer, JBIG BIH, and full decoded K bitmap. No printer connection was used.\n");
} finally {
  rmSync(workDir, { recursive: true, force: true });
}
