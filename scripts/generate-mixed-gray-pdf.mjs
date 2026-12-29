#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Generates a local PDF fixture only. It never invokes CUPS, a queue, a
// backend, network I/O, or a printer.
import { execFileSync } from "node:child_process";
import { resolve } from "node:path";
import { writeFileSync } from "node:fs";

const output = process.argv[2];
if (!output || !resolve(output).startsWith("/")) {
  throw new Error("usage: generate-mixed-gray-pdf.mjs /absolute/output.pdf");
}
const ps = resolve(output + ".source.ps");
const source = [
  "%!PS-Adobe-3.0",
  "%%BoundingBox: 0 0 595 842",
  "%%Pages: 1",
  "%%EndComments",
  "%%Page: 1 1",
  "/Helvetica findfont 18 scalefont setfont 36 800 moveto (Dell C1765 offline grayscale diagnostic) show",
  "0 setgray 0.35 setlinewidth newpath 36 774 moveto 559 774 lineto stroke",
  "/Helvetica findfont 10 scalefont setfont 36 748 moveto (Fine-line, gradient, tonal-texture, text, and patch fixture) show",
  "0.25 setgray 0.20 setlinewidth",
  "newpath 36 730 moveto 559 730 lineto stroke",
  "newpath 36 727 moveto 559 727 lineto stroke",
  "newpath 36 721 moveto 559 721 lineto stroke",
  "/Helvetica findfont 8 scalefont setfont 36 706 moveto (0.20 pt, 0.35 pt and 0.50 pt lines above; fine text below.) show",
  "% horizontal continuous grayscale gradient",
  "0 1 239 { /i exch def i 239 div setgray 36 i add 560 1 110 rectfill } for",
  "0 setgray /Helvetica findfont 10 scalefont setfont 36 545 moveto (Continuous grayscale gradient) show",
  "% deterministic photo-like tonal texture (24 x 15 nonuniform gray cells)",
  "gsave 319 560 translate",
  "0 1 14 { /y exch def 0 1 23 { /x exch def x 13 mul y 29 mul add x y mul 7 mul add 255 mod 255 div setgray x 10 mul y 8 mul 10 8 rectfill } for } for",
  "grestore",
  "0 setgray /Helvetica findfont 10 scalefont setfont 319 545 moveto (Photo-like tonal texture) show",
  "/Helvetica findfont 11 scalefont setfont 36 518 moveto (The quick brown fox jumps over the lazy dog. 0123456789) show",
  "0.45 setgray /Helvetica findfont 7 scalefont setfont 36 504 moveto (Fine text: grayscale screening validation at 600 dpi.) show",
  "% four neutral patches with white labels",
  "0 setgray 36 430 80 60 rectfill 0.25 setgray 136 430 80 60 rectfill 0.50 setgray 236 430 80 60 rectfill 0.75 setgray 336 430 80 60 rectfill",
  "1 setgray /Helvetica findfont 8 scalefont setfont 49 459 moveto (BLACK) show 149 459 moveto (75%) show 249 459 moveto (50%) show 349 459 moveto (25%) show",
  "0 setgray 0.2 setlinewidth",
  "newpath 36 390 moveto 559 390 lineto stroke newpath 36 389 moveto 559 389 lineto stroke",
  "newpath 36 370 moveto 559 370 lineto stroke newpath 36 369 moveto 559 369 lineto stroke",
  "newpath 36 350 moveto 559 350 lineto stroke newpath 36 349 moveto 559 349 lineto stroke",
  "0.55 setgray /Helvetica findfont 7 scalefont setfont 36 320 moveto (Lower page deliberately blank: page-content bounds are part of the fixture.) show",
  "showpage",
  "%%EOF",
  ""
].join("\n");
writeFileSync(ps, source);
execFileSync("/opt/homebrew/bin/ps2pdf", [ps, resolve(output)], { stdio: "pipe" });
console.log(JSON.stringify({pdf: resolve(output), postscript: ps, scope: "local fixture generation only"}, null, 2));
