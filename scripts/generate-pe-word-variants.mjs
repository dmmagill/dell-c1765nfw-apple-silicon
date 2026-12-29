#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Development-only PE isolation generator. It never sends, installs, or queues data.
import { createHash } from "node:crypto";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { resolve } from "node:path";

const argv = process.argv.slice(2);
const get = key => { const i = argv.indexOf(key); return i < 0 ? null : argv[i + 1]; };
const baselinePath = get("--baseline"), zeroPath = get("--zero"), outputDir = get("--output");
if (!baselinePath || !zeroPath || !outputDir) {
  throw Error("usage: generate-pe-word-variants.mjs --baseline BASELINE.prn --zero ZERO.prn --output DIR");
}
const marker = Buffer.from([0x1b, 0x50, 0x45, 0x3c]);
const sha256 = value => createHash("sha256").update(value).digest("hex");
const baseline = readFileSync(baselinePath), zero = readFileSync(zeroPath);
if (baseline.length !== zero.length) throw Error("baseline and zero candidate lengths differ");
const peAt = baseline.indexOf(marker), zeroPeAt = zero.indexOf(marker);
if (peAt < 0 || zeroPeAt !== peAt || baseline.indexOf(marker, peAt + 1) !== -1) throw Error("expected exactly one aligned ESC PE< record");
const diffs = [];
for (let i = 0; i < baseline.length; i++) if (baseline[i] !== zero[i]) diffs.push(i);
if (!diffs.length || diffs.some(i => i < peAt || i >= peAt + 64)) throw Error("pair differs outside its 64-byte PE record");
const relative = diffs.map(i => i - peAt);
const groups = new Map();
for (const offset of relative) {
  const word = Math.floor(offset / 4);
  if (!groups.has(word)) groups.set(word, []);
  groups.get(word).push(offset);
}
mkdirSync(outputDir, { recursive: true });
const payloadStart = (() => { const ps = baseline.indexOf(Buffer.from([0x1b, 0x50, 0x53, 0x3c])); if (ps < 0) throw Error("ESC PS< missing"); return ps + 64; })();
const lengths = [26, 30, 34, 38].map(o => baseline[payloadStart - 64 + o] | baseline[payloadStart - 64 + o + 1] << 8 | baseline[payloadStart - 64 + o + 2] << 16);
const payloadEnd = payloadStart + lengths.reduce((a, b) => a + b, 0);
const make = (name, offsets) => {
  const result = Buffer.from(baseline);
  for (const offset of offsets) result[peAt + offset] = zero[peAt + offset];
  const changed = [];
  for (let i = 0; i < result.length; i++) if (result[i] !== baseline[i]) changed.push(i);
  if (changed.length !== offsets.length || changed.some(i => !offsets.includes(i - peAt))) throw Error(`variant ${name} changed an unexpected byte`);
  if (!result.subarray(payloadStart, payloadEnd).equals(baseline.subarray(payloadStart, payloadEnd))) throw Error(`variant ${name} altered JBIG payload`);
  const path = resolve(outputDir, `${name}.REVIEW-ONLY.prn`);
  writeFileSync(path, result, { mode: 0o600 });
  return { name, path, sha256: sha256(result), bytes: result.length, changedPEOffsets: offsets };
};
const makeSurvivor = (name, survivingOffsets) => {
  const result = Buffer.from(zero);
  for (const offset of survivingOffsets) result[peAt + offset] = baseline[peAt + offset];
  const changed = [];
  for (let i = 0; i < result.length; i++) if (result[i] !== baseline[i]) changed.push(i);
  const expected = relative.filter(offset => !survivingOffsets.includes(offset));
  if (changed.length !== expected.length || changed.some(i => !expected.includes(i - peAt))) throw Error(`survivor ${name} changed an unexpected byte`);
  if (!result.subarray(payloadStart, payloadEnd).equals(baseline.subarray(payloadStart, payloadEnd))) throw Error(`survivor ${name} altered JBIG payload`);
  const path = resolve(outputDir, `${name}.REVIEW-ONLY.prn`);
  writeFileSync(path, result, { mode: 0o600 });
  return { name, path, sha256: sha256(result), bytes: result.length, survivingPEOffsets: survivingOffsets, changedPEOffsets: expected };
};
const makeZeroLiteral = (name, assignments) => {
  const result = Buffer.from(zero);
  for (const [offset, value] of assignments) result[peAt + offset] = value;
  const changed = [];
  for (let i = 0; i < result.length; i++) if (result[i] !== zero[i]) changed.push(i);
  const expected = assignments.map(([offset]) => peAt + offset);
  if (changed.length !== expected.length || changed.some((value, index) => value !== expected[index])) throw Error(`literal ${name} changed an unexpected byte`);
  if (!result.subarray(payloadStart, payloadEnd).equals(baseline.subarray(payloadStart, payloadEnd))) throw Error(`literal ${name} altered JBIG payload`);
  const path = resolve(outputDir, `${name}.REVIEW-ONLY.prn`);
  writeFileSync(path, result, { mode: 0o600 });
  return { name, path, sha256: sha256(result), bytes: result.length, zeroBaseAssignments: assignments.map(([offset, value]) => ({ offset, value })), changedAbsoluteOffsets: changed };
};
const variants = [];
const orderedGroups = [...groups];
for (const [word, offsets] of orderedGroups) variants.push(make(`pe-word-${String(word).padStart(2, "0")}-offsets-${word * 4}-${word * 4 + 3}`, offsets));
const firstHalf = orderedGroups.slice(0, 6).flatMap(([, offsets]) => offsets);
const secondHalf = orderedGroups.slice(6).flatMap(([, offsets]) => offsets);
variants.push(make("pe-groups-01-06-zeroed", firstHalf));
variants.push(make("pe-groups-07-12-zeroed", secondHalf));
const quarters = [
  orderedGroups.slice(0, 3),
  orderedGroups.slice(3, 6),
  orderedGroups.slice(6, 9),
  orderedGroups.slice(9, 12)
].map(groupSet => groupSet.flatMap(([, offsets]) => offsets));
variants.push(make("pe-groups-01-03-and-07-09-zeroed", [...quarters[0], ...quarters[2]]));
variants.push(make("pe-groups-01-03-and-10-12-zeroed", [...quarters[0], ...quarters[3]]));
variants.push(make("pe-groups-04-06-and-07-09-zeroed", [...quarters[1], ...quarters[2]]));
variants.push(make("pe-groups-04-06-and-10-12-zeroed", [...quarters[1], ...quarters[3]]));
for (let index = 0; index < orderedGroups.length; index++) {
  const [word, offsets] = orderedGroups[index];
  variants.push(makeSurvivor(`pe-survivor-group-${String(index + 1).padStart(2, "0")}-word-${String(word).padStart(2, "0")}`, offsets));
}
variants.push(make("pe-all-paired-differences-zeroed", relative));
variants.push(makeZeroLiteral("pe-all-zero-plus-offset-09-01", [[9, 0x01]]));
const manifest = {
  scope: "review-only local PE isolation; no queue, package, network, or printer action",
  baseline: { path: resolve(baselinePath), bytes: baseline.length, sha256: sha256(baseline), peAt },
  pairedZeroCandidate: { path: resolve(zeroPath), bytes: zero.length, sha256: sha256(zero), peAt: zeroPeAt },
  payload: { start: payloadStart, end: payloadEnd, lengths, sha256: sha256(baseline.subarray(payloadStart, payloadEnd)) },
  pairedDifferenceOffsets: relative,
  groups: [...groups].map(([word, offsets]) => ({ wordIndex: word, range: [word * 4, word * 4 + 3], changedPEOffsets: offsets })),
  variants
};
writeFileSync(resolve(outputDir, "manifest.json"), JSON.stringify(manifest, null, 2) + "\n", { mode: 0o600 });
process.stdout.write(JSON.stringify(manifest, null, 2) + "\n");
