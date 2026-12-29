#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline instruction-literal replay of one retained exact-grid patch. No
// filter, CUPS service, queue, socket, or production component is used.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";

const grid="/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-lut-grid-study-kWEH1I";
const dylib="/Library/Printers/Dell/lib/dlthm1zcl.dylib";
const out=process.argv[2]||"/private/tmp/dell-exact-grid-shiftcmyk-replay.json";
const PW=10240,PH=6828,BPL=1280,HEADER=1800,SOURCE_BPL=14307,info=0xa4310,bases=[0xa36e0,0xa3920,0xa3b60,0xa3df0];
const sha=x=>createHash("sha256").update(x).digest("hex"); const die=x=>{throw Error(x)};
function p4(path){const b=readFileSync(path);let o=0;const tok=()=>{while(b[o]<=32)o++;const s=o;while(b[o]>32)o++;return b.subarray(s,o).toString()};if(tok()!=="P4"||+tok()!==PW||+tok()!==PH||b[o]>32)die(`bad PBM ${path}`);return b.subarray(o+1)}
const report=JSON.parse(readFileSync(`${grid}/report.json`));
// Node 0 (black) takes DEFRGB2CMYK's endpoint fallback. This is the first
// retained node that reaches the ordinary four-lane interpolation branch.
const node=report.allGrid.run.patches.find(p=>p.r===0&&p.g===0&&p.b===1);
if(!node)die("first ordinary exact-grid node missing");
const options=report.allGrid.run.options;
if(options.ColorModel!=="RGB"||options.PageSize!=="A4"||options.ImageType!=="Standard"||options.Screen!=="Auto"||options.TonerMode!=="False") die(`unexpected exact-grid settings: ${JSON.stringify(options)}`);
const raster=readFileSync(report.allGrid.raster.path);
if(sha(raster)!==report.allGrid.raster.sha256 || raster.length!==HEADER+SOURCE_BPL*PH) die("exact-grid raster provenance/geometry mismatch");
let badSource=null;for(let y=node.y;y<node.y+node.h&&!badSource;y++)for(let x=node.x;x<node.x+node.w;x++){const at=HEADER+y*SOURCE_BPL+x*3,actual=[raster[at],raster[at+1],raster[at+2]];if(actual.some((v,i)=>v!==node.rgb[i])){badSource={x,y,actual,expected:node.rgb};break}}
if(badSource)die(`RGB 0/0/16 patch provenance mismatch: ${JSON.stringify(badSource)}`);
const lib=readFileSync(dylib), tables=bases.map((base,q)=>{const w=lib.readUInt32LE(info+12*q),h=lib.readUInt32LE(info+12*q+4),phase=lib.readUInt32LE(info+12*q+8);return {q,w,h,phase,bytes:lib.subarray(base,base+w*h)}});
const masks=[0x80,0xc1,0x60,0x30,0x18,0x0c,0x06,0x03];
const actual=[0,1,2,3].map(q=>p4(`${grid}/record6-grid-standard-auto-false-${q}.pbm`));
// The retained capture parser numbers streams in HBPL order Y/M/C/K. The
// established callback routing is segment 0->ID1/C->payload 2,
// 1->ID2/M->payload 1, 2->ID3/Y->payload 0, 3->ID0/K->payload 3.
const payloadForNumeric=[2,1,0,3];
// Measured by the local x86_64 offline probe of the original library after
// running its own LutTableInfo(17,1,1,1) support-table constructor and loading
// the selected record-6 and paired record-3 buffers. This is not the raw
// record-6 node (which is [0,0,20,0]).
const converterSamples=[148,119,64,199];
const expected=Array.from({length:4},()=>Array.from({length:node.h},()=>Buffer.alloc(node.w/4)));
const first=[]; let firstMismatch=null, mismatches=[0,0,0,0];
function state(q,sourceX,sourceY){const t=tables[q],counter=sourceY,row=counter%t.h,col=(Math.floor(counter/t.h)+3*sourceX)%t.w,ts=[t.bytes[row*t.w+col],t.bytes[row*t.w+col+1],t.bytes[row*t.w+col+2]],v=converterSamples[q],a=masks[2*(sourceX%4)],b=masks[2*(sourceX%4)+1],code=v<ts[0]?0:v>=ts[2]?((a+b)&0xff):v>=ts[1]?a:b;return {numericPlane:q,converterByte:v,splitSample:v,coordinate:{sourceX,sourceY,counter,row,column:col},thresholds:ts,masks:[a,b],code}}
for(let y=0;y<node.h;y++) for(let x=0;x<node.w;x++) for(let q=0;q<4;q++) {
  // ScreenBit2ShiftCMYK: S+0 begins at zero and advances by S+4 == 1 per
  // input line; it uses source x, row=(S+0)%height, col=(S+0/height+3*x)%width.
  const t=tables[q], counter=node.y+y, row=counter%t.h, col=(Math.floor(counter/t.h)+3*(node.x+x))%t.w;
  // ScreenBit2ShiftCMYK's sample index starts at zero at the full incoming
  // line, not at a chart-patch boundary.  This patch begins at source x=270.
  const ts=[t.bytes[row*t.w+col],t.bytes[row*t.w+col+1],t.bytes[row*t.w+col+2]], v=converterSamples[q], a=masks[2*((node.x+x)%4)],b=masks[2*((node.x+x)%4)+1];
  const code=v<ts[0]?0:v>=ts[2]?((a+b)&0xff):v>=ts[1]?a:b;
  expected[q][y][x>>2]|=code;
  if(x===0&&y===0)first.push(state(q,node.x,node.y));
}
for(let q=0;q<4;q++) for(let y=0;y<node.h;y++) for(let x=0;x<node.w*2;x++) {const e=(expected[q][y][x>>3]>>(7-(x&7)))&1, ax=node.x*2+x, ay=node.y+y, payloadPlane=payloadForNumeric[q], a=(actual[payloadPlane][ay*BPL+(ax>>3)]>>(7-(ax&7)))&1;if(e!==a){mismatches[q]++;if(!firstMismatch)firstMismatch={numericPlane:q,payloadPlane,source:{rgb:node.rgb,node:{r:node.r,g:node.g,b:node.b},rect:{x:node.x,y:node.y,w:node.w,h:node.h}},pixel:{x:ax,y:ay,sourceX:node.x+(x>>1),sourceY:ay,expected:e,actual:a},callback:state(q,node.x+(x>>1),ay)}}}
const result={scope:"offline same-raster replay of retained exact-grid patch; production and ARM64 unchanged",node,provenance:{raster:{path:report.allGrid.raster.path,sha256:sha(raster),patchVerified:true,sourcePixels:node.w*node.h,rgb:node.rgb},capture:{path:report.allGrid.run.prn,sha256:report.allGrid.run.prnSha256,options},descriptor:{inputCode:2,outputCode:4,HTMethod:"0x44",screenByte:0,sourceScreenByte:"R+0x75=0",tonerMode:false},screenState:"Normal compiled tables; ScreenBit2ShiftCMYK; S+0/S+4/S+8=0/1/0"},ordinaryConverterEvidence:{rawRecord6Node:node.record6,supportTableProbe:{constructor:"LutTableInfo(17,1,1,1)",records:"6 at +0x7838 and paired 3 at +0xc4fc",converterOutput:converterSamples}},screen:{state:{initialCounter:0,increment:1,tonerSaveState:0,masks},tables:tables.map(t=>({numericPlane:t.q,payloadPlane:payloadForNumeric[t.q],width:t.w,height:t.h,phase:t.phase,sha256:sha(t.bytes)}))},firstPixel:first,comparison:{sameRasterAndJob:true,mismatches,totalBits:node.w*2*node.h*4,firstMismatch,exact:!firstMismatch},limits:"No values are fitted. A mismatch stops this replay; it does not justify extending to the rest of the grid or changing the ARM64 path."};
writeFileSync(out,JSON.stringify(result,null,2)+"\n"); console.log(JSON.stringify({out,node:node.rgb,comparison:result.comparison}));
