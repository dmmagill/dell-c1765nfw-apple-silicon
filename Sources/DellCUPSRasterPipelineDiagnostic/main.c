/*
 * SPDX-License-Identifier: MIT
 *
 * OFFLINE, TEST-ONLY ARM64 CUPS Raster diagnostic.  This is intentionally not
 * a production CUPS filter: it has no stdout printer-data path, network code,
 * package reference, or fallback conversion.  It consumes a retained raster
 * fixture and confirms the post-screen reference-plane geometry, then stops
 * at the first unrecovered Dell colour/screen stage.
 */
#include <cups/cups.h>
#include <cups/raster.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { kExpectedPlaneWidth = 10240, kExpectedPlaneHeight = 6828, kPlaneRowBytes = 1280 };

static void usage(const char *name) {
    fprintf(stderr, "usage: %s --input retained.ras --reference-dir decoded-plane-directory --report report.json\\n", name);
}

static uint64_t fnv1a_update(uint64_t hash, const unsigned char *bytes, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        hash ^= bytes[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static int validate_p4(const char *directory, const char *plane, char *error, size_t error_size) {
    char path[4096];
    snprintf(path, sizeof(path), "%s/%s.pbm", directory, plane);
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        snprintf(error, error_size, "cannot open %s: %s", path, strerror(errno));
        return 0;
    }
    char magic[3] = {0};
    int width = 0, height = 0;
    if (fscanf(fp, "%2s %d %d", magic, &width, &height) != 3 || strcmp(magic, "P4") != 0) {
        snprintf(error, error_size, "invalid P4 header in %s", path);
        fclose(fp);
        return 0;
    }
    int separator = fgetc(fp);
    if (separator == EOF || separator > 0x20) {
        snprintf(error, error_size, "invalid P4 header separator in %s", path);
        fclose(fp);
        return 0;
    }
    if (width != kExpectedPlaneWidth || height != kExpectedPlaneHeight) {
        snprintf(error, error_size, "%s is %dx%d, expected %dx%d", path, width, height, kExpectedPlaneWidth, kExpectedPlaneHeight);
        fclose(fp);
        return 0;
    }
    size_t expected = (size_t)kPlaneRowBytes * (size_t)kExpectedPlaneHeight;
    unsigned char block[8192];
    size_t total = 0, count;
    while ((count = fread(block, 1, sizeof(block), fp)) != 0) total += count;
    fclose(fp);
    if (total != expected) {
        snprintf(error, error_size, "%s has %zu P4 bytes, expected %zu", path, total, expected);
        return 0;
    }
    return 1;
}

int main(int argc, char **argv) {
    const char *input = NULL, *reference_dir = NULL, *report_path = NULL;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--input") && i + 1 < argc) input = argv[++i];
        else if (!strcmp(argv[i], "--reference-dir") && i + 1 < argc) reference_dir = argv[++i];
        else if (!strcmp(argv[i], "--report") && i + 1 < argc) report_path = argv[++i];
        else { usage(argv[0]); return 2; }
    }
    if (!input || !reference_dir || !report_path) { usage(argv[0]); return 2; }

    char error[512] = {0};
    const char *planes[] = {"Y", "M", "C", "K"};
    for (size_t i = 0; i < 4; ++i) {
        if (!validate_p4(reference_dir, planes[i], error, sizeof(error))) {
            fprintf(stderr, "ERROR: test-only raster diagnostic: %s\\n", error);
            return 2;
        }
    }

    int fd = open(input, O_RDONLY);
    if (fd < 0) { fprintf(stderr, "ERROR: cannot open CUPS Raster %s: %s\\n", input, strerror(errno)); return 2; }
    cups_raster_t *raster = cupsRasterOpen(fd, CUPS_RASTER_READ);
    if (!raster) { fprintf(stderr, "ERROR: cannot open CUPS Raster stream %s\\n", input); close(fd); return 2; }

    cups_page_header2_t header;
    unsigned page_count = 0;
    unsigned long long rows = 0, bytes = 0;
    uint64_t hash = UINT64_C(1469598103934665603);
    unsigned width = 0, height = 0, bpp = 0, bytes_per_line = 0;
    int result = 0;
    while (cupsRasterReadHeader2(raster, &header)) {
        ++page_count;
        if (page_count != 1 || header.cupsWidth == 0 || header.cupsHeight == 0 || header.cupsBytesPerLine == 0) {
            fprintf(stderr, "ERROR: unsupported CUPS Raster page/header\\n"); result = 2; break;
        }
        width = header.cupsWidth; height = header.cupsHeight; bpp = header.cupsBitsPerPixel; bytes_per_line = header.cupsBytesPerLine;
        unsigned char *row = malloc(bytes_per_line);
        if (!row) { fprintf(stderr, "ERROR: allocation failed for CUPS Raster row\\n"); result = 2; break; }
        for (unsigned y = 0; y < height; ++y) {
            if (cupsRasterReadPixels(raster, row, bytes_per_line) != bytes_per_line) {
                fprintf(stderr, "ERROR: truncated CUPS Raster at row %u\\n", y); result = 2; break;
            }
            hash = fnv1a_update(hash, row, bytes_per_line);
            ++rows; bytes += bytes_per_line;
        }
        free(row);
        if (result) break;
    }
    cupsRasterClose(raster);
    close(fd);
    if (result || page_count != 1) return result ? result : 2;

    FILE *report = fopen(report_path, "w");
    if (!report) { fprintf(stderr, "ERROR: cannot write report %s: %s\\n", report_path, strerror(errno)); return 2; }
    fprintf(report,
        "{\\n"
        "  \\\"scope\\\": \\\"offline test-only; no printer bytes, CUPS queue, or network\\\",\\n"
        "  \\\"raster\\\": {\\\"path\\\": \\\"%s\\\", \\\"pages\\\": %u, \\\"width\\\": %u, \\\"height\\\": %u, \\\"bitsPerPixel\\\": %u, \\\"bytesPerLine\\\": %u, \\\"rowsRead\\\": %llu, \\\"bytesRead\\\": %llu, \\\"fnv1a64\\\": \\\"%016" PRIx64 "\\\"},\\n"
        "  \\\"referencePlanes\\\": {\\\"directory\\\": \\\"%s\\\", \\\"validatedP4Geometry\\\": \\\"10240x6828, 1280 bytes/row, Y/M/C/K\\\"},\\n"
        "  \\\"pipeline\\\": [\\\"CUPS Raster rows: consumed\\\", \\\"Dell RGB LUT/UCR conversion: blocked (unrecovered)\\\", \\\"numeric lane to named plane: provisional only\\\", \\\"StartScreen callback selector/phase: unresolved\\\", \\\"clean-room JBIG output: deliberately not generated\\\"],\\n"
        "  \\\"firstUnrecoveredStage\\\": \\\"CUPS Raster RGB samples to Dell DEFRGB2CMYK lane values\\\",\\n"
        "  \\\"comparison\\\": \\\"No generated planes exist to compare: source-to-lane conversion and screening are not established. Reference P4s are validated but are decoded original post-screen planes, not raw callback captures.\\\"\\n"
        "}\\n", input, page_count, width, height, bpp, bytes_per_line, rows, bytes, hash, reference_dir);
    fclose(report);
    fprintf(stderr, "ERROR: test-only raster diagnostic consumed CUPS Raster but stopped before unrecovered Dell RGB LUT/UCR and screening; no JBIG or printer data was emitted.\\n");
    return 3;
}
