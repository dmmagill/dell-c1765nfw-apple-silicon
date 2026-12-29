/* SPDX-License-Identifier: MIT
 * Native CUPS dispatcher for the fixed-profile Gray/RGB renderers. */
#include <cups/cups.h>
#include <cups/raster.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define DEFAULT_SERVERBIN "/usr/libexec/cups"
#define MAX_RASTER_BYTES (512LL * 1024LL * 1024LL)

static int write_all(int fd, const unsigned char *p, size_t n) {
    while (n) {
        ssize_t written = write(fd, p, n);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return 0;
        p += (size_t)written;
        n -= (size_t)written;
    }
    return 1;
}

static int spool_input(int source, int destination) {
    unsigned char buffer[65536];
    off_t total = 0;
    for (;;) {
        ssize_t count = read(source, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) return 0;
        if (count == 0) return total > 0;
        if (total > MAX_RASTER_BYTES - count || !write_all(destination, buffer, (size_t)count)) return 0;
        total += count;
    }
}

static int read_model_option(const char *options, char **copy_out, int *gray_out) {
    char *copy = strdup(options ? options : "");
    if (!copy) return -1;
    const char *value = NULL;
    char *save = NULL;
    for (char *word = strtok_r(copy, " ", &save); word; word = strtok_r(NULL, " ", &save)) {
        if (strncmp(word, "ColorModel=", 11)) continue;
        const char *candidate = word + 11;
        if (value || (strcmp(candidate, "Gray") && strcmp(candidate, "RGB"))) {
            free(copy);
            return -1;
        }
        value = candidate;
    }
    *copy_out = copy;
    *gray_out = value ? !strcmp(value, "Gray") : -1;
    return 1;
}

static int raster_model(int spool_fd, int *gray_out) {
    int probe_fd = dup(spool_fd);
    if (probe_fd < 0 || lseek(probe_fd, 0, SEEK_SET) < 0) {
        if (probe_fd >= 0) close(probe_fd);
        return 0;
    }
    cups_raster_t *raster = cupsRasterOpen(probe_fd, CUPS_RASTER_READ);
    if (!raster) {
        close(probe_fd);
        return 0;
    }
    cups_page_header2_t header;
    memset(&header, 0, sizeof(header));
    int ok = cupsRasterReadHeader2(raster, &header) != 0;
    if (ok && header.cupsBitsPerColor == 8 && header.cupsBitsPerPixel == 8 &&
        header.cupsNumColors == 1 && header.cupsColorSpace == CUPS_CSPACE_W) {
        *gray_out = 1;
    } else if (ok && header.cupsBitsPerColor == 8 && header.cupsBitsPerPixel == 24 &&
               header.cupsNumColors == 3 &&
               (header.cupsColorSpace == CUPS_CSPACE_RGB || header.cupsColorSpace == CUPS_CSPACE_SRGB)) {
        *gray_out = 0;
    } else {
        ok = 0;
    }
    cupsRasterClose(raster);
    return ok;
}

int main(int argc, char **argv) {
    if (argc != 6 && argc != 7) {
        fputs("ERROR: Dell experimental dispatcher: invalid CUPS filter arguments\n", stderr);
        return 1;
    }

    char *option_copy = NULL;
    int requested_gray = -1;
    if (read_model_option(argv[5], &option_copy, &requested_gray) < 0) {
        fputs("ERROR: Dell experimental dispatcher: ColorModel must be exactly Gray or RGB\n", stderr);
        return 1;
    }

    char temp_name[1024] = {0};
    int spool_fd = cupsTempFd(temp_name, (int)sizeof(temp_name));
    int input_fd = -1;
    if (spool_fd < 0) {
        free(option_copy);
        fputs("ERROR: Dell experimental dispatcher: cannot create secure CUPS raster spool\n", stderr);
        return 1;
    }
    if (argc == 7 && argv[6][0] && strcmp(argv[6], "-")) input_fd = open(argv[6], O_RDONLY);
    else input_fd = dup(STDIN_FILENO);
    if (input_fd < 0 || !spool_input(input_fd, spool_fd) || lseek(spool_fd, 0, SEEK_SET) < 0) {
        if (input_fd >= 0) close(input_fd);
        close(spool_fd);
        if (temp_name[0]) unlink(temp_name);
        free(option_copy);
        fputs("ERROR: Dell experimental dispatcher: CUPS Raster spool failed or exceeded 512 MiB\n", stderr);
        return 1;
    }
    close(input_fd);

    int raster_gray = -1;
    if (!raster_model(spool_fd, &raster_gray)) {
        close(spool_fd);
        if (temp_name[0]) unlink(temp_name);
        free(option_copy);
        fputs("ERROR: Dell experimental dispatcher: unsupported or unreadable CUPS Raster color header\n", stderr);
        return 1;
    }
    if (requested_gray >= 0 && requested_gray != raster_gray) {
        close(spool_fd);
        if (temp_name[0]) unlink(temp_name);
        free(option_copy);
        fputs("ERROR: Dell experimental dispatcher: ColorModel conflicts with CUPS Raster header\n", stderr);
        return 1;
    }
    free(option_copy);

    const char *root = getenv("DELL_C1765_FILTER_ROOT");
    char renderer[96];
    if (root) {
        /* Explicit override exists only to stage offline tests. */
        snprintf(renderer, sizeof(renderer), "%s",
            raster_gray ? "dell-c1765-gray-experimental-filter" : "dell-c1765-rgb-experimental-filter");
    } else {
        root = getenv("CUPS_SERVERBIN");
        if (!root) root = DEFAULT_SERVERBIN;
        snprintf(renderer, sizeof(renderer), "filter/%s",
            raster_gray ? "dell-c1765-gray-experimental-filter" : "dell-c1765-rgb-experimental-filter");
    }
    char path[1024];
    int n = snprintf(path, sizeof(path), "%s/%s", root, renderer);
    if (n < 0 || (size_t)n >= sizeof(path)) {
        close(spool_fd);
        if (temp_name[0]) unlink(temp_name);
        fputs("ERROR: Dell experimental dispatcher: renderer path is too long\n", stderr);
        return 1;
    }

    size_t option_length = strlen(argv[5]);
    size_t child_options_size = option_length + (requested_gray < 0 ? sizeof(" ColorModel=Gray") : 1);
    char *child_options = malloc(child_options_size);
    if (!child_options) {
        close(spool_fd);
        if (temp_name[0]) unlink(temp_name);
        fputs("ERROR: Dell experimental dispatcher: cannot allocate renderer options\n", stderr);
        return 1;
    }
    memcpy(child_options, argv[5], option_length);
    if (requested_gray < 0) {
        snprintf(child_options + option_length, child_options_size - option_length, " ColorModel=%s",
                 raster_gray ? "Gray" : "RGB");
    } else {
        child_options[option_length] = '\0';
    }

    char *child_argv[7] = {argv[0], argv[1], argv[2], argv[3], argv[4], child_options, NULL};
    if (lseek(spool_fd, 0, SEEK_SET) < 0 || dup2(spool_fd, STDIN_FILENO) < 0) {
        free(child_options);
        close(spool_fd);
        if (temp_name[0]) unlink(temp_name);
        fputs("ERROR: Dell experimental dispatcher: cannot rewind raster spool\n", stderr);
        return 1;
    }
    close(spool_fd);
    if (temp_name[0]) unlink(temp_name);
    execv(path, child_argv);
    perror("ERROR: Dell experimental dispatcher: cannot launch renderer");
    free(child_options);
    return 1;
}
