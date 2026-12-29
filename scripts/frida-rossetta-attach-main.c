/*
 * Harmless attach-mode companion for frida-rossetta-poc.S.
 *
 * This executable is deliberately inert until its own parent-side review
 * controller sends SIGUSR1. It neither opens sockets nor loads Dell code.
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

extern void frida_probe_instruction(void);
extern unsigned char frida_probe_cell;

static volatile sig_atomic_t proceed;

static void allow_probe(int signal_number) {
  (void)signal_number;
  proceed = 1;
}

int main(void) {
  struct sigaction action = {0};
  action.sa_handler = allow_probe;
  sigemptyset(&action.sa_mask);
  if (sigaction(SIGUSR1, &action, NULL) != 0) return 2;

  /* Bounds a forgotten review process; the controller must signal within 30 s. */
  alarm(30);
  printf("FRIDA_ROSETTA_READY pid=%ld\n", (long)getpid());
  fflush(stdout);
  while (!proceed) pause();
  alarm(0);

  frida_probe_instruction();
  printf("probe-cell=%02x\n", frida_probe_cell);
  return frida_probe_cell == 0x98 ? 0 : 1;
}
