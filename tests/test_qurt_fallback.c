/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Unit test for the clean-room single-threaded QuRT fallback header (tf_qurt.h)
 * and its compat forwarding headers (qurt_thread.h, qurt_futex.h, qurt_hvx.h).
 */

#include "qurt_thread.h"
#include "qurt_futex.h"
#include "qurt_hvx.h"

#include <stdint.h>

static void dummy_worker(void *arg) {
    (void)arg;
}

#if defined(__hexagon__)

int tf_qurt_hexagon_smoke(void) {
    static uint8_t stack[1024];
    qurt_thread_attr_t attr;
    qurt_thread_t tid = 42U;
    uint32_t futex = 0U;
    int st = -1;

    qurt_thread_attr_init(&attr);
    qurt_thread_attr_set_stack_addr(&attr, stack);
    qurt_thread_attr_set_stack_size(&attr, sizeof(stack));
    qurt_thread_attr_set_priority(&attr, (unsigned short)qurt_thread_get_priority(qurt_thread_get_id()));
    int rc = qurt_thread_create(&tid, &attr, dummy_worker, NULL);
    (void)qurt_futex_wait((void *)&futex, 0);
    (void)qurt_futex_wake((void *)&futex, 1);
    (void)qurt_hvx_unlock();
    (void)qurt_thread_join(tid, &st);
    return rc;
}

#else

#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

int main(void) {
    uint8_t stack[1024];
    qurt_thread_attr_t attr;
    qurt_thread_t tid = 99U;
    uint32_t futex = 7U;
    int st = 123;

    CHECK(TF_QURT_SINGLE_THREADED == 1);
    CHECK(qurt_thread_get_id() == 0U);
    CHECK(qurt_thread_get_priority(0U) == 100);

    qurt_thread_attr_init(&attr);
    CHECK(attr.stack_addr == NULL);
    CHECK(attr.stack_size == 0U);
    CHECK(attr.priority == 100U);

    qurt_thread_attr_set_stack_addr(&attr, stack);
    qurt_thread_attr_set_stack_size(&attr, sizeof(stack));
    qurt_thread_attr_set_priority(&attr, 64U);
    CHECK(attr.stack_addr == stack);
    CHECK(attr.stack_size == sizeof(stack));
    CHECK(attr.priority == 64U);

    /* Single-threaded fallback: thread_create returns -1 cleanly */
    CHECK(qurt_thread_create(&tid, &attr, dummy_worker, NULL) == -1);
    CHECK(tid == 0U);
    CHECK(qurt_thread_join(tid, &st) == -1);
    CHECK(st == 0);
    CHECK(qurt_futex_wait((void *)&futex, 7) == 0);
    CHECK(qurt_futex_wake((void *)&futex, 3) == 0);
    CHECK(qurt_hvx_unlock() == 0);

    printf("PASS test_qurt_fallback (single-threaded clean-room fallback)\n");
    return 0;
}

#endif
