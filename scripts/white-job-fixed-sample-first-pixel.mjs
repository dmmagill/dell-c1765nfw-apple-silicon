#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline trace of one ScreenBit2ShiftCMYK pixel with the fixed ordinary-RGB
// converter samples. It reads only retained original-library data and PBMs.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";

const dylib="/Library/Printers/Dell/lib/dlthm1zcl.dylib";
const out=process.argv[2]||"/private/tmp/dell-white-job-fixed-sample-first-pixel.json";
const info=0xa4310, bases=[0xa36e0,0xa3920,0xa3b60,0xa3df0];
const samples=[148,119,64,199];
const masks=[0x80,0xc1,0x60,0x30,0x18,0x0c,0x06,0x03];
// Established callback segment -> retained HBPL payload order.
const payloadForSegment=[2,1,0,3];
const sha=b=>createHash("sha256").update(b).digest("hex");
const lib=readFileSync(dylib);
const initial={counter:0,increment:1,tonerSaveState:0,tonerSaveEnabled:false};
const segments=[0,1,2,3].map(q=>{
  const width=lib.readUInt32LE(info+12*q), height=lib.readUInt32LE(info+12*q+4), phase=lib.readUInt32LE(info+12*q+8);
  const row=initial.counter%height, column=(Math.floor(initial.counter/height)+3*0)%width;
  const entry=bases[q]+row*width+column;
  const threshold=[lib[entry],lib[entry+1],lib[entry+2]], sample=samples[q], pair=[masks[0],masks[1]];
  const code=sample<threshold[0] ? 0 : sample>=threshold[2] ? (pair[0]|pair[1]) : sample>=threshold[1] ? pair[0] : pair[1];
  const payload=payloadForSegment[q];
  return {
    segment:q, converterSample:sample,
    normalTable:{base:`0x${bases[q].toString(16)}`,width,height,storedPhase:phase,entry:`0x${entry.toString(16)}`,row,column,threshold},
    comparison: sample<threshold[0] ? "sample < threshold[0]" : sample>=threshold[2] ? "sample >= threshold[2]" : sample>=threshold[1] ? "sample >= threshold[1]" : "threshold[0] <= sample < threshold[1]",
    maskBytes:pair.map(x=>`0x${x.toString(16).padStart(2,"0")}`),
    result:{packedCode:`0x${code.toString(16).padStart(2,"0")}`,callbackOutput:{byteOffset:0,sourceSampleX:0},payloadPlane:payload}
  };
});
const report={
  scope:"offline fixed-sample trace; production filter and ARM64 diagnostic unchanged",
  samples, callbackInitialState:initial,
  coordinateRule:"row = counter mod height; column = floor(counter / height) + 3*x, modulo width; x=0 and counter=0 produce row=0,column=0",
  segments,
  comparisonNotPerformed:"The retained white decoded PBMs are not compared here: this fixed ordinary-RGB input belongs to RGB 0/0/16, while the white job's all-white fast path supplies [0,0,0,0].",
  limits:"No sample, table, phase, or mask was fitted or changed. Use exact-grid-shiftcmyk-replay.mjs for the same-raster RGB 0/0/16 comparison."
};
writeFileSync(out,JSON.stringify(report,null,2)+"\n");
console.log(JSON.stringify({out,comparisonNotPerformed:report.comparisonNotPerformed,segments:segments.map(s=>({q:s.segment,code:s.result.packedCode,payloadPlane:s.result.payloadPlane}))}));
