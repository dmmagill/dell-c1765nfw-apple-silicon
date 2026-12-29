#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Offline-only full-page validation of the clean-room T.82 diagnostic target.
// It consumes the retained decoded planes and invokes only the development
// decoder; it never calls a CUPS backend, a production filter, or a printer.
import { execFileSync } from "node:child_process";
import { mkdtempSync, readdirSync, readFileSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { encodeMinimalT82 } from "./clean-room-t82-minimal.mjs";

const sourceRoot="/private/tmp/dell-hbpl-lut-study.cEmboe";
const decoder=process.env.JBIG_JBGTOPBM||"/opt/homebrew/bin/jbgtopbm";
const width=10240,height=6828,stride=1280,expectedBytes=stride*height,expectedStripes=54;
function readP4(path){const b=readFileSync(path);let at=0;const token=()=>{while(b[at]<=0x20)at++;const start=at;while(b[at]>0x20)at++;return b.subarray(start,at).toString("ascii");};if(token()!=="P4"||Number(token())!==width||Number(token())!==height||b[at]>0x20)throw new Error(`unexpected P4 header: ${path}`);const pixels=b.subarray(at+1);if(pixels.length!==expectedBytes)throw new Error(`unexpected P4 payload bytes: ${pixels.length}`);return pixels;}
function stripeMarkers(stream){const markers=[];for(let at=20;at<stream.length;at++){if(stream[at]!==0xff)continue;const next=stream[++at];if(next===0)continue;if(next!==3)throw new Error(`unexpected protected marker ff${next.toString(16)}`);markers.push(at-1);}return markers;}
function firstDifference(actual,expected){for(let byte=0;byte<expected.length;byte++)if(actual[byte]!==expected[byte]){const d=actual[byte]^expected[byte],bit=7-Math.floor(Math.log2(d));return {x:byte%stride*8+bit,y:Math.floor(byte/stride),expected:(expected[byte]>>bit)&1,actual:(actual[byte]>>bit)&1};}return null;}
const captures=readdirSync(sourceRoot,{withFileTypes:true}).filter(entry=>entry.isDirectory()).map(entry=>entry.name).sort();
if(captures.length!==14)throw new Error(`expected 14 retained captures, found ${captures.length}`);
let passed=0,maxRss=0;const began=Date.now();
for(const capture of captures)for(const plane of ["Y","M","C","K"]){const source=`${sourceRoot}/${capture}/${plane}.pbm`,bits=readP4(source),started=Date.now(),result=encodeMinimalT82({bits,width,height,traceMode:"edges"}),dir=mkdtempSync(`${tmpdir()}/dell-t82-full-page-`),encoded=`${dir}/${capture}-${plane}.jbg`,decoded=`${dir}/${capture}-${plane}.pbm`;writeFileSync(encoded,result.stream);let error="";try{const bih=result.stream.subarray(0,20);if(bih[0]!==0||bih[1]!==0||bih[2]!==1||bih[3]!==0||bih.readUInt32BE(4)!==width||bih.readUInt32BE(8)!==height||bih.readUInt32BE(12)!==128||bih[16]!==0||bih[17]!==0||bih[18]!==0||bih[19]!==0x40)error="unexpected BIH";const markers=stripeMarkers(result.stream);if(!error&&(result.stripeEndings.length!==expectedStripes||markers.length!==expectedStripes))error=`stripe count ${result.stripeEndings.length}/${markers.length} != 54`;if(!error&&result.stripeEndings.some((ending,index)=>ending.stripe!==index))error="non-sequential stripe endings";for(const boundary of Array.from({length:53},(_,index)=>(index+1)*128)){const point=result.trace.find(entry=>entry.x===0&&entry.y===boundary);if(!point||point.state!==0||point.preMps!==0||point.preA!==0x10000||point.preC!==0||point.preCT!==11)error=`missing SDRST reset trace at row ${boundary}`;}execFileSync(decoder,[encoded,decoded],{stdio:"pipe"});const got=readP4(decoded),difference=firstDifference(got,bits);if(!error&&difference)error=`pixel (${difference.x},${difference.y}) ${difference.actual} != ${difference.expected}`;}catch(cause){error=cause.stderr?.toString().trim()||cause.message;}const rss=process.memoryUsage().rss;maxRss=Math.max(maxRss,rss);console.log(`${capture}/${plane}: ${error?`FAIL ${error}`:"PASS"} ms=${Date.now()-started} rss-bytes=${rss} artifacts=${dir}`);if(error)process.exitCode=1;else passed++;}
console.log(`full-pages: pass=${passed}/56 runtime-ms=${Date.now()-began} max-rss-bytes=${maxRss}`);
