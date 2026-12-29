/*
 * Harmless x86_64 Rosetta/Frida probe fixture.  This file is not built or run
 * by the project.  Its sole memory write is a one-byte add to its own local
 * data symbol, so the expected before/after state is deterministic.
 */
	.text
	.globl _frida_probe_before
	.globl _frida_probe_after
	.globl _frida_probe_instruction
	.p2align 4, 0x90
_frida_probe_instruction:
	movabsq $0x1122334455667788, %rax
	leaq _frida_probe_cell(%rip), %rcx
_frida_probe_before:
	addb %al, (%rcx) /* 00 01: expected 0x10 + 0x88 = 0x98 */
_frida_probe_after:
	retq

	.data
	.globl _frida_probe_cell
	.p2align 0
_frida_probe_cell:
	.byte 0x10
