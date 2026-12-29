#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Regenerate a persistent, offline-only RGB reference corpus.  It uses
// cupsfilter solely to create a CUPS Raster template and invoke the installed
// original filter; stdout is always captured locally and DEVICE_URI is USB
// offline.  No queue or backend is used.
import { spawnSync, execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { resolve } from "node:path";

const root = resolve(process.cwd(), process.argv[2] || "evidence/rgb-exact-grid-v1");
const PPD = "/etc/cups/ppd/Dell_Original_Driver.ppd";
const FILTER = "/usr/libexec/cups/filter/dlthm1z";
const LIB = "/Library/Printers/Dell/lib/dlthm1zcl.dylib";
const LUT = "/Library/Printers/Dell/lib/dlthm1zlut.dat";
const DEC = "/opt/homebrew/bin/jbgtopbm";
const CUPS = "/usr/sbin/cupsfilter";
// This PDF supplies only a fresh CUPS-produced header/template.  Its page
// pixels are overwritten below, so it does not become part of either chart.
const TEMPLATE_PDF = "/private/tmp/dell-gray-cups-test.pdf";
const W=4769,H=6828,BPL=14307,HEADER=1800,PW=10240,PH=6828,PBPL=1280;
const RECORD6=0x1cce4, levels=Array.from({length:17},(_,i)=>i===16?255:i*16);
const options={ColorModel:"RGB",PageSize:"A4",Resolution:"600dpi",ImageType:"Standard",Screen:"Auto",TonerMode:"False"};
const sha=b=>createHash("sha256").update(b).digest("hex");
const die=m=>{throw Error(m)};
const fileHash=p=>sha(readFileSync(p));
const le24=(b,o)=>b[o]|b[o+1]<<8|b[o+2]<<16;
function run(command,args,env={}) { const r=spawnSync(command,args,{env:{...process.env,...env},encoding:null,maxBuffer:256*1024*1024}); if(r.error||r.status!==0)die(`${command}: ${Buffer.from(r.stderr||[]).toString()||r.error?.message||r.status}`); return r; }
function opts(){return Object.entries(options).flatMap(([k,v])=>["-o",`${k}=${v}`]);}
function p4(path){const b=readFileSync(path);let at=0;const token=()=>{while(b[at]<=32)at++;const s=at;while(b[at]>32)at++;return b.subarray(s,at).toString()};if(token()!=="P4"||+token()!==PW||+token()!==PH||b[at]>32)die(`bad PBM ${path}`);return b.subarray(at+1)}
function parse(stream){const ps=stream.indexOf(Buffer.from([27,80,83,60]));if(ps<0)die("HBPL PS record missing");const lengths=[26,30,34,38].map(o=>le24(stream,ps+o));if(lengths.reduce((a,v)=>a+v,0)!==stream.readUInt32LE(ps+16))die("HBPL plane lengths invalid");let at=ps+64;return lengths.map(n=>{const plane=stream.subarray(at,at+n);at+=n;return plane});}
function writeRaster(path, patches, template){const out=Buffer.alloc(template.length,255);template.copy(out,0,0,HEADER);for(const p of patches)for(let y=p.y;y<p.y+p.h;y++)for(let x=p.x;x<p.x+p.w;x++){const at=HEADER+y*BPL+x*3;out[at]=p.rgb[0];out[at+1]=p.rgb[1];out[at+2]=p.rgb[2];}writeFileSync(path,out);return {path,sha256:sha(out),bytes:out.length};}
function execute(name,raster){
  const optionString=Object.entries(options).map(([k,v])=>`${k}=${v}`).join(" ");
  const r=run(FILTER,["1","offline",name+".ras","1",optionString,raster],{PPD,DEVICE_URI:"usb://offline/",CUPS_SERVERROOT:"/etc/cups"});
  const log=Buffer.from(r.stderr||[]).toString();
  if(/(?:connect|socket:|network|backend)/i.test(log))die(`${name}: unexpected connection evidence in log`);
  const prn=`${root}/${name}.prn`;writeFileSync(prn,r.stdout);writeFileSync(`${root}/${name}.log`,log);
  const streams=parse(r.stdout),planes=[];
  for(let i=0;i<4;i++){const jbg=`${root}/${name}-plane${i}.jbg`,pbm=`${root}/${name}-plane${i}.pbm`;writeFileSync(jbg,streams[i]);execFileSync(DEC,[jbg,pbm],{stdio:"pipe"});const bitmap=p4(pbm);planes.push({index:i,jbigPath:jbg,jbigSha256:sha(streams[i]),pbmPath:pbm,decodedSha256:sha(bitmap),decodedBytes:bitmap.length});}
  return {prn,prnSha256:sha(r.stdout),bytes:r.stdout.length,log:`${root}/${name}.log`,planes};
}
function node(r,g,b,x,y){const rgb=[levels[r],levels[g],levels[b]],lut=readFileSync(LUT),at=RECORD6+r*1156+g*68+b*4;return {r,g,b,rgb,x,y,w:54,h:54,record6:Array.from(lut.subarray(at,at+4))};}
function replayTarget(planeBytes,target){
  const lib=readFileSync(LIB),bases=[0xa36e0,0xa3920,0xa3b60,0xa3df0],info=0xa4310,masks=[0x80,0xc1,0x60,0x30,0x18,0x0c,0x06,0x03],sample=[0xf7,0xe6,0x94,0xa1],payload=[2,1,0,3];
  const tables=bases.map((base,q)=>({w:lib.readUInt32LE(info+12*q),h:lib.readUInt32LE(info+12*q+4),bytes:lib.subarray(base,base+lib.readUInt32LE(info+12*q)*lib.readUInt32LE(info+12*q+4))}));
  const planes=[];
  for(let q=0;q<4;q++){
    let testedBytes=0,mismatchingBytes=0,mismatchingPixels=0,first=null;
    for(let y=0;y<target.h;y++)for(let group=Math.ceil(target.x/4)*4;group+3<target.x+target.w;group+=4){
      const t=tables[q],sy=target.y+y;let packed=0,states=[];
      for(let i=0;i<4;i++){const sx=group+i,row=sy%t.h,col=(Math.floor(sy/t.h)+3*sx)%t.w,at=row*t.w+col,threshold=[t.bytes[at],t.bytes[at+1],t.bytes[at+2]],a=masks[2*(sx%4)],b=masks[2*(sx%4)+1],v=sample[q],code=v<threshold[0]?0:v>=threshold[2]?((a+b)&255):v>=threshold[1]?a:b;packed|=code;states.push({rasterX:sx,threshold,a,b,code});}
      const actual=planeBytes[payload[q]][sy*PBPL+(group>>2)];testedBytes++;
      if(packed!==actual){mismatchingBytes++;for(let bit=0;bit<8;bit++){const expectedBit=(packed>>(7-bit))&1,actualBit=(actual>>(7-bit))&1;if(expectedBit===actualBit)continue;mismatchingPixels++;if(!first)first={numericPlane:q,payloadPlane:payload[q],raster:{x:group+Math.floor(bit/2),y:sy,rgb:target.rgb},printer:{x:group*2+bit,y:sy},sample:sample[q],states,expectedByte:packed,actualByte:actual,expectedBit,actualBit};}}
    }
    planes.push({numericPlane:q,payloadPlane:payload[q],testedFullCallbackBytes:testedBytes,testedPixels:testedBytes*8,mismatchingBytes,mismatchingPixels,firstMismatch:first});
  }
  return {candidate:"unfitted literal screen replay using only the previously observed RGB 00/00/10 samples f7/e6/94/a1 and fixed Normal tables",comparedRegion:"only complete four-sample callback groups strictly inside the requested 54x54 RGB 00/00/10 patch; outer partial groups are deliberately excluded",planes};
}

if(![PPD,FILTER,LIB,LUT,DEC,CUPS,TEMPLATE_PDF].every(existsSync))die("required installed reference component absent");
rmSync(root,{recursive:true,force:true});mkdirSync(root,{recursive:true});
const templatePath=`${root}/fresh-a4-rgb-template.ras`;
const templateRun=run(CUPS,["-e","-p",PPD,"-i","application/pdf","-m","application/vnd.cups-raster",...opts(),TEMPLATE_PDF],{DEVICE_URI:"usb://offline/"});
const templateLog=Buffer.from(templateRun.stderr||[]).toString();if(/(?:connect|socket:|network|backend)/i.test(templateLog))die("template: unexpected connection evidence in log");writeFileSync(templatePath,templateRun.stdout);writeFileSync(`${root}/fresh-a4-template.log`,templateLog);
if(templateRun.stdout.length!==HEADER+BPL*H)die(`fresh template geometry mismatch: ${templateRun.stdout.length}`);
const all=[];for(let r=0;r<17;r++)for(let g=0;g<17;g++)for(let b=0;b<17;b++){const i=all.length;all.push(node(r,g,b,216+(i%68)*54,216+Math.floor(i/68)*54));}
const baselineTarget=all.find(p=>p.r===0&&p.g===0&&p.b===1);const exactRaster=writeRaster(`${root}/rgb-exact-grid.ras`,all,templateRun.stdout);const exact=execute("rgb-exact-grid-standard-auto-false",exactRaster.path);
const held=[node(0,0,1,810,540),node(1,0,0,918,540),node(0,1,0,1026,540),node(1,1,1,1134,540)];const heldRaster=writeRaster(`${root}/rgb-heldout.ras`,held,templateRun.stdout);const heldRun=execute("rgb-heldout-standard-auto-false",heldRaster.path);
const exactBitmaps=exact.planes.map(p=>p4(p.pbmPath)),heldBitmaps=heldRun.planes.map(p=>p4(p.pbmPath));
const geometry={cupsRaster:{width:W,height:H,bitsPerColor:8,bitsPerPixel:24,bytesPerLine:BPL,headerBytes:HEADER},decodedPlane:{width:PW,height:PH,bytesPerLine:PBPL}};
const manifest={scope:"fresh offline original-x86 RGB reference; no queue, backend, network, or printer",timestamp:new Date().toISOString(),options,geometry,components:{filter:{path:FILTER,sha256:fileHash(FILTER)},ppd:{path:PPD,sha256:fileHash(PPD)},library:{path:LIB,sha256:fileHash(LIB)},lut:{path:LUT,sha256:fileHash(LUT)},decoder:{path:DEC}},template:{sourcePdf:TEMPLATE_PDF,sourcePdfSha256:fileHash(TEMPLATE_PDF),raster:templatePath,sha256:fileHash(templatePath),bytes:templateRun.stdout.length,log:`${root}/fresh-a4-template.log`},exactGrid:{raster:exactRaster,patchCount:all.length,target:baselineTarget,run:exact,replay:replayTarget(exactBitmaps,baselineTarget)},heldOut:{raster:heldRaster,patches:held,run:heldRun,replay:replayTarget(heldBitmaps,held[0])},limits:"Held-out replay uses the fixed prior candidate unchanged. It is valid only for its observed RGB 00/00/10 vector and complete interior callback groups. Any mismatch is evidence against that candidate, not a parameter-fitting opportunity."};
writeFileSync(`${root}/manifest.json`,JSON.stringify(manifest,null,2)+"\n");console.log(JSON.stringify({root,exact:manifest.exactGrid.replay,heldOut:manifest.heldOut.replay,manifestSha256:fileHash(`${root}/manifest.json`)}));
