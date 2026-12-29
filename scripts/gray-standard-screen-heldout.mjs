#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline analysis only. This reads retained PBMs and report metadata; it does
// not execute a filter, open CUPS, contact a backend, or emit printer bytes.
import { readFileSync, writeFileSync } from "node:fs";
import { resolve } from "node:path";

const WIDTH = 10240, HEIGHT = 6828, ROW = 1280;
const die = message => { throw new Error(message); };

let captureDir = null;
for (let i = 2; i < process.argv.length; ++i) {
  if (process.argv[i] === "--capture-dir") captureDir = resolve(process.argv[++i]);
  else die("usage: gray-standard-screen-heldout.mjs --capture-dir retained-gray-study-directory");
}
if (!captureDir) die("--capture-dir is required");
const report = JSON.parse(readFileSync(`${captureDir}/report.json`, "utf8"));
const train = report.runs.find(run => run.name === "gray-standard-train-a");
const held = report.runs.find(run => run.name === "gray-standard-heldout-shifted");
if (!train || !held) die("required train/held-out runs absent from report");

function pixelsFor(run) {
  const path = `${captureDir}/${run.name}-K.pbm`;
  const data = readFileSync(path);
  let at = 0;
  const token = () => { while (data[at] <= 0x20) ++at; const start = at; while (data[at] > 0x20) ++at; return data.subarray(start, at).toString("ascii"); };
  if (token() !== "P4" || Number(token()) !== WIDTH || Number(token()) !== HEIGHT || data[at] > 0x20) die(`invalid P4 header: ${path}`);
  const pixels = data.subarray(at + 1);
  if (pixels.length !== ROW * HEIGHT) die(`invalid P4 length: ${path}`);
  return pixels;
}
const trainPixels = pixelsFor(train), heldPixels = pixelsFor(held);
const bit = (pixels, x, y) => (pixels[y * ROW + (x >> 3)] >> (7 - (x & 7))) & 1;

// The fixture is aligned to the recovered 18-pixel base screen. Determine the
// smallest tested common super-period from training pixels before modeling;
// Gray must not be assumed to use the RGB 18x18 tile.
const periodCandidates = [18, 36, 54, 72];
function findPeriodDisagreements(period, limit = 16) {
  const disagreements = [];
  for (const patch of train.patches) {
    const { x, y, w, h } = patch.outputRect;
  if (x % period || y % period || w < period || h < period) return [{ reason: "patch-origin-not-aligned-or-too-small", period, patch: patch.name }];
    for (let py = 0; py < period; ++py) for (let px = 0; px < period; ++px) {
      const first = bit(trainPixels, x + px, y + py);
      for (let row = y + py; row < y + h; row += period) for (let col = x + px; col < x + w; col += period) {
        if (bit(trainPixels, col, row) !== first && disagreements.length < limit) disagreements.push({ tone: patch.tone, phaseX: px, phaseY: py, x: col, y: row });
      }
    }
  }
  return disagreements;
}
const periodSearch = periodCandidates.map(period => ({ period, disagreements: findPeriodDisagreements(period) }));
const selected = periodSearch.find(result => result.disagreements.length === 0);
if (!selected) die(`no tested fixed Gray screen period: ${JSON.stringify(periodSearch)}`);
const PERIOD = selected.period;

// Each aligned train patch covers 60x18 complete screen periods. Extract one
// bit per phase only after rejecting any repeated-cell disagreement.
const phaseByTone = new Map();
const repeatedCellDisagreements = [];
for (const patch of train.patches) {
  const { x, y, w, h } = patch.outputRect;
  if (x % PERIOD || y % PERIOD || w < PERIOD || h < PERIOD) die(`train patch origin is not period-aligned or is too small: ${patch.name}`);
  const phase = Array.from({ length: PERIOD }, () => Array(PERIOD).fill(0));
  for (let py = 0; py < PERIOD; ++py) for (let px = 0; px < PERIOD; ++px) {
    const first = bit(trainPixels, x + px, y + py);
    for (let row = y + py; row < y + h; row += PERIOD) for (let col = x + px; col < x + w; col += PERIOD) {
      if (bit(trainPixels, col, row) !== first) repeatedCellDisagreements.push({ tone: patch.tone, phaseX: px, phaseY: py, x: col, y: row });
    }
    phase[py][px] = first;
  }
  phaseByTone.set(patch.tone, phase);
}
if (repeatedCellDisagreements.length) die(`training patch is not a fixed ${PERIOD}x${PERIOD} phase tile; first=${JSON.stringify(repeatedCellDisagreements[0])}`);

