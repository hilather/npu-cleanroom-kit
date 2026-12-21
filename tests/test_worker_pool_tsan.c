/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Host-side pthread mock + ThreadSanitizer concurrency and ABI-record tests
 * for the clean-room 3-worker HVX pool (tf_qurt.h with NPU_KIT_WORKERS=3).
 *
 * Clean-room provenance:
 *   Authored from scratch strictly from:
 *     - WORKER-POOL-SPEC.md (two-team behaviour-only spec, 2026-12-21)
 *     - hilather/tritspeed-android engine/vulkan_m1/hmx/hmx_prefill_dsp.c
 *       (pool_start, pool_stop, pool_kick, pool_wait, hvx_worker_entry)
 */

#define _POSIX_C_SOURCE 200809L

#ifndef NPU_KIT_WORKERS
#define NPU_KIT_WORKERS 3
#endif

#include "tf_qurt.h"

#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        abort(); \
    } \
} while (0)

_Static_assert(TF_QURT_SINGLE_THREADED == 0, "NPU_KIT_WORKERS=3 must enable worker mode");
_Static_assert(sizeof(qurt_thread_t) == 4U, "qurt_thread_t must be 4 bytes");
_Static_assert(sizeof(qurt_thread_attr_t) == 64U, "qurt_thread_attr_t must be 64 bytes");
_Static_assert(_Alignof(qurt_thread_attr_t) == 8U, "qurt_thread_attr_t must be 8-byte aligned");

static inline uint16_t load_u16_le(const uint8_t *p) {
    return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8);
}

static inline uint32_t load_u32_le(const uint8_t *p) {
    return (uint32_t)p[0]
        | ((uint32_t)p[1] << 8)
        | ((uint32_t)p[2] << 16)
        | ((uint32_t)p[3] << 24);
}

static void sleep_ms(long ms) {
    struct timespec ts;
    ts.tv_sec = ms / 1000L;
    ts.tv_nsec = (ms % 1000L) * 1000000L;
    nanosleep(&ts, NULL);
}

/* =========================================================================
 * Host pthread mock of the exact 7 Section-2 QuRT runtime exports
 * ========================================================================= */

#define MAX_MOCK_THREADS 64U

typedef struct {
    void (*entrypoint)(void *);
    void *arg;
    qurt_thread_t tid;
} mock_trampoline_arg_t;

static pthread_mutex_t g_mock_thread_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_mock_pthreads[MAX_MOCK_THREADS];
static bool g_mock_slot_used[MAX_MOCK_THREADS];
static uint32_t g_mock_create_count = 0U;
static int g_mock_fail_on_create_idx = -1; /* >=0 to fail that 0-based create call */
static int g_mock_reported_priority = 120;
static uint16_t g_mock_last_seen_priority = 0U;

static pthread_mutex_t g_futex_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_futex_cv = PTHREAD_COND_INITIALIZER;
static _Atomic uint32_t g_futex_wait_calls = 0U;
static _Atomic uint32_t g_futex_active_waiters = 0U;
static _Atomic uint32_t g_futex_spurious_returns = 0U;
static _Atomic uint32_t g_futex_wake_calls = 0U;
static _Atomic uint32_t g_hvx_unlock_calls = 0U;
static _Atomic int g_inject_spurious_wakeups = 0;

static _Thread_local int tls_hvx_held = 0;
static _Thread_local qurt_thread_t tls_thread_id = 1U;

static void mock_reset_stats(int reported_prio, int fail_on_idx) {
    pthread_mutex_lock(&g_mock_thread_mtx);
    g_mock_create_count = 0U;
    g_mock_fail_on_create_idx = fail_on_idx;
    g_mock_reported_priority = reported_prio;
    g_mock_last_seen_priority = 0U;
    pthread_mutex_unlock(&g_mock_thread_mtx);

    CHECK(atomic_load_explicit(&g_futex_active_waiters, memory_order_seq_cst) == 0U);
    atomic_store_explicit(&g_futex_wait_calls, 0U, memory_order_seq_cst);
    atomic_store_explicit(&g_futex_spurious_returns, 0U, memory_order_seq_cst);
    atomic_store_explicit(&g_futex_wake_calls, 0U, memory_order_seq_cst);
    atomic_store_explicit(&g_hvx_unlock_calls, 0U, memory_order_seq_cst);
}

