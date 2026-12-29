// SPDX-License-Identifier: MIT
// Development-only x86_64 interposer used with a disposable copied filter.
// It wraps only the dynamically-resolved NTDCMS entry point and forwards all
// other dlsym calls unchanged. The wrapper has the recovered SysV ABI.
#define _DARWIN_C_SOURCE
#include <dlfcn.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>

typedef void *(*DlsymFn)(void *, const char *);
typedef int (*NTDCMSFn)(int, const unsigned char *, void *, int, int);
static DlsymFn real_dlsym;
static NTDCMSFn real_ntdcms;
static _Atomic unsigned calls;
static int trace_fd = -1;
static _Thread_local int in_log;

static void log_line(const char *fmt, ...) {
  if (trace_fd < 0 || in_log) return;
  in_log = 1;
  char line[512];
  va_list args; va_start(args, fmt);
  int count = vsnprintf(line, sizeof line, fmt, args);
  va_end(args);
  if (count > 0) write(trace_fd, line, (size_t)count < sizeof line ? (size_t)count : sizeof line);
  in_log = 0;
}

__attribute__((constructor)) static void setup(void) {
  const char *path = getenv("DELL_NTDCMS_TRACE_PATH");
  if (path) trace_fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  // RTLD_NEXT is the standard interposer escape hatch. If it cannot resolve,
  // dlsym forwarding is deliberately left unavailable rather than guessed.
  real_dlsym = (DlsymFn)dlsym(RTLD_NEXT, "dlsym");
  log_line("ntdcms-dlsym-trace loaded real_dlsym=%p\n", real_dlsym);
}

static int ntdcms_wrapper(int edi, const unsigned char *rsi, void *rdx, int ecx, int r8d) {
  unsigned ordinal = atomic_fetch_add(&calls, 1);
  // Group 54 is the only group that can contain raw ordinal 216 under the
  // proven (ordinal+3)>>2 expression. The bounded read is within the proven
  // 14,307-byte CUPS RGB row and does not write through RSI.
  if (r8d == 54 && rsi) {
    log_line("ntdcms ordinal=%u edi=%d rsi=%p rdx=%p ecx=%d r8d=%d first=%02x%02x%02x rgb270=%02x%02x%02x\n",
      ordinal, edi, rsi, rdx, ecx, r8d, rsi[0], rsi[1], rsi[2], rsi[810], rsi[811], rsi[812]);
  }
  if (!real_ntdcms) return -1;
  return real_ntdcms(edi, rsi, rdx, ecx, r8d);
}

void *dlsym(void *handle, const char *symbol) {
  if (!real_dlsym) return NULL;
  void *result = real_dlsym(handle, symbol);
  if (symbol && strcmp(symbol, "NTDCMS") == 0 && result) {
    real_ntdcms = (NTDCMSFn)result;
    log_line("wrapped NTDCMS original=%p wrapper=%p\n", result, ntdcms_wrapper);
    return (void *)ntdcms_wrapper;
  }
  return result;
}
