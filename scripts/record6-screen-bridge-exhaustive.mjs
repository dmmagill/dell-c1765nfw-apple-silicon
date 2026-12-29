#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline analysis only: test necessary pixel-level consequences of a direct
// record-6-lane -> ordered-screen-buffer bridge. It never runs a filter.
import {readFileSync,writeFileSync} from "node:fs";
import {createHash} from "node:crypto";
const gridDir="/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-lut-grid-study-kWEH1I";
const heldDir="/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-plane3-heldout-XnZh1Z";
const out=process.argv[2]||"/private/tmp/dell-record6-screen-bridge-report.json";
const W=10240,BPL=1280,T=18;
const sha=b=>createHash("sha256").update(b).digest("hex");
function pbm(p){const b=readFileSync(p);let i=0;const tok=()=>{while(b[i]<=32)i++;let s=i;while(b[i]>32)i++;return b.subarray(s,i).toString()};if(tok()!=="P4"||+tok()!==W||+tok()!==6828)throw Error(`bad ${p}`);while(b[i]<=32)i++;return b.subarray(i)}
const bit=(b,x,y)=>(b[y*BPL+(x>>3)]>>(7-(x&7)))&1;
const G=JSON.parse(readFileSync(`${gridDir}/report.json`));
const H=JSON.parse(readFileSync(`${heldDir}/report.json`));
const train=G.allGrid.run.patches, trainPB=[0,1,2,3].map(i=>pbm(`${gridDir}/record6-grid-standard-auto-false-${i}.pbm`));
// For a pair (lane, plane), learn the best independent monotone threshold at
// each absolute 18x18 phase. The two directions are the only byte transforms
// supported here: v and 255-v. Any curve/UCR/cross-lane operation is outside
// this direct-bridge test.
function fit(lane,plane,invert){let err=0,total=0,thresholds=[];for(let py=0;py<T;py++)for(let px=0;px<T;px++){const pos=new Array(256).fill(0),neg=new Array(256).fill(0);for(const p of train){let v=p.record6[lane];if(invert)v=255-v;const y=bit(trainPB[plane],p.x*2+px,p.y+py);(y?pos:neg)[v]++}let below=0,above=neg.reduce((a,x)=>a+x,0),best=above,t=0;for(let q=0;q<256;q++){below+=pos[q];above-=neg[q];if(below+above<best){best=below+above;t=q+1}}err+=best;total+=train.length;thresholds.push(t)}return {lane,plane,invert,error:err,total,rate:err/total,thresholds};}
const fits=[];for(let p=0;p<4;p++)for(let l=0;l<4;l++)for(const inv of [false,true])fits.push(fit(l,p,inv));
function perms(a){if(a.length<2)return [a];let z=[];for(let i=0;i<a.length;i++)for(const r of perms(a.filter((_,j)=>j!==i)))z.push([a[i],...r]);return z}
const candidates=[];for(const perm of perms([0,1,2,3]))for(let mask=0;mask<16;mask++){const parts=perm.map((l,p)=>fits.find(f=>f.plane===p&&f.lane===l&&f.invert===!!(mask>>p&1)));candidates.push({assignment:perm,transforms:parts.map(x=>x.invert?"255-v":"v"),error:parts.reduce((s,x)=>s+x.error,0),rate:parts.reduce((s,x)=>s+x.error,0)/(4*324*train.length),parts});}
candidates.sort((a,b)=>a.error-b.error);const best=candidates[0];
// Record-6 corners are present in the held-out report. Use only the
// recovered trilinear grid rule for a measurement check, not to assert a
// runtime pointer identity.
function interp(corners,rgb){const f=rgb.map(v=>v&15),w=[];for(let n=0;n<8;n++){let q=1;for(let a=0;a<3;a++)q*=((n>>(2-a))&1)?f[a]:16-f[a];w.push(q)}return [0,1,2,3].map(k=>Math.floor(corners.reduce((s,c,n)=>s+c[k]*w[n],0)/4096));}
function patchLanes(p){
  // The exact targeted runs preserve the same recovered record-6 bytes.
  // Held-out half-grid points instead carry the eight record-6 corners.
  if(p.record6)return p.record6;
  if(p.gridCorners)return interp(p.gridCorners,p.rgb);
  throw Error("no recovered record-6 value for patch");
}
function predictPatch(p,plane,fit0,bitmap){let bad=0,n=0,vals=patchLanes(p);for(let py=0;py<T;py++)for(let px=0;px<T;px++){let v=vals[fit0.lane];if(fit0.invert)v=255-v;const want=v>=fit0.thresholds[py*T+px]?1:0;for(let ry=py;ry<p.h;ry+=T)for(let rx=px;rx<p.w*2;rx+=T){bad+=want!==bit(bitmap,p.x*2+rx,p.y+ry);n++}}return {bad,n,rate:bad/n}}
const held=[];for(const run of H.runs){const planes=[0,1,2,3].map(i=>pbm(`${heldDir}/${run.name}-${i}.pbm`));const stats=run.patches.map(p=>({rgb:p.rgb,planes:best.parts.map((f,i)=>predictPatch(p,i,f,planes[i]) )}));const bad=stats.reduce((s,x)=>s+x.planes.reduce((a,v)=>a+v.bad,0),0),n=stats.reduce((s,x)=>s+x.planes.reduce((a,v)=>a+v.n,0),0);held.push({name:run.name,options:run.options,error:bad,total:n,rate:bad/n,patches:stats});}
const settings=[];for(const run of G.targeted.runs){const planes=[0,1,2,3].map(i=>pbm(`${gridDir}/${run.name}-${i}.pbm`));const stats=run.patches.map(p=>({rgb:p.rgb,planes:best.parts.map((f,i)=>predictPatch(p,i,f,planes[i]) )}));const bad=stats.reduce((s,x)=>s+x.planes.reduce((a,v)=>a+v.bad,0),0),n=stats.reduce((s,x)=>s+x.planes.reduce((a,v)=>a+v.n,0),0);settings.push({name:run.name,options:run.options,error:bad,total:n,rate:bad/n,patches:stats});}
const report={scope:"offline retained-capture pixel-pattern test; no filter, queue, or printer used",training:{captures:`${gridDir}/record6-grid-standard-auto-false-[0..3].pbm`,patches:train.length,model:"per-phase monotone threshold; all 24 lane permutations and all 16 v/255-v transform masks",best:{assignment:best.assignment,transforms:best.transforms,error:best.error,total:4*324*train.length,rate:best.rate,exact:best.error===0},runnerUp:candidates.slice(1,4).map(x=>({assignment:x.assignment,transforms:x.transforms,rate:x.rate}))},heldOut:{captures:heldDir,results:held},settingValidation:{captures:gridDir,results:settings},limits:"An exact result would be measured evidence only, not pointer identity. Nonzero error rejects the tested direct bridge; this script does not model unproven cross-lane/UCR/selector operations."};
writeFileSync(out,JSON.stringify(report,null,2)+"\n");console.log(JSON.stringify({out,trainRate:best.rate,held:held.map(x=>[x.name,x.rate])}));
