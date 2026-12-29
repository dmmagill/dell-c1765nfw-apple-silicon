#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline PBM analysis only: no filter, CUPS, network, or printer operation.
import { createHash } from "node:crypto";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { resolve } from "node:path";

const WIDTH = 10240, HEIGHT = 6828, ROW = 1280, PERIOD = 72;
const die = message => { throw new Error(message); };
let captureDir = null;
for (let i = 2; i < process.argv.length; ++i) {
  if (process.argv[i] === "--capture-dir") captureDir = resolve(process.argv[++i]);
  else die("usage: gray-standard-tone-tile-analysis.mjs --capture-dir retained-gray-study-directory");
}
if (!captureDir) die("--capture-dir is required");
const report = JSON.parse(readFileSync(`${captureDir}/report.json`, "utf8"));
const train = report.runs.find(run => run.name === "gray-standard-train-a");
const held = report.runs.find(run => run.name === "gray-standard-heldout-shifted");
if (!train || !held) die("required train/held-out captures absent");

function readP4(name) {
  const path = `${captureDir}/${name}-K.pbm`, data = readFileSync(path);
  let at = 0;
  const token = () => { while (data[at] <= 0x20) ++at; const start = at; while (data[at] > 0x20) ++at; return data.subarray(start, at).toString("ascii"); };
  if (token() !== "P4" || Number(token()) !== WIDTH || Number(token()) !== HEIGHT || data[at] > 0x20) die(`invalid P4: ${path}`);
  const pixels = data.subarray(at + 1);
  if (pixels.length !== ROW * HEIGHT) die(`invalid P4 length: ${path}`);
  return pixels;
}
const trainPixels = readP4(train.name), heldPixels = readP4(held.name);
const bit = (pixels, x, y) => (pixels[y * ROW + (x >> 3)] >> (7 - (x & 7))) & 1;
const sha = bytes => createHash("sha256").update(bytes).digest("hex");

function tileForPatch(pixels, patch) {
  const rect = patch.outputRect;
  // Pick a complete global-phase tile inside the patch. The tile indices are
  // global x/y mod 72, not patch-relative offsets, so different patch starts
  // can be compared without shifting or fitting them.
  const x0 = Math.ceil(rect.x / PERIOD) * PERIOD;
  const y0 = Math.ceil(rect.y / PERIOD) * PERIOD;
  if (x0 + PERIOD > rect.x + rect.w || y0 + PERIOD > rect.y + rect.h) die(`no complete tile inside ${patch.name}`);
  const bytes = Buffer.alloc((PERIOD / 8) * PERIOD);
  for (let py = 0; py < PERIOD; ++py) for (let px = 0; px < PERIOD; ++px) {
    if (bit(pixels, x0 + px, y0 + py)) bytes[py * (PERIOD / 8) + (px >> 3)] |= 0x80 >> (px & 7);
  }
  return { bytes, anchor: { x: x0, y: y0 }, patchStartPhase: { x: rect.x % PERIOD, y: rect.y % PERIOD } };
}
function predict(tile, x, y) { return (tile.bytes[(y % PERIOD) * (PERIOD / 8) + ((x % PERIOD) >> 3)] >> (7 - (x % PERIOD & 7))) & 1; }
function verifyPatch(pixels, patch, tile) {
  const r = patch.outputRect;
  let total = 0, edge = 0, interior = 0, first = null;
  for (let y = r.y; y < r.y + r.h; ++y) for (let x = r.x; x < r.x + r.w; ++x) {
    const actual = bit(pixels, x, y), expected = predict(tile, x, y);
    if (actual === expected) continue;
    ++total;
    const isEdge = x - r.x < PERIOD || r.x + r.w - 1 - x < PERIOD || y - r.y < PERIOD || r.y + r.h - 1 - y < PERIOD;
    if (isEdge) ++edge; else ++interior;
    if (!first) first = { x, y, phaseX: x % PERIOD, phaseY: y % PERIOD, expected, actual, edge: isEdge };
  }
  return { total, edge, interior, first };
}
function hamming(a, b) {
  let n = 0;
  for (let i = 0; i < a.length; ++i) { let v = a[i] ^ b[i]; while (v) { v &= v - 1; ++n; } }
  return n;
}
function analyzeSet(pixels, patches, label, outputDir) {
  const records = [];
  for (const patch of patches) {
    const tile = tileForPatch(pixels, patch);
    const verification = verifyPatch(pixels, patch, tile);
    const pbm = Buffer.concat([Buffer.from(`P4\n${PERIOD} ${PERIOD}\n`, "ascii"), tile.bytes]);
    const path = `${outputDir}/${label}-tone-${patch.tone}-phase-72.pbm`;
    writeFileSync(path, pbm);
    records.push({ tone: patch.tone, sourceRect: patch.sourceRect, outputRect: patch.outputRect, patchStartPhase: tile.patchStartPhase, tileAnchor: tile.anchor, tileSha256: sha(tile.bytes), tilePath: path, repetition: verification, tile });
  }
  return records;
}

const outputDir = `${captureDir}/gray-tone-tiles`;
mkdirSync(outputDir, { recursive: true });
const training = analyzeSet(trainPixels, train.patches, "train", outputDir);
const heldOut = analyzeSet(heldPixels, held.patches, "heldout", outputDir);
const comparisons = heldOut.map(h => ({
  heldOutTone: h.tone,
  fixedGlobalPhase: h.patchStartPhase,
  againstTraining: training.map(t => ({ trainingTone: t.tone, hammingBits: hamming(h.tile.bytes, t.tile.bytes), exactTileMatch: h.tile.bytes.equals(t.tile.bytes) }))
}));

const result = {
  scope: "offline retained-PBM tile analysis; no filter/CUPS/backend/network/printer operation",
  periodicity: { period: `${PERIOD}x${PERIOD}`, training: training.map(({ tile, ...record }) => record), heldOut: heldOut.map(({ tile, ...record }) => record), interpretation: "Each uniform patch is tested across every pixel, including its first/last 72 output pixels. A zero repetition count proves only a fixed global 72x72 tile for that patch." },
  phase: { trainingPatchStarts: training.map(record => ({ tone: record.tone, phase: record.patchStartPhase })), heldOutPatchStarts: heldOut.map(record => ({ tone: record.tone, phase: record.patchStartPhase })), finding: "Training patches all start at global phase 0,0. Held-out patches start at 2,1 but are evaluated against the same global modulo-72 coordinates; no phase shift was fitted." },
  heldOutVsTrainingTiles: comparisons,
  toneRule: "Not derived here. The held-out tones are not assigned a training tile, interpolated, or used to alter any result; tile equality/Hamming comparisons are descriptive only.",
  conclusion: "Per-tone periodicity may be established independently of a tone-to-tile conversion rule. Without an independently recovered rule choosing a tile for an untested input tone, the held-out raster cannot be predicted from training-only per-tone tiles."
};
writeFileSync(`${captureDir}/gray-tone-tile-analysis.json`, JSON.stringify(result, null, 2) + "\n");
console.log(`gray-tone-tiles: training=${training.length} heldout=${heldOut.length} report=${captureDir}/gray-tone-tile-analysis.json`);
