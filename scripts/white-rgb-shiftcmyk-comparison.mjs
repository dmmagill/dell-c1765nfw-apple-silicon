#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline-only reconstruction of the resolved white-RGB ScreenBit2ShiftCMYK
// path. It reads retained files; it never loads a filter, opens CUPS, or
// contacts a printer.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";

const dylib="/Library/Printers/Dell/lib/dlthm1zcl.dylib";
const lut="/Library/Printers/Dell/lib/dlthm1zlut.dat";
const raster="/private/tmp/dell-hbpl-planes.vCL6xl/white.ras";
const planes=["C","M","Y","K"].map(q=>`/private/tmp/dell-arm64-jbig.Q4v6I3/m0-white-${q}.pbm`);
const output=process.argv[2]||"/private/tmp/dell-white-rgb-shiftcmyk-comparison.json";
const HEADER=1800, SOURCE_WIDTH=4769, SOURCE_HEIGHT=6828, SOURCE_BPL=14307;
const LINE_SAMPLES=5120, OUTPUT_WIDTH=10240, OUTPUT_BPL=1280, RECORD6=0x1cce4;
const info=0xa4310, bases=[0xa36e0,0xa3920,0xa3b60,0xa3df0];
const sha=x=>createHash("sha256").update(x).digest("hex");
const die=x=>{throw Error(x)};
function p4(path){const b=readFileSync(path);let o=0;const token=()=>{while(b[o]<=32)o++;const a=o;while(b[o]>32)o++;return b.subarray(a,o).toString()};if(token()!=="P4"||+token()!==OUTPUT_WIDTH||+token()!==SOURCE_HEIGHT)die(`unexpected PBM geometry: ${path}`);if(b[o]>32)die(`missing PBM separator: ${path}`);const pixels=b.subarray(o+1);if(pixels.length!==OUTPUT_BPL*SOURCE_HEIGHT)die(`unexpected PBM payload: ${path}`);return {path,sha256:sha(b),pixels};}

const lib=readFileSync(dylib), tableInfo=[0,1,2,3].map(q=>({
  width:lib.readUInt32LE(info+q*12), height:lib.readUInt32LE(info+q*12+4), phase:lib.readUInt32LE(info+q*12+8),
  bytes:lib.subarray(bases[q],bases[q]+lib.readUInt32LE(info+q*12)*lib.readUInt32LE(info+q*12+4))
}));
const source=readFileSync(raster);if(source.length!==HEADER+SOURCE_BPL*SOURCE_HEIGHT)die("unexpected retained CUPS Raster geometry");
for(let y=0;y<SOURCE_HEIGHT;y++)for(let x=0;x<SOURCE_BPL;x++)if(source[HEADER+y*SOURCE_BPL+x]!==255)die(`white raster is not all 0xff at byte ${x}, row ${y}`);
const l=readFileSync(lut), record6White=Array.from(l.subarray(RECORD6+16*1156+16*68+16*4,RECORD6+16*1156+16*68+16*4+4));
// DEFRGB2CMYK has a distinct all-white fast path before its record-6 lookup:
// 0xb19c loads the four bytes beginning at RGB[p], masks them with the
// 0x00ffffff BigEndianWhite value initialized at 0x7c7c, and branches at
// 0xb1ab when all RGB bytes are ff.  0xb1ad then writes a zero u32 to
// R+0x88+4*p.  This retained white raster meets that predicate at every pixel.
const samples=[0,0,0,0];

