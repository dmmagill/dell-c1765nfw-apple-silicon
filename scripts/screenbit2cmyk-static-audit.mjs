#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Analysis only.  This extracts the static Normal screen table layout used by
// ScreenBit2CMYK from the installed original library.  It never loads the
// library, invokes a filter, modifies a queue, or contacts a printer.
import {createHash} from "node:crypto";
import {readFileSync,writeFileSync} from "node:fs";

const dylib=process.argv[2]||"/Library/Printers/Dell/lib/dlthm1zcl.dylib";
const gridDir="/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-lut-grid-study-kWEH1I";
const heldDir="/var/folders/mw/r3__zqkd2w516y9r8mwnb19h0000gn/T/dell-plane3-heldout-XnZh1Z";
const out=process.argv[3]||"/private/tmp/dell-screenbit2cmyk-static-audit.json";
const b=readFileSync(dylib), u32=o=>b.readUInt32LE(o), u64=o=>Number(b.readBigUInt64LE(o));
const sha=x=>createHash("sha256").update(x).digest("hex");

// NormalScreenInfo is four packed {u32 width, u32 height, u32 phaseOffset}
// records.  The first two fields are read together by a qword load in
// StartScreen, then split back into its low/high 32-bit operands.  The
// table bases are direct external data symbols from the original Mach-O.
const info=0xa4310;
const bases=[0xa36e0,0xa3920,0xa3b60,0xa3df0];
const tables=[0,1,2,3].map(q=>{
  const width=u32(info+q*12), height=u32(info+q*12+4), phaseOffset=u32(info+q*12+8), bytes=width*height;
  const raw=b.subarray(bases[q],bases[q]+bytes);
  return {numericIndex:q,tableVmAddress:`0x${bases[q].toString(16)}`,
    width,height,phaseOffset,bytes,sha256:sha(raw),first24:[...raw.subarray(0,24)]};
});
function p4Header(path){
  const x=readFileSync(path); let i=0;
  const token=()=>{while(x[i]<=32)i++;const s=i;while(x[i]>32)i++;return x.subarray(s,i).toString()};
  const magic=token(), width=+token(), height=+token(); while(x[i]<=32)i++;
  if(magic!=="P4") throw Error(`${path}: expected P4`);
  return {path,bytes:x.length,width,height,payloadBytes:x.length-i};
}
const grid=JSON.parse(readFileSync(`${gridDir}/report.json`));
const held=JSON.parse(readFileSync(`${heldDir}/report.json`));
const capturePlanes=[0,1,2,3].map(q=>p4Header(`${gridDir}/record6-grid-standard-auto-false-${q}.pbm`));

const report={
  scope:"static/offline audit only; no library load, filter execution, CUPS, queue, network, or printer",
  original:{path:dylib,sha256:sha(b)},
  callback:{
    function:"ScreenBit2CMYK(int)",
    sourceRecord:"SOURCEINF + 0x1e0*s",
    runtimeInputs:{
      requiredPointerTable:"*(u64 *)(record + 0x98)",
      fourSampleSlices:"((u8 **)*(u64 *)(record + 0x98))[0..3]",
      requiredLineLength:"*(u32 *)(*(u64 *)(record + 0xf8))",
      requiredLineCounter:"*(u32 *)(*(u64 *)(record + 0x120) + 0)",
      requiredSelectedScreenState:"*(u64 *)(record + 0x120)"
    },
    staticOperation:{
      vertical:"for numeric q: row_q = lineCounter mod height_q",
      horizontal:"for source pixel x: column_q = (3*x) mod width_q",
      thresholds:"t0,t1,t2 = screen_q[row_q*width_q + column_q + 0..2]",
      sample:"v_q = sampleSlice_q[x] (no byte transform in ScreenBit2CMYK)",
      code:"0 if v<t0; B if t0<=v<t1; A if t1<=v<t2; A|B if v>=t2",
      masks:"A/B pairs are (S+0x20,+0x21),(+0x22,+0x23),(+0x24,+0x25),(+0x26,+0x27), selected by x mod 4; RGB HTMethod=0x44 leaves initialized 80 40 20 10 08 04 02 01 unchanged because the rewrite predicate tests source+0x31 bit 0x08",
      packedWrite:"OR code into callback segment q at byte floor(x/4); every segment is cleared first",
      rowAdvance:"lineCounter += *(u32 *)(screenState+4), initialized to 1"
    }
  },
  normalScreenTables:tables,
  decodedCaptureChecks:{
    exactGridPlanes:capturePlanes,
    exactGridPatchGeometry:grid.screenAccounting.fixedPatchSource,
    exactGridDecodedPatchGeometry:grid.screenAccounting.fixedPatchPrinter,
    heldOutPatchGeometry:held.patchGeometry,
    observation:"The decoded printer patches are twice their source width. This is a measured output geometry only; without the active runtime callback and mask state it cannot be attributed to ScreenBit2CMYK."
  },
  pixelValidation:{
    status:"blocked before prediction",
    reason:"The retained artifacts establish the RGB producer but do not retain the selected post-line callback, live screen-state counter/table bases, or post-scale line length. Synthesizing those fields or deriving them from decoded pixels would test an invented bridge, not this instruction-level operation.",
    requiredOfflineObservation:"For one original-filter row: selected +0x140 target; record+0x98 and its four qwords; line length; screen-state counter/increment/table bases; and the four sample bytes at one x. Then the formula can be compared pixel-by-pixel across exact-grid and held-out inputs."
  }
};
writeFileSync(out,JSON.stringify(report,null,2)+"\n");
console.log(JSON.stringify({out,normalTables:tables.map(t=>[t.width,t.height,t.sha256]),pixelValidation:report.pixelValidation.status}));
