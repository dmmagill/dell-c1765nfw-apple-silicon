#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline two-pixel boundary audit for the provenance-checked exact-grid run.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";

const grid="/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-lut-grid-study-kWEH1I";
const dylib="/Library/Printers/Dell/lib/dlthm1zcl.dylib";
const out=process.argv[2]||"/private/tmp/dell-exact-grid-rgb0016-boundary-audit.json";
const HEADER=1800,SOURCE_BPL=14307,PBPL=1280,info=0xa4310,bases=[0xa36e0,0xa3920,0xa3b60,0xa3df0];
const masks=[0x80,0xc1,0x60,0x30,0x18,0x0c,0x06,0x03], samples=[148,119,64,199], payloadForSegment=[2,1,0,3];
const sha=b=>createHash("sha256").update(b).digest("hex");
function p4(path){const b=readFileSync(path);let o=0;const word=()=>{while(b[o]<=32)o++;const s=o;while(b[o]>32)o++;return b.subarray(s,o).toString()};if(word()!=="P4"||+word()!==10240||+word()!==6828||b[o]>32)throw Error(`bad PBM ${path}`);return b.subarray(o+1)}
const report=JSON.parse(readFileSync(`${grid}/report.json`));
const node=report.allGrid.run.patches.find(p=>p.r===0&&p.g===0&&p.b===1); if(!node)throw Error("missing RGB 0/0/16 patch");
const raster=readFileSync(report.allGrid.raster.path);if(sha(raster)!==report.allGrid.raster.sha256)throw Error("wrong source raster");
const decoded=[0,1,2,3].map(q=>p4(`${grid}/record6-grid-standard-auto-false-${q}.pbm`)),lib=readFileSync(dylib);
function sourceRgb(x,y){const at=HEADER+y*SOURCE_BPL+x*3;return Array.from(raster.subarray(at,at+3))}
function bit(q,x,y){return(decoded[q][y*PBPL+(x>>3)]>>(7-(x&7)))&1}
function trace(sourceX,sourceY,allowOrdinary){const printerX=sourceX*2, entries=[];for(let q=0;q<4;q++){const w=lib.readUInt32LE(info+q*12),h=lib.readUInt32LE(info+q*12+4),row=sourceY%h,column=(Math.floor(sourceY/h)+3*sourceX)%w,at=bases[q]+row*w+column,thresholds=[lib[at],lib[at+1],lib[at+2]],pair=[masks[2*(sourceX%4)],masks[2*(sourceX%4)+1]],sample=allowOrdinary?samples[q]:null,code=sample===null?null:sample<thresholds[0]?0:sample>=thresholds[2]?(pair[0]|pair[1]):sample>=thresholds[1]?pair[0]:pair[1],payload=payloadForSegment[q];entries.push({segment:q,payloadPlane:payload,normalTable:{base:`0x${bases[q].toString(16)}`,row,column,entry:`0x${at.toString(16)}`,thresholds},sample,maskBytes:pair.map(v=>`0x${v.toString(16).padStart(2,"0")}`),predictedPackedCode:code===null?null:`0x${code.toString(16).padStart(2,"0")}`,decodedBitAtPrinterX:bit(payload,printerX,sourceY),decodedPair:[bit(payload,printerX,sourceY),bit(payload,printerX+1,sourceY)]})}const rawByte=decoded[2][sourceY*PBPL+(printerX>>3)];return {source:{x:sourceX,y:sourceY,rgb:sourceRgb(sourceX,sourceY)},printer:{x:printerX,y:sourceY,byteOffset:sourceY*PBPL+(printerX>>3),sharedPayload2Byte:`0x${rawByte.toString(16).padStart(2,"0")}`},entries}}
const left=trace(269,216,false), right=trace(270,216,true);
const result={scope:"offline provenance-matched boundary audit; no filter, queue, socket, or production component used",provenance:{rasterSha256:sha(raster),captureSha256:report.allGrid.run.prnSha256,options:report.allGrid.run.options,patch:{rgb:node.rgb,x:node.x,y:node.y,w:node.w,h:node.h},coordinateMapping:"chart generator places source patch x=270..323 at decoded printer x=540..647 (2 output pixels/source sample); x=539 maps to preceding source x=269"},callbackState:{counter:216,increment:1,tonerSaveState:0,coordinateRule:"row=counter%height; column=(floor(counter/height)+3*sourceX)%width; masks are indexed by full-line sourceX%4"},left,right,findings:{boundaryIsChartEdgeNotScreenPeriod:"printer x=540 is divisible by 18, but the proven source-patch edge is x=270 and the callback table columns advance 75->78 across 269->270; the two-pixel mapping, not an 18-pixel reset, causes this boundary",leftSamples:"unknown: source RGB 0/0/0 takes DEFRGB2CMYK endpoint fallback, while [148,119,64,199] is proven only for ordinary RGB 0/0/16",firstOrdinaryMismatch:{segment:0,payloadPlane:2,printer:{x:540,y:216},predictedBit:0,decodedBit:right.entries[0].decodedBitAtPrinterX}}};
writeFileSync(out,JSON.stringify(result,null,2)+"\n"); console.log(JSON.stringify({out,left:left.source,right:right.source,first:result.findings.firstOrdinaryMismatch}));
