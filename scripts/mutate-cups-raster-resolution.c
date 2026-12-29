/*
 * SPDX-License-Identifier: MIT
 * Offline test helper: copy one CUPS Raster page while changing only its
 * declared HWResolution. It never invokes a filter, backend, or network.
 */
#include <cups/raster.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc != 5) {
        fprintf(stderr, "usage: %s input.ras output.ras xdpi ydpi\n", argv[0]);
        return 2;
    }
    int in_fd = open(argv[1], O_RDONLY), out_fd = open(argv[2], O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (in_fd < 0 || out_fd < 0) return 2;
    cups_raster_t *in = cupsRasterOpen(in_fd, CUPS_RASTER_READ);
    cups_raster_t *out = cupsRasterOpen(out_fd, CUPS_RASTER_WRITE);
    cups_page_header2_t h;
    if (!in || !out || !cupsRasterReadHeader2(in, &h)) return 2;
    h.HWResolution[0] = (unsigned)strtoul(argv[3], NULL, 10);
    h.HWResolution[1] = (unsigned)strtoul(argv[4], NULL, 10);
    unsigned char *row = malloc(h.cupsBytesPerLine);
    int ok = row && cupsRasterWriteHeader2(out, &h);
    for (unsigned y = 0; ok && y < h.cupsHeight; ++y)
        ok = cupsRasterReadPixels(in, row, h.cupsBytesPerLine) == h.cupsBytesPerLine &&
             cupsRasterWritePixels(out, row, h.cupsBytesPerLine) == h.cupsBytesPerLine;
    free(row); cupsRasterClose(in); cupsRasterClose(out); close(in_fd); close(out_fd);
    return ok ? 0 : 1;
}
