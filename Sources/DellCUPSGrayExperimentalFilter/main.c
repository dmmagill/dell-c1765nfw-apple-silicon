/* SPDX-License-Identifier: MIT
 * Review-only ARM64 CUPS adapter; gray_renderer.c is the CUPS-independent core. */
#include <cups/cups.h>
#include <cups/raster.h>
#include <CommonCrypto/CommonDigest.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "gray_renderer.h"
#include "native_t82.h"

#define kDefaultSupport "/Library/Application Support/Dell C1765 Experimental"
#define kDefaultTable kDefaultSupport "/gray-normal-screen-black.bin"
#define kMaximumDocumentBytes (512LL * 1024LL * 1024LL)

static void fail(const char *m) { fprintf(stderr, "ERROR: experimental Gray filter: %s\n", m); }
static void fail_errno(const char *m) { fprintf(stderr, "ERROR: experimental Gray filter: %s: %s\n", m, strerror(errno)); }
static char *next_option_word(char **cursor) {
    char *read = *cursor;
    while (*read == ' ') read++;
    if (!*read) { *cursor = read; return NULL; }
    char *word = read, *write = read;
    while (*read && *read != ' ') {
        if (*read == '\\' && read[1]) read++;
        *write++ = *read++;
    }
    if (*read == ' ') read++;
    *write = '\0';
    *cursor = read;
    return word;
}
static int file_ok(const char *kind, const char *path) {
    struct stat st;
    if (!path || path[0] != '/' || stat(path, &st) || !S_ISREG(st.st_mode) || access(path, R_OK)) {
        fprintf(stderr, "ERROR: experimental Gray filter: cannot read %s at %s: %s\n", kind, path ? path : "(unset)", strerror(errno));
        return 0;
    }
    return 1;
}
static int write_all(int fd, const unsigned char *p, size_t n) { while (n) { ssize_t r = write(fd, p, n); if (r < 0 && errno == EINTR) continue; if (r <= 0) return 0; p += r; n -= (size_t)r; } return 1; }
static int spool_sink(void *ctx, const uint8_t *p, size_t n) { return write_all(*(int *)ctx, p, n); }
static int spool_copy(int fd) { unsigned char b[65536]; if (lseek(fd, 0, SEEK_SET) < 0) return 0; for (;;) { ssize_t n = read(fd, b, sizeof(b)); if (n < 0 && errno == EINTR) continue; if (n < 0) return 0; if (!n) return 1; if (!write_all(STDOUT_FILENO, b, (size_t)n)) return 0; } }
static int read_file(const char *path, unsigned char **p, size_t *n) {
    struct stat st; int fd = open(path, O_RDONLY); size_t done = 0;
    *p = NULL; *n = 0;
    if (fd < 0 || fstat(fd, &st) || st.st_size < 0) { if (fd >= 0) close(fd); return 0; }
    *n = (size_t)st.st_size; *p = malloc(*n ? *n : 1);
    while (*p && done < *n) { ssize_t got = read(fd, *p + done, *n - done); if (got < 0 && errno == EINTR) continue; if (got <= 0) break; done += (size_t)got; }
    close(fd);
    if (done != *n) { free(*p); *p = NULL; *n = 0; return 0; }
    return 1;
}
static int gray_table_hash_ok(const unsigned char *data,size_t length){
    static const char digits[]="0123456789abcdef";unsigned char digest[CC_SHA256_DIGEST_LENGTH];char actual[CC_SHA256_DIGEST_LENGTH*2+1];
    if(!CC_SHA256(data,(CC_LONG)length,digest))return 0;
    for(size_t i=0;i<sizeof(digest);i++){actual[2*i]=digits[digest[i]>>4];actual[2*i+1]=digits[digest[i]&15];}actual[sizeof(actual)-1]=0;
    return !strcmp(actual,"f1b020ed82df1c9abcc96a1c64d85bcd9304811915c90b44fb04e5228539c690");
}
static int metadata(const char *w) {
    static const char *exact[] = {"AP_ColorMatchingMode=AP_VendorColorMatching","AP_D_InputSlot=","nocollate","MediaType=Plain","Duplex=None","sides=one-sided","finishings=3","number-up=1","noTonerMode","DestinationPrinterID=Dell_C1765_Gray_Experimental","noPaperInfoIsSuggested..b.","noPDFIsProtected..b.","pserrorhandler-requested=standard"};
    static const char *prefix[] = {"com.apple.print.","job-uuid=","job-originating-host-name=","date-time-at-creation=","date-time-at-processing=","time-at-creation=","time-at-processing=","document-name-supplied=","job-impressions="};
    for (size_t i = 0; i < sizeof(exact)/sizeof(exact[0]); ++i) if (!strcmp(w, exact[i])) return 1;
    if (!strcmp(w, "AP_D_InputSlot=") || !strcmp(w, "PaperInfoIsSuggested..b.") ||
        !strcmp(w, "pserrorhandler-requested=standard")) return 1;
    if (!strncmp(w, "DestinationPrinterID=", 21) && w[21]) {
        for (const unsigned char *p = (const unsigned char *)w + 21; *p; ++p)
            if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
                  (*p >= '0' && *p <= '9') || *p == '_' || *p == '-' || *p == '.')) return 0;
        return 1;
    }
    for (size_t i = 0; i < sizeof(prefix)/sizeof(prefix[0]); ++i) if (!strncmp(w, prefix[i], strlen(prefix[i]))) return 1;
    return 0;
}
static int exact_options(const char *options, unsigned *height) {
    static const char *name[] = {"ColorModel","PageSize","ImageType","Screen","TonerMode","DrvResolution","Resolution","media"};
    static const char *value[] = {"Gray",NULL,"Standard","Auto","False","600dpi","600dpi",NULL};
    unsigned seen = 0; int valid = 1; char *copy, *cursor = NULL;
    if (!options || !*options) return 1;
    if (!(copy = strdup(options))) return 0;
    cursor = copy;
    for (char *word = next_option_word(&cursor); word; word = next_option_word(&cursor)) {
        if (!strcmp(word, "noTonerMode")) { if (seen & (1u << 4)) { valid = 0; break; } seen |= 1u << 4; continue; }
        if (metadata(word)) continue;
        char *eq = strchr(word, '='); if (!eq) { valid = 0; break; }
        *eq = '\0'; const char *v = eq + 1; int known = 0;
        for (unsigned i = 0; i < sizeof(name)/sizeof(name[0]); ++i) if (!strcmp(word, name[i])) {
            unsigned bit = 1u << i; known = 1;
            if (seen & bit) { valid = 0; break; }
            if (!value[i]) {
                unsigned h = !strcmp(v, "Letter") ? DELL_GRAY_LETTER_H :
                             !strcmp(v, "A4") ? DELL_GRAY_A4_H : 0;
                if (!h || (*height && *height != h)) { valid = 0; break; }
                *height = h;
            } else if (strcmp(v, value[i]) && !(i == 4 && !strcmp(v, "false"))) {
                valid = 0; break;
            }
            seen |= bit;
            break;
        }
        if (!known || !valid) { valid = 0; break; }
    }
    free(copy); return valid;
}
typedef struct { cups_raster_t *raster; } cups_reader_t;
static ssize_t cups_read_row(void *ctx, uint8_t *row, size_t n) { return cupsRasterReadPixels(((cups_reader_t *)ctx)->raster, row, (unsigned)n); }

