#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline PBM analysis only: no filter, CUPS, backend, network, or printer use.
import { readFileSync, writeFileSync } from "node:fs";
import { resolve } from "node:path";

const PERIOD = 72;
const TILE_BYTES = (PERIOD / 8) * PERIOD;
const die = message => { throw new Error(message); };
let captureDir = null;
for (let i = 2; i < process.argv.length; ++i) {
  if (process.argv[i] === "--capture-dir") captureDir = resolve(process.argv[++i]);
  else die("usage: gray-standard-tile-monotonic-audit.mjs --capture-dir retained-gray-study-directory");
}
if (!captureDir) die("--capture-dir is required");

const report = JSON.parse(readFileSync(`${captureDir}/report.json`, "utf8"));
const train = report.runs.find(run => run.name === "gray-standard-train-a");
const held = report.runs.find(run => run.name === "gray-standard-heldout-shifted");
if (!train || !held) die("required Gray training and held-out records are absent");

function readTile(label, tone) {
  const path = `${captureDir}/gray-tone-tiles/${label}-tone-${tone}-phase-72.pbm`;
  const data = readFileSync(path);
  const header = Buffer.from(`P4\n${PERIOD} ${PERIOD}\n`, "ascii");
  if (data.length !== header.length + TILE_BYTES || !data.subarray(0, header.length).equals(header)) {
    die(`invalid ${PERIOD}x${PERIOD} P4 tile: ${path}`);
  }
  return { path, bytes: data.subarray(header.length) };
}
const bit = (bytes, x, y) => (bytes[y * (PERIOD / 8) + (x >> 3)] >> (7 - (x & 7))) & 1;
const training = [...train.patches].sort((a, b) => a.tone - b.tone).map(patch => ({ tone: patch.tone, ...readTile("train", patch.tone) }));
const heldOut = [...held.patches].sort((a, b) => a.tone - b.tone).map(patch => ({ tone: patch.tone, ...readTile("heldout", patch.tone) }));

let offEvents = 0, onEvents = 0;
const changingCells = [];
for (let y = 0; y < PERIOD; ++y) for (let x = 0; x < PERIOD; ++x) {
  const sequence = training.map(tile => ({ tone: tile.tone, asserted: bit(tile.bytes, x, y) }));
  const transitions = [];
  for (let i = 1; i < sequence.length; ++i) {
    const before = sequence[i - 1], after = sequence[i];
    if (before.asserted === after.asserted) continue;
    const direction = before.asserted ? "off" : "turn-back-on";
    if (direction === "off") ++offEvents;
    else ++onEvents;
    transitions.push({ fromTone: before.tone, toTone: after.tone, fromAsserted: before.asserted, toAsserted: after.asserted, direction });
  }
  if (transitions.length) changingCells.push({ phaseX: x, phaseY: y, sequence, transitions });
}
const cellsWithTurnBackOn = changingCells.filter(cell => cell.transitions.some(event => event.direction === "turn-back-on"));

// Held-out records are intentionally only read after deriving the training
// transition result.  This audit never assigns an untested tone a training
// tile or changes a training-derived rule from the held-out bitmap.
const heldOutDescriptive = heldOut.map(tile => ({
  tone: tile.tone,
  hammingBitsAgainstEachTrainingTile: training.map(reference => {
    let n = 0;
    for (let i = 0; i < TILE_BYTES; ++i) { let value = tile.bytes[i] ^ reference.bytes[i]; while (value) { value &= value - 1; ++n; } }
    return { trainingTone: reference.tone, hammingBits: n };
  })
}));
const result = {
  scope: "Offline retained-PBM analysis only; no filter, CUPS, backend, network, or printer operation.",
  inputToneOrder: training.map(tile => tile.tone),
  tileGeometry: { width: PERIOD, height: PERIOD, positions: PERIOD * PERIOD },
  nestedness: {
    assertedBitDirection: "Input tones are ordered dark-to-light. Strict nested monotonicity would allow asserted-to-deasserted transitions only; any deasserted-to-asserted event is a turn-back-on violation.",
    nestedAtEveryPosition: onEvents === 0,
    offEvents,
    turnBackOnEvents: onEvents,
    cellsWithAnyTransition: changingCells.length,
    cellsWithTurnBackOn: cellsWithTurnBackOn.length,
    firstTurnBackOn: cellsWithTurnBackOn.length ? cellsWithTurnBackOn[0] : null,
    everyChangingCell: changingCells
  },
  heldOutBlindValidation: {
    policy: "Computed after the training-only audit. No held-out tone is selected, interpolated, or fitted.",
    descriptiveHammingAgainstTrainingTiles: heldOutDescriptive
  },
  conclusion: onEvents === 0
    ? "The nine observed tiles are nested at every phase position, but this alone does not recover the original lookup/table rule for untested tones."
    : "The nine observed tiles are not nested at every phase position, so a per-position monotone threshold rule is contradicted by training data before held-out comparison."
};
const out = `${captureDir}/gray-tone-tile-monotonic-audit.json`;
writeFileSync(out, JSON.stringify(result, null, 2) + "\n");
console.log(JSON.stringify({ out, offEvents, turnBackOnEvents: onEvents, cellsWithAnyTransition: changingCells.length, cellsWithTurnBackOn: cellsWithTurnBackOn.length, firstTurnBackOn: result.nestedness.firstTurnBackOn }, null, 2));
