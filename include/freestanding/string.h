/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Clean-room provenance: authored from scratch from ISO/IEC 9899:2011 (C11)
 * Section 7.24 (<string.h>). Intended solely for freestanding Hexagon DSP
 * builds where standard string/memory primitives resolve against the device
 * DSP runtime libc at dynamic load time.
 */

#ifndef NPU_CLEANROOM_FREESTANDING_STRING_H
#define NPU_CLEANROOM_FREESTANDING_STRING_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#define NPU_CLEANROOM_RESTRICT_
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L
#define NPU_CLEANROOM_RESTRICT_ restrict
#else
#define NPU_CLEANROOM_RESTRICT_
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

void *memcpy(void *NPU_CLEANROOM_RESTRICT_ dst,
             const void *NPU_CLEANROOM_RESTRICT_ src,
             size_t n);
void *memmove(void *dst, const void *src, size_t n);
void *memset(void *dst, int c, size_t n);
int memcmp(const void *s1, const void *s2, size_t n);
size_t strlen(const char *s);

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#undef NPU_CLEANROOM_RESTRICT_

#ifdef __cplusplus
}
#endif

#endif /* NPU_CLEANROOM_FREESTANDING_STRING_H */