int main(int argc, char **argv) {
    if ((argc == 4 || argc == 5 || argc == 6) && !strcmp(argv[1], "--native-t82")) {
        struct stat st; uint8_t *bits = NULL, *stream = NULL; size_t n = 0, sn = 0; int in = open(argv[2], O_RDONLY), out = -1, ok = 0;
        if (in < 0 || fstat(in, &st) || st.st_size < 0) goto native_done;
        n = (size_t)st.st_size; bits = malloc(n ? n : 1); if (!bits || read(in, bits, n) != (ssize_t)n) goto native_done;
        unsigned width = argc == 6 ? (unsigned)strtoul(argv[4], NULL, 10) : 10240;
        unsigned height = argc == 6 ? (unsigned)strtoul(argv[5], NULL, 10) : (argc == 5 ? (unsigned)strtoul(argv[4], NULL, 10) : 6828);
        if (!dell_t82_encode_10240(bits, n, width, height, &stream, &sn)) goto native_done;
        out = open(argv[3], O_CREAT|O_TRUNC|O_WRONLY, 0600); ok = out >= 0 && write_all(out, stream, sn);
native_done:
        if (in >= 0) close(in); if (out >= 0) close(out); free(bits); free(stream); return ok ? 0 : 1;
    }
    const char *enabled = getenv("DELL_C1765_EXPERIMENTAL_GRAY_ENABLE"), *table = getenv("DELL_C1765_EXPERIMENTAL_GRAY_SCREEN_TABLE");
    unsigned char *table_bytes = NULL; size_t table_length = 0; int fd = -1, spool = -1, ok = 0; char temp_name[1024] = {0};
    cups_raster_t *raster = NULL; cups_page_header2_t header; cups_reader_t reader;
    if (enabled && strcmp(enabled, "1")) { fail("explicit enable is not 1"); return 1; }
    char staged_table[1024];
    if (!table) {
        table = kDefaultTable;
        if (access(table, R_OK) != 0) {
            const char *serverbin = getenv("CUPS_SERVERBIN");
            if (serverbin && serverbin[0] == '/' && snprintf(staged_table, sizeof(staged_table), "%s/dell-c1765-support/gray-normal-screen-black.bin", serverbin) < (int)sizeof(staged_table)) table = staged_table;
        }
    }
    if (!file_ok("screen table", table)) goto done;
    unsigned expected_height = 0;
    if ((argc != 6 && argc != 7) || strcmp(argv[4], "1") || !exact_options(argv[5], &expected_height)) { fail("only one copy of ColorModel=Gray PageSize=A4 or Letter ImageType=Standard Screen=Auto TonerMode=False is accepted"); goto done; }
    if (!read_file(table, &table_bytes, &table_length) || table_length != 648 || !gray_table_hash_ok(table_bytes, table_length)) { fail("pinned NormalScreenBlack table is missing, malformed, or modified"); goto done; }
    fd = argc == 7 ? open(argv[6], O_RDONLY) : dup(STDIN_FILENO); raster = fd < 0 ? NULL : cupsRasterOpen(fd, CUPS_RASTER_READ);
    if (!raster) { fail("cannot open CUPS Raster"); goto done; }
    spool = cupsTempFd(temp_name, sizeof(temp_name));
    if (spool < 0) { fail_errno("cannot create CUPS temporary output"); goto done; }
    char host[256] = {0}; if (gethostname(host, sizeof(host)-1)) strcpy(host, "offline");
    dell_gray_job_metadata_t metadata = {host, argv[2], argv[3], "offline"};
    int started = 0; unsigned pages = 0; ok = 1; int spool_context = spool;
    for (;;) {
        memset(&header, 0, sizeof(header));
        if (!cupsRasterReadHeader2(raster, &header)) { if (cupsRasterErrorString() && *cupsRasterErrorString()) ok = 0; break; }
        if (++pages > 100) { fail("page count exceeds the supported document limit"); ok = 0; break; }
        if (!expected_height) expected_height = header.cupsHeight;
        if (header.cupsHeight != expected_height || header.cupsColorSpace != CUPS_CSPACE_W ||
            header.cupsColorOrder != CUPS_ORDER_CHUNKED) {
            fail("raster paper size or Gray color space conflicts with the job"); ok = 0; break;
        }
        dell_gray_raster_profile_t profile = {header.cupsWidth,header.cupsHeight,header.cupsBytesPerLine,header.cupsBitsPerColor,header.cupsBitsPerPixel,header.cupsNumColors,header.HWResolution[0],header.HWResolution[1]};
        if (!started) { if (!dell_gray_fixed_job_start(&metadata, spool_sink, &spool_context)) { fail("unsafe PJL metadata or job header failure"); ok = 0; break; } started = 1; }
        reader.raster = raster;
        if (!dell_gray_fixed_raster_page_to_hbpl(&profile, table_bytes, table_length, cups_read_row, &reader, spool_sink, &spool_context)) {
            fail("requires every page to be A4 (4769x6828) or Letter (4911x6411), 600-dpi, 8-bit, one-component CUPS Raster"); ok = 0; break;
        }
        off_t spool_position = lseek(spool, 0, SEEK_CUR);
        if (spool_position < 0 || spool_position > kMaximumDocumentBytes) { fail("HBPL document exceeds the 512 MiB safety limit"); ok = 0; break; }
    }
    if (!pages) { fail("CUPS Raster contains no pages"); ok = 0; }
    if (ok && !dell_gray_fixed_job_end(spool_sink, &spool_context)) { fail("cannot finalize HBPL document"); ok = 0; }
    if (ok && !spool_copy(spool)) { fail("cannot copy complete HBPL document"); ok = 0; }
done:
    if (raster) cupsRasterClose(raster); if (fd >= 0) close(fd); if (spool >= 0) close(spool); if (temp_name[0]) unlink(temp_name); free(table_bytes); return ok ? 0 : 1;
}