static void *mock_thread_trampoline(void *raw_arg) {
    mock_trampoline_arg_t *targ = (mock_trampoline_arg_t *)raw_arg;
    void (*fn)(void *) = targ->entrypoint;
    void *arg = targ->arg;
    tls_thread_id = targ->tid;
    tls_hvx_held = 0;
    free(targ);

    fn(arg);

    /* Section 4: worker must release its HVX context before exiting. */
    CHECK(tls_hvx_held == 0);
    return NULL;
}

qurt_thread_t qurt_thread_get_id(void) {
    return tls_thread_id;
}

int qurt_thread_get_priority(qurt_thread_t thread_id) {
    CHECK(thread_id != 0U);
    pthread_mutex_lock(&g_mock_thread_mtx);
    int prio = g_mock_reported_priority;
    pthread_mutex_unlock(&g_mock_thread_mtx);
    return prio;
}

static void validate_attr_record(const qurt_thread_attr_t *attr) {
    CHECK(attr != NULL);
    for (size_t i = 0x00U; i <= 0x11U; i++) {
        CHECK(attr->raw[i] == 0x00U);
    }
    uint16_t prio = load_u16_le(&attr->raw[0x12]);
    CHECK(prio >= 1U && prio <= 254U);
    CHECK(attr->raw[0x14] == 0x00U);
    CHECK(attr->raw[0x15] == 0xFFU);
    CHECK(attr->raw[0x16] == 0xFEU);
    CHECK(attr->raw[0x17] == 0xFFU);
    CHECK(load_u16_le(&attr->raw[0x16]) == 0xFFFEU);

    uint32_t stack_size = load_u32_le(&attr->raw[0x18]);
    CHECK(stack_size == 0x4000U);

    uint32_t stack_addr_lo32 = load_u32_le(&attr->raw[0x1C]);
    CHECK(stack_addr_lo32 != 0U);
    CHECK((stack_addr_lo32 & 127U) == 0U);

    for (size_t i = 0x20U; i < 64U; i++) {
        CHECK(attr->raw[i] == 0x00U);
    }
}

int qurt_thread_create(
    qurt_thread_t *thread_id,
    qurt_thread_attr_t *attr,
    void (*entrypoint)(void *),
    void *arg
) {
    CHECK(thread_id != NULL);
    CHECK(entrypoint != NULL);
    validate_attr_record(attr);

    uint16_t prio = load_u16_le(&attr->raw[0x12]);

    pthread_mutex_lock(&g_mock_thread_mtx);
    uint32_t call_idx = g_mock_create_count++;
    g_mock_last_seen_priority = prio;
    if (g_mock_fail_on_create_idx >= 0 && (int)call_idx == g_mock_fail_on_create_idx) {
        pthread_mutex_unlock(&g_mock_thread_mtx);
        *thread_id = 0U;
        return -1;
    }

    uint32_t slot = 0U;
    for (uint32_t i = 1U; i < MAX_MOCK_THREADS; i++) {
        if (!g_mock_slot_used[i]) {
            slot = i;
            g_mock_slot_used[i] = true;
            break;
        }
    }
    CHECK(slot != 0U);

    mock_trampoline_arg_t *targ = (mock_trampoline_arg_t *)malloc(sizeof(*targ));
    CHECK(targ != NULL);
    targ->entrypoint = entrypoint;
    targ->arg = arg;
    targ->tid = slot + 100U;

    /* Use default host pthread stack so ThreadSanitizer shadow/stack checks work cleanly. */
    int rc = pthread_create(&g_mock_pthreads[slot], NULL, mock_thread_trampoline, targ);
    if (rc != 0) {
        g_mock_slot_used[slot] = false;
        free(targ);
        pthread_mutex_unlock(&g_mock_thread_mtx);
        *thread_id = 0U;
        return -1;
    }
    *thread_id = slot;
    pthread_mutex_unlock(&g_mock_thread_mtx);
    return 0;
}

int qurt_thread_join(qurt_thread_t tid, int *status) {
    pthread_mutex_lock(&g_mock_thread_mtx);
    CHECK(tid > 0U && tid < MAX_MOCK_THREADS);
    CHECK(g_mock_slot_used[tid]);
    pthread_t pt = g_mock_pthreads[tid];
    pthread_mutex_unlock(&g_mock_thread_mtx);

    int rc = pthread_join(pt, NULL);
    CHECK(rc == 0);

    pthread_mutex_lock(&g_mock_thread_mtx);
    g_mock_slot_used[tid] = false;
    pthread_mutex_unlock(&g_mock_thread_mtx);

    if (status) {
        *status = 0;
    }
    return 0;
}

