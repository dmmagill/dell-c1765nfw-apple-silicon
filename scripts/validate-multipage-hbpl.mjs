#!/usr/bin/env node
// Offline structural/decoded-plane comparison for multi-page HBPL captures.
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { execFileSync } from "node:child_process";
import { basename, resolve } from "node:path";

const [referencePath, candidatePath, outputDir] = process.argv.slice(2);
if (!referencePath || !candidatePath || !outputDir) {
  throw new Error("usage: validate-multipage-hbpl.mjs REFERENCE.prn CANDIDATE.prn OUTPUT_DIR");
}
const decoder = process.env.JBGTOPBM || "/opt/homebrew/bin/jbgtopbm";
mkdirSync(outputDir, { recursive: true });
const u24 = (b, o) => b[o] | (b[o + 1] << 8) | (b[o + 2] << 16);
const u32 = (b, o) => (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (b[o + 3] << 24)) >>> 0;
const findAll = (b, s) => {
  const out = [];
  for (let at = 0; (at = b.indexOf(s, at)) >= 0; at += s.length) out.push(at);
  return out;
};
const parse = (path, tag) => {
  const b = readFileSync(path), psMarker = Buffer.from("\x1bPS<"), peMarker = Buffer.from("\x1bPE<");
  const ps = findAll(b, psMarker), jp = findAll(b, Buffer.from("\x1bJP")), pe = findAll(b, peMarker);
  const eoj = findAll(b, Buffer.from("@PJL EOJ\r\n"));
  if (!ps.length || ps.length !== pe.length || jp.length !== 1 || eoj.length !== 1)
    throw new Error(`${tag}: expected one JP/EOJ and one PE per PS, got PS=${ps.length} JP=${jp.length} PE=${pe.length} EOJ=${eoj.length}`);
  if (tag === "candidate" && (!b.subarray(0, jp[0]).includes(Buffer.from("@PJL SET BITSPERPIXEL=2\r\n")) ||
      b[jp[0]+8] !== 0 || b[jp[0]+9] !== 0))
    throw new Error("candidate: expected two-bit packed samples with JP flags cleared");
  const pages = [];
  for (let page = 0; page < ps.length; page++) {
    const at = ps[page];
    if (at + 64 > b.length) throw new Error(`${tag} page ${page + 1}: short PS record`);
    const lens = [26, 30, 34, 38].map(o => u24(b, at + o));
    const payloadTotal = lens.reduce((a, x) => a + x, 0);
    if (u32(b, at + 16) !== payloadTotal) throw new Error(`${tag} page ${page + 1}: PS total differs from plane lengths`);
    let cursor = at + 64;
    const planes = [];
    for (let p = 0; p < 4; p++) {
      const end = cursor + lens[p];
      if (end > b.length) throw new Error(`${tag} page ${page + 1}: plane ${p} is truncated`);
      if (lens[p] === 0) {
        planes.push({ jbgPath: null, pbmPath: null, bytes: 0, pbm: null });
        cursor = end;
        continue;
      }
      const jbgPath = resolve(outputDir, `${tag}-page${page + 1}-plane${p}.jbg`);
      const pbmPath = resolve(outputDir, `${tag}-page${page + 1}-plane${p}.pbm`);
      writeFileSync(jbgPath, b.subarray(cursor, end));
      execFileSync(decoder, [jbgPath, pbmPath], { stdio: "pipe" });
      planes.push({ jbgPath, pbmPath, bytes: lens[p], pbm: readFileSync(pbmPath) });
      cursor = end;
    }
    if (cursor !== pe[page] || !b.subarray(cursor, cursor + 4).equals(peMarker))
      throw new Error(`${tag} page ${page + 1}: PE is not immediately after its four JBIG planes`);
    if (page + 1 < ps.length && pe[page] + 64 !== ps[page + 1])
      throw new Error(`${tag} page ${page + 1}: page records are not contiguous`);
    pages.push({ at, width: u32(b, at + 4), height: u32(b, at + 8), pageCode: b[at + 20], lens, planes });
  }
  if (pe.at(-1) + 64 > b.length || !b.subarray(pe.at(-1) + 64).includes(Buffer.from("@PJL EOJ\r\n")))
    throw new Error(`${tag}: EOJ not found after final PE`);
  return { path, bytes: b.length, pageCount: pages.length, counts: { ps: ps.length, jp: jp.length, pe: pe.length, eoj: eoj.length }, pages };
};

const ref = parse(referencePath, "reference"), candidate = parse(candidatePath, "candidate");
if (ref.pageCount !== candidate.pageCount) throw new Error(`page count mismatch ${ref.pageCount} != ${candidate.pageCount}`);
const comparisons = [];
for (let page = 0; page < ref.pageCount; page++) {
  const a = ref.pages[page], b = candidate.pages[page];
  if (a.width !== b.width || a.height !== b.height || a.pageCode !== b.pageCode)
    throw new Error(`page ${page + 1}: geometry or page code differs`);
  for (let plane = 0; plane < 4; plane++) {
    if (Boolean(a.planes[plane].pbm) !== Boolean(b.planes[plane].pbm) ||
        (a.planes[plane].pbm && !a.planes[plane].pbm.equals(b.planes[plane].pbm)))
      throw new Error(`page ${page + 1} plane ${plane}: decoded PBM differs`);
  }
  comparisons.push({ page: page + 1, width: a.width, height: a.height,
    referenceJBIG: a.lens, candidateJBIG: b.lens, decodedPlanes: "exact match (zero-length channels remain uncoded)" });
}
const report = { reference: { path: referencePath, bytes: ref.bytes },
  candidate: { path: candidatePath, bytes: candidate.bytes },
  framing: { reference: ref.counts, candidate: candidate.counts }, comparisons };
const reportPath = resolve(outputDir, "multipage-validation.json");
writeFileSync(reportPath, JSON.stringify(report, null, 2) + "\n");
console.log(`${basename(candidatePath)}: pages=${candidate.pageCount}, decoded planes exact, report=${reportPath}`);
