/*
 * SPDX-License-Identifier: MIT
 *
 * OFFLINE, TEST-ONLY ARM64 Gray/Standard/Auto/TonerMode=False diagnostic.
 * It has no stdout printer-data path, backend, network code, packaging
 * reference, or production-filter linkage.  A local 648-byte table is an
 * explicit test input; no Dell table payload is embedded or redistributed.
 */
#include <cups/cups.h>
#include <cups/raster.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { kRasterWidth = 4769, kRasterHeight = 6828, kRasterBpl = 4769,
       kCallbackSamples = 5120, kOutputWidth = 10240, kOutputBpl = 1280,
       kTableWidth = 108, kTableHeight = 6, kTableBytes = 648 };

static void usage(const char *name) {
    fprintf(stderr, "usage: %s --input gray.ras --screen-table local-648-byte-table --output k.raw --report report.json\\n", name);
}

static int read_exact_file(const char *path, unsigned char *bytes, size_t expected) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    const size_t read = fread(bytes, 1, expected, fp);
    const int extra = fgetc(fp);
    fclose(fp);
    return read == expected && extra == EOF;
}

static unsigned char screen_code(unsigned char sample, const unsigned char *t,
                                 unsigned char mask0, unsigned char mask1) {
    if (sample < t[0]) return 0;
    if (sample >= t[2]) return (unsigned char)(mask0 + mask1);
    return sample >= t[1] ? mask0 : mask1;
}

int main(int argc, char **argv) {
    const char *input = NULL, *table_path = NULL, *output_path = NULL, *report_path = NULL;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--input") && i + 1 < argc) input = argv[++i];
        else if (!strcmp(argv[i], "--screen-table") && i + 1 < argc) table_path = argv[++i];
        else if (!strcmp(argv[i], "--output") && i + 1 < argc) output_path = argv[++i];
        else if (!strcmp(argv[i], "--report") && i + 1 < argc) report_path = argv[++i];
        else { usage(argv[0]); return 2; }
    }
    if (!input || !table_path || !output_path || !report_path) { usage(argv[0]); return 2; }

    unsigned char table[kTableBytes];
    if (!read_exact_file(table_path, table, sizeof(table))) {
        fprintf(stderr, "ERROR: screen table must be exactly %d bytes: %s\\n", kTableBytes, table_path); return 2;
    }
    int fd = open(input, O_RDONLY);
    if (fd < 0) { fprintf(stderr, "ERROR: cannot open %s: %s\\n", input, strerror(errno)); return 2; }
    cups_raster_t *raster = cupsRasterOpen(fd, CUPS_RASTER_READ);
    if (!raster) { fprintf(stderr, "ERROR: cannot parse CUPS Raster\\n"); close(fd); return 2; }
    cups_page_header2_t header;
    if (!cupsRasterReadHeader2(raster, &header) || header.cupsWidth != kRasterWidth ||
        header.cupsHeight != kRasterHeight || header.cupsBitsPerPixel != 8 ||
        header.cupsBytesPerLine != kRasterBpl) {
        fprintf(stderr, "ERROR: only one %dx%d 8-bit Gray raster with %d-byte rows is supported\\n", kRasterWidth, kRasterHeight, kRasterBpl);
        cupsRasterClose(raster); close(fd); return 2;
    }
    FILE *out = fopen(output_path, "wb");
    if (!out) { fprintf(stderr, "ERROR: cannot write %s: %s\\n", output_path, strerror(errno)); cupsRasterClose(raster); close(fd); return 2; }
    unsigned char row[kRasterBpl], callback[kCallbackSamples], packed[kOutputBpl];
    const unsigned char masks[8] = {0x80,0x40,0x20,0x10,0x08,0x04,0x02,0x01};
    int ok = 1;
    for (unsigned y = 0; y < kRasterHeight; ++y) {
        if (cupsRasterReadPixels(raster, row, sizeof(row)) != sizeof(row)) { ok = 0; break; }
        // The recovered code-9 SPCGray2Key branch writes the complement of
        // each 8-bit CUPS Gray sample.  The filter's proven 351 raw-white
        // row-extension positions therefore become zero at this callback.
        for (unsigned x = 0; x < kRasterBpl; ++x) callback[x] = (unsigned char)(255u - row[x]);
        memset(callback + kRasterBpl, 0, kCallbackSamples - kRasterBpl);
        memset(packed, 0, sizeof(packed));
        unsigned index = ((y / kTableHeight) * 279u) % kTableWidth;
        for (unsigned x = 0; x < kCallbackSamples; ++x) {
            const unsigned mask = 2u * (x & 3u);
            packed[x / 4u] = (unsigned char)(packed[x / 4u] + screen_code(callback[x], table + (y % kTableHeight) * kTableWidth + index, masks[mask], masks[mask + 1u]));
            index += 3u; if (index >= kTableWidth) index = 0;
        }
        if (fwrite(packed, 1, sizeof(packed), out) != sizeof(packed)) { ok = 0; break; }
    }
    fclose(out); cupsRasterClose(raster); close(fd);
    if (!ok) { fprintf(stderr, "ERROR: truncated raster or output write failure\\n"); return 2; }
    FILE *report = fopen(report_path, "w");
    if (!report) { fprintf(stderr, "ERROR: cannot write report\\n"); return 2; }
    fprintf(report, "{\\n  \\\"scope\\\": \\\"offline ARM64 Gray/Standard/Auto/TonerMode=False K-bitmap diagnostic; no HBPL, printer bytes, queue, or network\\\",\\n  \\\"input\\\": \\\"%s\\\",\\n  \\\"screenTable\\\": \\\"%s\\\",\\n  \\\"output\\\": {\\\"path\\\": \\\"%s\\\", \\\"width\\\": %d, \\\"height\\\": %d, \\\"bytesPerRow\\\": %d},\\n  \\\"algorithm\\\": \\\"complement each of 4769 CUPS Gray bytes (SPCGray2Key); zero the 351 post-conversion white-padding samples; table row=y%%6; initial index=((y/6)*279)%%108; add 3 with wrap; unsigned three-threshold mask-pair screen\\\"\\n}\\n", input, table_path, output_path, kOutputWidth, kRasterHeight, kOutputBpl);
    fclose(report);
    return 0;
}
