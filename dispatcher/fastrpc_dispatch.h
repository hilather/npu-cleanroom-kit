/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Clean-room provenance: authored from scratch from the public BSD-3-Clause
 * quic/fastrpc header inc/remote.h (commit cee3789f0dad7238908acf3c6fded7d17a71ba6a)
 * and the wire contract observed in hilather/tritspeed-android
 * engine/vulkan_m1/vk_hmx_bridge.c (commit f58a82f343a9852f36273d9c146f73b34f8a01fe).
 */

#ifndef NPU_CLEANROOM_FASTRPC_DISPATCH_H
#define NPU_CLEANROOM_FASTRPC_DISPATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "AEEStdDef.h"
#include "AEEStdErr.h"
#include "remote.h"

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__cplusplus)
#define FASTRPC_DISPATCH_STATIC_ASSERT(cond, msg) static_assert((cond), msg)
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
#define FASTRPC_DISPATCH_STATIC_ASSERT(cond, msg) _Static_assert((cond), msg)
#else
#define FASTRPC_DISPATCH_STATIC_ASSERT_JOIN2(a, b) a##b
#define FASTRPC_DISPATCH_STATIC_ASSERT_JOIN(a, b) FASTRPC_DISPATCH_STATIC_ASSERT_JOIN2(a, b)
#define FASTRPC_DISPATCH_STATIC_ASSERT(cond, msg) \
    typedef char FASTRPC_DISPATCH_STATIC_ASSERT_JOIN(fastrpc_dispatch_sa_, __LINE__)[(cond) ? 1 : -1]
#endif

/*
 * Verify ABI layout of remote_buf and remote_arg on target architectures:
 *   - Hexagon DSP (ILP32): sizeof(void *) == 4, sizeof(size_t) == 4 => 8 bytes each
 *   - LP64 host (x86_64/aarch64 Linux): sizeof(void *) == 8, sizeof(size_t) == 8 => 16 bytes each
 */
#if defined(__hexagon__)
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(void *) == 4u, "Hexagon target must be ILP32 (4-byte pointers)");
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(size_t) == 4u, "Hexagon target must have 4-byte size_t");
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(remote_buf) == 8u, "remote_buf must be 8 bytes on Hexagon ILP32");
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(remote_arg) == 8u, "remote_arg must be 8 bytes on Hexagon ILP32");
#elif defined(__LP64__) || defined(_LP64)
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(void *) == 8u, "LP64 target must have 8-byte pointers");
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(size_t) == 8u, "LP64 target must have 8-byte size_t");
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(remote_buf) == 16u, "remote_buf must be 16 bytes on LP64");
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(remote_arg) == 16u, "remote_arg must be 16 bytes on LP64");
#else
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(remote_buf) == 2u * sizeof(void *), "unexpected remote_buf size");
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(remote_arg) >= sizeof(remote_buf), "remote_arg smaller than remote_buf");
#endif

/*
 * Validate FastRPC scalar buffer/handle counts.
 * Intentionally ignores REMOTE_SCALARS_METHOD_ATTR(sc) so method attributes
 * (such as non-zero transport attribute flags) dispatch normally, matching
 * upstream quic/fastrpc skeletons.
 */
static inline bool fastrpc_check_scalars(
    uint32_t sc,
    uint32_t in_bufs,
    uint32_t out_bufs,
    uint32_t in_handles,
    uint32_t out_handles)
{
    return (REMOTE_SCALARS_INBUFS(sc) == in_bufs) &&
           (REMOTE_SCALARS_OUTBUFS(sc) == out_bufs) &&
           (REMOTE_SCALARS_INHANDLES(sc) == in_handles) &&
           (REMOTE_SCALARS_OUTHANDLES(sc) == out_handles);
}

/*
 * Validate a raw byte buffer descriptor (such as primIn or primROut).
 */
static inline bool fastrpc_check_buf(const remote_arg *arg, size_t min_bytes)
{
    if (arg == NULL) {
        return false;
    }
    if (arg->buf.nLen < min_bytes) {
        return false;
    }
    if (min_bytes > 0u && arg->buf.pv == NULL) {
        return false;
    }
    return true;
}

/*
 * Overflow-free validation for an IDL sequence<T> buffer:
 *   - count must fit in a non-negative 32-bit signed length (count <= INT32_MAX)
 *   - arg->buf.nLen / elem_size >= (size_t)count (cannot overflow 32-bit size_t)
 *   - when count > 0, arg->buf.pv must be non-NULL and aligned to min_align bytes
 */
static inline bool fastrpc_check_seq(
    const remote_arg *arg,
    uint32_t count,
    size_t elem_size,
    size_t min_align)
{
    if (arg == NULL || elem_size == 0u) {
        return false;
    }
    if (count > (uint32_t)INT32_MAX) {
        return false;
    }
    if ((arg->buf.nLen / elem_size) < (size_t)count) {
        return false;
    }
    if (count > 0u) {
        if (arg->buf.pv == NULL) {
            return false;
        }
        if (min_align > 1u && (((uintptr_t)arg->buf.pv % min_align) != 0u)) {
            return false;
        }
    }
    return true;
}

/*
 * Alignment-safe, strict-aliasing-safe, explicit little-endian 32-bit
 * scalar load/store helpers using direct bytewise uint8_t accesses
 * (zero libc memcpy calls under -ffreestanding).
 */
static inline uint32_t fastrpc_load_u32_le(const void *base, size_t byte_offset)
{
    const uint8_t *p = (const uint8_t *)base + byte_offset;
    return ((uint32_t)p[0]) |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static inline int32_t fastrpc_load_i32_le(const void *base, size_t byte_offset)
{
    uint32_t u = fastrpc_load_u32_le(base, byte_offset);
#if defined(__GNUC__) || defined(__clang__)
    int32_t s;
    __builtin_memcpy(&s, &u, sizeof(s));
    return s;
#else
    return (u <= 0x7FFFFFFFu) ? (int32_t)u : (int32_t)(u - 0x80000000u) - 0x7FFFFFFF - 1;
#endif
}

static inline void fastrpc_store_u32_le(void *base, size_t byte_offset, uint32_t val)
{
    uint8_t *p = (uint8_t *)base + byte_offset;
    p[0] = (uint8_t)(val & 0xFFu);
    p[1] = (uint8_t)((val >> 8) & 0xFFu);
    p[2] = (uint8_t)((val >> 16) & 0xFFu);
    p[3] = (uint8_t)((val >> 24) & 0xFFu);
}

static inline void fastrpc_store_i32_le(void *base, size_t byte_offset, int32_t val)
{
    fastrpc_store_u32_le(base, byte_offset, (uint32_t)val);
}

#ifdef __cplusplus
}
#endif

#endif /* NPU_CLEANROOM_FASTRPC_DISPATCH_H */
