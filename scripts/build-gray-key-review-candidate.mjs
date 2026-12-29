#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// OFFLINE REVIEW ONLY.  Builds one validated Gray K plane into a retained
// one-plane Dell envelope.  It has no queue, socket, backend, or printer code.
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, resolve } from "node:path";
import { encodeMinimalT82 } from "./clean-room-t82-minimal.mjs";

const WIDTH = 10240, HEIGHT = 6828, BPL = 1280, BITMAP_BYTES = BPL * HEIGHT;
const PS = Buffer.from([0x1b, 0x50, 0x53, 0x3c]), PE = Buffer.from([0x1b, 0x50, 0x45, 0x3c]);
const EOJ = Buffer.from("\x1b%-12345X@PJL EOJ\r\n", "ascii");
const DECODER = process.env.JBIG_JBGTOPBM || "/opt/homebrew/bin/jbgtopbm";
const sha256 = bytes => createHash("sha256").update(bytes).digest("hex");
const die = message => { throw new Error(message); };
const le24 = (b, at) => b[at] | b[at + 1] << 8 | b[at + 2] << 16;
function putLe24(b, at, n) { if (!Number.isInteger(n) || n < 0 || n > 0xffffff) die("24-bit payload length out of range"); b[at] = n; b[at + 1] = n >> 8; b[at + 2] = n >> 16; }
function parse(source) {
  const psAt = source.indexOf(PS); if (psAt < 64 || psAt + 64 > source.length) die("missing PS record");
  const ps = source.subarray(psAt, psAt + 64), lengths = [26, 30, 34, 38].map(at => le24(ps, at));
  const total = ps.readUInt32LE(16), payloadAt = psAt + 64, peAt = payloadAt + total;
  if (lengths.reduce((a, b) => a + b, 0) !== total || peAt + 64 > source.length || !source.subarray(peAt, peAt + 4).equals(PE) || !source.subarray(peAt + 64).equals(EOJ)) die("unsupported retained one-page envelope");
  if (lengths[0] || lengths[1] || lengths[2] || !lengths[3]) die("source is not a one-K-plane envelope");
  return { psAt, ps, payloadAt, peAt, lengths, trailer: source.subarray(peAt + 64) };
}
function parsePbm(data) {
  let at = 0;
  const token = () => { while (data[at] <= 0x20) ++at; const begin = at; while (data[at] > 0x20) ++at; return data.subarray(begin, at).toString("ascii"); };
  if (token() !== "P4" || Number(token()) !== WIDTH || Number(token()) !== HEIGHT) die("decoder returned unexpected PBM geometry");
  if (data[at] === 0x0d && data[at + 1] === 0x0a) at += 2; else if (data[at] <= 0x20) ++at;
  const bits = data.subarray(at); if (bits.length !== BITMAP_BYTES) die("decoder returned wrong pixel count"); return bits;
}
function verifyBih(stream) {
  if (stream.length < 20 || stream[0] !== 0 || stream[1] !== 0 || stream[2] !== 1 || stream[3] !== 0 || stream.readUInt32BE(4) !== WIDTH || stream.readUInt32BE(8) !== HEIGHT || stream.readUInt32BE(12) !== 128 || stream[16] || stream[17] || stream[18] || stream[19] !== 0x40) die("clean-room stream BIH is not the recovered one-plane profile");
  let endings = 0; for (let at = 20; at < stream.length; ++at) if (stream[at] === 0xff) { const next = stream[++at]; if (next === 0) continue; if (next !== 3) die("unexpected protected marker"); ++endings; }
  if (endings !== 54) die(`expected 54 stripe endings, got ${endings}`);
}

