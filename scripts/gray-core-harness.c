/* SPDX-License-Identifier: MIT
 * Uninstalled local harness for the extracted Gray core.  It deliberately
 * consumes only the retained fixed-layout CUPS Raster fixture, not libcups. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../Sources/DellCUPSGrayExperimentalFilter/gray_renderer.h"

enum { HEADER = 1800, WIDTH = 4769, HEIGHT = 6828, BPL = 4769 };
typedef struct { int fd; unsigned rows; } raster_source_t;
typedef struct { int fd; } file_sink_t;

static ssize_t read_row(void *context, uint8_t *row, size_t length) {
    raster_source_t *source = context;
    if (source->rows >= HEIGHT || length != BPL) return -1;
    ssize_t total = 0;
    while ((size_t)total < length) {
        ssize_t n = read(source->fd, row + total, length - (size_t)total);
        if (n <= 0) return -1;
        total += n;
    }
    ++source->rows;
    return total;
}
static int write_bytes(void *context, const uint8_t *bytes, size_t length) {
    file_sink_t *sink = context;
    while (length) {
        ssize_t n = write(sink->fd, bytes, length);
        if (n <= 0) return 0;
        bytes += n; length -= (size_t)n;
    }
    return 1;
}
static int load(const char *path, uint8_t **bytes, size_t *length) {
    struct stat st; int fd = open(path, O_RDONLY); ssize_t got;
    *bytes = NULL; *length = 0;
    if (fd < 0 || fstat(fd, &st) || st.st_size < 0) { if (fd >= 0) close(fd); return 0; }
    *length = (size_t)st.st_size; *bytes = malloc(*length ? *length : 1);
    got = *bytes ? read(fd, *bytes, *length) : -1; close(fd);
    if (got != (ssize_t)*length) { free(*bytes); *bytes = NULL; *length = 0; return 0; }
    return 1;
}
int main(int argc, char **argv) {
    uint8_t *table = NULL; size_t table_len = 0;
    struct stat raster_st; int raster = -1, output = -1, ok = 0;
    if (argc != 4) { fprintf(stderr, "usage: %s RASTER TABLE OUTPUT\n", argv[0]); return 64; }
    raster = open(argv[1], O_RDONLY);
    if (raster < 0 || fstat(raster, &raster_st) || raster_st.st_size != (off_t)HEADER + (off_t)WIDTH * HEIGHT ||
        lseek(raster, HEADER, SEEK_SET) != HEADER || !load(argv[2], &table, &table_len)) goto done;
    output = open(argv[3], O_CREAT | O_EXCL | O_WRONLY, 0600);
    if (output < 0) goto done;
    raster_source_t source = {raster, 0}; file_sink_t sink = {output};
    dell_gray_raster_profile_t profile = {WIDTH,HEIGHT,BPL,8,8,1,600,600};
    /* Metadata is supplied, not copied from a stream: it is the retained
       reference job's observed CUPS identity solely for byte comparison. */
    dell_gray_job_metadata_t metadata = {"example.local", "example-user", "gray-all-values-phase-aligned.ras", "example-user"};
    ok = dell_gray_fixed_raster_to_hbpl_serialized(&profile, table, table_len,
        &metadata, read_row, &source, write_bytes, &sink) && source.rows == HEIGHT;
done:
    if (raster >= 0) close(raster); if (output >= 0) close(output);
    if (!ok && argc == 4) unlink(argv[3]);
    free(table); return ok ? 0 : 1;
}