// Exact arithmetic/packs from ScreenBit2ShiftCMYK at 0x39404. Its resolved
// state is S+0=0, S+4=1, S+8=0, Normal table dimensions, and masks below.
// S+8=0 skips the TONERSAVECURVE branch; it is not silently omitted.
// StartScreen first writes 80 40 20 10 08 04 02 01, then the resolved
// nonzero-dimension branch at 0x377ca applies its SSE word-3/shuffle transform
// before registering ScreenBit2ShiftCMYK. These are the eight bytes that the
// callback at 0x39666 subsequently reads; using the pre-transform bytes would
// repeat the rejected direct model.
const masks=[0x80,0xc1,0x60,0x30,0x18,0x0c,0x06,0x03];
// The retained all-white raster takes this same converter branch on every row.
// With four zero samples, every callback comparison is below its first table
// byte, so every one of the 6,828 output rows remains the cleared zero line.
const predicted=tableInfo.map(()=>Buffer.alloc(OUTPUT_BPL*SOURCE_HEIGHT));
const first=[];
for(let x=0;x<LINE_SAMPLES;x++)for(let q=0;q<4;q++){
  const t=tableInfo[q], row=0%t.height, col=(3*x)%t.width, values=[t.bytes[row*t.width+col],t.bytes[row*t.width+col+1],t.bytes[row*t.width+col+2]];
  const v=samples[q], a=masks[2*(x%4)], b=masks[2*(x%4)+1];
  const code=v<values[0]?0:v>=values[2]?(a|b):v>=values[1]?a:b;
  predicted[q][x>>2]|=code;
  if(x===0)first.push({numericPlane:q,inputByte:v,thresholds:values,masks:[a,b],coordinate:{sourceX:x,tableRow:row,tableColumn:col},code});
}
const actual=planes.map(p4), comparisons=actual.map((p,q)=>{let mismatch=-1;for(let i=0;i<p.pixels.length;i++)if(p.pixels[i]!==predicted[q][i]){mismatch=i;break}return {numericPlane:q,capture:p.path,captureSha256:p.sha256,predictedSha256:sha(predicted[q]),equal:mismatch<0,firstMismatch:mismatch<0?null:{byte:mismatch,x:(mismatch*8),y:Math.floor(mismatch/OUTPUT_BPL),expected:predicted[q][mismatch],actual:p.pixels[mismatch],inputBytes:samples,table:{width:tableInfo[q].width,height:tableInfo[q].height,phase:tableInfo[q].phase},masks:[masks[2*((mismatch*4)%4)],masks[2*((mismatch*4)%4)+1]],callbackState:{counterBefore:0,counterAfter:1,tonerSaveEnabled:false}}};});
const report={
  scope:"offline retained white-RGB comparison; production filter and ARM64 raster diagnostic are untouched",
  resolvedPath:{HTMethod:"0x44",outputCode:4,"R+0x2c":3,"L+0x0c":4,screen:"Normal compiled tables",callback:"ScreenBit2ShiftCMYK @ 0x39404",lineProducer:"Buffer2LineCMYK: R+0x88+4*i+q -> (*(R+0x98))[q][i]"},
  inputs:{raster:{path:raster,sha256:sha(source),bytes:source.length,allRasterBytesAre255:true,geometry:{width:SOURCE_WIDTH,height:SOURCE_HEIGHT,bytesPerLine:SOURCE_BPL}},converter:{allWhiteFastPath:{predicate:"DEFRGB2CMYK 0xb19c..0xb1ab: (u32 RGB[p] & 0x00ffffff) == 0x00ffffff",result:"0xb1ad writes u32 0 to R+0x88+4*p",firstPixelInput:[255,255,255],firstPixelOutput:samples},record6NormalPathOnly:{path:lut,offset:RECORD6+16*1156+16*68+16*4,bytes:record6White,note:"not consumed by the all-white fast path"}},callbackState:{counterBefore:0,counterIncrement:1,tonerSaveState:"S+8=0, so the proven TONERSAVECURVE branch is skipped",lineSamples:LINE_SAMPLES,preShiftMasks:[0x80,0x40,0x20,0x10,0x08,0x04,0x02,0x01],masks,maskTransform:"StartScreen 0x377ca..0x377fa: unpack 16-bit words with 3, multiply words by 3, then pshufb"}},
  tables:tableInfo.map((t,q)=>({numericPlane:q,width:t.width,height:t.height,phase:t.phase,address:`0x${bases[q].toString(16)}`,sha256:sha(t.bytes)})),
  firstPixelState:first,comparisons,
  result:comparisons.every(x=>x.equal)?"exact match for this all-white retained job":"mismatch reported above without parameter fitting",
  limits:"The content reconstruction is sufficient only for this all-white fast-path comparison. The live R+0x98 pointer addresses/allocation and generic row-feeding ABI remain unobserved; this result does not establish them or generalize to non-white raster input."
};
writeFileSync(output,JSON.stringify(report,null,2)+"\n");
console.log(JSON.stringify({output,result:report.result,comparisons:comparisons.map(x=>({numericPlane:x.numericPlane,equal:x.equal,firstMismatch:x.firstMismatch}))}));
