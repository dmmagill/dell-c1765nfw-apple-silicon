// SPDX-License-Identifier: MIT
// Development-only x86_64 probe for a disposable ad-hoc-signed dlthm1z copy.
// It never targets the installed filter or Dell dylib.  The copied filter
// resolves NTDCMS with dlsym and stores it in its writable __DATA common slot;
// a helper thread waits for that one documented store, atomically replaces the
// slot with this ABI-compatible wrapper, and forwards every call unchanged.
#define _DARWIN_C_SOURCE
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <time.h>

typedef int (*NTDCMSFn)(int, const unsigned char *, void *, int, int);
// `ScreenBit2ShiftCMYK(int)` is registered at dlthm1zcl:0x37809 and every
// indirect dispatcher supplies only EDI=source.  Its epilogue returns without
// defining a result used by the dispatcher, so this void/int signature is the
// exact observed call contract for the disposable hook.
typedef void (*ScreenFn)(int);
// BitToDevice at dlthm1zcl.dylib:0x24dd9..0x24de3 loads four 32-bit values
// from its line descriptor into EDI/ESI/EDX/ECX, then calls SOURCEINF+0x130.
// The installed filter's dupUnlockBuffer routines return void; this type keeps
// the complete call-site register contract when forwarding to them.
typedef void (*UnlockFn)(int, int, int, int);

// `nm`/instruction listing on the original, and only its disposable copy,
// establish this unslid slot: _pfNTDCMS = 0x1000158b8.
static const uintptr_t kPfNTDCMSUnslid = 0x1000158b8ULL;
static const uintptr_t kNtdcmsHandleUnslid = 0x100015220ULL;
// Runtime observation of SOURCEINF+0x130 on the disposable copied filter
// establishes these as UnlockBuffer[0..3], not the similarly-shaped
// dupUnlockBuffer[0..3] registrations visible earlier in filter setup.
static const uintptr_t kUnlockOffsets[4] = {
  0x10000f390ULL, 0x10000f0a0ULL, 0x10000edb0ULL, 0x10000ead0ULL,
};
static const uintptr_t kLineBufferSlots[4] = {
  0x1000153d0ULL, 0x1000153d8ULL, 0x1000153e0ULL, 0x1000153e8ULL,
};
static const uintptr_t kCOffsetSlots[4] = {
  0x100015820ULL, 0x100015828ULL, 0x100015830ULL, 0x100015838ULL,
};
static const uintptr_t kPaperWidthSlot = 0x100014ec4ULL;
static const uintptr_t kOutputColorSlot = 0x100014efcULL;
static _Atomic(NTDCMSFn) original_ntdcms;
static _Atomic(ScreenFn) original_screen[4];
static _Atomic(ScreenFn) *screen_slots[4];
static _Atomic int screen_one_shot[4];
static _Atomic int screen_capture_pending[4];
static _Atomic unsigned screen_ordinal[4];
static _Atomic uint64_t screen_invocation_id;
static _Atomic(UnlockFn) original_unlock[4];
static _Atomic unsigned unlock_ordinal[4];
static _Atomic int setup_captured[4];
static _Atomic int code9_sample_captured[4];
static _Atomic unsigned ordinal;
static int trace_fd = -1;
static _Thread_local int in_log;
static void *sourceinf_storage;
static pthread_mutex_t sourceinf_lock = PTHREAD_MUTEX_INITIALIZER;

typedef struct {
  int used;
  uint64_t id;
  uintptr_t thread_id;
  const unsigned char *begin;
  size_t bytes;
} ActiveGrayRange;
static ActiveGrayRange active_gray_ranges[64];
static pthread_mutex_t active_gray_ranges_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t gray_replay_lock = PTHREAD_MUTEX_INITIALIZER;

// Development-only on-disk record.  It keeps concurrent callbacks from being
// mistaken for page order: consumers must reconstruct a row as 4*call+source
// and validate the recorded counter instead of trusting append order.
typedef struct {
  uint32_t magic;      // "GKRP" in host little-endian bytes
  uint32_t source;
  uint32_t call;
  uint32_t counter;
  uint32_t bytes;
  uint32_t reserved;
  uint64_t invocation_id;
} GrayReplayRecord;

// Development-only CMYK screen replay record.  The payload is appended as
// four 5,120-byte entry slices followed by four 1,280-byte post-callback
// packed segments.  It is intentionally sufficient to replay only the
// already-selected screen stage; it does not claim to reconstruct the RGB
// converter that produced the entry slices.
typedef struct {
  uint32_t magic;      // "CMRP" in host little-endian bytes
  uint32_t source;
  uint32_t call;
  uint32_t counter;
  uint32_t increment;
  uint32_t curve_enabled;
  uint32_t line_bytes;
  int16_t dims[12];
  uint8_t masks[8];
  uint64_t invocation_id;
} CMYKReplayRecord;
_Static_assert(sizeof(CMYKReplayRecord) == 72, "CMYK replay file layout");
static pthread_mutex_t cmyk_replay_lock = PTHREAD_MUTEX_INITIALIZER;

static uint64_t monotonic_ns(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
  return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}

static void log_line(const char *fmt, ...) {
  if (trace_fd < 0 || in_log) return;
  in_log = 1;
  char line[512];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  if (n > 0) write(trace_fd, line, (size_t)n < sizeof line ? (size_t)n : sizeof line);
  in_log = 0;
}

static void *sourceinf_address(void) {
  if (sourceinf_storage) return sourceinf_storage;
  pthread_mutex_lock(&sourceinf_lock);
  if (!sourceinf_storage) {
    uintptr_t slide = (uintptr_t)_dyld_get_image_vmaddr_slide(0);
    void *handle = *(void **)(slide + kNtdcmsHandleUnslid);
    if (handle) sourceinf_storage = dlsym(handle, "SOURCEINF");
    log_line("sourceinf-storage=%p\n", sourceinf_storage);
  }
  pthread_mutex_unlock(&sourceinf_lock);
  return sourceinf_storage;
}

// Read a library-global value only through the already instruction-proven
// dlopen handle stored by the disposable filter.  This is used for bounded
// diagnostics at the verified UnlockBuffer callback, never for behavior.
static uint32_t library_global_u32(const char *name, int *found) {
  uintptr_t slide = (uintptr_t)_dyld_get_image_vmaddr_slide(0);
  void *handle = *(void **)(slide + kNtdcmsHandleUnslid);
  const uint32_t *value = handle ? (const uint32_t *)dlsym(handle, name) : NULL;
  if (found) *found = value != NULL;
  return value ? *value : 0;
}

static int listed_group(unsigned group) {
  const char *list = getenv("DELL_NTDCMS_CAPTURE_GROUPS");
  if (!list || !*list) return 0;
  while (*list) {
    char *end = NULL;
    unsigned long value = strtoul(list, &end, 10);
    if (end == list) return 0;
    if (value == group) return 1;
    list = (*end == ',') ? end + 1 : end;
  }
  return 0;
}

static int listed_unlock_row(unsigned row) {
  const char *range = getenv("DELL_UNLOCK_CAPTURE_ROWS");
  if (!range || !*range) return 0;
  char *end = NULL;
  unsigned long first = strtoul(range, &end, 10);
  if (end == range) return 0;
  if (*end == '\0') return row == first;
  if (*end != '-') return 0;
  char *last_end = NULL;
  unsigned long last = strtoul(end + 1, &last_end, 10);
  return last_end && *last_end == '\0' && row >= first && row <= last;
}

// This optional bounded range is used only after the unlocked callback has
// verified the 5,120-sample allocation.  It maps distinctive raster edges to
// live converter indices without assuming that raw x equals callback x.
static int requested_sample_range(unsigned *first, unsigned *last) {
  const char *range = getenv("DELL_SCREEN_SAMPLE_RANGE");
  if (!range || !*range) return 0;
  char *end = NULL;
  unsigned long a = strtoul(range, &end, 10);
  if (end == range || *end != '-') return 0;
  char *tail = NULL;
  unsigned long b = strtoul(end + 1, &tail, 10);
  if (!tail || *tail || a > b || b >= 5120) return 0;
  *first = (unsigned)a; *last = (unsigned)b;
  return 1;
}

static int requested_one_shot(int source, int group) {
  const char *value = getenv("DELL_SCREEN_ONE_SHOT");
  if (!value || !*value) return 0;
  char *end = NULL; long wanted_source = strtol(value, &end, 10);
  if (end == value || *end != ':') return 0;
  char *tail = NULL; long wanted_group = strtol(end + 1, &tail, 10);
  return tail && *tail == '\0' && wanted_source == source && wanted_group == group;
}

// Setup is already complete before the filter begins feeding rows to NTDCMS.
// This one-shot capture is intentionally metadata-only: it reads only source,
// line, and screen fields that the selected callbacks themselves dereference.
// It never follows a conversion/table pointer into unbounded data or changes a
// slot.  DELL_SETUP_CAPTURE_SOURCE selects one source index (0..3).
static int requested_setup_source(int source) {
  const char *value = getenv("DELL_SETUP_CAPTURE_SOURCE");
  if (!value || !*value || source < 0 || source > 3) return 0;
  char *end = NULL;
  long selected = strtol(value, &end, 10);
  return end && *end == '\0' && selected == source;
}