let sourcePath, bitmapPath, outputPath;
for (let i = 2; i < process.argv.length; ++i) {
  if (process.argv[i] === "--source") sourcePath = resolve(process.argv[++i] || "");
  else if (process.argv[i] === "--bitmap") bitmapPath = resolve(process.argv[++i] || "");
  else if (process.argv[i] === "--output") outputPath = resolve(process.argv[++i] || "");
  else die("usage: build-gray-key-review-candidate.mjs --source original-one-plane.prn --bitmap k.raw --output absolute-review.prn");
}
if (!sourcePath?.startsWith("/") || !bitmapPath?.startsWith("/") || !outputPath?.startsWith("/")) die("all paths must be absolute");
const source = readFileSync(sourcePath), bitmap = readFileSync(bitmapPath), original = parse(source);
if (bitmap.length !== BITMAP_BYTES) die(`K bitmap is ${bitmap.length}, expected ${BITMAP_BYTES}`);
const encoded = encodeMinimalT82({ bits: bitmap, width: WIDTH, height: HEIGHT, traceMode: "edges" });
verifyBih(encoded.stream);
mkdirSync(dirname(outputPath), { recursive: true });
const decodedPath = `${outputPath}.K.decoded.pbm`, streamPath = `${outputPath}.K.clean-room.jbg`;
writeFileSync(streamPath, encoded.stream);
execFileSync(DECODER, [streamPath, decodedPath], { stdio: "pipe" });
const decoded = parsePbm(readFileSync(decodedPath));
for (let i = 0; i < bitmap.length; ++i) if (bitmap[i] !== decoded[i]) die(`clean-room K decode differs at byte ${i}, row ${Math.floor(i / BPL)}, column ${(i % BPL) * 8}`);
const ps = Buffer.from(original.ps), lengths = [0, 0, 0, encoded.stream.length];
ps.writeUInt32LE(encoded.stream.length, 16); [26, 30, 34, 38].forEach((at, i) => putLe24(ps, at, lengths[i]));
const pe = Buffer.alloc(64, 0); source.copy(pe, 0, original.peAt, original.peAt + 6);
const candidate = Buffer.concat([source.subarray(0, original.psAt), ps, encoded.stream, pe, original.trailer]);
const candidatePe = original.psAt + 64 + encoded.stream.length;
const reparsed = parse(candidate);
if (reparsed.psAt !== original.psAt || reparsed.peAt !== candidatePe || reparsed.lengths[3] !== encoded.stream.length || !candidate.subarray(candidatePe, candidatePe + 6).equals(source.subarray(original.peAt, original.peAt + 6)) || candidate.subarray(candidatePe + 6, candidatePe + 64).some(Boolean)) die("candidate envelope invariant failed");
const candidateK = candidate.subarray(reparsed.payloadAt, reparsed.peAt);
writeFileSync(`${outputPath}.K.from-candidate.jbg`, candidateK); execFileSync(DECODER, [`${outputPath}.K.from-candidate.jbg`, `${outputPath}.K.from-candidate.pbm`], { stdio: "pipe" });
const candidateDecoded = parsePbm(readFileSync(`${outputPath}.K.from-candidate.pbm`));
for (let i = 0; i < bitmap.length; ++i) if (bitmap[i] !== candidateDecoded[i]) die(`candidate payload decode differs at byte ${i}`);
writeFileSync(outputPath, candidate);
const report = { scope: "offline review-only candidate; no CUPS, queue, backend, socket, or printer", profile: "Gray/A4/600dpi/Standard/Auto/TonerMode=False only", source: { path: sourcePath, bytes: source.length, sha256: sha256(source), psAt: original.psAt, peAt: original.peAt, originalLengths: original.lengths }, bitmap: { path: bitmapPath, bytes: bitmap.length, sha256: sha256(bitmap) }, candidate: { path: outputPath, bytes: candidate.length, sha256: sha256(candidate), psAt: original.psAt, payloadAt: original.psAt + 64, peAt: candidatePe, lengths, bih: { width: WIDTH, height: HEIGHT, l0: 128, options: 64, stripes: 54 }, decodedPixels: "identical to ARM64 source bitmap" }, framing: { preserved: "PJL, JP, all PS bytes except total/K lengths, PE bytes 0..5, EOJ trailer", updated: "PS+16 total payload u32le; PS+26/+30/+34 zero; PS+38 K u24le", experimental: "PE bytes 6..63 are zeroed only under the earlier successful-capture observation; meanings and general safety remain unresolved" } };
writeFileSync(`${outputPath}.report.json`, JSON.stringify(report, null, 2) + "\n");
console.log(`review Gray candidate: ${outputPath}\nbytes=${candidate.length} sha256=${sha256(candidate)} K=${encoded.stream.length}\nreport=${outputPath}.report.json`);
