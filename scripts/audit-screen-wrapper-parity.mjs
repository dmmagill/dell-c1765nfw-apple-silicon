#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Compare two unwrapped and one wrapped offline HBPL stream.  PE bytes are
// normalization-only; callback parity requires exact PS length fields and
// exact JBIG payload bytes, not merely matching decoded coverage.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";

const [unwrapped, repeatA, repeatB, wrapped, output="/private/tmp/dell-screen-wrapper-parity.json"] = process.argv.slice(2);
if (![unwrapped, repeatA, repeatB, wrapped].every(Boolean)) throw Error("usage: audit-screen-wrapper-parity.mjs unwrapped repeat-a repeat-b wrapped [output]");
const sha=x=>createHash("sha256").update(x).digest("hex");
const read=p=>readFileSync(p);
function peNormalize(input) { const b=Buffer.from(input); for(let i=0;i+4<=b.length;i++) if(b[i]===0x1b&&b[i+1]===0x50&&b[i+2]===0x45&&b[i+3]===0x3c)b.fill(0,i+6,i+64); return b; }
function diffs(a,b) { const out=[]; for(let i=0;i<Math.max(a.length,b.length);i++)if(a[i]!==b[i])out.push({offset:i,unwrapped:a[i]??null,other:b[i]??null});return out; }
function le24(b,o){return b[o]|b[o+1]<<8|b[o+2]<<16;}
function layout(b) { const jp=b.indexOf(Buffer.from([0x1b,0x4a,0x50])),ps=b.indexOf(Buffer.from([0x1b,0x50,0x53,0x3c])); if(jp<0||ps<0)throw Error("missing JP/PS");const lengths=[26,30,34,38].map(o=>le24(b,ps+o));let at=ps+64;return {jp,ps,lengths,planes:lengths.map((length,index)=>{const start=at;at+=length;return {index,start,length,end:at};})}; }
const raw=[unwrapped,repeatA,repeatB,wrapped].map(read), normalized=raw.map(peNormalize), base=normalized[0], l=layout(raw[0]);
const classify=o=>{if(o>=l.ps+16&&o<l.ps+42)return "PS plane-length field";if(l.planes.some(p=>o>=p.start&&o<p.end))return "JBIG payload";if(o>=l.jp&&o<l.ps)return "JP/other HBPL envelope";if(o<l.jp)return "PJL/header";return "other envelope";};
const repeatAChanges=diffs(base,normalized[1]),repeatBChanges=diffs(base,normalized[2]),wrappedChanges=diffs(base,normalized[3]).map(x=>({...x,classification:classify(x.offset)}));
const payloadParity=l.planes.map(p=>({plane:p.index,length:p.length,lengthFieldSame:raw[0].subarray(l.ps+26+p.index*4,l.ps+29+p.index*4).equals(raw[3].subarray(l.ps+26+p.index*4,l.ps+29+p.index*4)),payloadSame:raw[0].subarray(p.start,p.end).equals(raw[3].subarray(p.start,p.end)),sha256:sha(raw[0].subarray(p.start,p.end))}));
const result={scope:"offline parity audit; no filter, queue, backend, or printer run",inputs:[unwrapped,repeatA,repeatB,wrapped].map((path,i)=>({path,bytes:raw[i].length,sha256:sha(raw[i])})),repeatStability:{repeatAChanges,repeatBChanges,stable:!repeatAChanges.length&&!repeatBChanges.length},wrappedChanges,payloadParity,callbackParityPass:payloadParity.every(p=>p.lengthFieldSame&&p.payloadSame),rule:"PE bytes 6--63 may be normalized; a screen observer is accepted only if two unwrapped runs are stable after that normalization and all PS length fields plus all four JBIG payload byte ranges match the wrapped run exactly. PJL/JP differences are reported but cannot by themselves establish callback corruption."};
writeFileSync(output,JSON.stringify(result,null,2)+"\n");console.log(JSON.stringify({output,repeatStable:result.repeatStability.stable,wrappedChanges,callbackParityPass:result.callbackParityPass}));
