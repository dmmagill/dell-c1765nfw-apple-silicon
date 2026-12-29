#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline reverse constraints for one constant converter byte per numeric
// segment over the interior of the retained RGB 0/0/16 patch.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";

const grid="/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-lut-grid-study-kWEH1I",libPath="/Library/Printers/Dell/lib/dlthm1zcl.dylib";
const out=process.argv[2]||"/private/tmp/dell-exact-grid-rgb0016-sample-constraints.json";
const PBPL=1280,info=0xa4310,bases=[0xa36e0,0xa3920,0xa3b60,0xa3df0],masks=[0x80,0xc1,0x60,0x30,0x18,0x0c,0x06,0x03],payloadForSegment=[2,1,0,3],support=[148,119,64,199];
const sha=b=>createHash("sha256").update(b).digest("hex");
function p4(path){const b=readFileSync(path);let o=0;const word=()=>{while(b[o]<=32)o++;const s=o;while(b[o]>32)o++;return b.subarray(s,o).toString()};if(word()!=="P4"||+word()!==10240||+word()!==6828||b[o]>32)throw Error(`bad PBM ${path}`);return b.subarray(o+1)}
function ranges(values){if(!values.length)return[];const a=[];let s=values[0],p=s;for(const v of values.slice(1)){if(v===p+1){p=v;continue}a.push(s===p?`${s}`:`${s}-${p}`);s=p=v}a.push(s===p?`${s}`:`${s}-${p}`);return a}
const report=JSON.parse(readFileSync(`${grid}/report.json`)),node=report.allGrid.run.patches.find(p=>p.r===0&&p.g===0&&p.b===1);if(!node)throw Error("missing node");
const lib=readFileSync(libPath),actual=[0,1,2,3].map(q=>p4(`${grid}/record6-grid-standard-auto-false-${q}.pbm`));
// Use only complete four-sample groups strictly inside the 54-pixel patch.
// This excludes the preceding black patch and both outer partial groups.
const groups=[];for(let sx=node.x+2;sx+3<node.x+node.w;sx+=4)if(sx%4===0)groups.push(sx);
if(!groups.length)throw Error("no complete interior groups");
function code(v,t,a,b){return v<t[0]?0:v>=t[2]?((a+b)&0xff):v>=t[1]?a:b}
function predicted(q,v,sx,y){const w=lib.readUInt32LE(info+12*q),h=lib.readUInt32LE(info+12*q+4),row=y%h,col=(Math.floor(y/h)+3*sx)%w,at=bases[q]+row*w+col,t=[lib[at],lib[at+1],lib[at+2]],a=masks[2*(sx%4)],b=masks[2*(sx%4)+1];return code(v,t,a,b)}
const segments=[];for(let q=0;q<4;q++){const payload=payloadForSegment[q],bytes=[];for(let y=node.y;y<node.y+node.h;y++)for(const sx of groups)bytes.push({y,sx,actual:actual[payload][y*PBPL+(sx>>2)]});let exact=[],best=Infinity,bestValues=[];for(let v=0;v<256;v++){let errors=0;for(const e of bytes){let value=0;for(let i=0;i<4;i++)value=(value+predicted(q,v,e.sx+i,e.y))&0xff;if(value!==e.actual)errors++}if(errors===0)exact.push(v);if(errors<best){best=errors;bestValues=[v]}else if(errors===best)bestValues.push(v)}let supportErrors=0;for(const e of bytes){let value=0;for(let i=0;i<4;i++)value=(value+predicted(q,support[q],e.sx+i,e.y))&0xff;if(value!==e.actual)supportErrors++}segments.push({numericSegment:q,payloadPlane:payload,interiorGroups:{first:groups[0],last:groups.at(-1),count:groups.length,rows:node.h,bytesCompared:bytes.length},allowableSamples:exact,allowableRanges:ranges(exact),supportSample:support[q],supportErrors,bestErrorBytes:best,bestSampleRanges:ranges(bestValues)} )}
const result={scope:"offline reverse constraints; values are constraints from fixed callback model, not observations of original live samples",provenance:{raster:report.allGrid.raster,prn:{path:report.allGrid.run.prn,sha256:report.allGrid.run.prnSha256},options:report.allGrid.run.options,node},model:{callback:"ScreenBit2ShiftCMYK",tables:"Normal compiled tables",counter:"counter=y, S+4=1",maskOperation:"the callback uses addb, so a code at/above high is (mask0+mask1) modulo 256; generated group bytes add four source codes modulo 256",excluded:"black-patch boundary groups and outer partial groups"},segments,fullPatchConsistentVector:segments.every(s=>s.allowableSamples.length>0),heldOutCheck:segments.every(s=>s.allowableSamples.length>0)?"not run automatically: any candidate vector must first be reviewed because reverse constraints are not observations":"blocked: no exact per-segment sample constraint survives the provenance-matched patch interior, so no consistent vector exists to test on held-out captures",nextPremiseToRevisit:"callback input sample/state/coordinate relation before packed q0 write; do not tune tables or masks"};
writeFileSync(out,JSON.stringify(result,null,2)+"\n");console.log(JSON.stringify({out,groups,segments,fullPatchConsistentVector:result.fullPatchConsistentVector,heldOutCheck:result.heldOutCheck}));
