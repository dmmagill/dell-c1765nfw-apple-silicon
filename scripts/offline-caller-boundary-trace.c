// SPDX-License-Identifier: MIT
// Development-only x86_64 DYLD interposer for a disposable original-filter
// copy. It observes one CUPS row and a memcpy that uses that exact pointer;
// it does not modify either buffer or communicate with a printer.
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
#undef memcpy

typedef unsigned (*CupsReadFn)(void *, unsigned char *, unsigned);
typedef void *(*MemcpyFn)(void *, const void *, size_t);
static CupsReadFn real_cups_read;
static MemcpyFn real_memcpy;
static _Atomic unsigned row_ordinal;
static _Atomic uintptr_t target_row;
static _Atomic int target_seen;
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
  const char *path = getenv("DELL_CALLER_TRACE_PATH");
  if (path) trace_fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  real_cups_read = (CupsReadFn)dlsym(RTLD_NEXT, "cupsRasterReadPixels");
  real_memcpy = (MemcpyFn)dlsym(RTLD_NEXT, "memcpy");
  log_line("caller-trace loaded cups=%p memcpy=%p\n", real_cups_read, real_memcpy);
}

unsigned cupsRasterReadPixels(void *raster, unsigned char *buffer, unsigned bytes) {
  if (!real_cups_read) real_cups_read = (CupsReadFn)dlsym(RTLD_NEXT, "cupsRasterReadPixels");
  unsigned count = real_cups_read ? real_cups_read(raster, buffer, bytes) : 0;
  unsigned ordinal = atomic_fetch_add(&row_ordinal, 1);
  if (ordinal == 216 && count == 14307 && buffer) {
    atomic_store(&target_row, (uintptr_t)buffer);
    atomic_store(&target_seen, 1);
    log_line("raster ordinal=%u buffer=%p requested=%u returned=%u rgb270=%02x%02x%02x\n",
      ordinal, buffer, bytes, count, buffer[810], buffer[811], buffer[812]);
  }
  return count;
}

void *memcpy(void *destination, const void *source, size_t count) {
  if (!real_memcpy) real_memcpy = (MemcpyFn)dlsym(RTLD_NEXT, "memcpy");
  void *result = real_memcpy ? real_memcpy(destination, source, count) : destination;
  if (atomic_load(&target_seen) && (uintptr_t)source == atomic_load(&target_row)) {
    log_line("copy source=%p destination=%p count=%zu\n", source, destination, count);
  }
  return result;
}