static void capture_setup_once(const unsigned char *record, int source, unsigned row) {
  if (!record || !requested_setup_source(source)) return;
  int expected = 0;
  if (!atomic_compare_exchange_strong(&setup_captured[source], &expected, 1)) return;

  uint32_t stage_count = *(const uint32_t *)(record + 0x20);
  uint32_t stage_index = *(const uint32_t *)(record + 0x1c);
  if (stage_count == 0 || stage_count > 16) {
    log_line("setup-rejected source=%d row=%u stage=%u count=%u\n", source, row, stage_index, stage_count);
    return;
  }

  log_line("setup source=%d row=%u HT=%08x mode=%08x in=%02x out=%02x lineMode=%02x screen=%02x "
           "stage=%u count=%u p80=%p p88=%p p90=%p p98=%p p120=%p pf=",
           source, row, *(const uint32_t *)(record + 0x30), *(const uint32_t *)(record + 0x40),
           record[0x71], record[0x72], record[0x73], record[0x75],
           stage_index, stage_count, *(void * const *)(record + 0x80), *(void * const *)(record + 0x88),
           *(void * const *)(record + 0x90), *(void * const *)(record + 0x98), *(void * const *)(record + 0x120));
  for (uint32_t i = 0; i < stage_count; ++i)
    log_line("%s%p", i ? "/" : "", *(void * const *)(record + 0x140 + 8 * i));
  log_line("\n");

  const unsigned char *line = *(const unsigned char * const *)(record + 0xf8);
  if (line) {
    log_line("setup-line source=%d ptr=%p fields=%u/%u/%u/%u/%u out=%p outv=%p\n",
             source, line, *(const uint32_t *)(line + 0x00), *(const uint32_t *)(line + 0x04),
             *(const uint32_t *)(line + 0x08), *(const uint32_t *)(line + 0x0c),
             *(const uint32_t *)(line + 0x0e), *(void * const *)(line + 0x28), *(void * const *)(line + 0x30));
  } else {
    log_line("setup-line source=%d ptr=(nil)\n", source);
  }

  const unsigned char *screen = *(const unsigned char * const *)(record + 0x120);
  if (!screen) {
    log_line("setup-screen source=%d ptr=(nil)\n", source);
    return;
  }
  const int16_t *dims = *(const int16_t * const *)(screen + 0x10);
  const unsigned char * const *tables = *(const unsigned char * const **)(screen + 0x18);
  log_line("setup-screen source=%d ptr=%p counter=%u inc=%u curve=%u count=%u dims=%p tables=%p masks=%02x%02x%02x%02x%02x%02x%02x%02x\n",
           source, screen, *(const uint32_t *)(screen + 0x00), *(const uint32_t *)(screen + 0x04),
           *(const uint32_t *)(screen + 0x08), *(const uint32_t *)(screen + 0x0c), dims, tables,
           screen[0x20], screen[0x21], screen[0x22], screen[0x23], screen[0x24], screen[0x25], screen[0x26], screen[0x27]);
  if (dims)
    log_line("setup-screen-dims source=%d %d/%d/%d/%d/%d/%d/%d/%d/%d/%d/%d/%d\n", source,
             dims[0],dims[1],dims[2],dims[3],dims[4],dims[5],dims[6],dims[7],dims[8],dims[9],dims[10],dims[11]);
  if (tables)
    log_line("setup-screen-tables source=%d %p/%p/%p/%p\n", source, tables[0],tables[1],tables[2],tables[3]);
}

// Code-9's selected SPCGray2Key loop reads the source byte at R+0x80[rdx+1],
// looks up the low byte at (C0+0x48)[value*8], writes it as lane 3 at
// R+0x88[4*index+3], and Buffer2LineKey later supplies the single R+0x98
// slice to ScreenBit2ShiftKey.  Capture only the first completed row and a
// bounded prefix, after the original call returned.  The prefix makes no
// coordinate claim; it is a direct observation of the three live buffers.
static void capture_code9_sample_once(const unsigned char *record, int source, unsigned row) {
  if (!record || !requested_setup_source(source) || record[0x72] != 9) return;
  int expected = 0;
  if (!atomic_compare_exchange_strong(&code9_sample_captured[source], &expected, 1)) return;
  uint32_t line_bytes = *(const uint32_t *)(record + 0x04);
  uint32_t input_bytes = *(const uint32_t *)(record + 0x10);
  uint32_t first = *(const uint32_t *)(record + 0x24);
  uint32_t last = *(const uint32_t *)(record + 0x28);
  const unsigned char *input = *(const unsigned char * const *)(record + 0x80);
  const unsigned char *converted = *(const unsigned char * const *)(record + 0x88);
  const unsigned char * const *slices = *(const unsigned char * const **)(record + 0x98);
  const unsigned char *state = *(const unsigned char * const *)(record + 0xc0);
  const unsigned char *map = state ? *(const unsigned char * const *)(state + 0x48) : NULL;
  if (line_bytes != 5120 || input_bytes != 5120 || !input || !converted || !slices || !slices[0] || !map || first > last || last >= line_bytes) {
    log_line("code9-sample-rejected source=%d row=%u first=%u last=%u lineBytes=%u inputBytes=%u input=%p converted=%p slices=%p map=%p\n",
             source,row,first,last,line_bytes,input_bytes,input,converted,slices,map);
    return;
  }
  // SPCGray2Key computes rdx=first-1 then reads input[rdx+1], which is
  // exactly input[first] even for the observed first=0 case.
  uint32_t index = first;
  unsigned char in = input[index];
  unsigned char expected_lane3 = map[8u * in];
  log_line("code9-sample source=%d row=%u first=%u last=%u index=%u inputPlus1=%02x map8=%02x "
           "converted=%02x/%02x/%02x/%02x slice0=%02x/%02x/%02x/%02x\n",
           source,row,first,last,index,in,expected_lane3,
           converted[4u * index],converted[4u * index + 1],converted[4u * index + 2],converted[4u * index + 3],
           slices[0][index],slices[0][index + 1],slices[0][index + 2],slices[0][index + 3]);
}

static void capture_precall_row(unsigned row, int source, int group,
                                const unsigned char *rsi,
                                const unsigned char *record) {
  const char *directory = getenv("DELL_NTDCMS_CAPTURE_DIR");
  uint32_t input_bytes = *(const uint32_t *)(record + 0x10);
  // +0x10 is the exact ImageLineAlloc memcpy length. Refuse every unknown
  // extent rather than reading arbitrary caller memory.
  if (!directory || !listed_group((unsigned)group) || !rsi || input_bytes != 15360) return;
  char path[1024];
  int n = snprintf(path, sizeof path, "%s/pre-group-%04d-source-%d-row-%u.bin",
                   directory, group, source, row);
  if (n <= 0 || (size_t)n >= sizeof path) return;
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0) { log_line("pre-capture error=open group=%d source=%d\n", group, source); return; }
  ssize_t wrote = write(fd, rsi, input_bytes);
  close(fd);
  log_line("pre-capture row=%u group=%d source=%d bytes=%u wrote=%zd path=%s\n",
           row, group, source, input_bytes, wrote, path);
}

enum { kReplayFirst = 272, kReplayPixels = 8 };

typedef struct {
  int valid;
  int source;
  unsigned call;
  uint64_t invocation_id;
  uint64_t thread_id;
  uint32_t stage, counter, increment, curve_enabled, line_bytes;
  int16_t dims[12];
  unsigned char masks[8];
  const unsigned char *tables[4];
  const unsigned char *outv[4];
  unsigned char samples[4][kReplayPixels];
  unsigned char thresholds[4][kReplayPixels][3];
  unsigned indices[4][kReplayPixels];
  int full_capture;
  unsigned char full_samples[4][5120];
  unsigned char full_output[4][1280];
} ScreenSnapshot;

static unsigned char replay_code(unsigned char sample, const unsigned char thresholds[3],
                                 unsigned char mask0, unsigned char mask1);

// Code-9 reaches ScreenBit2ShiftKey, not the four-slice CMYK callback above.
// Its static contract is deliberately kept separate: one R+0x98 sample slice,
// table pointer 0, and an output-vector index from L+0x20.  The snapshot is
// taken before the original callback and reads only the fields it dereferences.
typedef struct {
  int valid;
  int source;
  unsigned call;
  uint64_t invocation_id;
  uintptr_t thread_id;
  uint32_t stage, counter, increment, curve_enabled, pixels, output_bytes;
  uint8_t output_slot;
  int16_t width, height, multiplier;
  unsigned char masks[8];
  const unsigned char *sample_ptr, *table, *output;
  unsigned char samples[5120];
  unsigned char samples_after[5120];
  unsigned char output_copy[1280];
  uint64_t entry_ns, return_ns;
  uint64_t first_overlap_id;
  unsigned overlap_count, input_changed_bytes, first_input_change;
  const unsigned char *input_after_ptr;
  int input_copied;
  int output_copied;
} GrayKeySnapshot;

