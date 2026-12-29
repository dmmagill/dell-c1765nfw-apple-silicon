// SPDX-License-Identifier: MIT
// Analysis-only x86_64 interposer. It is compiled outside the package and
// loaded only by the copied original filter through a temporary CUPS filter
// wrapper. It redirects the colour-library dlopen to an unchanged temporary
// copy, proving the diagnostic run does not execute the installed library.
#include <dlfcn.h>
#include <string.h>
#include <unistd.h>

static const char original[] = "/Library/Printers/Dell/lib/dlthm1zcl.dylib";
static const char copy[] = "/private/tmp/dell-sourceinf-offline-probe/dlthm1zcl.dylib";

__attribute__((constructor)) static void sourceinf_probe_loaded(void) {
    (void)write(STDERR_FILENO, "sourceinf-probe: trace loaded\\n", 31);
}

void *dlopen(const char *path, int mode) {
    static void *(*next_dlopen)(const char *, int);
    if (next_dlopen == NULL) {
        next_dlopen = dlsym(RTLD_NEXT, "dlopen");
    }
    if (path != NULL && strcmp(path, original) == 0) {
        (void)write(STDERR_FILENO, "sourceinf-probe: redirected colour library\\n", 43);
        return next_dlopen(copy, mode);
    }
    return next_dlopen(path, mode);
}
