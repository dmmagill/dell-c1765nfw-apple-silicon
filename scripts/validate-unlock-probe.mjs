#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline validation for the disposable dlthm1z unlock-callback probe.
// It checks only the statically proven route: source s / callback call n
// stores packed segments 0..3 into decoded payload rows 4*n+s, mapped to
// payload planes 2,1,0,3 respectively.  It does not assign toner names.
import fs from 'node:fs';
import path from 'node:path';

const [tracePath, planeDirectory, prefix] = process.argv.slice(2);
if (!tracePath || !planeDirectory || !prefix) {
  throw new Error('usage: validate-unlock-probe.mjs TRACE PBM_DIRECTORY PREFIX');
}

function pbmPayload(file) {
  const bytes = fs.readFileSync(file);
  let newlines = 0;
  let offset = 0;
  while (offset < bytes.length && newlines !== 3) {
    if (bytes[offset++] === 0x0a) newlines += 1;
  }
  if (newlines !== 3) throw new Error(`invalid retained PBM header: ${file}`);
  return bytes.subarray(offset);
}

const planes = [0, 1, 2, 3].map((plane) =>
  pbmPayload(path.join(planeDirectory, `${prefix}-${plane}.pbm`)));
const planeForSegment = [2, 1, 0, 3];
const pattern = /^unlock source=(\d+) call=(\d+) .* s0=[0-9a-f]{16} s0b67=([0-9a-f]{2}) s1b67=([0-9a-f]{2}) s2b67=([0-9a-f]{2}) s3b67=([0-9a-f]{2}) /;
let checked = 0;
const failures = [];
for (const line of fs.readFileSync(tracePath, 'utf8').split('\n')) {
  const match = pattern.exec(line);
  if (!match) continue;
  const source = Number(match[1]);
  const call = Number(match[2]);
  const row = 4 * call + source;
  if (row >= 6828) continue;
  for (let segment = 0; segment !== 4; segment += 1) {
    const actual = Number.parseInt(match[3 + segment], 16);
    const plane = planeForSegment[segment];
    const expected = planes[plane][row * 1280 + 67];
    checked += 1;
    if (actual !== expected && failures.length < 16) {
      failures.push({ source, call, row, segment, plane, actual, expected });
    }
  }
}
const result = { checked, failures, status: failures.length ? 'failed' : 'passed' };
console.log(JSON.stringify(result, null, 2));
if (!checked || failures.length) process.exitCode = 1;