int qurt_futex_wait(void *addr, int expected_val) {
    /* Section 4: never sleep on futex while holding an HVX context. */
    CHECK(tls_hvx_held == 0);
    CHECK(addr != NULL);

    uint32_t call_no = atomic_fetch_add_explicit(&g_futex_wait_calls, 1U, memory_order_seq_cst);
    const _Atomic uint32_t *word = (const _Atomic uint32_t *)addr;

    pthread_mutex_lock(&g_futex_mtx);
    if ((int)atomic_load_explicit(word, memory_order_seq_cst) == expected_val) {
        if (atomic_load_explicit(&g_inject_spurious_wakeups, memory_order_seq_cst) != 0 &&
            (call_no % 2U) == 0U) {
            /* Inject a spurious wakeup so the caller must re-check the word. */
            atomic_fetch_add_explicit(&g_futex_spurious_returns, 1U, memory_order_seq_cst);
        } else {
            atomic_fetch_add_explicit(&g_futex_active_waiters, 1U, memory_order_seq_cst);
            pthread_cond_wait(&g_futex_cv, &g_futex_mtx);
            atomic_fetch_sub_explicit(&g_futex_active_waiters, 1U, memory_order_seq_cst);
        }
    }
    pthread_mutex_unlock(&g_futex_mtx);
    return 0;
}

int qurt_futex_wake(void *addr, int max_wake) {
    CHECK(addr != NULL);
    CHECK(max_wake >= 0);

    atomic_fetch_add_explicit(&g_futex_wake_calls, 1U, memory_order_seq_cst);
    pthread_mutex_lock(&g_futex_mtx);
    if (max_wake == 1) {
        pthread_cond_signal(&g_futex_cv);
    } else if (max_wake > 1) {
        pthread_cond_broadcast(&g_futex_cv);
    }
    pthread_mutex_unlock(&g_futex_mtx);
    return 0;
}

int qurt_hvx_unlock(void) {
    tls_hvx_held = 0;
    atomic_fetch_add_explicit(&g_hvx_unlock_calls, 1U, memory_order_seq_cst);
    return 0;
}

/* =========================================================================
 * Worker pool reproducing hmx_prefill_dsp.c exactly
 * ========================================================================= */

#define N_WORKERS          3U
#define WORKER_STACK_BYTES (16U * 1024U)
#define MAX_A_TILES        64U
#define MAX_B_KTILES       32U

typedef enum {
    JOB_NONE = 0,
    JOB_PACK_A = 1,
    JOB_DEQUANT_B_3 = 2,
    JOB_DEQUANT_B_4 = 3,
    JOB_QUIT = 4
} job_kind_t;

typedef struct {
    _Atomic uint32_t seq __attribute__((aligned(128)));
    _Atomic uint32_t done_cnt __attribute__((aligned(128)));
    _Atomic uint32_t sleeping __attribute__((aligned(128)));
    uint32_t kind;
    uint32_t n_workers_active;
    uint32_t job_epoch;
    /* JOB_PACK_A */
    uint32_t *a_out;
    uint32_t *a_visits;
    uint32_t n_mtiles;
    uint32_t n_ktiles;
    /* JOB_DEQUANT_B */
    uint32_t *b_out;
    uint32_t *b_visits;
    uint32_t b_n_ktiles;
} pool_state_t;

static pool_state_t g_pool __attribute__((aligned(128)));
static uint8_t g_worker_stacks[N_WORKERS][WORKER_STACK_BYTES] __attribute__((aligned(128)));
static qurt_thread_t g_workers[N_WORKERS];
static uint32_t g_n_workers = 0U;
static _Atomic uint32_t g_spin_iters = 4000U;

static inline void host_pause(void) {
    sched_yield();
}

static inline void simulated_hvx_touch(void) {
    /* Section 4: first vector instruction implicitly acquires HVX context. */
    tls_hvx_held = 1;
}