static void track_gray_range_enter(GrayKeySnapshot *shot) {
  uintptr_t start = (uintptr_t)shot->output, end = start + shot->output_bytes;
  pthread_mutex_lock(&active_gray_ranges_lock);
  unsigned free_slot = 64;
  for (unsigned i = 0; i != 64; ++i) {
    ActiveGrayRange *active = &active_gray_ranges[i];
    if (!active->used) { if (free_slot == 64) free_slot = i; continue; }
    uintptr_t other_start = (uintptr_t)active->begin, other_end = other_start + active->bytes;
    if (start < other_end && other_start < end) {
      if (shot->overlap_count++ == 0) shot->first_overlap_id = active->id;
    }
  }
  if (free_slot != 64) {
    active_gray_ranges[free_slot] = (ActiveGrayRange){.used = 1, .id = shot->invocation_id,
      .thread_id = shot->thread_id, .begin = shot->output, .bytes = shot->output_bytes};
  } else {
    log_line("gray-key-range-rejected id=%llu reason=active-table-full\n", (unsigned long long)shot->invocation_id);
  }
  pthread_mutex_unlock(&active_gray_ranges_lock);
}

static void track_gray_range_leave(const GrayKeySnapshot *shot) {
  pthread_mutex_lock(&active_gray_ranges_lock);
  for (unsigned i = 0; i != 64; ++i) {
    if (active_gray_ranges[i].used && active_gray_ranges[i].id == shot->invocation_id) {
      active_gray_ranges[i].used = 0;
      break;
    }
  }
  pthread_mutex_unlock(&active_gray_ranges_lock);
}

static int snapshot_gray_key(GrayKeySnapshot *shot, int source, unsigned call, uint64_t invocation_id,
                             const unsigned char *record) {
  memset(shot, 0, sizeof *shot);
  const unsigned char * const *slices = *(const unsigned char * const **)(record + 0x98);
  const unsigned char *screen = *(const unsigned char * const *)(record + 0x120);
  const unsigned char *line = *(const unsigned char * const *)(record + 0xf8);
  const int16_t *dims = screen ? *(const int16_t * const *)(screen + 0x10) : NULL;
  const unsigned char * const *tables = screen ? *(const unsigned char * const **)(screen + 0x18) : NULL;
  const unsigned char * const *outv = line ? *(const unsigned char * const **)(line + 0x30) : NULL;
  uint32_t pixels = line ? *(const uint32_t *)(line + 0x00) : 0;
  uint32_t output_bytes = line ? *(const uint32_t *)(line + 0x08) : 0;
  const uint8_t *slot_state = line ? *(const uint8_t * const *)(line + 0x20) : NULL;
  uint8_t output_slot = slot_state ? *slot_state : 0xff;
  if (!slices || !slices[0] || !screen || !line || !dims || !tables || !tables[0] || !outv || !slot_state ||
      output_slot >= 4 || !outv[output_slot] || pixels != 5120 || output_bytes != 1280 ||
      *(const uint32_t *)(screen + 0x0c) != 1 || dims[0] <= 2 || dims[1] <= 0) return 0;
  shot->valid = 1; shot->source = source; shot->call = call;
  shot->invocation_id = invocation_id;
  shot->thread_id = (uintptr_t)pthread_self();
  shot->entry_ns = monotonic_ns();
  shot->stage = *(const uint32_t *)(record + 0x14);
  shot->counter = *(const uint32_t *)(screen + 0x00);
  shot->increment = *(const uint32_t *)(screen + 0x04);
  shot->curve_enabled = *(const uint32_t *)(screen + 0x08);
  shot->pixels = pixels; shot->output_bytes = output_bytes; shot->output_slot = output_slot;
  shot->width = dims[0]; shot->height = dims[1]; shot->multiplier = dims[2];
  memcpy(shot->masks, screen + 0x20, sizeof shot->masks);
  shot->sample_ptr = slices[0]; shot->table = tables[0]; shot->output = outv[output_slot];
  // R+0x98[0] is exactly 5,120 bytes on the observed Key path.  Copy it at
  // entry: retaining the pointer across the forwarded call would not prove
  // the callback consumed the later contents if another worker reuses it.
  memcpy(shot->samples, slices[0], pixels);
  return 1;
}

static void log_gray_key_snapshot(const GrayKeySnapshot *shot) {
  // The checksum is over exactly width*height threshold bytes: allocation
  // bounds established by StartScreen's width*height allocation, not a guess
  // about the table's following memory.
  uint32_t hash = 2166136261u;
  unsigned table_bytes = (unsigned)shot->width * (unsigned)shot->height;
  for (unsigned i = 0; i != table_bytes; ++i) hash = (hash ^ shot->table[i]) * 16777619u;
  log_line("gray-key-enter id=%llu thread=%llx startNs=%llu source=%d call=%u stage=%u counter=%u increment=%u curve=%u pixels=%u outBytes=%u "
           "slot=%u dims=%d/%d/%d table=%p tableBytes=%u tableFnv=%08x input=%p out=%p "
           "overlapCount=%u firstOverlap=%llu masks=%02x%02x%02x%02x%02x%02x%02x%02x\n",
           (unsigned long long)shot->invocation_id, (unsigned long long)shot->thread_id, (unsigned long long)shot->entry_ns,
           shot->source, shot->call, shot->stage, shot->counter, shot->increment, shot->curve_enabled,
           shot->pixels, shot->output_bytes, shot->output_slot, shot->width, shot->height, shot->multiplier,
           shot->table, table_bytes, hash, shot->sample_ptr, shot->output,
           shot->overlap_count, (unsigned long long)shot->first_overlap_id,
           shot->masks[0],shot->masks[1],shot->masks[2],shot->masks[3],
           shot->masks[4],shot->masks[5],shot->masks[6],shot->masks[7]);
}

// The original callback clears and writes the output pointer captured above.
// Copy only after proving the same source/slot still names the same pointer;
// otherwise no comparison is reported for this invocation.
static void snapshot_gray_key_output(GrayKeySnapshot *shot, const unsigned char *record) {
  const unsigned char *line = *(const unsigned char * const *)(record + 0xf8);
  const unsigned char * const *outv = line ? *(const unsigned char * const **)(line + 0x30) : NULL;
  const unsigned char * const *slices = *(const unsigned char * const **)(record + 0x98);
  shot->return_ns = monotonic_ns();
  shot->input_after_ptr = slices ? slices[0] : NULL;
  if (!slices || slices[0] != shot->sample_ptr) {
    log_line("gray-key-input-rejected id=%llu thread=%llx source=%d call=%u entry=%p return=%p\n",
             (unsigned long long)shot->invocation_id,(unsigned long long)shot->thread_id,
             shot->source,shot->call,shot->sample_ptr,shot->input_after_ptr);
  } else {
    memcpy(shot->samples_after, slices[0], shot->pixels);
    shot->input_copied = 1;
    for (unsigned i = 0; i != shot->pixels; ++i)
      if (shot->samples[i] != shot->samples_after[i]) {
        if (shot->input_changed_bytes++ == 0) shot->first_input_change = i;
      }
  }
  if (!line || !outv || shot->output_slot >= 4 || outv[shot->output_slot] != shot->output) {
    log_line("gray-key-output-rejected id=%llu thread=%llx source=%d call=%u line=%p outv=%p expected=%p\n",
             (unsigned long long)shot->invocation_id,(unsigned long long)shot->thread_id,
             shot->source,shot->call,line,outv,shot->output);
    return;
  }
  memcpy(shot->output_copy, shot->output, shot->output_bytes);
  shot->output_copied = 1;
  log_line("gray-key-output id=%llu thread=%llx endNs=%llu source=%d call=%u input=%p/%p inputChanged=%u firstInputChange=%u output=%p bytes=%u overlapCount=%u firstOverlap=%llu\n",
           (unsigned long long)shot->invocation_id,(unsigned long long)shot->thread_id,
           (unsigned long long)shot->return_ns,shot->source,shot->call,shot->sample_ptr,shot->input_after_ptr,
           shot->input_changed_bytes,shot->first_input_change,shot->output,shot->output_bytes,
           shot->overlap_count,(unsigned long long)shot->first_overlap_id);
}

static int replay_gray_key(const GrayKeySnapshot *shot, unsigned char *predicted) {
  // The curve loop at 0x39eca..0x39efb mutates the input slice in place.
  // Without an observed curve table it is intentionally not approximated.
  if (shot->curve_enabled != 0 || shot->increment == 0 || shot->width <= 2 || shot->height <= 0) return 0;
  memset(predicted, 0, shot->output_bytes);
  // Literal register flow from ScreenBit2ShiftKey's instruction bytes:
  // 39e97 idivl height: EAX=counter/height, EDX=counter%height;
  // 39e9a imull width,EDX: row-base offset; 39eb4 imull multiplier,EAX;
  // 39ebf idivl width: EAX=discarded quotient and EDX=the live horizontal
  // index.  The prior diagnostic incorrectly retained EAX (the quotient).
  // This uses the signed division/remainder held by EDX, not a fitted phase.
  int32_t numerator = ((int32_t)shot->counter / (int32_t)shot->height) * (int32_t)shot->multiplier;
  int32_t index = numerator % (int32_t)shot->width;
  unsigned row_base = (unsigned)(shot->counter % (uint32_t)shot->height) * (unsigned)shot->width;
  unsigned mask_index = 0, output_index = 0;
  for (unsigned x = 0; x != shot->pixels; ++x) {
    if (index >= shot->width) index = 0; // cmovge at 0x39f0c..0x39f0f
    unsigned at = row_base + (unsigned)index;
    unsigned char code = replay_code(shot->samples[x], shot->table + at,
                                     shot->masks[mask_index], shot->masks[mask_index + 1]);
    predicted[output_index] = (unsigned char)(predicted[output_index] + code);
    if (mask_index == 6) ++output_index; // cmoveq at 0x39f63..0x39f66
    mask_index = mask_index == 6 ? 0 : mask_index + 2;
    index += 3;
  }
  return output_index == shot->output_bytes;
}

