// SPDX-License-Identifier: MIT
// Offline diagnostic prototype derived from ITU-T T.82 (03/93) 6.2/6.7/6.8,
// Table 24 and 7.1. It intentionally supports 1x1 through 3x3 probes, the
// fixed 4x4 coverage corpus, and a fixed selected-width single-stripe matrix.
// All other geometries are rejected.

const QE=[0x5a1d,0x2586,0x1114,0x080b,0x03d8,0x01da,0x00e5,0x006f,0x0036,0x001a,0x000d,0x0006,0x0003,0x0001,0x5a7f,0x3f25,0x2cf2,0x207c,0x17b9,0x1182,0x0cef,0x09a1,0x072f,0x055c,0x0406,0x0303,0x0240,0x01b1,0x0144,0x00f5,0x00b7,0x008a,0x0068,0x004e,0x003b,0x002c,0x5ae1,0x484c,0x3a0d,0x2ef1,0x261f,0x1f33,0x19a8,0x1518,0x1177,0x0e74,0x0bfb,0x09f8,0x0861,0x0706,0x05cd,0x04de,0x040f,0x0363,0x02d4,0x025c,0x01f8,0x01a4,0x0160,0x0125,0x00f6,0x00cb,0x00ab,0x008f,0x5b12,0x4d04,0x412c,0x37d8,0x2fe8,0x293c,0x2379,0x1edf,0x1aa9,0x174e,0x1424,0x119c,0x0f6b,0x0d51,0x0bb6,0x0a40,0x5832,0x4d1c,0x438e,0x3bdd,0x34ee,0x2eae,0x299a,0x2516,0x5570,0x4ca9,0x44d9,0x3e22,0x3824,0x32b4,0x2e17,0x56a8,0x4f46,0x47e5,0x41cf,0x3c3d,0x375e,0x5231,0x4c0f,0x4639,0x415e,0x5627,0x50e7,0x4b85,0x5597,0x504f,0x5a10,0x5522,0x59eb];
const NL=[1,14,16,18,20,23,25,28,30,33,35,9,10,12,15,36,38,39,40,42,43,45,46,48,49,51,52,54,56,57,59,60,62,63,32,33,37,64,65,67,68,69,70,72,73,74,75,77,78,79,48,50,50,51,52,53,54,55,56,57,58,59,61,61,65,80,81,82,83,84,86,87,87,72,72,74,74,75,77,77,80,88,89,90,91,92,93,86,88,95,96,97,99,99,93,95,101,102,103,104,99,105,106,107,103,105,108,109,110,111,110,112,112];
const NM=[1,2,3,4,5,6,7,8,9,10,11,12,13,13,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,9,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,52,53,54,55,56,57,58,59,60,61,62,63,32,65,66,67,68,69,70,71,72,73,74,75,76,77,78,79,48,81,82,83,84,85,86,87,71,89,90,91,92,93,94,86,96,97,98,99,100,93,102,103,104,99,106,107,103,109,107,111,109,111];
// T.82 Table 24 SWTCH bit, transcribed from the normative NLPS column.
const SW=new Set([0,14,36,64,80,88,95,105,110,112]);
function u32(n){const b=Buffer.alloc(4);b.writeUInt32BE(n);return b;}
export function encodeMinimalT82({bits,width,height,traceMode="all"}){
  const selectedWidth=[7,8,9,15,16,17].includes(width)&&[3,4].includes(height);
  const productionWidth=width===10240&&[1,2,127,128].includes(height);
  const productionMultiStripe=width===10240&&[129,256,257].includes(height);
  const productionFullPage=width===10240&&height===6828&&Buffer.isBuffer(bits);
  // Letter review diagnostic: independently retained planes establish this
  // one final partial stripe (50*128 + 11 rows), not a general height range.
  const productionLetter=width===10240&&height===6411&&Buffer.isBuffer(bits);
  const packed=Buffer.isBuffer(bits),pixelCount=width*height,packedBytes=Math.ceil(width/8)*height;
  if (!Number.isInteger(width)||!Number.isInteger(height)||!((width===1&&height===1)||(width===1&&height===2)||(width===2&&height===1)||(width===2&&height===2)||(width===3&&height===3)||(width===4&&height===4)||selectedWidth||productionWidth||productionMultiStripe||productionFullPage||productionLetter)||!(packed?bits.length===packedBytes:Array.isArray(bits)&&bits.length===pixelCount&&!bits.some(x=>x!==0&&x!==1))) throw new Error("unsupported: only fixed diagnostic probes, selected 10240-wide boundary probes, and validated packed A4/Letter planes are enabled");
  const pixelAt=(index)=>packed?((bits[index>>3]>>(7-(index&7)))&1):bits[index];
  // T.82 6.8.2.8/6.8.2.9: BUFFER is initially empty.  Treating it as
  // zero synthesizes a code byte when the first BYTEOUT is deferred to FLUSH.
  const stripeRows=128,multiStripe=height>stripeRows; let a=0x10000,c=0,ct=11,buffer=-1,sc=0; const out=[], st=new Uint8Array(4096),mps=new Uint8Array(4096),trace=[],outputEvents=[],stripeEndings=[];
  const byteout=()=>{const t=Math.floor(c/0x80000),before={type:"BYTEOUT",t,buffer,sc,c,ct,outputBytes:out.length};if(t>0xff){if(buffer>=0)out.push((buffer+1)&255,...Array(sc).fill(0));sc=0;buffer=t&255;before.path="carry";}else if(t===0xff){sc++;before.path="stack-ff";}else{if(buffer>=0)out.push(buffer,...Array(sc).fill(255));sc=0;buffer=t;before.path="normal";}c%=0x80000;ct=8;outputEvents.push({...before,afterBuffer:buffer,afterSc:sc,afterC:c,emitted:out.slice(before.outputBytes)});};
  const renorm=()=>{let steps=0;while(a<0x8000){a*=2;c*=2;steps++;if(--ct===0)byteout();}return steps;};
  // T.82 6.2.5 / Table 12: retained Dell-profile streams use SDRST (ff03).
  // Restart arithmetic and context/QM state at each following stripe, and
  // treat rows before that stripe as background for the Figure-15 template.
  const finishStripe=(stripe)=>{const outputStart=out.length,termination={stripe,preA:a,preC:c,preCT:ct,buffer,sc};let t=Math.floor((a-1+c)/0x10000)*0x10000;c=t<c?t+0x8000:t;c*=2**ct;if(c>0x7ffffff){if(buffer>=0)out.push((buffer+1)&255);if(c&0x7fff800)out.push(...Array(sc).fill(0));}else{if(buffer>=0)out.push(buffer);for(let i=0;i<sc;i++)out.push(255);}if(c&0x7fff800){out.push(Math.floor(c/0x80000)&255);if(c&0x7f800)out.push(Math.floor(c/0x800)&255);}while(out.length>outputStart&&out.at(-1)===0)out.pop();termination.clearC=t<c?t+0x8000:t;termination.finalC=c;termination.path=c>0x7ffffff?"carry":"normal";termination.outputEnd=out.length;stripeEndings.push(termination);};
  for(let index=0;index<pixelCount;index++){
    const x=index%width,y=Math.floor(index/width);
    if(multiStripe&&x===0&&y>0&&(y%stripeRows)===0){finishStripe(y/stripeRows-1);a=0x10000;c=0;ct=11;buffer=-1;sc=0;st.fill(0);mps.fill(0);}
    // T.82 Fig.15 two-line template. The fixed 10-bit CX layout used by
    // the T.82 decoder trace is: bits9..4 = previous row x-3..x+2 and
    // bits3..0 = current row x-4..x-1. Off-image references are zero.
    const stripeStart=multiStripe?Math.floor(y/stripeRows)*stripeRows:0;
    const at=(row,column)=>(row<stripeStart||column<0||row>=height||column>=width)?0:pixelAt(row*width+column);
    const neighbours={topMinus3:at(y-1,x-3),topMinus2:at(y-1,x-2),topMinus1:at(y-1,x-1),top:at(y-1,x),topPlus1:at(y-1,x+1),topPlus2:at(y-1,x+2),leftMinus4:at(y,x-4),leftMinus3:at(y,x-3),leftMinus2:at(y,x-2),left:at(y,x-1)};
    const boundaryRow=multiStripe&&((y%stripeRows)<=1||(y%stripeRows)>=stripeRows-2);
    const cx=(neighbours.topMinus3<<9)|(neighbours.topMinus2<<8)|(neighbours.topMinus1<<7)|(neighbours.top<<6)|(neighbours.topPlus1<<5)|(neighbours.topPlus2<<4)|(neighbours.leftMinus4<<3)|(neighbours.leftMinus3<<2)|(neighbours.leftMinus2<<1)|neighbours.left,s=st[cx],preMps=mps[cx],q=QE[s],shouldTrace=traceMode==="all"||(traceMode==="edges"&&(x<3||x>=width-3)&&(y<2||y===height-1||boundaryRow)),preA=a,preC=c,preCT=ct,outputBytes=out.length; a-=q; let renormSteps=0,decision;
    // T.82 6.8.2.6 / Fig. 24: an MPS observation advances NMPS whenever
    // it requires RENORME.  That includes the conditional exchange arm;
    // the former probe advanced only the non-exchange arm.
    const pixel=pixelAt(index);
    if(pixel===mps[cx]){decision="MPS";if(a<0x8000){if(a<q){c+=a;a=q;decision="MPS-conditional-exchange";}st[cx]=NM[s];renormSteps=renorm();}}
    else {decision="LPS";if(a>=q){c+=a;a=q;}else decision="LPS-conditional-exchange";if(SW.has(s))mps[cx]^=1;st[cx]=NL[s];renormSteps=renorm();}
    if(shouldTrace)trace.push({index,x,y,neighbours,cx,state:s,preMps,qe:q,preA,preC,preCT,outputBytes,pixel,decision,postA:a,postC:c,postCT:ct,renormSteps,afterState:st[cx],afterMps:mps[cx],emitted:out.slice(outputBytes)});
  }
  finishStripe(stripeEndings.length);
  const protectedData=[];let outputStart=0;for(const ending of stripeEndings){for(const b of out.subarray?out.subarray(outputStart,ending.outputEnd):out.slice(outputStart,ending.outputEnd)){protectedData.push(b);if(b===255)protectedData.push(0);}protectedData.push(255,3);outputStart=ending.outputEnd;}
  const bih=Buffer.concat([Buffer.from([0,0,1,0]),u32(width),u32(height),u32(128),Buffer.from([0,0,0,0x40])]);
  return {stream:Buffer.concat([bih,Buffer.from(protectedData)]),trace,raw:Buffer.from(out),protected:Buffer.from(protectedData),termination:stripeEndings.at(-1),stripeEndings,outputEvents};
}
