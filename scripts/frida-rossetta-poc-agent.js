/*
 * Review-only Frida agent for frida-rossetta-poc.S.
 * Interceptor callbacks at arbitrary instruction addresses run before the
 * addressed instruction; _after is the instruction immediately following the
 * two-byte addb %al,(%rcx). No target data is modified by this agent.
 */
'use strict';

const before = Module.getGlobalExportByName('frida_probe_before');
const after = Module.getGlobalExportByName('frida_probe_after');
const cell = Module.getGlobalExportByName('frida_probe_cell');

let expected = null;
let countBefore = 0;
let countAfter = 0;

Interceptor.attach(after, function () {
  if (expected === null) return;
  countAfter += 1;
  const actual = cell.readU8();
  send({ event: 'after', pc: this.context.rip.toString(),
    memoryAddress: cell.toString(), memoryAfter: actual,
    expectedMemoryAfter: 0x98, matchingTarget: expected.rcx === cell.toString() });
});

Interceptor.attach(before, function () {
  countBefore += 1;
  const rax = this.context.rax;
  const rcx = this.context.rcx;
  const memoryBefore = rcx.readU8();
  expected = { rcx: rcx.toString() };
  send({ event: 'before', pc: this.context.rip.toString(),
    rax: rax.toString(), al: rax.and(0xff).toUInt32(), rcx: rcx.toString(),
    expectedRax: '0x1122334455667788', expectedAl: 0x88,
    expectedRcx: cell.toString(), memoryBefore, expectedMemoryBefore: 0x10 });
});

send({ event: 'armed', before: before.toString(), after: after.toString(),
  cell: cell.toString(), expectedBytes: '0001', note: 'accept only one before and one after event' });