static void append_gray_replay(const GrayKeySnapshot *shot, const unsigned char *predicted) {
  const char *path = getenv("DELL_GRAY_SCREEN_REPLAY_PATH");
  if (!path || !*path) return;
  GrayReplayRecord record = {
    .magic = UINT32_C(0x50524b47), .source = (uint32_t)shot->source,
    .call = shot->call, .counter = shot->counter, .bytes = shot->output_bytes,
    .reserved = 0, .invocation_id = shot->invocation_id,
  };
  // A mutex covers the header and payload pair; the file is analysis-only and
  // this has no connection to the forwarded callback or its output buffers.
  pthread_mutex_lock(&gray_replay_lock);
  int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0600);
  if (fd < 0 || write(fd, &record, sizeof record) != (ssize_t)sizeof record ||
      write(fd, predicted, shot->output_bytes) != (ssize_t)shot->output_bytes)
    log_line("gray-key-replay-write-error call=%u path=%s\n", shot->call, path);
  if (fd >= 0) close(fd);
  pthread_mutex_unlock(&gray_replay_lock);
}

static void compare_gray_key_replay(const GrayKeySnapshot *shot) {
  unsigned char predicted[1280];
  if (!replay_gray_key(shot, predicted)) {
    log_line("gray-key-replay-rejected source=%d call=%u curve=%u increment=%u dims=%d/%d/%d\n",
             shot->source,shot->call,shot->curve_enabled,shot->increment,shot->width,shot->height,shot->multiplier);
    return;
  }
  if (!shot->output_copied) return;
  unsigned mismatches = 0, first = 0;
  for (unsigned i = 0; i != shot->output_bytes; ++i)
    if (predicted[i] != shot->output_copy[i]) { if (mismatches++ == 0) first = i; }
  log_line("gray-key-replay id=%llu thread=%llx source=%d call=%u bytes=%u mismatches=%u%s\n",
           (unsigned long long)shot->invocation_id,(unsigned long long)shot->thread_id,
           shot->source,shot->call,shot->output_bytes,mismatches,
           mismatches ? "" : " match");
  if (mismatches)
    log_line("gray-key-replay-first id=%llu thread=%llx source=%d call=%u byte=%u predicted=%02x actual=%02x\n",
             (unsigned long long)shot->invocation_id,(unsigned long long)shot->thread_id,
             shot->source,shot->call,first,predicted[first],shot->output_copy[first]);
  if (mismatches) {
    int32_t numerator = ((int32_t)shot->counter / (int32_t)shot->height) * (int32_t)shot->multiplier;
    int32_t index = numerator % (int32_t)shot->width;
    unsigned row_base = (unsigned)(shot->counter % (uint32_t)shot->height) * (unsigned)shot->width;
    for (unsigned x = 0; x != first * 4; ++x) { if (index >= shot->width) index = 0; index += 3; }
    for (unsigned n = 0; n != 4; ++n) {
      if (index >= shot->width) index = 0;
      unsigned at = row_base + (unsigned)index, mask = 2 * n;
      log_line("gray-key-replay-input id=%llu thread=%llx source=%d call=%u x=%u index=%u sample=%u thresholds=%u/%u/%u masks=%02x/%02x code=%02x\n",
               (unsigned long long)shot->invocation_id,(unsigned long long)shot->thread_id,
               shot->source,shot->call,first * 4 + n,at,shot->samples[first * 4 + n],
               shot->table[at],shot->table[at+1],shot->table[at+2],shot->masks[mask],shot->masks[mask+1],
               replay_code(shot->samples[first * 4 + n],shot->table+at,shot->masks[mask],shot->masks[mask+1]));
      index += 3;
    }
  }
  else append_gray_replay(shot, predicted);
}

static int capture_screen_call(int source, unsigned call) {
  const char *wanted = getenv("DELL_SCREEN_CAPTURE");
  if (!wanted || !*wanted) return 0;
  if (strncmp(wanted, "all:", 4) == 0) {
    const char *calls = wanted + 4;
    if (strcmp(calls, "all") == 0) return source >= 0 && source < 4;
    char *end = NULL;
    unsigned long wanted_call = strtoul(calls, &end, 10);
    return end && *end == '\0' && call == wanted_call;
  }
  unsigned long wanted_source = strtoul(wanted, NULL, 10);
  const char *colon = strchr(wanted, ':');
  if (!colon || wanted_source > 3) return 0;
  if (strcmp(colon + 1, "all") == 0) return source == (int)wanted_source;
  char *end = NULL;
  unsigned long wanted_call = strtoul(colon + 1, &end, 10);
  return end && *end == '\0' && source == (int)wanted_source && call == wanted_call;
}

// This is a literal, bounded transcription of the four sample loops in
// ScreenBit2ShiftCMYK: sample < T0 adds nothing; T0..T1 adds mask1;
// T1..T2 adds mask0; >=T2 adds mask0+mask1.  The callback uses addb, so the
// uint8_t accumulation below deliberately wraps.  The caller has already
// copied every value at callback entry; this helper neither reads live state
// nor assigns a coordinate origin.
static unsigned char replay_code(unsigned char sample, const unsigned char thresholds[3],
                                 unsigned char mask0, unsigned char mask1) {
  if (sample < thresholds[0]) return 0;
  if (sample >= thresholds[2]) return (unsigned char)(mask0 + mask1);
  return sample >= thresholds[1] ? mask0 : mask1;
}

static int snapshot_screen(ScreenSnapshot *shot, int source, unsigned call, uint64_t invocation_id,
                           const unsigned char *record) {
  memset(shot, 0, sizeof *shot);
  const unsigned char * const *p = *(const unsigned char * const **)(record + 0x98);
  const unsigned char *screen = *(const unsigned char * const *)(record + 0x120);
  const unsigned char *line = *(const unsigned char * const *)(record + 0xf8);
  const unsigned char *out = line ? *(const unsigned char * const *)(line + 0x28) : NULL;
  const unsigned char * const *outv = line ? *(const unsigned char * const **)(line + 0x30) : NULL;
  const int16_t *dims = screen ? *(const int16_t * const *)(screen + 0x10) : NULL;
  const unsigned char * const *tables = screen ? *(const unsigned char * const **)(screen + 0x18) : NULL;
  uint32_t line_bytes = line ? *(const uint32_t *)(line + 0x08) : 0;
  if (!p || !screen || !line || !out || !outv || !dims || !tables || line_bytes != 5120) return 0;
  for (unsigned q = 0; q != 4; ++q) {
    if (dims[2*q] <= 2 || dims[2*q+1] <= 0 || !tables[q] || !outv[q]) return 0;
  }
  shot->source = source; shot->call = call; shot->invocation_id = invocation_id;
  pthread_threadid_np(NULL, &shot->thread_id);
  shot->stage = *(const uint32_t *)(record + 0x14);
  shot->counter = *(const uint32_t *)(screen + 0x00);
  shot->increment = *(const uint32_t *)(screen + 0x04);
  shot->curve_enabled = *(const uint32_t *)(screen + 0x08);
  shot->line_bytes = line_bytes;
  memcpy(shot->dims, dims, sizeof shot->dims);
  memcpy(shot->masks, screen + 0x20, sizeof shot->masks);
  for (unsigned q = 0; q != 4; ++q) {
    shot->tables[q] = tables[q]; shot->outv[q] = outv[q];
    unsigned width = (unsigned)dims[2*q], height = (unsigned)dims[2*q+1];
    unsigned row = shot->counter % height;
    // The callback prologue divides S+0 by Hq, multiplies the quotient by
    // the signed multiplier at dims[8+q], divides by Wq, and retains EDX as
    // the initial horizontal cursor.  The loop then adds three per x.
    int32_t base = ((int32_t)(shot->counter / height) * (int32_t)dims[8+q]) % (int32_t)width;
    if (base < 0) base += (int32_t)width;
    for (unsigned n = 0; n != kReplayPixels; ++n) {
      unsigned x = kReplayFirst + n;
      // A bounded snapshot at x=272 must include the prologue's cursor and
      // all earlier loop advances; neither may be reset at the probe span.
      unsigned column = ((unsigned)base + 3 * x) % width;
      unsigned index = row * width + column;
      shot->indices[q][n] = index;
      shot->samples[q][n] = p[q][x];
      shot->thresholds[q][n][0] = tables[q][index];
      shot->thresholds[q][n][1] = tables[q][index + 1];
      shot->thresholds[q][n][2] = tables[q][index + 2];
    }
  }
  // Full-line capture is an explicitly requested, disposable diagnostic
  // mode.  The source and allocation checks above prove four independent
  // 5,120-byte slices; do not infer contiguity between them.
  if (getenv("DELL_CMYK_SCREEN_REPLAY_PATH") && shot->curve_enabled == 0) {
    for (unsigned q = 0; q != 4; ++q) memcpy(shot->full_samples[q], p[q], 5120);
    shot->full_capture = 1;
  }
  shot->valid = 1;
  return 1;
}