static inline void pack_a_slice(uint32_t tid, uint32_t n_threads) {
    uint32_t nm = g_pool.n_mtiles;
    uint32_t nk = g_pool.n_ktiles;
    uint32_t idx = 0U;
    uint32_t next_mine = tid;
    for (uint32_t mi = 0U; mi < nm; mi++) {
        for (uint32_t kti = 0U; kti < nk; kti++, idx++) {
            if (idx == next_mine) {
                simulated_hvx_touch();
                g_pool.a_out[idx] = (g_pool.job_epoch << 16) ^ (idx * 2654435761U) ^ 0xA5A5U;
                g_pool.a_visits[idx] += 1U;
                next_mine += n_threads;
            }
        }
    }
}

static inline void dequant_b_slice(uint32_t tid, uint32_t n_threads) {
    uint32_t nk = g_pool.b_n_ktiles;
    for (uint32_t kti = tid; kti < nk; kti += n_threads) {
        simulated_hvx_touch();
        g_pool.b_out[kti] = (g_pool.job_epoch << 16) ^ (kti * 2246822519U) ^ 0x5A5AU;
        g_pool.b_visits[kti] += 1U;
    }
}

static void hvx_worker_entry(void *arg) {
    uint32_t wid = (uint32_t)(uintptr_t)arg;
    uint32_t last_seq = 0U;
    for (;;) {
        uint32_t cur = atomic_load_explicit(&g_pool.seq, memory_order_acquire);
        if (cur == last_seq) {
            uint32_t spins = atomic_load_explicit(&g_spin_iters, memory_order_relaxed);
            while (spins--) {
                cur = atomic_load_explicit(&g_pool.seq, memory_order_acquire);
                if (cur != last_seq) break;
                host_pause();
            }
            if (cur == last_seq) {
                qurt_hvx_unlock();
                atomic_fetch_add_explicit(&g_pool.sleeping, 1U, memory_order_seq_cst);
                cur = atomic_load_explicit(&g_pool.seq, memory_order_seq_cst);
                if (cur == last_seq) {
                    qurt_futex_wait((void *)&g_pool.seq, (int)last_seq);
                }
                atomic_fetch_sub_explicit(&g_pool.sleeping, 1U, memory_order_seq_cst);
                continue;
            }
        }
        last_seq = cur;
        uint32_t kind = g_pool.kind;
        if (kind == JOB_QUIT) break;
        if (kind == JOB_PACK_A) {
            pack_a_slice(wid + 1U, g_pool.n_workers_active + 1U);
        } else if (kind == JOB_DEQUANT_B_3) {
            dequant_b_slice(wid, g_pool.n_workers_active);
        } else if (kind == JOB_DEQUANT_B_4) {
            dequant_b_slice(wid + 1U, g_pool.n_workers_active + 1U);
        }
        atomic_fetch_add_explicit(&g_pool.done_cnt, 1U, memory_order_release);
    }
    qurt_hvx_unlock();
}

static void pool_start(void) {
    if (g_n_workers > 0U) return;
    memset(&g_pool, 0, sizeof(g_pool));
    atomic_init(&g_pool.seq, 0U);
    atomic_init(&g_pool.done_cnt, 0U);
    atomic_init(&g_pool.sleeping, 0U);

    int prio = qurt_thread_get_priority(qurt_thread_get_id());
    if (prio < 1) prio = 1;
    if (prio > 254) prio = 254;
    for (uint32_t i = 0U; i < N_WORKERS; i++) {
        qurt_thread_attr_t attr;
        /* Poison stack record before init to confirm attr_init clears all 64 bytes. */
        memset(&attr, 0xCC, sizeof(attr));
        qurt_thread_attr_init(&attr);
        qurt_thread_attr_set_stack_addr(&attr, g_worker_stacks[i]);
        qurt_thread_attr_set_stack_size(&attr, WORKER_STACK_BYTES);
        qurt_thread_attr_set_priority(&attr, (unsigned short)prio);
        if (qurt_thread_create(&g_workers[i], &attr, hvx_worker_entry, (void *)(uintptr_t)i) != 0) {
            break;
        }
        g_n_workers++;
    }
}

static void pool_stop(void) {
    if (g_n_workers == 0U) return;
    g_pool.kind = JOB_QUIT;
    atomic_fetch_add_explicit(&g_pool.seq, 1U, memory_order_seq_cst);
    qurt_futex_wake((void *)&g_pool.seq, (int)g_n_workers);
    for (uint32_t i = 0U; i < g_n_workers; i++) {
        int st = -1;
        CHECK(qurt_thread_join(g_workers[i], &st) == 0);
        CHECK(st == 0);
    }
    g_n_workers = 0U;
}

