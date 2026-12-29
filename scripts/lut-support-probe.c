// SPDX-License-Identifier: MIT
// Offline x86_64 analysis helper.  It invokes only the original library's
// exported, allocator-only LutTableInfo(17,1,1,1) constructor and prints two
// generated 24-byte support entries.  It has no filter, CUPS, or network code.
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void *(*LutTableInfoFn)(int, int, int, int);
typedef void (*DefRGB2CMYKFn)(int);

int main(int argc, char **argv) {
  const int dump_all_support = argc == 2 && strcmp(argv[1], "--all-support") == 0;
  const int dump_all_weights = argc == 2 && strcmp(argv[1], "--all-weights") == 0;
  const int dump_weight = argc == 5 && strcmp(argv[1], "--weight") == 0;
  if (argc != 1 && !dump_all_support && !dump_all_weights && !dump_weight) {
    fputs("usage: lut-support-probe [--all-support | --all-weights | --weight R G B]\n", stderr);
    return 2;
  }
  void *image = dlopen("/Library/Printers/Dell/lib/dlthm1zcl.dylib", RTLD_NOW | RTLD_LOCAL);
  if (!image) { fprintf(stderr, "dlopen: %s\n", dlerror()); return 1; }
  LutTableInfoFn make = (LutTableInfoFn)dlsym(image, "LutTableInfo");
  if (!make) { fprintf(stderr, "dlsym: %s\n", dlerror()); return 1; }
  DefRGB2CMYKFn convert = (DefRGB2CMYKFn)dlsym(image, "_Z11DEFRGB2CMYKi");
  void **sourceinf = (void **)dlsym(image, "SOURCEINF");
  uint32_t *big_endian_white = (uint32_t *)dlsym(image, "BigEndianWhite");
  if (!convert || !sourceinf || !big_endian_white) {
    fprintf(stderr, "missing export: convert=%p SOURCEINF=%p BigEndianWhite=%p\n",
        (void *)convert, (void *)sourceinf, (void *)big_endian_white);
    return 1;
  }
  uint8_t *table = make(17, 1, 1, 1);
  if (!table) { fputs("LutTableInfo returned null\n", stderr); return 1; }
  printf("layout side=%u nodeStride=%u axisStride=%u planeStride=%u recordBytes=%u quant=%u shift=%u recordOffset=%u\n",
      *(uint32_t *)(table+0), *(uint32_t *)(table+4), *(uint32_t *)(table+8),
      *(uint32_t *)(table+0x10), *(uint32_t *)(table+0x20), *(uint32_t *)(table+0x24),
      *(uint32_t *)(table+0x28), *(uint32_t *)(table+0x2c));
  for (int value = 0; value <= 16; value += 16) {
    uint32_t *entry = (uint32_t *)(table + 0x38 + value * 24);
    printf("value=%d entry=%u,%u,%u,%u,%u,%u\n", value, entry[0], entry[1], entry[2], entry[3], entry[4], entry[5]);
  }
  if (dump_all_support) {
    for (int value = 0; value != 256; ++value) {
      uint32_t *entry = (uint32_t *)(table + 0x38 + value * 24);
      printf("support[%d]=%u,%u,%u,%u,%u,%u\n", value,
          entry[0], entry[1], entry[2], entry[3], entry[4], entry[5]);
    }
    free(table);
    dlclose(image);
    return 0;
  }
  if (dump_weight) {
    unsigned rgb[3];
    for (unsigned q = 0; q != 3; ++q) {
      char *end = NULL;
      unsigned long value = strtoul(argv[q + 2], &end, 0);
      if (!end || *end || value > 255) {
        fputs("weight RGB values must be bytes\n", stderr);
        free(table); dlclose(image); return 2;
      }
      rgb[q] = (unsigned)value;
    }
    const uint32_t *r = (const uint32_t *)(table + 0x38 + rgb[0] * 24);
    const uint32_t *g = (const uint32_t *)(table + 0x38 + rgb[1] * 24);
    const uint32_t *b = (const uint32_t *)(table + 0x38 + rgb[2] * 24);
    size_t offset = (size_t)r[3] + g[4] + b[5];
    if (offset + 6 > 0x7838) {
      fputs("generated weight offset is outside support storage\n", stderr);
      free(table); dlclose(image); return 1;
    }
    printf("weight rgb=%u,%u,%u offset=%zu bytes=%u,%u,%u,%u,%u,%u\n",
        rgb[0], rgb[1], rgb[2], offset, table[offset], table[offset+1],
        table[offset+2], table[offset+3], table[offset+4], table[offset+5]);
    free(table); dlclose(image); return 0;
  }
  if (dump_all_weights) {
    for (unsigned rvalue = 0; rvalue != 16; ++rvalue) for (unsigned gvalue = 0; gvalue != 16; ++gvalue) for (unsigned bvalue = 0; bvalue != 16; ++bvalue) {
      const uint32_t *r = (const uint32_t *)(table + 0x38 + rvalue * 24);
      const uint32_t *g = (const uint32_t *)(table + 0x38 + gvalue * 24);
      const uint32_t *b = (const uint32_t *)(table + 0x38 + bvalue * 24);
      size_t offset = (size_t)r[3] + g[4] + b[5];
      printf("weight[%u,%u,%u]=%u,%u,%u,%u,%u,%u\n", rvalue, gvalue, bvalue,
          table[offset], table[offset+1], table[offset+2], table[offset+3], table[offset+4], table[offset+5]);
    }
    free(table); dlclose(image); return 0;
  }
  // This mirrors only the instruction-proven fields consumed by
  // DEFRGB2CMYK's one-pixel normal path. It neither initializes a screen nor
  // invokes any filter callback.
  FILE *fp = fopen("/Library/Printers/Dell/lib/dlthm1zlut.dat", "rb");
  if (!fp) { perror("open LUT"); return 1; }
  if (fseek(fp, 0x1cce4, SEEK_SET) || fread(table + 0x7838, 1, 0x4cc4, fp) != 0x4cc4) {
    fputs("record-6 read failed\n", stderr); return 1;
  }
  // The normal status!=1 interpolation body also addresses the paired record
  // immediately after record 6; Initial3DLUT loads record 3 there.
  if (fseek(fp, 0xe698, SEEK_SET) || fread(table + 0x7838 + 0x4cc4, 1, 0x4cc4, fp) != 0x4cc4) {
    fputs("record-3 read failed\n", stderr); return 1;
  }
  fclose(fp);
  uint8_t *source = calloc(1, 0x1e0), *state = calloc(1, 16), *status = calloc(1, 1), *rgb = calloc(1, 4), *output = calloc(1, 4);
  if (!source || !state || !status || !rgb || !output) { fputs("allocation failed\n", stderr); return 1; }
  rgb[0]=0; rgb[1]=0; rgb[2]=16;
  *(uint32_t *)(source+0x24)=0; *(uint32_t *)(source+0x28)=0;
  *(void **)(source+0x78)=status; *(void **)(source+0x80)=rgb;
  *(void **)(source+0x88)=output; *(void **)(source+0xc0)=state;
  *(void **)(state+8)=table; *big_endian_white=0x00ffffff; *sourceinf=source;
  convert(0);
  printf("converter_rgb_0_0_16=%u,%u,%u,%u stage=%u\n", output[0], output[1], output[2], output[3], *(uint32_t *)(source+0x14));
  *sourceinf=NULL;
  free(output); free(rgb); free(status); free(state); free(source);
  free(table);
  dlclose(image);
  return 0;
}
