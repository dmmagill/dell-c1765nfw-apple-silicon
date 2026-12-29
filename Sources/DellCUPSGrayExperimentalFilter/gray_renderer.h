/* SPDX-License-Identifier: MIT */
#ifndef DELL_GRAY_RENDERER_H
#define DELL_GRAY_RENDERER_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

enum { DELL_GRAY_A4_W = 4769, DELL_GRAY_A4_H = 6828,
       DELL_GRAY_LETTER_W = 4911, DELL_GRAY_LETTER_H = 6411 };

/* This is deliberately independent of CUPS and PAPPL. */
typedef struct {
    unsigned width, height, bytes_per_line;
    unsigned bits_per_color, bits_per_pixel, num_colors;
    unsigned xdpi, ydpi;
} dell_gray_raster_profile_t;

typedef ssize_t (*dell_gray_read_row_fn)(void *context, uint8_t *row, size_t bytes);
typedef int (*dell_gray_write_fn)(void *context, const uint8_t *bytes, size_t length);

typedef struct {
    const uint8_t *screen_table;
    size_t screen_table_length;
    const uint8_t *envelope_template;
    size_t envelope_template_length;
} dell_gray_renderer_resources_t;

typedef struct {
    const char *host;
    const char *user;
    const char *title;
    const char *owner;
} dell_gray_job_metadata_t;

/* Accepts only the validated A4/600-dpi, 8-bit, one-component geometry.
   It emits nothing unless all rows are read and the complete HBPL can be
   assembled.  The caller owns both resources for the whole call. */
int dell_gray_fixed_raster_to_hbpl(const dell_gray_raster_profile_t *profile,
    const dell_gray_renderer_resources_t *resources,
    dell_gray_read_row_fn read_row, void *read_context,
    dell_gray_write_fn write_bytes, void *write_context);

/* Serialize A4 or Letter from validated 600-dpi Gray rows and the screen table. */
int dell_gray_fixed_raster_to_hbpl_serialized(const dell_gray_raster_profile_t *profile,
    const uint8_t *screen_table, size_t screen_table_length,
    const dell_gray_job_metadata_t *metadata,
    dell_gray_read_row_fn read_row, void *read_context,
    dell_gray_write_fn write_bytes, void *write_context);

/* Multi-page primitives: one document header/trailer, with one page record
   emitted for each validated raster page. These are CUPS-independent. */
int dell_gray_fixed_job_start(const dell_gray_job_metadata_t *metadata,
    dell_gray_write_fn write_bytes, void *write_context);
int dell_gray_fixed_raster_page_to_hbpl(const dell_gray_raster_profile_t *profile,
    const uint8_t *screen_table, size_t screen_table_length,
    dell_gray_read_row_fn read_row, void *read_context,
    dell_gray_write_fn write_bytes, void *write_context);
int dell_gray_fixed_job_end(dell_gray_write_fn write_bytes, void *write_context);

#endif