static int write_full(int fd, const void *data, size_t bytes) {
  const unsigned char *p = data;
  while (bytes) {
    ssize_t n = write(fd, p, bytes);
    if (n <= 0) return 0;
    p += (size_t)n; bytes -= (size_t)n;
  }
  return 1;
}

static void append_cmyk_screen_replay(ScreenSnapshot *shot, const unsigned char *record) {
  const char *path = getenv("DELL_CMYK_SCREEN_REPLAY_PATH");
  if (!path || !*path || !shot->full_capture) return;
  const unsigned char *line = *(const unsigned char * const *)(record + 0xf8);
  const unsigned char * const *outv = line ? *(const unsigned char * const **)(line + 0x30) : NULL;
  const unsigned char *screen = *(const unsigned char * const *)(record + 0x120);
  if (!line || !outv || !screen || *(const uint32_t *)(line + 0x08) != 5120 ||
      *(const uint32_t *)(screen + 0x08) != 0) {
    log_line("cmyk-replay-rejected id=%llu source=%d call=%u reason=state\n",
             (unsigned long long)shot->invocation_id, shot->source, shot->call);
    return;
  }
  for (unsigned q = 0; q != 4; ++q) {
    if (outv[q] != shot->outv[q]) {
      log_line("cmyk-replay-rejected id=%llu source=%d call=%u reason=output-pointer q=%u\n",
               (unsigned long long)shot->invocation_id, shot->source, shot->call, q);
      return;
    }
    memcpy(shot->full_output[q], outv[q], 1280);
  }
  CMYKReplayRecord header = {
    .magic = UINT32_C(0x50524d43), .source = (uint32_t)shot->source,
    .call = shot->call, .counter = shot->counter, .increment = shot->increment,
    .curve_enabled = shot->curve_enabled, .line_bytes = shot->line_bytes,
    .invocation_id = shot->invocation_id,
  };
  memcpy(header.dims, shot->dims, sizeof header.dims);
  memcpy(header.masks, shot->masks, sizeof header.masks);
  pthread_mutex_lock(&cmyk_replay_lock);
  int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0600);
  int ok = fd >= 0 && write_full(fd, &header, sizeof header);
  for (unsigned q = 0; q != 4 && ok; ++q) ok = write_full(fd, shot->full_samples[q], 5120);
  for (unsigned q = 0; q != 4 && ok; ++q) ok = write_full(fd, shot->full_output[q], 1280);
  if (fd >= 0) close(fd);
  pthread_mutex_unlock(&cmyk_replay_lock);
  if (!ok) log_line("cmyk-replay-write-error id=%llu source=%d call=%u path=%s\n",
                    (unsigned long long)shot->invocation_id, shot->source, shot->call, path);
}

static void log_screen_snapshot(const ScreenSnapshot *shot) {
  log_line("screen-enter id=%llu thread=%llx source=%d call=%u stage=%u counter=%u increment=%u curve=%u lineBytes=%u "
           "dims=%d/%d/%d/%d/%d/%d/%d/%d steps=%d/%d/%d/%d masks=%02x%02x%02x%02x%02x%02x%02x%02x "
           "tables=%p/%p/%p/%p outv=%p/%p/%p/%p\n",
           (unsigned long long)shot->invocation_id, (unsigned long long)shot->thread_id, shot->source, shot->call, shot->stage, shot->counter, shot->increment, shot->curve_enabled, shot->line_bytes,
           shot->dims[0],shot->dims[1],shot->dims[2],shot->dims[3],shot->dims[4],shot->dims[5],shot->dims[6],shot->dims[7],
           shot->dims[8],shot->dims[9],shot->dims[10],shot->dims[11],
           shot->masks[0],shot->masks[1],shot->masks[2],shot->masks[3],shot->masks[4],shot->masks[5],shot->masks[6],shot->masks[7],
           shot->tables[0],shot->tables[1],shot->tables[2],shot->tables[3],
           shot->outv[0],shot->outv[1],shot->outv[2],shot->outv[3]);
  for (unsigned n = 0; n != kReplayPixels; ++n) {
    unsigned x = kReplayFirst+n, mask = 2*(x & 3);
    log_line("screen-input id=%llu source=%d call=%u sample=%u masks=%02x/%02x "
             "q0=%u@%u:%u,%u,%u q1=%u@%u:%u,%u,%u q2=%u@%u:%u,%u,%u q3=%u@%u:%u,%u,%u\n",
             (unsigned long long)shot->invocation_id,shot->source,shot->call,x,shot->masks[mask],shot->masks[mask+1],
             shot->samples[0][n],shot->indices[0][n],shot->thresholds[0][n][0],shot->thresholds[0][n][1],shot->thresholds[0][n][2],
             shot->samples[1][n],shot->indices[1][n],shot->thresholds[1][n][0],shot->thresholds[1][n][1],shot->thresholds[1][n][2],
             shot->samples[2][n],shot->indices[2][n],shot->thresholds[2][n][0],shot->thresholds[2][n][1],shot->thresholds[2][n][2],
             shot->samples[3][n],shot->indices[3][n],shot->thresholds[3][n][0],shot->thresholds[3][n][1],shot->thresholds[3][n][2]);
  }
}

static void compare_screen_replay(const ScreenSnapshot *shot, const unsigned char *record) {
  const unsigned char *screen = *(const unsigned char * const *)(record + 0x120);
  const unsigned char *line = *(const unsigned char * const *)(record + 0xf8);
  const unsigned char * const *outv = line ? *(const unsigned char * const **)(line + 0x30) : NULL;
  if (!screen || !outv) return;
  // Slot 2 is the narrowly selected audit target.  The original loop begins
  // its q2 output pointer at line+0x30[2] and increments it only after every
  // four input samples, so the selected four samples share outv[2]+first/4. Log the exact
  // effective table/output addresses and the flags implied by the captured
  // operands; these are a transcription of 0x3970f..0x39749, not a claim to
  // have sampled live CPU flags inside the unmodified library.
  {
    unsigned char predicted = 0;
    unsigned char *effective_out = (unsigned char *)shot->outv[2] + kReplayFirst / 4;
    for (unsigned n = 0; n != 4; ++n) {
      unsigned x = kReplayFirst + n, mask = 2 * (x & 3);
      unsigned char sample = shot->samples[2][n];
      const unsigned char *t = shot->tables[2] + shot->indices[2][n];
      unsigned char add = replay_code(sample, shot->thresholds[2][n],
                                      shot->masks[mask], shot->masks[mask+1]);
      // cmpb T0, CL then jb; otherwise cmpb T2, CL then jae; otherwise
      // cmpb T1, CL then jb.  These booleans state the three branch flags.
      int below_t0 = sample < t[0];
      int at_or_above_t2 = sample >= t[2];
      int below_t1 = sample < t[1];
      unsigned char before = predicted;
      if (!below_t0) predicted = (unsigned char)(predicted + add);
      log_line("q2-byte-step sample=%u table=%p index=%u thresholds=%u/%u/%u "
               "out=%p before=%02x cmpT0_CF=%d cmpT2_AE=%d cmpT1_CF=%d add=%02x after=%02x\n",
               x, t, shot->indices[2][n], t[0],t[1],t[2],effective_out,before,
               below_t0,at_or_above_t2,below_t1,add,predicted);
    }
    log_line("q2-byte-result out=%p predicted=%02x actual-after-callback=%02x\n",
             effective_out,predicted,outv[2][kReplayFirst/4]);
  }
  for (unsigned q = 0; q != 4; ++q) {
    unsigned char predicted[2] = {0,0};
    for (unsigned n = 0; n != kReplayPixels; ++n) {
      unsigned x = kReplayFirst+n, mask = 2*(x & 3);
      predicted[n/4] = (unsigned char)(predicted[n/4] + replay_code(shot->samples[q][n],
          shot->thresholds[q][n], shot->masks[mask], shot->masks[mask+1]));
    }
    unsigned char actual0 = outv[q][kReplayFirst/4];
    unsigned char actual1 = outv[q][kReplayFirst/4+1];
    log_line("screen-replay id=%llu source=%d call=%u q=%u bytes=%u/%u predicted=%02x/%02x actual=%02x/%02x %s\n",
             (unsigned long long)shot->invocation_id,shot->source,shot->call,q,kReplayFirst/4,kReplayFirst/4+1,
             predicted[0],predicted[1],actual0,actual1,
             (predicted[0] == actual0 && predicted[1] == actual1) ? "match" : "MISMATCH");
  }
  log_line("screen-exit id=%llu source=%d call=%u stage=%u counter=%u\n",(unsigned long long)shot->invocation_id,shot->source,shot->call,
           *(const uint32_t *)(record+0x14),*(const uint32_t *)(screen+0x00));
}

