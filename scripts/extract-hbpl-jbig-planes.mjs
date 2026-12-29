#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Development-only HBPL PS-plane extractor; it never decodes or sends data.
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
const [input,out]=process.argv.slice(2); if(!input||!out)throw Error("usage: extract-hbpl-jbig-planes.mjs INPUT.prn OUTDIR");
const b=readFileSync(input), marker=Buffer.from([0x1b,0x50,0x53,0x3c]),ps=b.indexOf(marker);if(ps<0)throw Error("PS record missing");const le24=o=>b[o]|b[o+1]<<8|b[o+2]<<16,lengths=[26,30,34,38].map(o=>le24(ps+o));let at=ps+64;mkdirSync(out,{recursive:true});const planes=lengths.map((n,i)=>{if(at+n>b.length)throw Error(`truncated plane ${i}`);const p=`${out}/plane${i}.jbg`;writeFileSync(p,b.subarray(at,at+n));at+=n;return {index:i,path:p,bytes:n}});console.log(JSON.stringify({input,ps,lengths,planes}));
