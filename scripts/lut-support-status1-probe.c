// SPDX-License-Identifier: MIT
// Offline x86_64 diagnostic for one ordinary-path converter sample.
// This intentionally reproduces only the live branch gate proven by the
// disposable-filter trace; it is not a complete job or screen pipeline.
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef void *(*LutTableInfoFn)(int, int, int, int);
typedef void (*DefRGB2CMYKFn)(int);

static int read_record(FILE *fp, long offset, uint8_t *dst, size_t size) {
  return fseek(fp, offset, SEEK_SET) == 0 && fread(dst, 1, size, fp) == size;
}

int main(int argc, char **argv) {
  unsigned r = 0, g = 0, b = 16, status_value = 1;
  unsigned flag_value = 0x01000000;
  uint32_t fallback0 = 0, fallback1 = 0;
  int have_fallback = 0;
  if (argc != 1 && argc != 6 && argc != 8) {
    fputs("usage: lut-support-status1-probe [R G B STATUS ImageObjectByteFlag [LutPlus30 LutPlus34]]\n", stderr);
    return 2;
  }
  if (argc == 6 || argc == 8) {
    r = (unsigned)strtoul(argv[1], NULL, 0);
    g = (unsigned)strtoul(argv[2], NULL, 0);
    b = (unsigned)strtoul(argv[3], NULL, 0);
    status_value = (unsigned)strtoul(argv[4], NULL, 0);
    flag_value = (unsigned)strtoul(argv[5], NULL, 0);
    if (r > 255 || g > 255 || b > 255 || status_value > 255) {
      fputs("all RGB/status arguments must be bytes\n", stderr); return 2;
    }
    if (argc == 8) {
      fallback0 = (uint32_t)strtoul(argv[6], NULL, 0);
      fallback1 = (uint32_t)strtoul(argv[7], NULL, 0);
      have_fallback = 1;
    }
  }
  void *image = dlopen("/Library/Printers/Dell/lib/dlthm1zcl.dylib", RTLD_NOW | RTLD_LOCAL);
  if (!image) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 1; }
  LutTableInfoFn make = (LutTableInfoFn)dlsym(image, "LutTableInfo");
  DefRGB2CMYKFn convert = (DefRGB2CMYKFn)dlsym(image, "_Z11DEFRGB2CMYKi");
  void **sourceinf = (void **)dlsym(image, "SOURCEINF");
  uint32_t *white = (uint32_t *)dlsym(image, "BigEndianWhite");
  uint32_t *byte_flag = (uint32_t *)dlsym(image, "ImageObjectByteFlag");
  if (!make || !convert || !sourceinf || !white || !byte_flag) {
    fputs("required original-library export missing\n", stderr); return 1;
  }

  uint8_t *table = make(17, 1, 1, 1);
  if (!table) { fputs("LutTableInfo returned null\n", stderr); return 1; }
  FILE *fp = fopen("/Library/Printers/Dell/lib/dlthm1zlut.dat", "rb");
  if (!fp) { perror("open LUT"); return 1; }
  int ok = read_record(fp, 0x1cce4, table + 0x7838, 0x4cc4) &&
           read_record(fp, 0xe698, table + 0x7838 + 0x4cc4, 0x4cc4);
  fclose(fp);
  if (!ok) { fputs("record-6/record-3 read failed\n", stderr); return 1; }
  if (have_fallback) {
    *(uint32_t *)(table + 0x30) = fallback0;
    *(uint32_t *)(table + 0x34) = fallback1;
  }

  uint8_t *source = calloc(1, 0x1e0), *state = calloc(1, 16);
  uint8_t *status = calloc(1, 1), *rgb = calloc(1, 4), *output = calloc(1, 4);
  if (!source || !state || !status || !rgb || !output) {
    fputs("allocation failed\n", stderr); return 1;
  }
  rgb[0] = (uint8_t)r; rgb[1] = (uint8_t)g; rgb[2] = (uint8_t)b;
  status[0] = (uint8_t)status_value;
  *(uint32_t *)(source + 0x24) = 0;
  *(uint32_t *)(source + 0x28) = 0;
  *(void **)(source + 0x78) = status;
  *(void **)(source + 0x80) = rgb;
  *(void **)(source + 0x88) = output;
  *(void **)(source + 0xc0) = state;
  *(void **)(state + 0x08) = table;
  *white = 0x00ffffff;
  *byte_flag = flag_value;
  *sourceinf = source;
  convert(0);

  printf("branch=status&3=%u ImageObjectByteFlag=%08x RGB=%02x,%02x,%02x fallback=%08x/%08x(%d) result=%02x,%02x,%02x,%02x\n",
      status[0] & 3, *byte_flag, rgb[0], rgb[1], rgb[2],
      *(uint32_t *)(table + 0x30), *(uint32_t *)(table + 0x34), have_fallback,
      output[0], output[1], output[2], output[3]);
  *sourceinf = NULL;
  free(output); free(rgb); free(status); free(state); free(source); free(table);
  dlclose(image);
  return 0;
}
