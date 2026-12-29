/* SPDX-License-Identifier: MIT */
#ifndef DELL_GRAY_NATIVE_T82_H
#define DELL_GRAY_NATIVE_T82_H
#include <stddef.h>
#include <stdint.h>
/* Literal C translation of clean-room-t82-minimal.mjs.  The caller owns *out. */
int dell_t82_encode_10240(const uint8_t *bits, size_t length, unsigned width,
    unsigned height, uint8_t **out, size_t *out_length);
#endif
