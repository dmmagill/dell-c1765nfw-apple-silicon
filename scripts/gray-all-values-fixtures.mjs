#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Generates offline true-CUPS-Gray fixtures only; it never runs a filter or
// communicates with a printer.
import { createHash } from "node:crypto";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { resolve } from "node:path";

const output = process.argv[2];
if (!output) throw new Error("usage: gray-all-values-fixtures.mjs OUTPUT_DIRECTORY");
const templatePath = "/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-original-gray-standard-xWTP4j/gray-standard-train.ras";
const HEADER = 1800, WIDTH = 4769, HEIGHT = 6828, BPL = 4769;
const PATCH_W = 252, PATCH_H = 240, COLS = 16, ROWS = 16;
const sha256 = bytes => createHash("sha256").update(bytes).digest("hex");

const template = readFileSync(templatePath);
if (template.length !== HEADER + WIDTH * HEIGHT) throw new Error("retained Gray template geometry changed");
mkdirSync(output, { recursive: true });

function build(name, startX, startY, valueAt) {
  const bytes = Buffer.alloc(template.length, 0xff);
  template.copy(bytes, 0, 0, HEADER);
  const patches = [];
  for (let row = 0; row < ROWS; ++row) for (let column = 0; column < COLS; ++column) {
    const value = valueAt(row * COLS + column);
    const x = startX + column * PATCH_W, y = startY + row * PATCH_H;
    if (x + PATCH_W > WIDTH || y + PATCH_H > HEIGHT) throw new Error("patch geometry exceeds A4 raster");
    for (let line = y; line < y + PATCH_H; ++line) bytes.fill(value, HEADER + line * BPL + x, HEADER + line * BPL + x + PATCH_W);
    patches.push({ row, column, x, y, width: PATCH_W, height: PATCH_H, value });
  }
  const path = resolve(output, `${name}.ras`);
  writeFileSync(path, bytes);
  return { path, sha256: sha256(bytes), patches };
}

// Training starts on the recovered horizontal 36-sample and vertical 6-row
// callback periods.  Held-out shifts by half of each period and uses a full
// permutation of 0..255 (73 is coprime with 256), so it cannot be fitted by
// changing patch order or phase after the training result is seen.
const training = build("gray-all-values-phase-aligned", 216, 216, index => index);
const heldout = build("gray-all-values-shifted-permuted", 234, 219, index => (index * 73 + 19) & 255);
const manifest = {
  scope: "offline fixture generation only; no CUPS invocation, queue, backend, network, or printer",
  geometry: { cupsGray: `${WIDTH}x${HEIGHT}`, bytesPerLine: BPL, bitsPerPixel: 8, patch: `${PATCH_W}x${PATCH_H}`, layout: "16x16" },
  training: { ...training, phase: { x: "216 mod 36 = 0", y: "216 mod 6 = 0" }, values: "row-major 0..255" },
  heldout: { ...heldout, phase: { x: "234 mod 36 = 18", y: "219 mod 6 = 3" }, values: "(index*73+19) mod 256" }
};
writeFileSync(resolve(output, "manifest.json"), JSON.stringify(manifest, null, 2) + "\n");
console.log(JSON.stringify(manifest, null, 2));
