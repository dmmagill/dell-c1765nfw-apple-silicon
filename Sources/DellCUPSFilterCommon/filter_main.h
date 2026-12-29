#ifndef DELL_CUPS_FILTER_NAME
#error "Define DELL_CUPS_FILTER_NAME before including filter_main.h"
#endif
#ifndef DELL_CUPS_UNRECOVERED_STREAM
#error "Define DELL_CUPS_UNRECOVERED_STREAM before including filter_main.h"
#endif

#include <cups/raster.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/*
 * Each Dell stream needs its own recovered encoder. This common guard verifies
 * CUPS Raster input but deliberately emits no printer bytes until its caller's
 * protocol is fully recovered. Sending raw CUPS Raster after PJL previously
 * made CUPS report success while the printer discarded the job.
 */

static int readRasterJob(int input) {
    cups_raster_t *raster = cupsRasterOpen(input, CUPS_RASTER_READ);
    if (!raster) {
        fprintf(stderr, "ERROR: %s could not open CUPS Raster input\n", DELL_CUPS_FILTER_NAME);
        return 1;
    }

    cups_page_header2_t header;
    unsigned page = 0;
    int result = 0;
    while (cupsRasterReadHeader2(raster, &header)) {
        page++;
        if (!header.cupsWidth || !header.cupsHeight || !header.cupsBytesPerLine ||
            !header.cupsBitsPerPixel) {
            fprintf(stderr, "ERROR: %s received invalid raster header on page %u\n",
                    DELL_CUPS_FILTER_NAME, page);
            result = 1;
            break;
        }

        unsigned char *row = malloc(header.cupsBytesPerLine);
        if (!row) {
            fprintf(stderr, "ERROR: %s could not allocate raster row for page %u: %s\n",
                    DELL_CUPS_FILTER_NAME, page, strerror(errno));
            result = 1;
            break;
        }
        for (unsigned y = 0; y < header.cupsHeight; y++) {
            if (cupsRasterReadPixels(raster, row, header.cupsBytesPerLine) != header.cupsBytesPerLine) {
                fprintf(stderr, "ERROR: %s received truncated raster data on page %u, row %u\n",
                        DELL_CUPS_FILTER_NAME, page, y);
                result = 1;
                break;
            }
        }
        free(row);
        if (result) break;
    }
    cupsRasterClose(raster);

    if (!result && !page) {
        fprintf(stderr, "ERROR: %s received no CUPS Raster pages\n", DELL_CUPS_FILTER_NAME);
        result = 1;
    }
    return result;
}

int main(int argc, char *argv[]) {
    int input = STDIN_FILENO;
    if (argc > 6 && argv[6][0]) {
        input = open(argv[6], O_RDONLY);
        if (input < 0) {
            fprintf(stderr, "ERROR: %s could not open input: %s\n",
                    DELL_CUPS_FILTER_NAME, strerror(errno));
            return 1;
        }
    }

    int result = readRasterJob(input);
    if (input != STDIN_FILENO) close(input);
    if (result) return result;

    fprintf(stderr,
            "ERROR: %s validated CUPS Raster but cannot emit it: %s. No printer data was sent.\n",
            DELL_CUPS_FILTER_NAME, DELL_CUPS_UNRECOVERED_STREAM);
    return 1;
}