// This wrapper is deliberately installed only after the live source stage
// slot is observed to contain the unmodified exported ScreenBit2ShiftCMYK
// address.  It neither selects a slot by number nor reconstructs coordinates.
// The selected callback reads all state through SOURCEINF itself, so EDI is
// its only ABI argument.  The bounded reads below are from fields the callback
// itself dereferences before its first output write.
static void screen_probe(int source) {
  void *storage = sourceinf_address();
  unsigned char *record = NULL;
  if (storage && source >= 0 && source < 4) {
    unsigned char *base = *(unsigned char **)storage;
    if (base) record = base + (size_t)source * 0x1e0;
  }
  unsigned invocation = atomic_fetch_add(&screen_ordinal[source], 1);
  uint64_t invocation_id = atomic_fetch_add(&screen_invocation_id, 1);
  ScreenSnapshot snapshot;
  GrayKeySnapshot gray_snapshot;
  int capture = record && (atomic_exchange(&screen_capture_pending[source], 0) || capture_screen_call(source, invocation));
  int gray = record && record[0x72] == 9;
  if (capture && gray && snapshot_gray_key(&gray_snapshot, source, invocation, invocation_id, record)) {
    track_gray_range_enter(&gray_snapshot);
    log_gray_key_snapshot(&gray_snapshot);
  }
  else if (capture && !gray && snapshot_screen(&snapshot, source, invocation, invocation_id, record)) {
    if (!snapshot.full_capture) log_screen_snapshot(&snapshot);
  }
  else if (capture)
    log_line("screen-enter-rejected source=%d call=%u code=%u\n", source, invocation,
             record ? record[0x72] : 0);

  ScreenFn target = atomic_load(&original_screen[source]);
  if (target) target(source);

  if (atomic_load(&screen_one_shot[source])) {
    _Atomic(ScreenFn) *slot = screen_slots[source];
    ScreenFn expected = screen_probe;
    if (slot && atomic_compare_exchange_strong(slot, &expected, target))
      log_line("screen-probe restored source=%d slot=%p original=%p\n", source, (void *)slot, (void *)target);
    atomic_store(&screen_one_shot[source], 0);
  }

  if (capture && gray && gray_snapshot.valid) {
    snapshot_gray_key_output(&gray_snapshot, record);
    track_gray_range_leave(&gray_snapshot);
    compare_gray_key_replay(&gray_snapshot);
  }
  else if (capture && !gray && snapshot.valid) {
    if (snapshot.full_capture) append_cmyk_screen_replay(&snapshot, record);
    else compare_screen_replay(&snapshot, record);
  }
}

static void install_screen_probe(const unsigned char *record, int source, int one_shot) {
  if (!getenv("DELL_SCREEN_DISPATCH_PROBE") || !*getenv("DELL_SCREEN_DISPATCH_PROBE")) return;
  uintptr_t slide = (uintptr_t)_dyld_get_image_vmaddr_slide(0);
  void *handle = *(void **)(slide + kNtdcmsHandleUnslid);
  const int gray = record[0x72] == 9;
  ScreenFn expected = handle ? (ScreenFn)dlsym(handle,
      gray ? "_Z18ScreenBit2ShiftKeyi" : "_Z19ScreenBit2ShiftCMYKi") : NULL;
  if (!expected && handle) expected = (ScreenFn)dlsym(handle,
      gray ? "__Z18ScreenBit2ShiftKeyi" : "__Z19ScreenBit2ShiftCMYKi");
  if (!expected) {
    log_line("screen-probe skipped source=%d reason=symbol-unresolved\n", source);
    return;
  }
  uint32_t count = *(const uint32_t *)(record + 0x20);
  if (count == 0 || count > 16) {
    log_line("screen-probe skipped source=%d reason=stage-count count=%u\n", source, count);
    return;
  }
  for (uint32_t stage = 0; stage < count; ++stage) {
    _Atomic(ScreenFn) *slot = (_Atomic(ScreenFn) *)(void *)(record + 0x140 + 8 * stage);
    ScreenFn observed = atomic_load(slot);
    if (observed == expected) {
      ScreenFn wanted = expected;
      if (atomic_compare_exchange_strong(slot, &wanted, screen_probe)) {
        atomic_store(&original_screen[source], expected);
        screen_slots[source] = slot;
        atomic_store(&screen_one_shot[source], one_shot);
        atomic_store(&screen_capture_pending[source], one_shot);
        log_line("screen-probe installed source=%d stage=%u code=%u slot=%p original=%p wrapper=%p\n",
                 source, stage, record[0x72], (void *)slot, (void *)expected, (void *)screen_probe);
      }
      return;
    }
  }
}

