#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Validates the bounded pre-screen observation from the disposable unlock probe.
// No toner names or raw-raster coordinate are assumed here.
import fs from 'node:fs';

const [tracePath] = process.argv.slice(2);
if (!tracePath) throw new Error('usage: validate-prescreen-probe.mjs TRACE');

const samples = new Map();
const converted = new Map();
const samplePattern = /^pre-screen source=(\d+) call=(\d+) callbackRow=(\d+) p=.* i268=([0-9a-f]{8}) i269=([0-9a-f]{8}) i270=([0-9a-f]{8}) i271=([0-9a-f]{8}) packed67=([0-9a-f]{2}\/[0-9a-f]{2}\/[0-9a-f]{2}\/[0-9a-f]{2})$/;
const convertedPattern = /^converted source=(\d+) call=(\d+) callbackRow=(\d+) i268=([0-9a-f]{8}) i269=([0-9a-f]{8}) i270=([0-9a-f]{8}) i271=([0-9a-f]{8})$/;
for (const line of fs.readFileSync(tracePath, 'utf8').trimEnd().split('\n')) {
  let match = samplePattern.exec(line);
  if (match) {
    samples.set(`${match[1]}:${match[2]}`, { row: Number(match[3]), values: match.slice(4, 8), packed: match[8] });
    continue;
  }
  match = convertedPattern.exec(line);
  if (match) converted.set(`${match[1]}:${match[2]}`, { row: Number(match[3]), values: match.slice(4, 8) });
}
const failures = [];
for (const [key, sample] of samples) {
  const source = converted.get(key);
  if (!source || source.row !== sample.row || source.values.join() !== sample.values.join()) {
    failures.push({ key, sample, converted: source ?? null });
  }
}
console.log(JSON.stringify({
  observations: samples.size,
  matchingConvertedToPrescreen: samples.size - failures.length,
  failures,
  source0Call54: samples.get('0:54') ?? null,
}, null, 2));
if (!samples.size || failures.length) process.exitCode = 1;
