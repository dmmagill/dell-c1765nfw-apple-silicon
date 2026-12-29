#!/usr/bin/env node
import { execFileSync } from "node:child_process";
import { mkdtempSync, readFileSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { encodeMinimalT82 } from "./clean-room-t82-minimal.mjs";
const decoder=process.env.JBIG_JBGTOPBM||"/opt/homebrew/bin/jbgtopbm";
const native=process.env.DELL_NATIVE_T82_HELPER;
// Do not add runs, odd widths, or multi-stripe inputs until the one-bit LPS
// Exhaustive small regressions plus a fixed 4x4 coverage corpus.  No larger
// or multi-stripe input is enabled.
const cases=[]; for (const [width,height] of [[1,1],[1,2],[2,1],[2,2],[3,3]]) for(let value=0;value<(1<<(width*height));value++) cases.push({name:`${width}x${height}-${value.toString(2).padStart(width*height,"0")}`,width,height,bits:Array.from({length:width*height},(_,i)=>(value>>(width*height-1-i))&1)});
const add4=(name,bits)=>cases.push({name:`4x4-${name}`,width:4,height:4,bits});
const grid=(f)=>Array.from({length:16},(_,i)=>f(i%4,Math.floor(i/4)));
add4("zero",grid(()=>0)); add4("one",grid(()=>1));
add4("checker-a",grid((x,y)=>(x+y)&1)); add4("checker-b",grid((x,y)=>1-((x+y)&1)));
for(let row=0;row<4;row++)add4(`row-${row}`,grid((_,y)=>Number(y===row)));
for(let col=0;col<4;col++)add4(`col-${col}`,grid((x)=>Number(x===col)));
for(let bit=0;bit<16;bit++)add4(`impulse-${bit}`,grid((x,y)=>Number(y*4+x===bit)));
for(const seed of [0x1,0x5,0x17,0x2d,0x51,0x79,0xa7,0xe3]){let state=seed;add4(`prng-${seed.toString(16)}`,Array.from({length:16},()=>{state=(state*13+7)&255;return state>>7;}));}
// Found by a local exhaustive 4x4 search; retain these to cover byte-output
// paths that the visual corpus cannot reach at this geometry.
add4("byteout-multi",[..."0000011100001011"].map(Number));
add4("byteout-carry",[..."0000111001110111"].map(Number));
const addSelected=(width,height,name,bits)=>cases.push({name:`${width}x${height}-${name}`,width,height,bits});
for(const width of [7,8,9,15,16,17])for(const height of [3,4]){
  const gridN=(f)=>Array.from({length:width*height},(_,i)=>f(i%width,Math.floor(i/width)));
  addSelected(width,height,"zero",gridN(()=>0)); addSelected(width,height,"one",gridN(()=>1));
  addSelected(width,height,"rows",gridN((_,y)=>y&1)); addSelected(width,height,"cols",gridN((x)=>x&1));
  for(const [label,x,y] of [["edge-tl",0,0],["edge-tr",width-1,0],["edge-bl",0,height-1],["edge-br",width-1,height-1],["edge-left-mid",0,Math.floor(height/2)],["edge-right-mid",width-1,Math.floor(height/2)]]) addSelected(width,height,label,gridN((px,py)=>Number(px===x&&py===y)));
  for(const seed of [0x1,0x5,0xa7,0xe3]){let state=seed;addSelected(width,height,`prng-${seed.toString(16)}`,Array.from({length:width*height},()=>{state=(state*13+7)&255;return state>>7;}));}
}
// Deterministically found by a local 7x3 search; forces a protected 0xff.
addSelected(7,3,"stuffing-target",[..."100100101111101001000"].map(Number));
const productionWidth=10240;
// Keep the 60 production-width inputs lazy: a 10,240×128 bitmap is useful
// coverage, but retaining every fixture as a JavaScript number array would
// obscure the encoder's actual memory use.
const addProduction=(height,name,makeBits)=>cases.push({name:`10240x${height}-${name}`,width:productionWidth,height,makeBits,traceMode:"edges"});
for(const height of [1,2,127,128]){
  const gridP=(f)=>Array.from({length:productionWidth*height},(_,i)=>f(i%productionWidth,Math.floor(i/productionWidth)));
  addProduction(height,"zero",()=>gridP(()=>0)); addProduction(height,"one",()=>gridP(()=>1));
  addProduction(height,"bits",()=>gridP((x)=>x&1)); addProduction(height,"rows",()=>gridP((_,y)=>y&1));
  addProduction(height,"prng",()=>{let state=0x1;return Array.from({length:productionWidth*height},()=>{state=(state*1664525+1013904223)>>>0;return state>>>31;});});
  for(const x of [0,7,8,9,10239])for(const [edge,y] of [["top",0],["bottom",height-1]])addProduction(height,`impulse-${x}-${edge}`,()=>gridP((px,py)=>Number(px===x&&py===y)));
}
// Recovered profile: L0=128.  These are the only enabled multi-stripe
// geometries; they exercise the first and (where present) second boundary.
const addMulti=(height,name,makeBits)=>cases.push({name:`10240x${height}-${name}`,width:productionWidth,height,makeBits,traceMode:"edges",multiStripe:true});
for(const height of [129,256,257]){
  const gridM=(f)=>Array.from({length:productionWidth*height},(_,i)=>f(i%productionWidth,Math.floor(i/productionWidth)));
  addMulti(height,"zero",()=>gridM(()=>0)); addMulti(height,"one",()=>gridM(()=>1));
  addMulti(height,"rows",()=>gridM((_,y)=>y&1));
  addMulti(height,"prng",()=>{let state=0x1;return Array.from({length:productionWidth*height},()=>{state=(state*1664525+1013904223)>>>0;return state>>>31;});});
  const boundaries=[127,128,...(height>256?[255,256]:[])];
  for(const y of boundaries)for(const x of [0,productionWidth-1])addMulti(height,`impulse-${x}-row-${y}`,()=>gridM((px,py)=>Number(px===x&&py===y)));
}
function readP4(path,width,height) { const b = readFileSync(path); let at = 0; const token = () => { while (b[at] <= 0x20) at++; const start = at; while (b[at] > 0x20) at++; return b.subarray(start, at).toString("ascii"); }; if (token() !== "P4" || Number(token()) !== width || Number(token()) !== height || b[at] > 0x20) throw new Error("unexpected decoder PBM header"); return b.subarray(at + 1); }
function stripeMarkers(stream) { const markers=[]; for(let i=20;i<stream.length;i++){if(stream[i]!==0xff)continue;const next=stream[++i];if(next===0)continue;if(next===2||next===3)markers.push(next);else throw new Error(`unexpected marker ff${next.toString(16)}`);} return markers; }
let maxRss=0;
for(const test of cases){const {name,width,height,traceMode,multiStripe}=test,bits=test.bits??test.makeBits(),r=encodeMinimalT82({bits,width,height,traceMode}),d=mkdtempSync(`${tmpdir()}/dell-t82-minimal-`),j=`${d}/${name}.jbg`,p=`${d}/${name}.pbm`,t=`${d}/${name}.trace.json`;writeFileSync(j,r.stream);writeFileSync(t,JSON.stringify({raw:r.raw.toString("hex"),protected:r.protected.toString("hex"),termination:r.termination,stripeEndings:r.stripeEndings,outputEvents:r.outputEvents,trace:r.trace},null,2));let error="";try{if(native){const raw=Buffer.alloc(Math.ceil(width/8)*height);for(let i=0;i<bits.length;i++){const x=i%width;raw[Math.floor(i/width)*Math.ceil(width/8)+(x>>3)]|=bits[i]<<(7-(x&7));}const nj=`${d}/${name}.native.jbg`;writeFileSync(`${d}/${name}.raw`,raw);execFileSync(native,["--native-t82",`${d}/${name}.raw`,nj,String(width),String(height)],{stdio:"pipe"});const n=readFileSync(nj);if(!n.equals(r.stream)){let i=0;while(i<n.length&&i<r.stream.length&&n[i]===r.stream[i])i++;error=`native stream byte ${i}: ${n[i]} != ${r.stream[i]}`;}}const bih=r.stream.subarray(0,20);if(!error&&(bih.length!==20||bih[0]!==0||bih[1]!==0||bih[2]!==1||bih[3]!==0||bih.readUInt32BE(4)!==width||bih.readUInt32BE(8)!==height||bih[16]!==0||bih[17]!==0||bih[18]!==0||bih[19]!==0x40))error="unexpected BIH fields";if(!error&&multiStripe){const expected=Math.ceil(height/128),markers=stripeMarkers(r.stream);if(r.stripeEndings.length!==expected||markers.length!==expected||markers.some(marker=>marker!==3))error=`stripe markers ${markers.join(",")} != ${expected} ff03 endings`; }execFileSync(decoder,[j,p],{stdio:"pipe"});const data=readP4(p,width,height),stride=Math.ceil(width/8),padding=width&7?((1<<(8-(width&7)))-1):0;if(!error&&data.length!==stride*height)error=`PBM payload bytes ${data.length} != ${stride*height}`;for(let row=0;!error&&row<height;row++){if(padding&&(data[row*stride+stride-1]&padding))error=`nonzero PBM padding in row ${row}`;for(let column=0;!error&&column<width;column++){const actual=(data[row*stride+(column>>3)]>>(7-(column&7)))&1;if(actual!==bits[row*width+column])error=`pixel (${column},${row}) ${actual} != ${bits[row*width+column]}`;}}}catch(e){error=e.stderr?.toString()||e.message;}const rss=process.memoryUsage().rss;maxRss=Math.max(maxRss,rss);console.log(`${name}: ${error?`FAIL ${error}`:"PASS"} rss-bytes=${rss} artifacts=${d}`);if(error)process.exitCode=1;}
console.log(`memory: max-rss-bytes=${maxRss}`);
