#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline comparison of the literal record-6 converter replay with the
// parity-gated, pre-screen numeric-lane captures.  This is intentionally
// separate from the ScreenBit2ShiftCMYK replay.
import { createHash } from "node:crypto";
import { closeSync, openSync, readSync, readFileSync, writeFileSync } from "node:fs";
import { convertRecord6Profile } from "./replay-rgb-four-slice.mjs";

const [manifestPath, captureName, recordsPath, outPath] = process.argv.slice(2);
if (![manifestPath, captureName, recordsPath, outPath].every(Boolean) || !["exactGrid", "heldOut", "third"].includes(captureName))
  throw Error("usage: compare-rgb-converter-capture.mjs MANIFEST exactGrid|heldOut|third CMRP-records OUTPUT.json");
const W=4769,H=6828,HEADER=1800,BPL=14307,LINE=5120, MAGIC=0x50524d43, HEADER_BYTES=72, RECORD=HEADER_BYTES+4*LINE+4*1280;
const sha=b=>createHash("sha256").update(b).digest("hex");
const manifest=JSON.parse(readFileSync(manifestPath)); const capture=manifest[captureName];
const fixed={ColorModel:"RGB",PageSize:"A4",Resolution:"600dpi",ImageType:"Standard",Screen:"Auto",TonerMode:"False"};
for(const [key,value] of Object.entries(fixed)) if(manifest.options[key]!==value) throw Error(`unsupported ${key}=${manifest.options[key]}`);
const raster=readFileSync(capture.raster.path);
if(raster.length!==HEADER+H*BPL) throw Error(`unexpected raster length ${raster.length}`);
const fd=openSync(recordsPath,"r"); const record=Buffer.alloc(RECORD); const rows=new Set();
const lanes=Array.from({length:4},()=>({comparedBytes:0,mismatchingBytes:0,firstMismatch:null}));
const branch={ordinaryInputs:0,whitePadding:0};
try {
  for(let ordinal=0;;ordinal++) {
    const got=readSync(fd,record,0,RECORD,null); if(got===0) break; if(got!==RECORD) throw Error(`truncated record ${ordinal}: ${got}/${RECORD}`);
    if(record.readUInt32LE(0)!==MAGIC) throw Error(`not a CMRP record ${ordinal}`);
    const source=record.readUInt32LE(4),call=record.readUInt32LE(8),counter=record.readUInt32LE(12),increment=record.readUInt32LE(16),curve=record.readUInt32LE(20),lineBytes=record.readUInt32LE(24);
    const y=4*call+source;
    if(source>3||y>=H||counter!==y||increment!==4||curve!==0||lineBytes!==LINE||rows.has(y)) throw Error(`unsupported row state record=${ordinal} source=${source} call=${call} y=${y}`);
    rows.add(y); const sampleAt=HEADER_BYTES;
    for(let x=0;x<LINE;x++) {
      let rgb, actual;
      if(x<W) { const at=HEADER+y*BPL+3*x; rgb=[raster[at],raster[at+1],raster[at+2]]; actual=convertRecord6Profile(rgb,1).output; if(actual[0]||actual[1]||actual[2]||actual[3]) branch.ordinaryInputs++; }
      else { rgb=[255,255,255]; actual=[0,0,0,0]; branch.whitePadding++; }
      const expected=[]; for(let q=0;q<4;q++) expected.push(record[sampleAt+q*LINE+x]);
      for(let q=0;q<4;q++) { const lane=lanes[q]; lane.comparedBytes++; if(expected[q]!==actual[q]) { lane.mismatchingBytes++; if(!lane.firstMismatch) { const converted=x<W?convertRecord6Profile(rgb,1):null, state=converted?.ordinary; lane.firstMismatch={captureRecord:ordinal,source,call,callbackRow:y,raster:{x:x<W?x:null,y,rgb},expectedNumericLanes:expected,observedNumericLanes:actual,branch:converted?.branch,lut:state?{baseOffsets:state.axes.map(v=>v.base),fractions:state.axes.map(v=>v.fraction),tetrahedralAxisOrder:state.order,weights:state.weights,nodeOffsets:state.node}:null,sourceInstructions:["LutTableInfo 0x3a819..0x3a899","DEFRGB2CMYK 0xb19c..0xb3fd","Buffer2LineCMYK direct numeric-lane split"]}; } } }
    }
  }
} finally { closeSync(fd); }
if(rows.size!==H) throw Error(`incomplete row capture ${rows.size}/${H}`);
const result={scope:"offline comparison only; original filter, installed driver, queues, and printer untouched",profile:"RGB/A4/600dpi/Standard/Auto/TonerMode=False; HTMethod=0x44; numeric lanes only",provenance:{manifest:{path:manifestPath,sha256:sha(readFileSync(manifestPath))},raster:{...capture.raster,actualSha256:sha(raster)},records:{path:recordsPath,sha256:sha(readFileSync(recordsPath)),bytes:RECORD*H,rows:H},originalStream:capture.run.prnSha256,options:manifest.options},mapping:"CMRP source/call maps to row=4*call+source; samples 0..4768 map to CUPS RGB bytes; samples 4769..5119 are the independently proven white extension",statusHandling:"The profile comparison explicitly supplies status&3=1. For RGB 00/00/00 this is independently confirmed by the observed record-6 endpoint b4/bf/a4/fb; no other status-dependent branch is claimed.",coverage:branch,lanes,exact:lanes.every(l=>l.mismatchingBytes===0),limits:"This proves or rejects numeric slice equality for the observed profile. It does not assign toner names, reproduce an unobserved alternate status-buffer branch, or enable RGB output."};
writeFileSync(outPath,JSON.stringify(result,null,2)+"\n"); console.log(JSON.stringify({outPath,exact:result.exact,lanes,coverage:branch}));
