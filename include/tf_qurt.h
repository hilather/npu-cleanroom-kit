/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Clean-room QuRT thread / futex / HVX header.
 *
 * Two build modes controlled by NPU_KIT_WORKERS:
 *
 * 1. Default (!defined(NPU_KIT_WORKERS) || (NPU_KIT_WORKERS == 0)):
 *    Single-threaded clean-room fallback (TF_QURT_SINGLE_THREADED == 1).
 *    qurt_thread_create() returns -1 cleanly, zero qurt_* dynamic symbols
 *    are imported, and kernels such as hmx_prefill_dsp.c execute on the
 *    main RPC thread with bit-identical numerical output.
 *
 * 2. Opt-in worker pool (defined(NPU_KIT_WORKERS) && (NPU_KIT_WORKERS > 0),
 *    e.g. NPU_KIT_WORKERS=3):
 *    Clean-room implementation (TF_QURT_SINGLE_THREADED == 0) authored
 *    strictly from the two-team behaviour-only specification
 *    (WORKER-POOL-SPEC.md, 2026-12-21) and our own tritspeed-android
 *    engine/vulkan_m1/hmx/hmx_prefill_dsp.c:
 *      - Inline stack-record builders for the 64-byte, 8-byte-aligned
 *        qurt_thread_attr_t record (zero imported qurt_thread_attr_* symbols).
 *      - Explicit default-visibility extern declarations for the exact 7
 *        DSP runtime imports:
 *          qurt_thread_get_id, qurt_thread_get_priority, qurt_thread_create,
 *          qurt_thread_join, qurt_futex_wait, qurt_futex_wake, qurt_hvx_unlock.
 *    Note: any NPU_KIT_WORKERS > 0 enables this 7-import QuRT runtime
 *    interface in tf_qurt.h; the kernel source itself (e.g.,
 *    hmx_prefill_dsp.c's `#define N_WORKERS 3U`) governs the actual worker
 *    thread count.
 */

#ifndef TF_QURT_H
#define TF_QURT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__cplusplus)
#define TF_QURT_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#define TF_QURT_ALIGNOF(T) alignof(T)
#elif defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
#define TF_QURT_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#define TF_QURT_ALIGNOF(T) _Alignof(T)
#else
#define TF_QURT_STATIC_ASSERT_CAT_(a, b) a##b
#define TF_QURT_STATIC_ASSERT_CAT(a, b) TF_QURT_STATIC_ASSERT_CAT_(a, b)
#define TF_QURT_STATIC_ASSERT(cond, msg) \
    typedef char TF_QURT_STATIC_ASSERT_CAT(tf_qurt_static_assert_, __LINE__)[(cond) ? 1 : -1]
#define TF_QURT_ALIGNOF(T) __alignof__(T)
#endif

#if defined(NPU_KIT_WORKERS) && (NPU_KIT_WORKERS > 0)

#undef TF_QURT_SINGLE_THREADED
#define TF_QURT_SINGLE_THREADED 0

typedef unsigned int qurt_thread_t;
TF_QURT_STATIC_ASSERT(sizeof(qurt_thread_t) == 4U, "qurt_thread_t must be 4 bytes");

#if defined(__hexagon__)
TF_QURT_STATIC_ASSERT(sizeof(void *) == 4U, "Hexagon pointers must be 32-bit");
#endif

typedef struct {
    union {
        uint64_t _align[8];
        uint8_t raw[64];
    };
} qurt_thread_attr_t;

TF_QURT_STATIC_ASSERT(sizeof(qurt_thread_attr_t) == 64U, "qurt_thread_attr_t must be 64 bytes");
TF_QURT_STATIC_ASSERT(TF_QURT_ALIGNOF(qurt_thread_attr_t) == 8U, "qurt_thread_attr_t must be 8-byte aligned");

/*
 * Stack attribute record setup helpers (inline stores; never imported).
 *
 * Observed little-endian layout (WORKER-POOL-SPEC.md Section 3):
 *   0x00..0x11 : zero (18 bytes)
 *   0x12..0x13 : uint16_t priority
 *   0x14       : zero (1 byte)
 *   0x15       : 0xFF (default)
 *   0x16..0x17 : 0xFFFE LE (0xFE, 0xFF default)
 *   0x18..0x1B : uint32_t stack size in bytes
 *   0x1C..0x1F : uint32_t stack base address
 *   0x20..0x3F : zero (32 bytes, including cleared 0x20..0x23 slot)
 */
static inline void qurt_thread_attr_init(qurt_thread_attr_t *attr) {
    if (!attr) {
        return;
    }
    for (size_t i = 0U; i < 8U; i++) {
        attr->_align[i] = 0ULL;
    }
    attr->raw[0x15] = 0xFFU;
    attr->raw[0x16] = 0xFEU;
    attr->raw[0x17] = 0xFFU;
}

static inline void qurt_thread_attr_set_priority(qurt_thread_attr_t *attr, unsigned short priority) {
    if (!attr) {
        return;
    }
    attr->raw[0x12] = (uint8_t)(priority & 0xFFU);
    attr->raw[0x13] = (uint8_t)((priority >> 8) & 0xFFU);
}

static inline void qurt_thread_attr_set_stack_size(qurt_thread_attr_t *attr, unsigned int size) {
    if (!attr) {
        return;
    }
    attr->raw[0x18] = (uint8_t)(size & 0xFFU);
    attr->raw[0x19] = (uint8_t)((size >> 8) & 0xFFU);
    attr->raw[0x1A] = (uint8_t)((size >> 16) & 0xFFU);
    attr->raw[0x1B] = (uint8_t)((size >> 24) & 0xFFU);
}

static inline void qurt_thread_attr_set_stack_addr(qurt_thread_attr_t *attr, void *addr) {
    if (!attr) {
        return;
    }
    uint32_t v = (uint32_t)(uintptr_t)addr;
    attr->raw[0x1C] = (uint8_t)(v & 0xFFU);
    attr->raw[0x1D] = (uint8_t)((v >> 8) & 0xFFU);
    attr->raw[0x1E] = (uint8_t)((v >> 16) & 0xFFU);
    attr->raw[0x1F] = (uint8_t)((v >> 24) & 0xFFU);
}

/* Exact 7 DSP runtime imports (WORKER-POOL-SPEC.md Section 2). */
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility push(default)
#endif

extern qurt_thread_t qurt_thread_get_id(void);
extern int qurt_thread_get_priority(qurt_thread_t thread_id);
extern int qurt_thread_create(
    qurt_thread_t *thread_id,
    qurt_thread_attr_t *attr,
    void (*entrypoint)(void *),
    void *arg
);
extern int qurt_thread_join(qurt_thread_t tid, int *status);
extern int qurt_futex_wait(void *addr, int expected_val);
extern int qurt_futex_wake(void *addr, int max_wake);
extern int qurt_hvx_unlock(void);

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC visibility pop
#endif

#else /* !defined(NPU_KIT_WORKERS) || (NPU_KIT_WORKERS == 0) */

#ifndef TF_QURT_SINGLE_THREADED
#define TF_QURT_SINGLE_THREADED 1
#endif

typedef unsigned int qurt_thread_t;

typedef struct {
    void *stack_addr;
    unsigned int stack_size;
    unsigned short priority;
    unsigned short _reserved;
} qurt_thread_attr_t;

static inline qurt_thread_t qurt_thread_get_id(void) {
    return 0U;
}

static inline int qurt_thread_get_priority(qurt_thread_t threadid) {
    (void)threadid;
    return 100;
}

static inline void qurt_thread_attr_init(qurt_thread_attr_t *attr) {
    if (attr) {
        attr->stack_addr = NULL;
        attr->stack_size = 0U;
        attr->priority = 100U;
        attr->_reserved = 0U;
    }
}

static inline void qurt_thread_attr_set_stack_addr(qurt_thread_attr_t *attr, void *addr) {
    if (attr) {
        attr->stack_addr = addr;
    }
}

static inline void qurt_thread_attr_set_stack_size(qurt_thread_attr_t *attr, unsigned int size) {
    if (attr) {
        attr->stack_size = size;
    }
}

static inline void qurt_thread_attr_set_priority(qurt_thread_attr_t *attr, unsigned short priority) {
    if (attr) {
        attr->priority = priority;
    }
}

static inline int qurt_thread_create(
    qurt_thread_t *thread_id,
    qurt_thread_attr_t *attr,
    void (*entrypoint)(void *),
    void *arg
) {
    if (thread_id) {
        *thread_id = 0U;
    }
    (void)attr;
    (void)entrypoint;
    (void)arg;
    return -1;
}

static inline int qurt_thread_join(qurt_thread_t tid, int *status) {
    (void)tid;
    if (status) {
        *status = 0;
    }
    return -1;
}

static inline int qurt_futex_wait(void *lock, int val) {
    (void)lock;
    (void)val;
    return 0;
}

static inline int qurt_futex_wake(void *lock, int n_to_wake) {
    (void)lock;
    (void)n_to_wake;
    return 0;
}

static inline int qurt_hvx_unlock(void) {
    return 0;
}

#endif /* NPU_KIT_WORKERS */

#ifdef __cplusplus
}
#endif

#endif /* TF_QURT_H */
