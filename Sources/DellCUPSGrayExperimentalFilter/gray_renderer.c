/* SPDX-License-Identifier: MIT */
#include "gray_renderer.h"
#include "native_t82.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { CALLBACK_SAMPLES = 5120, OUTPUT_BPL = 1280, SCREEN_BYTES = 648 };

static unsigned le24(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16); }
static void put_le24(unsigned char *p, size_t n) { p[0] = n; p[1] = n >> 8; p[2] = n >> 16; }
static void put_le32(unsigned char *p, size_t n) { p[0] = n; p[1] = n >> 8; p[2] = n >> 16; p[3] = n >> 24; }
static unsigned char screen_code(unsigned char sample, const unsigned char *t,
                                 unsigned char mask0, unsigned char mask1) {
    if (sample < t[0]) return 0;
    if (sample >= t[2]) return (unsigned char)(mask0 + mask1);
    return sample >= t[1] ? mask0 : mask1;
}

static int supported_profile(const dell_gray_raster_profile_t *p) {
    return p && ((p->width == DELL_GRAY_A4_W && p->height == DELL_GRAY_A4_H) ||
                 (p->width == DELL_GRAY_LETTER_W && p->height == DELL_GRAY_LETTER_H)) &&
        p->bytes_per_line == p->width && p->bits_per_color == 8 &&
        p->bits_per_pixel == 8 && p->num_colors == 1 &&
        p->xdpi == 600 && p->ydpi == 600;
}

static int make_raw(const dell_gray_raster_profile_t *profile, const uint8_t *table,
                    dell_gray_read_row_fn read_row, void *read_context, uint8_t **result) {
    const unsigned char masks[8] = {0x80,0x40,0x20,0x10,0x08,0x04,0x02,0x01};
    unsigned char row[DELL_GRAY_LETTER_W], callback[CALLBACK_SAMPLES], packed[OUTPUT_BPL];
    uint8_t *raw;
    if (!supported_profile(profile) || !table || !read_row || !result) return 0;
    raw = malloc((size_t)OUTPUT_BPL * profile->height);
    if (!raw) return 0;
    for (unsigned y = 0; y < profile->height; ++y) {
        if (read_row(read_context, row, profile->width) != (ssize_t)profile->width) { free(raw); return 0; }
        for (unsigned x = 0; x < profile->width; ++x) callback[x] = (unsigned char)(255u - row[x]);
        memset(callback + profile->width, 0, CALLBACK_SAMPLES - profile->width);
        memset(packed, 0, sizeof(packed));
        unsigned index = ((y / 6u) * 279u) % 108u;
        for (unsigned x = 0; x < CALLBACK_SAMPLES; ++x) {
            const unsigned mask = 2u * (x & 3u);
            packed[x / 4u] = (unsigned char)(packed[x / 4u] +
                screen_code(callback[x], table + (y % 6u) * 108u + index,
                            masks[mask], masks[mask + 1u]));
            index += 3u;
            if (index >= 108u) index = 0;
        }
        memcpy(raw + (size_t)y * OUTPUT_BPL, packed, sizeof(packed));
    }
    *result = raw;
    return 1;
}

int dell_gray_fixed_raster_to_hbpl(const dell_gray_raster_profile_t *profile,
    const dell_gray_renderer_resources_t *resources,
    dell_gray_read_row_fn read_row, void *read_context,
    dell_gray_write_fn write_bytes, void *write_context) {
    unsigned char *raw = NULL, *jbg = NULL, *envelope = NULL;
    size_t jl = 0, ps = 0, old_total = 0, old_pe = 0;
    int ok = 0;
    if (!supported_profile(profile) || profile->height != DELL_GRAY_A4_H || !resources || !read_row || !write_bytes ||
        !resources->screen_table || resources->screen_table_length != SCREEN_BYTES ||
        !resources->envelope_template || resources->envelope_template_length < 64) return 0;

    envelope = malloc(resources->envelope_template_length);
    if (!envelope || !make_raw(profile, resources->screen_table, read_row, read_context, &raw)) goto done;

    memcpy(envelope, resources->envelope_template, resources->envelope_template_length);
    while (ps + 64 <= resources->envelope_template_length && memcmp(envelope + ps, "\033PS<", 4)) ++ps;
    if (ps + 64 > resources->envelope_template_length || le24(envelope + ps + 26) ||
        le24(envelope + ps + 30) || le24(envelope + ps + 34)) goto done;
    old_total = envelope[ps + 16] | (envelope[ps + 17] << 8) |
        (envelope[ps + 18] << 16) | ((size_t)envelope[ps + 19] << 24);
    old_pe = ps + 64 + old_total;
    if (old_pe + 64 > resources->envelope_template_length || memcmp(envelope + old_pe, "\033PE<", 4)) goto done;
    if (!dell_t82_encode_10240(raw, (size_t)OUTPUT_BPL * profile->height, 10240, profile->height, &jbg, &jl) || jl > 0xffffff) goto done;
    put_le32(envelope + ps + 16, jl);
    put_le24(envelope + ps + 26, 0); put_le24(envelope + ps + 30, 0);
    put_le24(envelope + ps + 34, 0); put_le24(envelope + ps + 38, jl);
    /* Existing narrow experimental Gray framing policy; not a recovered PE rule. */
    memset(envelope + old_pe + 6, 0, 58);
    ok = write_bytes(write_context, envelope, ps + 64) &&
        write_bytes(write_context, jbg, jl) &&
        write_bytes(write_context, envelope + old_pe, 64) &&
        write_bytes(write_context, envelope + old_pe + 64,
                    resources->envelope_template_length - old_pe - 64);
done:
    free(raw); free(jbg); free(envelope);
    return ok;
}