const tones = [...phaseByTone.keys()].sort((a, b) => a - b);
// Candidate rule, learned only from training levels: each screen cell is on
// through its largest observed on-level. Applying it at a held-out level is a
// blind prediction, not an observed mapping for that level.
const threshold = Array.from({ length: PERIOD }, () => Array(PERIOD).fill(-1));
const monotonicViolationExamples = [];
let monotonicViolationCount = 0;
for (let py = 0; py < PERIOD; ++py) for (let px = 0; px < PERIOD; ++px) {
  let seenOff = false;
  for (const tone of tones) {
    const value = phaseByTone.get(tone)[py][px];
    if (value) {
      if (seenOff) {
        ++monotonicViolationCount;
        if (monotonicViolationExamples.length < 16) monotonicViolationExamples.push({ phaseX: px, phaseY: py, tone });
      }
      threshold[py][px] = tone;
    } else seenOff = true;
  }
}

function trainToneAt(x, y) {
  for (const patch of train.patches) {
    const rect = patch.outputRect;
    if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h) return { tone: patch.tone, region: "patch", patch };
  }
  // These reproduce the known input markers exactly, in output coordinates.
  if ((x >= 36 && x < 9036 && y < 18) || (x < 18 && y >= 36 && y < HEIGHT - 36) || (x >= 9520 && x < 9538 && y >= 36 && y < HEIGHT - 36)) return { tone: 0, region: "marker" };
  return { tone: 255, region: "background" };
}
function heldToneAt(x, y) {
  for (const patch of held.patches) {
    const rect = patch.outputRect;
    if (x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h) return { tone: patch.tone, region: "patch", patch };
  }
  return { tone: 255, region: "background" };
}
function prediction(tone, x, y) { return tone <= threshold[y % PERIOD][x % PERIOD] ? 1 : 0; }
function edgeClass(info, x, y) {
  if (info.region !== "patch") return info.region;
  const r = info.patch.outputRect;
  return x - r.x < PERIOD || r.x + r.w - 1 - x < PERIOD || y - r.y < PERIOD || r.y + r.h - 1 - y < PERIOD ? "patch-edge" : "patch-interior";
}
function compare(pixels, toneAt) {
  const byRegion = {}, byTone = {}, first = [];
  let total = 0;
  for (let y = 0; y < HEIGHT; ++y) for (let x = 0; x < WIDTH; ++x) {
    const info = toneAt(x, y), expected = prediction(info.tone, x, y), actual = bit(pixels, x, y);
    if (expected === actual) continue;
    ++total;
    const region = edgeClass(info, x, y);
    byRegion[region] = (byRegion[region] || 0) + 1;
    byTone[info.tone] = (byTone[info.tone] || 0) + 1;
    if (first.length < 16) first.push({ x, y, tone: info.tone, region, expected, actual, phaseX: x % PERIOD, phaseY: y % PERIOD, threshold: threshold[y % PERIOD][x % PERIOD] });
  }
  return { total, byRegion, byTone, first };
}

const trainingComparison = compare(trainPixels, trainToneAt);
const heldOutComparison = compare(heldPixels, heldToneAt);
const result = {
  scope: "offline bitmap-only candidate derivation; no filter/CUPS/backend/network/printer operation",
  captures: { training: { name: train.name, pbmSha256: train.decoded.pbmSha256 }, heldOut: { name: held.name, pbmSha256: held.decoded.pbmSha256 } },
  training: { tones, period: `${PERIOD}x${PERIOD}`, periodSearch, repeatedCellDisagreements: repeatedCellDisagreements.length, monotonicViolations: { count: monotonicViolationCount, examples: monotonicViolationExamples }, fullBitmapComparison: trainingComparison },
  heldOut: { tones: held.patches.map(p => p.tone), shift: { inputPixels: 1, outputX: 2, outputY: 1 }, fullBitmapComparison: heldOutComparison },
  rule: "per phase cell, output bit = (tone <= largest observed training tone with bit=1); held-out inputs were not used to form or alter thresholds",
  conclusion: trainingComparison.total === 0 && heldOutComparison.total === 0 ? "exact held-out bitmap match (measured evidence only)" : "candidate does not reproduce all pixels: grayscale prototype remains blocked"
};
writeFileSync(`${captureDir}/screen-heldout-model.json`, JSON.stringify(result, null, 2) + "\n");
console.log(`gray-screen-heldout: training-mismatches=${trainingComparison.total} heldout-mismatches=${heldOutComparison.total} report=${captureDir}/screen-heldout-model.json`);
