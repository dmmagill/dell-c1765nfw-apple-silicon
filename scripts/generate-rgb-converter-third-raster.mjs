#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Produces a deterministic, independently patterned RGB CUPS Raster using a
// previously CUPS-generated A4/600 header.  It is offline fixture generation.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";
const [templatePath,outPath]=process.argv.slice(2);
if(!templatePath||!outPath) throw Error("usage: generate-rgb-converter-third-raster.mjs TEMPLATE.ras OUTPUT.ras");
const H=6828,W=4769,BPL=14307,HEADER=1800,expected=HEADER+H*BPL;
const out=Buffer.from(readFileSync(templatePath)); if(out.length!==expected) throw Error(`unexpected template size ${out.length}`);
for(let y=0;y<H;y++) for(let x=0;x<W;x++) { const at=HEADER+y*BPL+3*x; out[at]=(37*x+13*y+17)&255; out[at+1]=(19*x+29*y+71)&255; out[at+2]=(53*x+7*y+131)&255; }
writeFileSync(outPath,out); console.log(JSON.stringify({outPath,bytes:out.length,sha256:createHash("sha256").update(out).digest("hex"),pattern:"r=(37*x+13*y+17)&255; g=(19*x+29*y+71)&255; b=(53*x+7*y+131)&255"}));