// The filter's dupUnlockBufferN routines calculate B=ceil(FWPaperWidth/8),
// copy each 2*B segment from one_bitlinebuffN, and then advance pOffsetCN.
// This read is consequently bounded by instruction-proven allocation/copy
// geometry and occurs immediately before the original routine advances it.
static void unlock_probe(unsigned source, int a, int b, int c, int d) {
  uintptr_t slide = (uintptr_t)_dyld_get_image_vmaddr_slide(0);
  int width = *(const int *)(slide + kPaperWidthSlot);
  int output_color = *(const int *)(slide + kOutputColorSlot);
  const unsigned char *line = *(const unsigned char * const *)(slide + kLineBufferSlots[source]);
  const unsigned char *destination = *(const unsigned char * const *)(slide + kCOffsetSlots[source]);
  unsigned invocation = atomic_fetch_add(&unlock_ordinal[source], 1);
  unsigned callback_row = 4 * invocation + source;
  if (width == 5120 && output_color != 0 && line && destination) {
    // Exactly four 1,280-byte segments are consumed on this recovered mode.
    // Log a compact, read-only sample before the original routine's memcpy.
    log_line("unlock source=%u call=%u args=%d,%d,%d,%d line=%p cDst=%p "
             "s0=%02x%02x%02x%02x%02x%02x%02x%02x s0b67=%02x "
             "s1b67=%02x s2b67=%02x s3b67=%02x tail=%02x%02x%02x%02x\n",
             source, invocation, a, b, c, d, line, destination,
             line[0], line[1], line[2], line[3], line[4], line[5], line[6], line[7],
             line[67], line[1280 + 67], line[2560 + 67], line[3840 + 67],
             line[1276], line[1277], line[1278], line[1279]);
  } else {
    log_line("unlock source=%u call=%u rejected width=%d outputColor=%d line=%p cDst=%p\n",
             source, invocation, width, output_color, line, destination);
  }

  // Callback byte 67 packs sample indices 268..271.  Read the upstream
  // per-channel samples only after verifying the exact StartLineAlloc layout:
  // four 5,120-byte slices rooted at R+0x90 and indexed by R+0x98.
  if (listed_unlock_row(callback_row)) {
    void *storage = sourceinf_address();
    unsigned char *record = NULL;
    if (storage) {
      unsigned char *base = *(unsigned char **)storage;
      if (base) record = base + (size_t)source * 0x1e0;
    }
    if (record) {
      uint32_t line_bytes = *(const uint32_t *)(record + 0x04);
      uint32_t input_bytes = *(const uint32_t *)(record + 0x10);
      uint32_t selector = *(const uint32_t *)(record + 0x30);
      const unsigned char *status = *(const unsigned char * const *)(record + 0x78);
      const unsigned char *state = *(const unsigned char * const *)(record + 0xc0);
      const uint32_t *lut = state ? *(const uint32_t * const *)(state + 0x08) : NULL;
      int have_white = 0, have_byte_flag = 0;
      uint32_t white = library_global_u32("BigEndianWhite", &have_white);
      uint32_t byte_flag = library_global_u32("ImageObjectByteFlag", &have_byte_flag);
      // Validate the known allocation signature before reading generated
      // support entries.  The three 24-byte entries correspond to the live
      // input R=0, G=0, B=16 at sample index 270.
      if (lut && lut[0] == 17 && lut[1] == 4 && lut[2] == 68 &&
          lut[4] == 1156 && lut[8] == 0x4cc4 &&
          line_bytes >= 325 && input_bytes == 15360 && status) {
        const uint32_t *r0 = (const uint32_t *)((const unsigned char *)lut + 0x38 + 0 * 24);
        const uint32_t *g0 = (const uint32_t *)((const unsigned char *)lut + 0x38 + 0 * 24);
        const uint32_t *b16 = (const uint32_t *)((const unsigned char *)lut + 0x38 + 16 * 24);
        log_line("converter-context source=%u call=%u row=%u fmt=%02x/%02x/%02x selector=%08x "
                 "lineBytes=%u inputBytes=%u status216/270/324=%02x/%02x/%02x state=%p lut=%p "
                 "lutmeta=%u/%u/%u/%u/%u/%u/%u/%u flag=%08x(%d) white=%08x(%d) "
                 "fallback=%08x/%08x r0=%u,%u,%u,%u,%u,%u g0=%u,%u,%u,%u,%u,%u b16=%u,%u,%u,%u,%u,%u\n",
                 source, invocation, callback_row, record[0x71], record[0x72], record[0x75],
                 selector, line_bytes, input_bytes, status[216], status[270], status[324], state, lut,
                 lut[0], lut[1], lut[2], lut[4], lut[8], lut[9], lut[10], lut[11],
                 byte_flag, have_byte_flag, white, have_white,
                 *(const uint32_t *)((const unsigned char *)lut + 0x30),
                 *(const uint32_t *)((const unsigned char *)lut + 0x34),
                 r0[0], r0[1], r0[2], r0[3], r0[4], r0[5],
                 g0[0], g0[1], g0[2], g0[3], g0[4], g0[5],
                 b16[0], b16[1], b16[2], b16[3], b16[4], b16[5]);
      } else {
        log_line("converter-context-rejected source=%u call=%u row=%u lineBytes=%u inputBytes=%u status=%p state=%p lut=%p meta=%u/%u/%u/%u/%u/%u/%u/%u flag=%08x(%d) white=%08x(%d)\n",
                 source, invocation, callback_row, line_bytes, input_bytes,
                 status, state, lut,
                 lut ? lut[0] : 0, lut ? lut[1] : 0, lut ? lut[2] : 0,
                 lut ? lut[4] : 0, lut ? lut[8] : 0, lut ? lut[9] : 0,
                 lut ? lut[10] : 0, lut ? lut[11] : 0,
                 byte_flag, have_byte_flag, white, have_white);
      }

      // ScreenBit2ShiftCMYK has completed by the unlock boundary and advances
      // S+0 by S+4 at its tail.  StartScreen's allocation contract gives us a
      // fixed 0x28-byte S object plus four dimension pairs and four table
      // pointers when S+0x0c==1 and R+0x72==4.  Refuse to inspect otherwise.
      const unsigned char *screen = *(const unsigned char * const *)(record + 0x120);
      if (screen && record[0x72] == 4 && *(const uint32_t *)(screen + 0x0c) == 1) {
        const int16_t *dims = *(const int16_t * const *)(screen + 0x10);
        const unsigned char * const *thresholds = *(const unsigned char * const **)(screen + 0x18);
        uint32_t counter_after = *(const uint32_t *)(screen + 0x00);
        uint32_t increment = *(const uint32_t *)(screen + 0x04);
        uint32_t counter_used = counter_after - increment;
        int valid = dims && thresholds && increment != 0;
        for (unsigned q = 0; q != 4 && valid; ++q) {
          valid = dims[2 * q] > 2 && dims[2 * q + 1] > 0 && thresholds[q];
        }
        if (valid) {
          log_line("screen-state source=%u call=%u callbackRow=%u counterAfter=%u increment=%u counterUsed=%u "
                   "dims=%d/%d,%d/%d,%d/%d,%d/%d masks=%02x%02x%02x%02x%02x%02x%02x%02x\n",
                   source, invocation, callback_row, counter_after, increment, counter_used,
                   dims[0], dims[1], dims[2], dims[3], dims[4], dims[5], dims[6], dims[7],
                   screen[0x20], screen[0x21], screen[0x22], screen[0x23],
                   screen[0x24], screen[0x25], screen[0x26], screen[0x27]);
          for (unsigned x = 268; x != 272; ++x) {
            unsigned values[4][3];
            for (unsigned q = 0; q != 4; ++q) {
              unsigned width_q = (unsigned)dims[2 * q];
              unsigned height_q = (unsigned)dims[2 * q + 1];
              // Raw ScreenBit2ShiftCMYK advances the horizontal threshold
              // origin once per completed table-height block, then by three
              // entries per sample: (floor(counter/H) + 3*x) mod W.
              unsigned index = (counter_used % height_q) * width_q +
                               ((counter_used / height_q + 3 * x) % width_q);
              values[q][0] = thresholds[q][index];
              values[q][1] = thresholds[q][index + 1];
              values[q][2] = thresholds[q][index + 2];
            }
            unsigned mask = 2 * (x & 3);
            log_line("screen-pixel source=%u call=%u callbackRow=%u x=%u mask=%02x/%02x "
                     "q0=%u,%u,%u q1=%u,%u,%u q2=%u,%u,%u q3=%u,%u,%u\n",
                     source, invocation, callback_row, x, screen[0x20 + mask], screen[0x21 + mask],
                     values[0][0], values[0][1], values[0][2], values[1][0], values[1][1], values[1][2],
                     values[2][0], values[2][1], values[2][2], values[3][0], values[3][1], values[3][2]);
          }
        } else {
          log_line("screen-state-rejected source=%u call=%u callbackRow=%u screen=%p dims=%p thresholds=%p counterAfter=%u increment=%u\n",
                   source, invocation, callback_row, screen, dims, thresholds, counter_after, increment);
        }
      } else {
        log_line("screen-state-rejected source=%u call=%u callbackRow=%u screen=%p channel=%u tableCount=%u\n",
                 source, invocation, callback_row, screen, record[0x72], screen ? *(const uint32_t *)(screen + 0x0c) : 0);
      }
    }
    const unsigned char *backing = record ? *(const unsigned char **)(record + 0x90) : NULL;
    const unsigned char *converted = record ? *(const unsigned char **)(record + 0x88) : NULL;
    const unsigned char *input = record ? *(const unsigned char **)(record + 0x80) : NULL;
    const unsigned char *status_bytes = record ? *(const unsigned char **)(record + 0x78) : NULL;
    uint32_t input_bytes = record ? *(const uint32_t *)(record + 0x10) : 0;
    const unsigned char * const *table = record ? *(const unsigned char * const **)(record + 0x98) : NULL;
    unsigned channels = record ? record[0x72] : 0;
    int slices_match = backing && table && channels == 4;
    for (unsigned q = 0; q != 4 && slices_match; ++q) {
      slices_match = table[q] == backing + q * 5120;
    }
    if (line && slices_match) {
      log_line("pre-screen source=%u call=%u callbackRow=%u p=%p/%p/%p/%p "
               "i268=%02x%02x%02x%02x i269=%02x%02x%02x%02x "
               "i270=%02x%02x%02x%02x i271=%02x%02x%02x%02x "
               "packed67=%02x/%02x/%02x/%02x\n",
               source, invocation, callback_row,
               table[0], table[1], table[2], table[3],
               table[0][268], table[1][268], table[2][268], table[3][268],
               table[0][269], table[1][269], table[2][269], table[3][269],
               table[0][270], table[1][270], table[2][270], table[3][270],
               table[0][271], table[1][271], table[2][271], table[3][271],
               line[67], line[1280 + 67], line[2560 + 67], line[3840 + 67]);
      // StartColorConvert allocates 8*width at R+0x88; DEFRGB2CMYK writes
      // four bytes at 4*i and Buffer2LineCMYK reads that same extent.  This
      // bounded observation tests the direct deinterleave without guessing a
      // later stage's pointer identity.
      if (converted) {
        unsigned capture_first = 0, capture_last = 0;
        if (input && input_bytes == 15360 && requested_sample_range(&capture_first, &capture_last)) {
          for (unsigned sample = capture_first; sample <= capture_last; ++sample) {
            log_line("converter-map source=%u call=%u callbackRow=%u sample=%u status=%02x in=%02x%02x%02x out=%02x%02x%02x%02x slices=%02x/%02x/%02x/%02x\n",
                     source, invocation, callback_row, sample,
                     status_bytes ? status_bytes[sample] : 0,
                     input[3 * sample], input[3 * sample + 1], input[3 * sample + 2],
                     converted[4 * sample], converted[4 * sample + 1], converted[4 * sample + 2], converted[4 * sample + 3],
                     table[0][sample], table[1][sample], table[2][sample], table[3][sample]);
          }
        }
        log_line("converted source=%u call=%u callbackRow=%u "
                 "i268=%02x%02x%02x%02x i269=%02x%02x%02x%02x "
                 "i270=%02x%02x%02x%02x i271=%02x%02x%02x%02x\n",
                 source, invocation, callback_row,
                 converted[4 * 268], converted[4 * 268 + 1], converted[4 * 268 + 2], converted[4 * 268 + 3],
                 converted[4 * 269], converted[4 * 269 + 1], converted[4 * 269 + 2], converted[4 * 269 + 3],
                 converted[4 * 270], converted[4 * 270 + 1], converted[4 * 270 + 2], converted[4 * 270 + 3],
                 converted[4 * 271], converted[4 * 271 + 1], converted[4 * 271 + 2], converted[4 * 271 + 3]);
        // DEFRGB2CMYK advances its input by three bytes and writes one
        // interleaved word at 4*i.  These three indices are measured callback
        // coordinates, not assumed raw-raster coordinates; R+0x80 is read
        // only at the proven 15,360-byte ImageLineAlloc extent.
        if (input && input_bytes == 15360) {
          log_line("converter-adjacent source=%u call=%u callbackRow=%u "
                   "i268-status=%02x-in=%02x%02x%02x-out=%02x%02x%02x%02x "
                   "i269-status=%02x-in=%02x%02x%02x-out=%02x%02x%02x%02x "
                   "i270-status=%02x-in=%02x%02x%02x-out=%02x%02x%02x%02x "
                   "i271-status=%02x-in=%02x%02x%02x-out=%02x%02x%02x%02x\n",
                   source, invocation, callback_row,
                   status_bytes ? status_bytes[268] : 0, input[3 * 268], input[3 * 268 + 1], input[3 * 268 + 2],
                   converted[4 * 268], converted[4 * 268 + 1], converted[4 * 268 + 2], converted[4 * 268 + 3],
                   status_bytes ? status_bytes[269] : 0, input[3 * 269], input[3 * 269 + 1], input[3 * 269 + 2],
                   converted[4 * 269], converted[4 * 269 + 1], converted[4 * 269 + 2], converted[4 * 269 + 3],
                   status_bytes ? status_bytes[270] : 0, input[3 * 270], input[3 * 270 + 1], input[3 * 270 + 2],
                   converted[4 * 270], converted[4 * 270 + 1], converted[4 * 270 + 2], converted[4 * 270 + 3],
                   status_bytes ? status_bytes[271] : 0, input[3 * 271], input[3 * 271 + 1], input[3 * 271 + 2],
                   converted[4 * 271], converted[4 * 271 + 1], converted[4 * 271 + 2], converted[4 * 271 + 3]);
          log_line("converter-nodes source=%u call=%u callbackRow=%u "
                   "i216-in=%02x%02x%02x-out=%02x%02x%02x%02x "
                   "i270-in=%02x%02x%02x-out=%02x%02x%02x%02x "
                   "i324-in=%02x%02x%02x-out=%02x%02x%02x%02x\n",
                   source, invocation, callback_row,
                   input[3 * 216], input[3 * 216 + 1], input[3 * 216 + 2],
                   converted[4 * 216], converted[4 * 216 + 1], converted[4 * 216 + 2], converted[4 * 216 + 3],
                   input[3 * 270], input[3 * 270 + 1], input[3 * 270 + 2],
                   converted[4 * 270], converted[4 * 270 + 1], converted[4 * 270 + 2], converted[4 * 270 + 3],
                   input[3 * 324], input[3 * 324 + 1], input[3 * 324 + 2],
                   converted[4 * 324], converted[4 * 324 + 1], converted[4 * 324 + 2], converted[4 * 324 + 3]);
        } else {
          log_line("converter-nodes rejected source=%u call=%u callbackRow=%u input=%p inputBytes=%u\n",
                   source, invocation, callback_row, input, input_bytes);
        }
      } else {
        log_line("converted rejected source=%u call=%u callbackRow=%u converted=(nil)\n",
                 source, invocation, callback_row);
      }
    } else {
      log_line("pre-screen rejected source=%u call=%u callbackRow=%u record=%p backing=%p table=%p channels=%u\n",
               source, invocation, callback_row, record, backing, table, channels);
    }
  }
  UnlockFn target = atomic_load(&original_unlock[source]);
  if (target) target(a, b, c, d);
}

