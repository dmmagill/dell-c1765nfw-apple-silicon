#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline-only matrix study for the retained controlled RGB raster. This never
// invokes a backend: all original-filter stdout is written to a local temp dir.
import { spawnSync, execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync, mkdtempSync, readFileSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { resolve, dirname } from "node:path";

const PPD="/etc/cups/ppd/Dell_Original_Driver.ppd", DEC="/opt/homebrew/bin/jbgtopbm";
const BASE_REPORT="/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-original-controlled-patches-JLtqSF/report.json";
const W=4769,H=6828,BPL=14307,PW=10240,PBPL=1280;
const types=["Standard","Photo","Graphics"], screens=["Auto","Fineness","Standard","Gradation"], toners=["False","True"];
const die=m=>{throw Error(m)}; const sha=b=>createHash("sha256").update(b).digest("hex");
const le24=(b,o)=>b[o]|b[o+1]<<8|b[o+2]<<16;
function key(o){return `${o.ImageType.toLowerCase()}-${o.Screen.toLowerCase()}-toner-${o.TonerMode==="True"?"on":"off"}`}
function parse(stream){const ps=stream.indexOf(Buffer.from([27,80,83,60]));if(ps<0)die("missing ESC PS<");const n=[26,30,34,38].map(o=>le24(stream,ps+o)),t=stream.readUInt32LE(ps+16);if(n.reduce((a,x)=>a+x,0)!==t)die("invalid plane lengths");let at=ps+64;return n.map(x=>{const p=stream.subarray(at,at+x);at+=x;return p})}
function p4(path){const b=readFileSync(path);let at=0;const t=()=>{while(b[at]<=32)at++;const s=at;while(b[at]>32)at++;return b.subarray(s,at).toString()};if(t()!=="P4"||+t()!==PW||+t()!==H||b[at]>32)die(`invalid PBM ${path}`);return b.subarray(at+1)}
function crop(b,p){const x0=p.rect.x*2,x1=(p.rect.x+p.rect.w)*2,rows=[];let bits=0;for(let y=p.rect.y;y<p.rect.y+p.rect.h;y++){const row=b.subarray(y*PBPL+(x0>>3),y*PBPL+(x1>>3));rows.push(row);for(const v of row){let q=v;while(q){q&=q-1;bits++}}}const area=(x1-x0)*p.rect.h;return {assertedBits:bits,area,coverage:bits/area,patternSha256:sha(Buffer.concat(rows))}}
function inspect(name,options,planePaths,origin){const planes=planePaths.map(p4);return {name,origin,options,fullPlaneSha256:planes.map(sha),patches:patches.map(p=>({name:p.name,rgb:p.rgb,rect:p.rect,numericPlanes:planes.map(b=>crop(b,p))}))}}
function run(out,name,options,input){const args=["-e","-p",PPD,"-i","application/vnd.cups-raster","-m","printer/foo",...Object.entries(options).flatMap(([k,v])=>["-o",`${k}=${v}`]),input];const r=spawnSync("cupsfilter",args,{env:{...process.env,DEVICE_URI:"file:///dev/null"},encoding:null,maxBuffer:32*1024*1024});const stderr=Buffer.from(r.stderr||[]).toString();if(r.error||r.status!==0)die(`${name}: ${stderr||r.error?.message||r.status}`);if(/(?:Connecting to|Connected to|backend|socket:\/\/)/i.test(stderr))die(`${name}: unexpected connection/backend log`);const s=Buffer.from(r.stdout||[]),prn=`${out}/${name}.prn`,log=`${out}/${name}.log`;writeFileSync(prn,s);writeFileSync(log,stderr);const jbg=parse(s),paths=[];for(let i=0;i<4;i++){const j=`${out}/${name}-plane${i}.jbg`,p=`${out}/${name}-plane${i}.pbm`;writeFileSync(j,jbg[i]);execFileSync(DEC,[j,p],{stdio:"pipe"});paths.push(p)}return inspect(name,options,paths,"new-offline-capture")}
let out=null;for(let i=2;i<process.argv.length;i++){if(process.argv[i]==="--output-dir")out=resolve(process.argv[++i]);else die("usage: original-raster-controlled-matrix.mjs [--output-dir path]")};if(!existsSync(BASE_REPORT)||!existsSync(PPD)||!existsSync(DEC))die("missing baseline report, PPD, or decoder");const base=JSON.parse(readFileSync(BASE_REPORT));const patches=base.runs[0].patches.map(({name,rgb,rect})=>({name,rgb,rect}));const input=base.raster.path;if(!existsSync(input))die(`missing controlled source raster ${input}`);out??=mkdtempSync(`${tmpdir()}/dell-original-controlled-matrix-`);
const oldDir=dirname(BASE_REPORT), oldByKey=new Map(base.runs.map(r=>[key(r.options),r]));const runs=[];
for(const ImageType of types)for(const Screen of screens)for(const TonerMode of toners){const options={ColorModel:"RGB",PageSize:"A4",ImageType,Screen,TonerMode},name=key(options),old=oldByKey.get(name);if(old){runs.push(inspect(name,options,[0,1,2,3].map(i=>`${oldDir}/${old.name}-plane${i}.pbm`),"existing-baseline"));}else runs.push(run(out,name,options,input));}
const byKey=new Map(runs.map(r=>[r.name,r]));const photoGraphics=toners.flatMap(TonerMode=>screens.map(Screen=>{const p=byKey.get(key({ImageType:"Photo",Screen,TonerMode})),g=byKey.get(key({ImageType:"Graphics",Screen,TonerMode}));return {screen:Screen,tonerMode:TonerMode,identicalFullPlanes:p.fullPlaneSha256.every((x,i)=>x===g.fullPlaneSha256[i])}}));
const report={scope:"offline original x86_64 reference only; no backend is invoked",networkCheck:"Every new run sets DEVICE_URI=file:///dev/null and rejects connection/backend/socket text in stderr",sourceRaster:base.raster,matrix:{imageTypes:types,screens,tonerModes:toners,cells:24,reusedExisting:runs.filter(x=>x.origin==="existing-baseline").length,newOfflineCaptures:runs.filter(x=>x.origin!=="existing-baseline").length},photoGraphics,runs};
writeFileSync(`${out}/report.json`,JSON.stringify(report,null,2)+"\n");
const tsv=["run\torigin\timageType\tscreen\ttonerMode\tpatch\trgb\tnumericPlane\tassertedBits\tarea\tcoverage\tpatternSha256"];
for(const r of runs)for(const p of r.patches)for(let i=0;i<4;i++){const n=p.numericPlanes[i];tsv.push([r.name,r.origin,r.options.ImageType,r.options.Screen,r.options.TonerMode,p.name,p.rgb.join(","),i,n.assertedBits,n.area,n.coverage,n.patternSha256].join("\t"));}
writeFileSync(`${out}/patch-coverage.tsv`,tsv.join("\n")+"\n");
console.log(`controlled-matrix: reused=${report.matrix.reusedExisting} new=${report.matrix.newOfflineCaptures} output=${out}`);
