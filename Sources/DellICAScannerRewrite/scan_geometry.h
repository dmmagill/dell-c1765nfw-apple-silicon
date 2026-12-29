#ifndef DELL_SCAN_GEOMETRY_H
#define DELL_SCAN_GEOMETRY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    uint32_t width, height, wireWidth, wireHeight;
} DellScanGeometry;

static inline bool dellScanGeometry(uint32_t width, uint32_t height, DellScanGeometry *geometry) {
    if (!width || !height || width > 16000 || height > 16000)
        return false;
    DellScanGeometry result = {width, height, (width + 31u) & ~31u, (height + 31u) & ~31u};
    if ((uint64_t)result.wireWidth * result.wireHeight * 3 > 128u * 1024u * 1024u)
        return false;
    *geometry = result;
    return true;
}

static inline bool dellSelectionOrigin(double offset, uint32_t dpi, uint32_t alignment,
                                       uint32_t *origin) {
    const double nativeDPI = 9600.0;
    double pixels = offset / nativeDPI * dpi;
    if (!(pixels >= 0 && pixels <= UINT16_MAX - 3))
        return false;
    uint32_t truncated = (uint32_t)pixels;
    *origin = (truncated + alignment - 1) & ~(alignment - 1);
    return true;
}

static inline bool dellCropRaster(DellScanGeometry geometry, uint8_t *bytes, size_t *length) {
    size_t wireStride = (size_t)geometry.wireWidth * 3;
    size_t pageStride = (size_t)geometry.width * 3;
    if (!bytes || !wireStride || *length % wireStride ||
        *length / wireStride < geometry.height || *length / wireStride > geometry.wireHeight)
        return false;
    for (uint32_t row = 0; row < geometry.height; ++row)
        memmove(bytes + row * pageStride, bytes + row * wireStride, pageStride);
    *length = pageStride * geometry.height;
    return true;
}

#endif
