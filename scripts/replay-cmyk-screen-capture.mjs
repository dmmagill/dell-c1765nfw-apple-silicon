#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Replays only the observed ScreenBit2ShiftCMYK boundary from a disposable,
// parity-gated capture.  It deliberately consumes the live four input slices;
// it does not claim to emulate DEFRGB2CMYK for unobserved RGB values.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";

const [manifestPath, captureName, recordsPath, outPath] = process.argv.slice(2);
if (![manifestPath, captureName, recordsPath, outPath].every(Boolean) || !["exactGrid", "heldOut"].includes(captureName))
  throw Error("usage: replay-cmyk-screen-capture.mjs MANIFEST exactGrid|heldOut RECORDS OUTPUT");
const manifest = JSON.parse(readFileSync(manifestPath));
const capture = manifest[captureName];
const options = manifest.options;
const fixed = { ColorModel:"RGB", PageSize:"A4", Resolution:"600dpi", ImageType:"Standard", Screen:"Auto", TonerMode:"False" };
for (const [key,value] of Object.entries(fixed)) if (options[key] !== value) throw Error(`unsupported capture option ${key}=${options[key]}`);
const W=10240,H=6828,BPL=1280, MAGIC=0x50524d43, HEADER=72, SLICES=4*5120, OUTPUT=4*1280, RECORD=HEADER+SLICES+OUTPUT;
const lib=readFileSync("/Library/Printers/Dell/lib/dlthm1zcl.dylib"), info=0xa4310, bases=[0xa36e0,0xa3920,0xa3b60,0xa3df0], payloadForNumeric=[2,1,0,3];
const raw=readFileSync(recordsPath); if(raw.length%RECORD) throw Error(`truncated record file: ${raw.length} not divisible by ${RECORD}`);
const sha=v=>createHash("sha256").update(v).digest("hex");
function p4(path) { const b=readFileSync(path); let at=0; const token=()=>{while(b[at]<=32)at++;const s=at;while(b[at]>32)at++;return b.subarray(s,at).toString()}; if(token()!=="P4"||+token()!==W||+token()!==H||b[at]>32)throw Error(`bad P4 ${path}`);return b.subarray(at+1); }
function code(v,t,a,b) { return v<t[0]?0:v>=t[2]?((a+b)&255):v>=t[1]?a:b; }
const actual=Array(4); for(const plane of capture.run.planes) actual[plane.index]=p4(plane.pbmPath);
const predicted=Array.from({length:4},()=>Buffer.alloc(BPL*H)); const rows=new Set(); const perQ=Array.from({length:4},()=>({callbackBytes:0,callbackMismatches:0,firstCallbackMismatch:null}));
for(let at=0,ordinal=0;at<raw.length;at+=RECORD,ordinal++) {
  if(raw.readUInt32LE(at)!==MAGIC) throw Error(`bad magic at record ${ordinal}`);
  const source=raw.readUInt32LE(at+4), call=raw.readUInt32LE(at+8), counter=raw.readUInt32LE(at+12), increment=raw.readUInt32LE(at+16), curve=raw.readUInt32LE(at+20), lineBytes=raw.readUInt32LE(at+24);
  const dims=Array.from({length:12},(_,i)=>raw.readInt16LE(at+28+2*i)); const masks=raw.subarray(at+52,at+60);
  const row=4*call+source; if(source>3||row>=H||rows.has(row)) throw Error(`invalid or duplicate row record ${ordinal}: source=${source} call=${call}`);
  if(counter!==row||increment!==4||curve!==0||lineBytes!==5120) throw Error(`unsupported live state record ${ordinal}: row=${row} counter=${counter} increment=${increment} curve=${curve} line=${lineBytes}`);
  rows.add(row); const sampleAt=at+HEADER, outputAt=sampleAt+SLICES;
  for(let q=0;q<4;q++) {
    const width=dims[2*q],height=dims[2*q+1]; if(width<=2||height<=0) throw Error(`bad dimensions record ${ordinal} q${q}`);
    const table=lib.subarray(bases[q],bases[q]+width*height), samples=raw.subarray(sampleAt+q*5120,sampleAt+(q+1)*5120), observed=raw.subarray(outputAt+q*1280,outputAt+(q+1)*1280), replay=Buffer.alloc(1280);
    const rowBase=(counter%height)*width, multiplier=dims[8+q], base=((Math.trunc(counter/height)*multiplier)%width+width)%width;
    for(let x=0;x<5120;x++) { const index=rowBase+(base+3*x)%width, pair=2*(x&3); replay[x>>2]=(replay[x>>2]+code(samples[x],[table[index],table[index+1],table[index+2]],masks[pair],masks[pair+1]))&255; }
    for(let byte=0;byte<1280;byte++) if(replay[byte]!==observed[byte]) { const state=perQ[q]; if(state.callbackMismatches++===0) state.firstCallbackMismatch={row,source,call,byte,predicted:replay[byte],observed:observed[byte]}; }
    perQ[q].callbackBytes+=1280; replay.copy(predicted[payloadForNumeric[q]],row*BPL);
  }
}
if(rows.size!==H) throw Error(`incomplete capture: ${rows.size}/${H} rows`);
const planes=[]; for(let payload=0;payload<4;payload++) { let mismatches=0,first=null;for(let i=0;i<actual[payload].length;i++)if(predicted[payload][i]!==actual[payload][i]){if(mismatches++===0)first={byte:i,x:(i%BPL)*8,y:Math.floor(i/BPL),predicted:predicted[payload][i],actual:actual[payload][i]};}planes.push({payloadPlane:payload,predictedSha256:sha(predicted[payload]),decodedSha256:sha(actual[payload]),bytes:BPL*H,mismatchingBytes:mismatches,firstMismatch:first}); }
const result={scope:"offline ScreenBit2ShiftCMYK replay from parity-gated disposable callback-entry slices; it validates screening, not an unobserved general RGB converter",capture:captureName,provenance:{manifest:manifestPath,manifestSha256:sha(readFileSync(manifestPath)),raster:capture.raster,originalStream:{path:capture.run.prn,sha256:capture.run.prnSha256},options,records:{path:recordsPath,sha256:sha(raw),bytes:raw.length,records:raw.length/RECORD,recordBytes:RECORD}},state:{rows:rows.size,expectedRows:H,tableRule:"row=(counter mod Hq); base=(trunc(counter/Hq)*multiplierq) mod Wq; column=(base+3*x) mod Wq; threshold bytes index+0..2; masks pair 2*(x mod 4)",payloadMapping:payloadForNumeric},callbackReplay:perQ,planes,exact:planes.every(p=>p.mismatchingBytes===0)&&perQ.every(q=>q.callbackMismatches===0)};
writeFileSync(outPath,JSON.stringify(result,null,2)+"\n"); console.log(JSON.stringify({outPath,exact:result.exact,planes,callbackReplay:perQ}));