static void safe_pjl_value(char *out,size_t capacity,const char *value) {
    size_t n=0;const unsigned char *p=(const unsigned char *)(value?value:"");
    while(*p&&n+1<capacity){out[n++]=(*p>=0x20&&*p<0x7f&&*p!='"'&&*p!='\\')?(char)*p:'_';p++;}
    out[n]=0;
}

int dell_gray_fixed_raster_to_hbpl_serialized(const dell_gray_raster_profile_t *profile,
    const uint8_t *screen_table, size_t screen_table_length,
    const dell_gray_job_metadata_t *metadata,
    dell_gray_read_row_fn read_row, void *read_context,
    dell_gray_write_fn write_bytes, void *write_context) {
    return dell_gray_fixed_job_start(metadata, write_bytes, write_context) &&
        dell_gray_fixed_raster_page_to_hbpl(profile, screen_table, screen_table_length,
            read_row, read_context, write_bytes, write_context) &&
        dell_gray_fixed_job_end(write_bytes, write_context);
}

int dell_gray_fixed_job_start(const dell_gray_job_metadata_t *metadata,
    dell_gray_write_fn write_bytes, void *write_context) {
    uint8_t jp[64] = {0}; char pjl[1024],host[256],user[128],title[256],owner[128]; int pjl_length;
    if (!metadata || !write_bytes) return 0;
    safe_pjl_value(host,sizeof(host),metadata->host);safe_pjl_value(user,sizeof(user),metadata->user);
    safe_pjl_value(title,sizeof(title),metadata->title);safe_pjl_value(owner,sizeof(owner),metadata->owner);
    pjl_length = snprintf(pjl, sizeof(pjl), "\033%%-12345X@PJL JOB NAME=PRINTER\r\n@PJL SET JOBATTR=\"HOST:%s\"\r\n@PJL SET JOBATTR=\"USER:%s\"\r\n@PJL SET JOBATTR=\"DOCU:%s\"\r\n@PJL SET JOBATTR=\"OWNR:%s\"\r\n@PJL SET DUPLEX=OFF\r\n@PJL SET MEDIASOURCE=0\r\n@PJL SET RENDERMODE=GRAYSCALE\r\n@PJL SET RESOLUTION=600\r\n@PJL SET BITSPERPIXEL=2\r\n@PJL SET COPIES=1\r\n@PJL SET JOBATTR=\"MMSI:OFF\"\r\n@PJL ENTER LANGUAGE=HBPL\r\n", host, user, title, owner);
    memcpy(jp, "\033JP\004\001\000\000\001", 8);
    return pjl_length >= 0 && (size_t)pjl_length < sizeof(pjl) &&
        write_bytes(write_context, (const uint8_t *)pjl, (size_t)pjl_length) &&
        write_bytes(write_context, jp, sizeof(jp));
}

int dell_gray_fixed_raster_page_to_hbpl(const dell_gray_raster_profile_t *profile,
    const uint8_t *screen_table, size_t screen_table_length,
    dell_gray_read_row_fn read_row, void *read_context,
    dell_gray_write_fn write_bytes, void *write_context) {
    uint8_t *raw = NULL, *jbg = NULL; size_t jl = 0; int ok = 0;
    uint8_t ps[64] = {0}, pe[64] = {0};
    if (!supported_profile(profile) || !screen_table || screen_table_length != SCREEN_BYTES ||
        !read_row || !write_bytes) return 0;
    if (!make_raw(profile, screen_table, read_row, read_context, &raw) ||
        !dell_t82_encode_10240(raw, (size_t)OUTPUT_BPL * profile->height, 10240, profile->height, &jbg, &jl) || jl > 0xffffff) goto done;
    /* PS+12 is the packed one-bit plane byte count (1280 bytes per row). */
    memcpy(ps, "\033PS<", 4); put_le32(ps + 4, 5120); put_le32(ps + 8, profile->height); put_le32(ps + 12, (size_t)profile->height * OUTPUT_BPL);
    put_le32(ps + 16, jl); ps[20] = profile->height == DELL_GRAY_LETTER_H ? 4 : 1; ps[21] = 1; ps[24] = 0x58; ps[25] = 0x02; put_le24(ps + 38, jl);
    memcpy(pe, "\033PE<", 4); /* empirically accepted fixed Gray profile policy */
    ok = write_bytes(write_context, ps, sizeof(ps)) && write_bytes(write_context, jbg, jl) &&
        write_bytes(write_context, pe, sizeof(pe));
done:
    free(raw); free(jbg); return ok;
}

int dell_gray_fixed_job_end(dell_gray_write_fn write_bytes, void *write_context) {
    return write_bytes && write_bytes(write_context,
        (const uint8_t *)"\033%-12345X@PJL EOJ\r\n", 19);
}