static void unlock_wrapper0(int a, int b, int c, int d) { unlock_probe(0, a, b, c, d); }
static void unlock_wrapper1(int a, int b, int c, int d) { unlock_probe(1, a, b, c, d); }
static void unlock_wrapper2(int a, int b, int c, int d) { unlock_probe(2, a, b, c, d); }
static void unlock_wrapper3(int a, int b, int c, int d) { unlock_probe(3, a, b, c, d); }

static void install_unlock_probe(const unsigned char *record, int source) {
  static UnlockFn const wrappers[4] = {
    unlock_wrapper0, unlock_wrapper1, unlock_wrapper2, unlock_wrapper3,
  };
  uintptr_t slide = (uintptr_t)_dyld_get_image_vmaddr_slide(0);
  _Atomic(UnlockFn) *slot = (_Atomic(UnlockFn) *)(void *)(record + 0x130);
  UnlockFn expected = (UnlockFn)(slide + kUnlockOffsets[source]);
  if (atomic_compare_exchange_strong(slot, &expected, wrappers[source])) {
    atomic_store(&original_unlock[source], expected);
    log_line("unlock-probe installed source=%d slot=%p original=%p wrapper=%p\n",
             source, (void *)slot, (void *)expected, (void *)wrappers[source]);
  } else if (expected != wrappers[source]) {
    log_line("unlock-probe skipped source=%d slot=%p observed=%p expected=%p\n",
             source, (void *)slot, (void *)expected,
             (void *)(slide + kUnlockOffsets[source]));
  }
}

// The call at 0x100004464 passes EDI, RSI, RDX, ECX, R8D under x86_64 SysV.
// C compiler ABI code preserves callee-saved registers and stack alignment;
// all five arguments and the original return value are forwarded exactly.
static int ntdcms_wrapper(int edi, const unsigned char *rsi, void *rdx,
                          int ecx, int r8d) {
  unsigned row = atomic_fetch_add(&ordinal, 1);
  void *source_storage = sourceinf_address();
  const unsigned char *record = NULL;
  if (source_storage && edi >= 0 && edi < 4) {
    unsigned char *base = *(unsigned char **)source_storage;
    if (base) record = base + (size_t)edi * 0x1e0;
  }
  if (record) {
    capture_setup_once(record, edi, row);
    install_unlock_probe(record, edi);
    if (requested_one_shot(edi, r8d)) install_screen_probe(record, edi, 1);
    else if (!getenv("DELL_SCREEN_ONE_SHOT")) install_screen_probe(record, edi, 0);
  }
  // Retained RGB fixtures prove a 14,307-byte row, so these are bounded,
  // read-only observations at the row origin and raw x=270 only.
  if (rsi) {
    log_line("row=%u edi=%d rsi=%p rdx=%p ecx=%d r8d=%d first=%02x%02x%02x rgb270=%02x%02x%02x\n",
      row, edi, rsi, rdx, ecx, r8d,
      rsi[0], rsi[1], rsi[2], rsi[810], rsi[811], rsi[812]);
  } else {
    log_line("row=%u edi=%d rsi=(nil) rdx=%p ecx=%d r8d=%d\n", row, edi, rdx, ecx, r8d);
  }
  if (record) capture_precall_row(row, edi, r8d, rsi, record);
  NTDCMSFn target = atomic_load(&original_ntdcms);
  int result = target ? target(edi, rsi, rdx, ecx, r8d) : -1;
  if (record) capture_code9_sample_once(record, edi, row);

  // Post-call state is inspected only as pointer/length metadata.  The
  // original library export and the slot holding its dlopen handle are both
  // instruction-proven; no unknown buffer is dereferenced here.  In
  // particular, +0x80/+0x88/+0x90/+0x98 are logged as qword fields only.
  if (source_storage && edi >= 0 && edi < 4) {
    unsigned char *base = *(unsigned char **)source_storage;
    if (base && record) {
      uint32_t line_bytes = *(uint32_t *)(record + 0x04);
      uint32_t input_bytes = *(uint32_t *)(record + 0x10);
      uint32_t stage = *(uint32_t *)(record + 0x14);
      void *p80 = *(void **)(record + 0x80);
      void *p88 = *(void **)(record + 0x88);
      void *p90 = *(void **)(record + 0x90);
      void *p98 = *(void **)(record + 0x98);
      log_line("post row=%u source=%d base=%p record=%p lineBytes=%u inputBytes=%u stage=%u p80=%p p88=%p p90=%p p98=%p result=%d\n",
        row, edi, base, record, line_bytes, input_bytes, stage,
        p80, p88, p90, p98, result);
    }
  }
  return result;
}

static void *install_after_assignment(void *unused) {
  (void)unused;
  // The injection is exported only by the disposable runner immediately
  // before it execs dlthm1z-copy, so image 0 is that copied executable.
  // A zero slide is valid for Mach-O and must not be treated as a failure.
  uintptr_t slide = (uintptr_t)_dyld_get_image_vmaddr_slide(0);
  _Atomic(NTDCMSFn) *slot = (_Atomic(NTDCMSFn) *)(slide + kPfNTDCMSUnslid);
  for (unsigned attempt = 0; attempt != 30000; ++attempt) {
    NTDCMSFn current = atomic_load(slot);
    if (current) {
      // Compare/exchange prevents replacing a later reinitialization value.
      NTDCMSFn expected = current;
      if (atomic_compare_exchange_strong(slot, &expected, ntdcms_wrapper)) {
        atomic_store(&original_ntdcms, current);
        log_line("pointer-probe installed slot=%p original=%p wrapper=%p attempts=%u\n",
          (void *)slot, (void *)current, (void *)ntdcms_wrapper, attempt);
        return NULL;
      }
    }
    struct timespec delay = {.tv_sec = 0, .tv_nsec = 1000000};
    nanosleep(&delay, NULL);
  }
  log_line("pointer-probe error=assignment-timeout\n");
  return NULL;
}

__attribute__((constructor)) static void begin_probe(void) {
  const char *path = getenv("DELL_NTDCMS_TRACE_PATH");
  if (path) trace_fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  pthread_t thread;
  int err = pthread_create(&thread, NULL, install_after_assignment, NULL);
  if (err == 0) pthread_detach(thread);
  else log_line("pointer-probe error=pthread_create:%d\n", err);
}
