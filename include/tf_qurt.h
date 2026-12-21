/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Clean-room QuRT fallback header (single-threaded RPC-thread execution).
 *
 * Provenance & Clean-Room Status (verified 2026-12-21):
 * - Qualcomm's Hexagon QuRT RTOS User Guide (80-VB419-178) requires Qualcomm
 *   account sign-in (HTTP 302 to account.qualcomm.com, "isPublic": false), and
 *   the public Hexagon SDK 6.7.0 web documentation (80-77512-1) contains no
 *   public QuRT API reference pages (no qurt_thread_attr_t layout or linkage
 *   specification). Furthermore, worker_pool is an SDK-pushed library rather
 *   than a DSP firmware export.
 * - Under the project's clean-room rule, we do not guess or consult gated SDK
 *   headers for QuRT ABI structs. Instead, this header implements the clean-
 *   room single-threaded fallback documented in PROVENANCE.md and README.md:
 *     - qurt_thread_create() cleanly returns -1 (no worker threads spawned),
 *       so DSP kernels with a worker-pool fallback (such as hmx_prefill_dsp.c,
 *       where g_n_workers remains 0) execute dequant/interleave on the RPC
 *       thread with bit-identical numerical output.
 *     - Zero unverified QuRT struct layouts are assumed and zero qurt_* dynamic
 *       symbols are imported by the resulting skeleton .so.
 */

#ifndef TF_QURT_H
#define TF_QURT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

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

#ifdef __cplusplus
}
#endif

#endif /* TF_QURT_H */