static inline void pool_kick(uint32_t kind) {
    g_pool.kind = kind;
    g_pool.n_workers_active = g_n_workers;
    atomic_store_explicit(&g_pool.done_cnt, 0U, memory_order_relaxed);
    atomic_fetch_add_explicit(&g_pool.seq, 1U, memory_order_seq_cst);
    if (atomic_load_explicit(&g_pool.sleeping, memory_order_seq_cst) > 0U) {
        qurt_futex_wake((void *)&g_pool.seq, (int)g_n_workers);
    }
}

static inline void pool_wait(void) {
    uint32_t expect = g_pool.n_workers_active;
    while (atomic_load_explicit(&g_pool.done_cnt, memory_order_acquire) < expect) {
        host_pause();
    }
}

/* =========================================================================
 * Test 1: Attribute record layout (WORKER-POOL-SPEC.md Section 3)
 * ========================================================================= */
static void test_attr_record_layout(void) {
    CHECK(sizeof(qurt_thread_attr_t) == 64U);
    CHECK(_Alignof(qurt_thread_attr_t) == 8U);
    CHECK(sizeof(qurt_thread_t) == 4U);

    /* NULL safety */
    qurt_thread_attr_init(NULL);
    qurt_thread_attr_set_priority(NULL, 100U);
    qurt_thread_attr_set_stack_size(NULL, 0x4000U);
    qurt_thread_attr_set_stack_addr(NULL, (void *)(uintptr_t)0x12345680U);

    qurt_thread_attr_t attr;
    memset(&attr, 0xAA, sizeof(attr));
    qurt_thread_attr_init(&attr);

    for (size_t i = 0x00U; i <= 0x11U; i++) CHECK(attr.raw[i] == 0x00U);
    CHECK(attr.raw[0x12] == 0x00U);
    CHECK(attr.raw[0x13] == 0x00U);
    CHECK(attr.raw[0x14] == 0x00U);
    CHECK(attr.raw[0x15] == 0xFFU);
    CHECK(attr.raw[0x16] == 0xFEU);
    CHECK(attr.raw[0x17] == 0xFFU);
    CHECK(load_u16_le(&attr.raw[0x16]) == 0xFFFEU);
    for (size_t i = 0x18U; i < 64U; i++) CHECK(attr.raw[i] == 0x00U);

    qurt_thread_attr_set_priority(&attr, 100U);
    qurt_thread_attr_set_stack_size(&attr, 0x4000U);
    qurt_thread_attr_set_stack_addr(&attr, (void *)(uintptr_t)0x12345680U);

    for (size_t i = 0x00U; i <= 0x11U; i++) CHECK(attr.raw[i] == 0x00U);
    CHECK(attr.raw[0x12] == 0x64U);
    CHECK(attr.raw[0x13] == 0x00U);
    CHECK(attr.raw[0x14] == 0x00U);
    CHECK(attr.raw[0x15] == 0xFFU);
    CHECK(attr.raw[0x16] == 0xFEU);
    CHECK(attr.raw[0x17] == 0xFFU);
    CHECK(attr.raw[0x18] == 0x00U);
    CHECK(attr.raw[0x19] == 0x40U);
    CHECK(attr.raw[0x1A] == 0x00U);
    CHECK(attr.raw[0x1B] == 0x00U);
    CHECK(attr.raw[0x1C] == 0x80U);
    CHECK(attr.raw[0x1D] == 0x56U);
    CHECK(attr.raw[0x1E] == 0x34U);
    CHECK(attr.raw[0x1F] == 0x12U);
    for (size_t i = 0x20U; i < 64U; i++) CHECK(attr.raw[i] == 0x00U);

    /* Verify multi-byte priority LE encoding as well */
    qurt_thread_attr_set_priority(&attr, 0x0102U);
    CHECK(attr.raw[0x12] == 0x02U);
    CHECK(attr.raw[0x13] == 0x01U);
    CHECK(attr.raw[0x14] == 0x00U);
    CHECK(attr.raw[0x15] == 0xFFU);

    /* Reuse across 3 workers, dirtying 0x20..0x23 before each re-init */
    for (uint32_t w = 0U; w < N_WORKERS; w++) {
        attr.raw[0x20] = 0xDE;
        attr.raw[0x21] = 0xAD;
        attr.raw[0x22] = 0xBE;
        attr.raw[0x23] = 0xEF;
        qurt_thread_attr_init(&attr);
        qurt_thread_attr_set_stack_addr(&attr, g_worker_stacks[w]);
        qurt_thread_attr_set_stack_size(&attr, WORKER_STACK_BYTES);
        qurt_thread_attr_set_priority(&attr, (unsigned short)(100U + w));
        validate_attr_record(&attr);
        CHECK(load_u32_le(&attr.raw[0x1C]) == (uint32_t)(uintptr_t)g_worker_stacks[w]);
        CHECK(load_u16_le(&attr.raw[0x12]) == (uint16_t)(100U + w));
    }
    printf("PASS test_attr_record_layout\n");
}

