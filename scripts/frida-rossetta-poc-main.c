/* Harmless companion for frida-rossetta-poc.S; not built or run automatically. */
#include <stdio.h>

extern void frida_probe_instruction(void);
extern unsigned char frida_probe_cell;

int main(void) {
  /* The agent must observe this as 0x10 before, then 0x98 after. */
  frida_probe_instruction();
  printf("probe-cell=%02x\n", frida_probe_cell);
  return frida_probe_cell == 0x98 ? 0 : 1;
}
