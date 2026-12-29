#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline-only CUPS Gray reference study. This uses the retained original PPD
// and dlthm1z filter through cupsfilter; it never invokes a backend or queue.
import { spawnSync, execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync, mkdtempSync, readFileSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { resolve } from "node:path";

const PPD = "/etc/cups/ppd/Dell_Original_Driver.ppd";
const DECODER = "/opt/homebrew/bin/jbgtopbm";
const TEMPLATE = "/private/tmp/dell-hbpl-planes.vCL6xl/a4gray.ras";
const WIDTH = 4769, HEIGHT = 6828, BPL = 4769, HEADER = 1800;
const OUT_WIDTH = 10240, OUT_BPL = 1280;
const OPTIONS = { ColorModel: "Gray", PageSize: "A4", ImageType: "Standard", Screen: "Auto", TonerMode: "False" };
const ESC_PS = Buffer.from([0x1b, 0x50, 0x53, 0x3c]);
const ESC_PE = Buffer.from([0x1b, 0x50, 0x45, 0x3c]);

const die = message => { throw new Error(message); };
const sha256 = bytes => createHash("sha256").update(bytes).digest("hex");
const le24 = (bytes, at) => bytes[at] | bytes[at + 1] << 8 | bytes[at + 2] << 16;

function makePatches(levels, shift) {
  // x values map to 2*x output coordinates. With shift=0 each patch begins
  // on an 18-pixel output-screen boundary and spans 60x18 screen periods.
  return levels.map((tone, i) => ({
    name: `gray-${tone}`,
    tone,
    x: 216 + (i % 3) * 648 + shift,
    y: 216 + Math.floor(i / 3) * 432 + shift,
    w: 540,
    h: 324
  }));
}

function putRect(raster, rect, tone) {
  if (rect.x < 0 || rect.y < 0 || rect.x + rect.w > WIDTH || rect.y + rect.h > HEIGHT) die(`out-of-range rectangle ${JSON.stringify(rect)}`);
  for (let y = rect.y; y < rect.y + rect.h; ++y) raster.fill(tone, HEADER + y * BPL + rect.x, HEADER + y * BPL + rect.x + rect.w);
}

function makeRaster(path, patches, includeEdgeMarkers) {
  const template = readFileSync(TEMPLATE);
  if (template.length !== HEADER + BPL * HEIGHT) die("retained Gray template geometry changed");
  const raster = Buffer.alloc(template.length, 0xff);
  template.copy(raster, 0, 0, HEADER);
  for (const patch of patches) putRect(raster, patch, patch.tone);
  if (includeEdgeMarkers) {
    // Marker positions are expressed in the known CUPS Gray coordinate space.
    // The top dark band and two side bars make row direction and right padding
    // measurable without relying on a decoded-payload-derived coordinate.
    putRect(raster, { x: 18, y: 0, w: 4500, h: 18 }, 0);
    putRect(raster, { x: 0, y: 36, w: 9, h: HEIGHT - 72 }, 0);
    putRect(raster, { x: WIDTH - 9, y: 36, w: 9, h: HEIGHT - 72 }, 0);
  }
  writeFileSync(path, raster);
  return { path, bytes: raster.length, sha256: sha256(raster), headerSha256: sha256(raster.subarray(0, HEADER)) };
}

function parseStream(stream) {
  const psAt = stream.indexOf(ESC_PS);
  if (psAt < 0 || psAt + 64 > stream.length) die("missing/truncated PS record");
  const lengths = [26, 30, 34, 38].map(at => le24(stream, psAt + at));
  const payloadLength = stream.readUInt32LE(psAt + 16);
  if (lengths.reduce((a, b) => a + b, 0) !== payloadLength) die("PS payload length mismatch");
  const payloadAt = psAt + 64, peAt = payloadAt + payloadLength;
  if (!stream.subarray(peAt, peAt + 4).equals(ESC_PE) || peAt + 64 > stream.length) die("missing/truncated PE record");
  return { psAt, lengths, payloadAt, payloadLength, peAt, k: stream.subarray(payloadAt + lengths[0] + lengths[1] + lengths[2], peAt), pe: stream.subarray(peAt, peAt + 64) };
}

function pbmPixels(path) {
  const data = readFileSync(path);
  let at = 0;
  const token = () => { while (data[at] <= 0x20) ++at; const start = at; while (data[at] > 0x20) ++at; return data.subarray(start, at).toString("ascii"); };
  if (token() !== "P4" || Number(token()) !== OUT_WIDTH || Number(token()) !== HEIGHT || data[at] > 0x20) die(`unexpected decoded PBM geometry: ${path}`);
  const pixels = data.subarray(at + 1);
  if (pixels.length !== OUT_BPL * HEIGHT) die(`unexpected decoded PBM byte count: ${path}`);
  return pixels;
}

function assertedInRect(pixels, x, y, w, h) {
  let count = 0;
  for (let row = y; row < y + h; ++row) for (let column = x; column < x + w; ++column) count += (pixels[row * OUT_BPL + (column >> 3)] >> (7 - (column & 7))) & 1;
  return count;
}

function diffOffsets(a, b) {
  if (a.length !== b.length) return { sameLength: false, count: Math.max(a.length, b.length), ranges: [{ start: 0, end: Math.max(a.length, b.length) - 1 }] };
  const offsets = [];
  for (let i = 0; i < a.length; ++i) if (a[i] !== b[i]) offsets.push(i);
  const ranges = [];
  for (const offset of offsets) {
    const last = ranges[ranges.length - 1];
    if (last && offset === last.end + 1) last.end = offset;
    else ranges.push({ start: offset, end: offset });
  }
  return { sameLength: true, count: offsets.length, ranges };
}

function byteChanges(a, b, start, end) {
  const changes = [];
  for (let at = start; at <= end; ++at) {
    if (a[at] !== b[at]) changes.push({ offset: at, before: a[at].toString(16).padStart(2, "0"), after: b[at].toString(16).padStart(2, "0") });
  }
  return changes;
}

function run(out, name, raster, patches, markerMode) {
  const args = ["-e", "-p", PPD, "-i", "application/vnd.cups-raster", "-m", "printer/foo",
    ...Object.entries(OPTIONS).flatMap(([key, value]) => ["-o", `${key}=${value}`]), raster];
  const result = spawnSync("cupsfilter", args, { env: { ...process.env, DEVICE_URI: "file:///dev/null" }, encoding: null, maxBuffer: 64 * 1024 * 1024 });
  const log = Buffer.from(result.stderr || []).toString();
  if (result.error || result.status !== 0) die(`${name}: cupsfilter failed: ${log || result.error?.message || result.status}`);
  if (/(?:Connecting to|Connected to|backend|socket:\/\/)/i.test(log)) die(`${name}: unexpected connection/backend transcript`);
  const stream = Buffer.from(result.stdout || []);
  const prn = `${out}/${name}.prn`, logPath = `${out}/${name}.log`, kJbig = `${out}/${name}-K.jbg`, kPbm = `${out}/${name}-K.pbm`;
  writeFileSync(prn, stream); writeFileSync(logPath, log);
  const parsed = parseStream(stream);
  if (parsed.lengths[0] !== 0 || parsed.lengths[1] !== 0 || parsed.lengths[2] !== 0 || parsed.lengths[3] === 0) die(`${name}: Gray stream did not contain exactly one K payload`);
  writeFileSync(kJbig, parsed.k);
  execFileSync(DECODER, [kJbig, kPbm], { stdio: "pipe" });
  const pixels = pbmPixels(kPbm);
  const patchMeasurements = patches.map(patch => {
    const x = patch.x * 2, w = patch.w * 2;
    const bits = assertedInRect(pixels, x, patch.y, w, patch.h);
    return { name: patch.name, tone: patch.tone, sourceRect: { x: patch.x, y: patch.y, w: patch.w, h: patch.h }, outputRect: { x, y: patch.y, w, h: patch.h }, assertedBits: bits, area: w * patch.h, coverage: bits / (w * patch.h) };
  });
  const trailingPaddingBits = assertedInRect(pixels, WIDTH * 2, 0, OUT_WIDTH - WIDTH * 2, HEIGHT);
  const markers = markerMode ? {
    topDarkBandAsserted: assertedInRect(pixels, 18 * 2, 0, 4500 * 2, 18),
    bottomControlAsserted: assertedInRect(pixels, 18 * 2, HEIGHT - 18, 4500 * 2, 18),
    leftEdgeAsserted: assertedInRect(pixels, 0, 36, 18, HEIGHT - 72),
    rightEdgeAsserted: assertedInRect(pixels, (WIDTH - 9) * 2, 36, 18, HEIGHT - 72)
  } : null;
  return { name, raster, options: OPTIONS, prn, prnBytes: stream.length, prnSha256: sha256(stream), log: logPath, psAt: parsed.psAt, peAt: parsed.peAt, planeLengths: parsed.lengths, kJbigSha256: sha256(parsed.k), decoded: { width: OUT_WIDTH, height: HEIGHT, rowBytes: OUT_BPL, assertedBits: assertedInRect(pixels, 0, 0, OUT_WIDTH, HEIGHT), trailingPaddingAssertedBits: trailingPaddingBits, pbmSha256: sha256(pixels) }, markers, patches: patchMeasurements, stream, pe: parsed.pe };
}

let out = null;
for (let i = 2; i < process.argv.length; ++i) {
  if (process.argv[i] === "--output-dir") out = resolve(process.argv[++i]);
  else die("usage: original-gray-standard-study.mjs [--output-dir fresh-or-empty-dir]");
}
if (![PPD, DECODER, TEMPLATE].every(existsSync)) die("original PPD, JBIG decoder, or retained Gray template is missing");
out ??= mkdtempSync(`${tmpdir()}/dell-original-gray-standard-`);
if (!existsSync(out)) die("output directory does not exist");

const trainPatches = makePatches([0, 32, 64, 96, 128, 160, 192, 224, 255], 0);
const heldOutPatches = makePatches([16, 48, 80, 112, 144, 176, 208, 240], 1);
const trainRaster = makeRaster(`${out}/gray-standard-train.ras`, trainPatches, true);
const heldRaster = makeRaster(`${out}/gray-standard-heldout-shifted.ras`, heldOutPatches, false);
const trainA = run(out, "gray-standard-train-a", trainRaster.path, trainPatches, true);
const held = run(out, "gray-standard-heldout-shifted", heldRaster.path, heldOutPatches, false);
const trainB = run(out, "gray-standard-train-b", trainRaster.path, trainPatches, true);
const repeatDiff = diffOffsets(trainA.stream, trainB.stream);
const outsidePe = repeatDiff.ranges.filter(range => range.start < trainA.peAt || range.end >= trainA.peAt + 64);
const peRelative = repeatDiff.ranges.filter(range => range.start >= trainA.peAt && range.end < trainA.peAt + 64).map(range => ({ start: range.start - trainA.peAt, end: range.end - trainA.peAt }));
const report = {
  scope: "offline original x86_64 CUPS filter only; cupsfilter stdout captured locally; no queue, backend, network, or printer invoked",
  originalFilter: "/usr/libexec/cups/filter/dlthm1z",
  options: OPTIONS,
  rasters: { train: trainRaster, heldOutShifted: heldRaster, inputGeometry: { width: WIDTH, height: HEIGHT, bitsPerPixel: 8, bytesPerLine: BPL } },
  runs: [trainA, held, trainB].map(({ stream, pe, ...run }) => run),
  repeatComparison: { identicalOutsidePE: outsidePe.length === 0, changedByteCount: repeatDiff.count, changedRanges: repeatDiff.ranges, peRelativeChangedRanges: peRelative, pePrefixEqual: trainA.pe.subarray(0, 6).equals(trainB.pe.subarray(0, 6)), peTrailingByteChanges: diffOffsets(trainA.pe.subarray(6), trainB.pe.subarray(6)), peBytes6to63ExactChanges: byteChanges(trainA.stream, trainB.stream, trainA.peAt + 6, trainA.peAt + 63).map(change => ({ offset: change.offset - trainA.peAt, before: change.before, after: change.after })) },
  measuredLimits: "Tone coverages and decoded K pixels are observations for these two fixtures only. The output-width relation, top/bottom marker placement, and trailing-padding count are measured against known fixture coordinates; no general Gray conversion or screen model is inferred."
};
delete trainA.stream; delete trainA.pe; delete held.stream; delete held.pe; delete trainB.stream; delete trainB.pe;
writeFileSync(`${out}/report.json`, JSON.stringify(report, null, 2) + "\n");
console.log(`gray-standard-study: output=${out} repeat-outside-pe=${outsidePe.length === 0 ? "none" : "present"} repeat-changed-bytes=${repeatDiff.count}`);
