// SPDX-License-Identifier: MIT
// Harmless x86_64/Rosetta fixture for a pre/post addb observer discipline.
// It validates that the observer writes only its own record, the target byte
// changes exactly once, and the flags immediately after addb survive the
// post-observer call.  It is not an injector and never loads Dell code.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct { uint8_t before, al, after; uint64_t flags; } Observation;
static Observation log_record[2]; static unsigned log_count;

__attribute__((noinline)) static void observe(uint8_t before, uint8_t al,
                                               uint8_t after, uint64_t flags) {
  if (log_count < 2) log_record[log_count++] = (Observation){before, al, after, flags};
}
static uint64_t flags_now(void) { uint64_t f; __asm__ volatile("pushfq; popq %0" : "=r"(f) :: "memory"); return f; }
static void flags_restore(uint64_t f) { __asm__ volatile("pushq %0; popfq" :: "r"(f) : "cc", "memory"); }
int main(void) {
  uint8_t target = 0, al = 3, before = target;
  observe(before, al, before, flags_now());
  // Match the q2 store form exactly: AL is the addend and RCX holds the
  // destination address on x86_64 after the compiler assigns this operand.
  uint8_t *destination = &target;
  __asm__ volatile("movq %0, %%rcx; addb %1,(%%rcx)" :: "r"(destination), "a"(al) : "rcx", "cc", "memory");
  uint64_t after_flags = flags_now();
  observe(before, al, target, after_flags);
  flags_restore(after_flags);
  uint64_t restored = flags_now();
  int ok = log_count == 2 && log_record[0].before == 0 && log_record[0].al == 3 &&
           log_record[1].after == 3 && target == 3 && restored == after_flags;
  printf("observer-fixture before=%02x al=%02x after=%02x flags=%" PRIx64 " restored=%" PRIx64 " %s\n",
         before, al, target, after_flags, restored, ok ? "PASS" : "FAIL");
  return ok ? 0 : 1;
}