/* =========================================================================
 * Test 2: Priority clamping edge cases
 * ========================================================================= */
static void test_priority_clamping(void) {
    const struct {
        int reported;
        uint16_t expected;
    } cases[] = {
        { -10, 1U },
        { 0, 1U },
        { 1, 1U },
        { 120, 120U },
        { 254, 254U },
        { 255, 254U },
        { 999, 254U },
    };

    for (size_t i = 0U; i < sizeof(cases) / sizeof(cases[0]); i++) {
        mock_reset_stats(cases[i].reported, 0); /* fail 1st create after validating attr */
        pool_start();
        CHECK(g_n_workers == 0U);
        CHECK(g_mock_last_seen_priority == cases[i].expected);
    }
    printf("PASS test_priority_clamping\n");
}

/* =========================================================================
 * Helper: Run one full GEMM-like wave (PACK_A + DEQUANT_B_4 + double-buffered
 * DEQUANT_B_3 || simulated HMX compute) and verify exact-once tile coverage
 * ========================================================================= */
static void run_gemm_wave(uint32_t epoch, uint32_t n_mtiles, uint32_t n_ktiles, uint32_t n_ntiles) {
    uint32_t a_out[MAX_A_TILES];
    uint32_t a_visits[MAX_A_TILES];
    uint32_t b_out[2][MAX_B_KTILES];
    uint32_t b_visits[2][MAX_B_KTILES];
    uint32_t hmx_acc = 0U;

    uint32_t total_a = n_mtiles * n_ktiles;
    CHECK(total_a <= MAX_A_TILES);
    CHECK(n_ktiles <= MAX_B_KTILES);
    CHECK(n_ntiles >= 2U);

    memset(a_out, 0, sizeof(a_out));
    memset(a_visits, 0, sizeof(a_visits));
    memset(b_out, 0, sizeof(b_out));
    memset(b_visits, 0, sizeof(b_visits));

    /* 1. 4-way (or (g_n_workers+1)-way) JOB_PACK_A */
    g_pool.job_epoch = epoch * 16U + 1U;
    g_pool.a_out = a_out;
    g_pool.a_visits = a_visits;
    g_pool.n_mtiles = n_mtiles;
    g_pool.n_ktiles = n_ktiles;
    pool_kick(JOB_PACK_A);
    pack_a_slice(0U, g_n_workers + 1U);
    pool_wait();

    for (uint32_t idx = 0U; idx < total_a; idx++) {
        uint32_t expected = (g_pool.job_epoch << 16) ^ (idx * 2654435761U) ^ 0xA5A5U;
        CHECK(a_visits[idx] == 1U);
        CHECK(a_out[idx] == expected);
    }

    /* 2. Initial JOB_DEQUANT_B_4 into buffer 0 */
    g_pool.job_epoch = epoch * 16U + 2U;
    g_pool.b_out = b_out[0];
    g_pool.b_visits = b_visits[0];
    g_pool.b_n_ktiles = n_ktiles;
    pool_kick(JOB_DEQUANT_B_4);
    dequant_b_slice(0U, g_n_workers + 1U);
    pool_wait();

    for (uint32_t kti = 0U; kti < n_ktiles; kti++) {
        uint32_t expected = (g_pool.job_epoch << 16) ^ (kti * 2246822519U) ^ 0x5A5AU;
        CHECK(b_visits[0][kti] == 1U);
        CHECK(b_out[0][kti] == expected);
    }

    /* 3. Double-buffered pipeline: workers run JOB_DEQUANT_B_3 into nxt while main reads cur */
    for (uint32_t ni = 0U; ni < n_ntiles; ni++) {
        uint32_t cur = ni & 1U;
        uint32_t nxt = cur ^ 1U;
        bool has_next = (ni + 1U < n_ntiles);
        uint32_t nxt_epoch = epoch * 16U + 3U + ni;

        if (has_next) {
            memset(b_out[nxt], 0, sizeof(b_out[nxt]));
            memset(b_visits[nxt], 0, sizeof(b_visits[nxt]));
            g_pool.job_epoch = nxt_epoch;
            g_pool.b_out = b_out[nxt];
            g_pool.b_visits = b_visits[nxt];
            g_pool.b_n_ktiles = n_ktiles;
            pool_kick(JOB_DEQUANT_B_3);
        }

        /* Simulated HMX compute on main thread reading a_out and b_out[cur] concurrently */
        for (uint32_t mi = 0U; mi < n_mtiles; mi++) {
            for (uint32_t kti = 0U; kti < n_ktiles; kti++) {
                hmx_acc ^= a_out[mi * n_ktiles + kti] + b_out[cur][kti];
            }
        }

        if (has_next) {
            pool_wait();
            for (uint32_t kti = 0U; kti < n_ktiles; kti++) {
                uint32_t expected = (nxt_epoch << 16) ^ (kti * 2246822519U) ^ 0x5A5AU;
                CHECK(b_visits[nxt][kti] == 1U);
                CHECK(b_out[nxt][kti] == expected);
            }
        }
    }
    (void)hmx_acc;
}

