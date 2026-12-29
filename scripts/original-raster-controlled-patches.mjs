#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline-only x86_64 Dell reference experiment.  This intentionally has no
// ARM64-filter or printer path: cupsfilter's stdout is retained locally.
import { spawnSync, execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync, mkdtempSync, readFileSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { resolve } from "node:path";

const PPD="/etc/cups/ppd/Dell_Original_Driver.ppd";
const DEC="/opt/homebrew/bin/jbgtopbm";
const TEMPLATE="/private/tmp/dell-hbpl-color-analysis.Sr8I3t/rgb-grid.ras";
const W=4769,H=6828,BPL=14307,HEADER=1800, PW=10240,PBPL=1280;
const base={ColorModel:"RGB",PageSize:"A4",ImageType:"Standard",Screen:"Auto",TonerMode:"False"};
const variants=[
  ["standard-auto-toner-off",{}],
  ["photo-auto-toner-off",{ImageType:"Photo"}],
  ["graphics-auto-toner-off",{ImageType:"Graphics"}],
  ["standard-auto-toner-on",{TonerMode:"True"}]
];
// All rectangles are well inside the printable raster.  The first three rows
// isolate neutral/full-primary families; row four has one-channel steps from
// white; row five is deliberately dark and mixed for K/UCR comparison.
const patches=[
  ["white",255,255,255], ["black",0,0,0], ["red",255,0,0], ["green",0,255,0],
  ["blue",0,0,255], ["cyan",0,255,255], ["magenta",255,0,255], ["yellow",255,255,0],
  ["neutral-192",192,192,192], ["neutral-128",128,128,128], ["neutral-64",64,64,64], ["neutral-32",32,32,32],
  ["r-224-from-white",224,255,255], ["g-224-from-white",255,224,255], ["b-224-from-white",255,255,224], ["dark-mix-96-64-32",96,64,32],
  ["r-192-from-white",192,255,255], ["g-192-from-white",255,192,255], ["b-192-from-white",255,255,192], ["dark-mix-32-64-96",32,64,96]
].map(([name,r,g,b],i)=>({name,rgb:[r,g,b],x:200+(i%4)*1120,y:200+Math.floor(i/4)*1300,w:1050,h:1200}));

const die=m=>{throw Error(m)};
const sha=b=>createHash("sha256").update(b).digest("hex");
const le24=(b,o)=>b[o]|b[o+1]<<8|b[o+2]<<16;
function parse(stream) {
  const ps=stream.indexOf(Buffer.from([27,80,83,60])); if(ps<0)die("missing ESC PS<");
  const lengths=[26,30,34,38].map(o=>le24(stream,ps+o)), total=stream.readUInt32LE(ps+16);
  if(lengths.reduce((a,n)=>a+n,0)!==total)die("invalid HBPL plane lengths");
  let at=ps+64; return lengths.map(n=>{const p=stream.subarray(at,at+n);at+=n;return p});
}
function p4(path) {
  const b=readFileSync(path); let at=0;
  const token=()=>{while(b[at]<=32)at++;const start=at;while(b[at]>32)at++;return b.subarray(start,at).toString()};
  if(token()!=="P4"||+token()!==PW||+token()!==H||b[at]>32)die(`unexpected PBM ${path}`);
  return b.subarray(at+1);
}
function coverage(bitmap,patch) {
  let ones=0; const x0=patch.x*2,x1=(patch.x+patch.w)*2;
  for(let y=patch.y;y<patch.y+patch.h;y++) for(let x=x0;x<x1;x++) ones+=(bitmap[y*PBPL+(x>>3)]>>(7-(x&7)))&1;
  return {assertedBits:ones,area:(x1-x0)*patch.h,coverage:ones/((x1-x0)*patch.h)};
}
function makeRaster(path) {
  const template=readFileSync(TEMPLATE); if(template.length!==HEADER+BPL*H)die("retained raster geometry changed");
  const raster=Buffer.alloc(template.length,255); template.copy(raster,0,0,HEADER);
  for(const p of patches) for(let y=p.y;y<p.y+p.h;y++) for(let x=p.x;x<p.x+p.w;x++) {
    const at=HEADER+y*BPL+x*3; raster[at]=p.rgb[0];raster[at+1]=p.rgb[1];raster[at+2]=p.rgb[2];
  }
  writeFileSync(path,raster); return {bytes:raster.length,sha256:sha(raster),headerSha256:sha(raster.subarray(0,HEADER))};
}
function run(out,name,input,overrides) {
  const opts={...base,...overrides}; const args=["-e","-p",PPD,"-i","application/vnd.cups-raster","-m","printer/foo",...Object.entries(opts).flatMap(([k,v])=>["-o",`${k}=${v}`]),input];
  const r=spawnSync("cupsfilter",args,{env:{...process.env,DEVICE_URI:"file:///dev/null"},encoding:null,maxBuffer:32*1024*1024});
  const stderr=Buffer.from(r.stderr||[]).toString();
  if(r.error||r.status!==0)die(`${name}: cupsfilter failed: ${stderr||r.error?.message||r.status}`);
  if(/(?:Connecting to|Connected to|backend|socket:\/\/)/i.test(stderr))die(`${name}: unexpected connection/backend log`);
  const stream=Buffer.from(r.stdout||[]), prn=`${out}/${name}.prn`, log=`${out}/${name}.log`; writeFileSync(prn,stream);writeFileSync(log,stderr);
  const planeBytes=parse(stream), decoded=[];
  for(let i=0;i<4;i++){const j=`${out}/${name}-plane${i}.jbg`, p=`${out}/${name}-plane${i}.pbm`;writeFileSync(j,planeBytes[i]);execFileSync(DEC,[j,p],{stdio:"pipe"});decoded.push(p4(p));}
  return {name,sourceRaster:input,options:opts,prn,prnBytes:stream.length,prnSha256:sha(stream),log,planeLengths:planeBytes.map(p=>p.length),patches:patches.map(p=>({name:p.name,rgb:p.rgb,rect:{x:p.x,y:p.y,w:p.w,h:p.h},numericPlaneCoverage:decoded.map(b=>coverage(b,p))}))};
}
let out;for(let i=2;i<process.argv.length;i++){if(process.argv[i]==="--output-dir")out=resolve(process.argv[++i]);else die("usage: original-raster-controlled-patches.mjs [--output-dir path]")};out??=mkdtempSync(`${tmpdir()}/dell-original-controlled-patches-`);if(!existsSync(TEMPLATE)||!existsSync(PPD)||!existsSync(DEC))die("required retained raster, PPD, or jbgtopbm is absent");
const raster=`${out}/controlled-rgb-patches.ras`, rasterInfo=makeRaster(raster);
const runs=variants.map(([name,overrides])=>run(out,name,raster,overrides));
const report={scope:"offline x86_64 reference only; cupsfilter stdout captured locally; no CUPS backend is invoked",networkCheck:"DEVICE_URI=file:///dev/null for every run; stderr was rejected if it named a connection, backend, or socket",raster:{path:raster,geometry:{width:W,height:H,bitsPerPixel:24,bytesPerLine:BPL},...rasterInfo},runs};
writeFileSync(`${out}/report.json`,JSON.stringify(report,null,2)+"\n");console.log(`controlled-raster-study: runs=${runs.length} output=${out}`);
