/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Clean-room provenance: authored from scratch from ISO/IEC 9899:2011 (C11)
 * Section 7.22 (<stdlib.h>). Intended solely for freestanding Hexagon DSP
 * builds where standard C library symbols resolve against the device DSP
 * runtime at dynamic load time.
 */

#ifndef NPU_CLEANROOM_FREESTANDING_STDLIB_H
#define NPU_CLEANROOM_FREESTANDING_STDLIB_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

int abs(int n);
long labs(long n);
long long llabs(long long n);

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#ifdef __cplusplus
}
#endif

#endif /* NPU_CLEANROOM_FREESTANDING_STDLIB_H */