static void wait_until_all_sleeping(uint32_t expected_sleepers) {
    for (int tries = 0; tries < 500; tries++) {
        if (atomic_load_explicit(&g_pool.sleeping, memory_order_seq_cst) == expected_sleepers &&
            atomic_load_explicit(&g_futex_active_waiters, memory_order_seq_cst) == expected_sleepers) {
            return;
        }
        sleep_ms(1);
    }
    fprintf(stderr, "FAIL: timed out waiting for %u workers to sleep (sleeping=%u, active_waiters=%u)\n",
            expected_sleepers,
            atomic_load_explicit(&g_pool.sleeping, memory_order_seq_cst),
            atomic_load_explicit(&g_futex_active_waiters, memory_order_seq_cst));
    abort();
}

static void wait_until_spurious_advances(uint32_t prev_spurious) {
    for (int tries = 0; tries < 500; tries++) {
        if (atomic_load_explicit(&g_futex_spurious_returns, memory_order_seq_cst) > prev_spurious) {
            return;
        }
        sleep_ms(1);
    }
    fprintf(stderr, "FAIL: timed out waiting for spurious futex return > %u (actual=%u)\n",
            prev_spurious,
            atomic_load_explicit(&g_futex_spurious_returns, memory_order_seq_cst));
    abort();
}

/* =========================================================================
 * Test 3: Rapid kick/wait (>= 200 cycles) + idle-sleep/wake + spurious
 *         wakeups + stop/join + second lifecycle
 * ========================================================================= */
