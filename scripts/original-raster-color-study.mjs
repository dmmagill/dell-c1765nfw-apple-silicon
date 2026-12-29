#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline-only Rosetta reference study. cupsfilter runs dlthm1z with a retained
// CUPS Raster file; stdout is captured locally and no backend is invoked.
import { execFileSync, spawnSync } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync, mkdtempSync, readFileSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { resolve } from "node:path";

const PPD="/etc/cups/ppd/Dell_Original_Driver.ppd", FILTER="/usr/libexec/cups/filter/dlthm1z", DEC="/opt/homebrew/bin/jbgtopbm";
const ROOT="/private/tmp/dell-hbpl-lut-study.cEmboe", COLOR="/private/tmp/dell-hbpl-color-analysis.Sr8I3t";
const fixtures=[
  ["rgb-grid",`${COLOR}/rgb-grid.ras`], ["gray-ramp",`${COLOR}/gray-ramp.ras`],
  ["red-steps",`${ROOT}/red-train.ras`], ["green-steps",`${ROOT}/green-train.ras`], ["blue-steps",`${ROOT}/blue-train.ras`],
  ["cyan-steps",`${ROOT}/cyan-train.ras`], ["magenta-steps",`${ROOT}/magenta-train.ras`], ["yellow-steps",`${ROOT}/yellow-train.ras`],
  ["phase-shift-0",`${COLOR}/shift-0.ras`], ["phase-shift-1",`${COLOR}/shift-1.ras`]
];
const variants=[
  ["standard-auto-toner-off",{}], ["photo-auto-toner-off",{ImageType:"Photo"}], ["graphics-auto-toner-off",{ImageType:"Graphics"}],
  ["standard-standard-toner-off",{Screen:"Standard"}], ["standard-fineness-toner-off",{Screen:"Fineness"}], ["standard-gradation-toner-off",{Screen:"Gradation"}],
  ["standard-auto-toner-on",{TonerMode:"True"}]
];
function die(m){throw Error(m)}; function sha(b){return createHash("sha256").update(b).digest("hex")}
function le24(b,o){return b[o]|b[o+1]<<8|b[o+2]<<16}
function parse(stream){const ps=stream.indexOf(Buffer.from([27,80,83,60]));if(ps<0)die("missing PS");const len=[26,30,34,38].map(o=>le24(stream,ps+o)),total=stream.readUInt32LE(ps+16),start=ps+64;if(len.reduce((a,b)=>a+b,0)!==total)die("invalid plane lengths");let at=start;return len.map(n=>{const x=stream.subarray(at,at+n);at+=n;return x})}
function pbm(p){const b=readFileSync(p);let at=0;const tok=()=>{while(b[at]<=32)at++;const s=at;while(b[at]>32)at++;return b.subarray(s,at).toString()};if(tok()!=="P4"||+tok()!==10240||+tok()!==6828||b[at]>32)die(`bad PBM ${p}`);return b.subarray(at+1)}
function metrics(b){let ones=0;for(const x of b){let v=x;while(v){v&=v-1;ones++}}return {sha256:sha(b),assertedBits:ones}}
function compare(a,b){let different=0,first=null;for(let i=0;i<a.length;i++){const d=a[i]^b[i];if(d){different+=d.toString(2).split("1").length-1;if(!first){const bit=7-Math.floor(Math.log2(d));first={x:(i%1280)*8+bit,y:Math.floor(i/1280)}}}}return {differentBits:different,firstDifference:first}}
let out=null;for(let i=2;i<process.argv.length;i++){if(process.argv[i]==="--output-dir")out=resolve(process.argv[++i]);else die("usage: original-raster-color-study.mjs [--output-dir new-dir]")};out??=mkdtempSync(`${tmpdir()}/dell-original-raster-study-`);if(!existsSync(out))die(`output directory missing: ${out}`);
for(const [,path] of fixtures)if(!existsSync(path))die(`missing retained fixture ${path}`);
const runs=[]; const baseOpts={ColorModel:"RGB",PageSize:"A4",ImageType:"Standard",Screen:"Auto",TonerMode:"False"};
function run(name,input,variant){const opts={...baseOpts,...variant};const optionString=Object.entries(opts).map(([k,v])=>`${k}=${v}`).join(" ");const args=["-e","-p",PPD,"-i","application/vnd.cups-raster","-m","printer/foo",...Object.entries(opts).flatMap(([k,v])=>["-o",`${k}=${v}`]),input];const result=spawnSync("cupsfilter",args,{env:{...process.env,DEVICE_URI:"file:///dev/null"},encoding:null,maxBuffer:32*1024*1024});const log=(result.stderr||Buffer.alloc(0)).toString();if(result.error||result.status!==0)die(`${name}: cupsfilter failed: ${log||result.error?.message||`exit ${result.status}`}`);if(/(?:Connecting to|Connected to|backend|socket:\/\/)/i.test(log))die(`${name}: unexpected connection/backend transcript in filter log`);
const stream=Buffer.from(result.stdout||Buffer.alloc(0));const prn=`${out}/${name}.prn`,logPath=`${out}/${name}.log`;writeFileSync(prn,stream);writeFileSync(logPath,log);const planes=parse(stream),decoded=[];for(let i=0;i<4;i++){const j=`${out}/${name}-${i}.jbg`,p=`${out}/${name}-${i}.pbm`;writeFileSync(j,planes[i]);execFileSync(DEC,[j,p],{stdio:"pipe"});decoded.push(pbm(p))}return {name,input,optionString,prnBytes:stream.length,prnSha256:sha(stream),logPath,planes:decoded.map(metrics),decoded}}
// Baseline runs cover every fixture; option variants vary exactly one PPD factor on rgb-grid.
for(const [name,input] of fixtures)runs.push(run(`${name}-standard-auto-toner-off`,input,{}));
for(const [name,variant] of variants.slice(1))runs.push(run(`rgb-grid-${name}`,`${COLOR}/rgb-grid.ras`,variant));
const baseline=runs.find(r=>r.name==="rgb-grid-standard-auto-toner-off");
for(const r of runs)r.comparedToRgbGridBaseline=r===baseline?null:r.decoded.map((p,i)=>compare(p,baseline.decoded[i]));
for(const r of runs)delete r.decoded;
const report={scope:"offline reference only; x86_64 dlthm1z invoked by cupsfilter, stdout captured locally; no backend is invoked and DEVICE_URI=file:///dev/null",originalFilter: FILTER,fixtures:fixtures.map(([name,input])=>({name,input})),runs,observedVsDeductions:{observed:"Plane coverage and bit differences are decoded measurements only.",deductions:"Numeric lane-to-toner names remain provisional; RGB LUT/UCR interpolation, StartScreen callback selection, per-plane phase, and TonerMode coverage effect are not inferred from this runner alone."},networkCheck:"cupsfilter invokes a filter chain only, never a CUPS backend; every run sets DEVICE_URI=file:///dev/null. The local logs/output have no connection transcript. sandbox-exec could not be used because sandbox_apply is disallowed in this environment."};
writeFileSync(`${out}/report.json`,JSON.stringify(report,null,2)+"\n");console.log(`original-raster-study: runs=${runs.length} output=${out}`);