static void test_pool_concurrency_and_lifecycles(void) {
    mock_reset_stats(120, -1);
    atomic_store_explicit(&g_inject_spurious_wakeups, 0, memory_order_relaxed);
    atomic_store_explicit(&g_spin_iters, 4000U, memory_order_relaxed);

    pool_start();
    CHECK(g_n_workers == N_WORKERS);

    /* Phase A: >= 200 rapid kick/wait cycles (testing spin-without-unlock fast path) */
    uint32_t total_kicks = 0U;
    for (uint32_t wave = 0U; wave < 50U; wave++) {
        /* Each wave executes 1 PACK_A + 1 DEQUANT_B_4 + 3 DEQUANT_B_3 = 5 kicks -> 250 kicks */
        run_gemm_wave(wave + 1U, 4U, 8U, 4U);
        total_kicks += 5U;
    }
    CHECK(total_kicks >= 200U);

    /* Phase B: Forced idle-sleep cycles (workers exhaust spins, unlock HVX, sleep in futex) */
    atomic_store_explicit(&g_spin_iters, 50U, memory_order_relaxed);
    wait_until_all_sleeping(N_WORKERS);
    for (uint32_t cycle = 0U; cycle < 4U; cycle++) {
        uint32_t unlocks_before = atomic_load_explicit(&g_hvx_unlock_calls, memory_order_seq_cst);
        uint32_t wakes_before = atomic_load_explicit(&g_futex_wake_calls, memory_order_seq_cst);

        /* Kick more jobs; pool_kick must see sleeping > 0 and call qurt_futex_wake */
        run_gemm_wave(100U + cycle, 3U, 9U, 3U);
        CHECK(atomic_load_explicit(&g_futex_wake_calls, memory_order_seq_cst) > wakes_before);

        /* Wait until all workers have unlocked HVX and re-entered futex sleep */
        wait_until_all_sleeping(N_WORKERS);
        /* Every sleeping worker must have called qurt_hvx_unlock() before futex_wait */
        CHECK(atomic_load_explicit(&g_hvx_unlock_calls, memory_order_seq_cst) >= unlocks_before + N_WORKERS);
    }

    /* Phase C: Spurious-wakeup resilience */
    atomic_store_explicit(&g_inject_spurious_wakeups, 1, memory_order_seq_cst);
    uint32_t spurious_prev = atomic_load_explicit(&g_futex_spurious_returns, memory_order_seq_cst);
    /* Wake workers from Phase B's sleep without advancing seq so they re-enter
     * qurt_futex_wait under spurious-wakeup injection before the first wave. */
    qurt_futex_wake((void *)&g_pool.seq, (int)g_n_workers);
    for (uint32_t cycle = 0U; cycle < 4U; cycle++) {
        wait_until_spurious_advances(spurious_prev);
        spurious_prev = atomic_load_explicit(&g_futex_spurious_returns, memory_order_seq_cst);
        run_gemm_wave(200U + cycle, 4U, 7U, 3U);
    }
    CHECK(atomic_load_explicit(&g_futex_spurious_returns, memory_order_seq_cst) >= 4U);
    atomic_store_explicit(&g_inject_spurious_wakeups, 0, memory_order_seq_cst);

    /* Stop + join (verifies exit qurt_hvx_unlock on all 3 workers) */
    uint32_t unlocks_pre_stop = atomic_load_explicit(&g_hvx_unlock_calls, memory_order_seq_cst);
    pool_stop();
    CHECK(g_n_workers == 0U);
    CHECK(atomic_load_explicit(&g_hvx_unlock_calls, memory_order_seq_cst) >= unlocks_pre_stop + N_WORKERS);

    /* Phase D: Second pool_start() -> jobs -> idle-sleep -> pool_stop() lifecycle */
    mock_reset_stats(90, -1);
    atomic_store_explicit(&g_spin_iters, 50U, memory_order_relaxed);
    pool_start();
    CHECK(g_n_workers == N_WORKERS);
    for (uint32_t wave = 0U; wave < 10U; wave++) {
        run_gemm_wave(300U + wave, 5U, 6U, 3U);
    }
    wait_until_all_sleeping(N_WORKERS);
    run_gemm_wave(350U, 2U, 11U, 3U);
    pool_stop();
    CHECK(g_n_workers == 0U);

    printf("PASS test_pool_concurrency_and_lifecycles (250+ rapid kicks, idle-sleep/wake, spurious wakeups, 2 lifecycles)\n");
}

/* =========================================================================
 * Test 4: Partial worker creation failure (3rd worker fails -> runs with 2)
 * ========================================================================= */
static void test_partial_create_failure(void) {
    mock_reset_stats(110, 2); /* fail on 0-based index 2 (3rd worker) */
    atomic_store_explicit(&g_inject_spurious_wakeups, 0, memory_order_relaxed);
    atomic_store_explicit(&g_spin_iters, 50U, memory_order_relaxed);

    pool_start();
    CHECK(g_n_workers == 2U);

    for (uint32_t wave = 0U; wave < 15U; wave++) {
        run_gemm_wave(400U + wave, 4U, 10U, 3U);
    }
    wait_until_all_sleeping(2U);
    run_gemm_wave(450U, 3U, 7U, 3U);

    pool_stop();
    CHECK(g_n_workers == 0U);
    printf("PASS test_partial_create_failure (graceful 2-worker fallback)\n");
}

int main(void) {
    /* Main thread also releases its simulated HVX context cleanly on exit */
    test_attr_record_layout();
    test_priority_clamping();
    test_pool_concurrency_and_lifecycles();
    test_partial_create_failure();
    qurt_hvx_unlock();
    CHECK(tls_hvx_held == 0);

    CHECK(pthread_cond_destroy(&g_futex_cv) == 0);
    CHECK(pthread_mutex_destroy(&g_futex_mtx) == 0);
    CHECK(pthread_mutex_destroy(&g_mock_thread_mtx) == 0);

    printf("ALL WORKER POOL TSAN TESTS PASSED\n");
    return 0;
}
