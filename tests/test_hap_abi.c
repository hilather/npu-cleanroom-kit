/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Clean-room HAP ABI layout assertions and weak-symbol dispatch unit tests.
 *
 * Build modes:
 *   1. Host without mocks (-fshort-enums -DTF_HAP_SHORT_ENUMS_TEST -DTF_HAP_TEST_WITH_MOCKS=0):
 *      Verifies all short-enum struct sizes/alignments/offsets and confirms
 *      all 13 HAP_compute_res_* shims degrade gracefully when weak DSP symbols
 *      are absent (NULL).
 *   2. Host with mocks (-fshort-enums -DTF_HAP_SHORT_ENUMS_TEST -DTF_HAP_TEST_WITH_MOCKS=1):
 *      Verifies all 13 HAP_compute_res_* shims and HAP_power_set forward every
 *      argument and return value, including HAP_compute_res_attr_init's v2->v1
 *      fallback behavior.
 *   3. Freestanding Hexagon v81 cross-compile (--target=hexagon-unknown-elf):
 *      Verifies all Hexagon ILP32 + short-enum _Static_asserts and emits a
 *      smoke-reference function so llvm-readelf -s can confirm all 14 weak
 *      undefined symbols and HAP_power_set.
 */

#include "HAP_power.h"
#include "HAP_compute_res.h"

/* =========================================================================
 * Compile-time ABI layout assertions
 * ========================================================================= */

_Static_assert(sizeof(compute_res_attr_t) == 160U, "compute_res_attr_t size must be 160");
_Static_assert(_Alignof(compute_res_attr_t) == 8U, "compute_res_attr_t align must be 8");
_Static_assert(sizeof(HAP_dcvs_v3_params_t) == 24U, "HAP_dcvs_v3_params_t size must be 24");
_Static_assert(_Alignof(HAP_dcvs_v3_params_t) == 4U, "HAP_dcvs_v3_params_t align must be 4");
_Static_assert(sizeof(HAP_power_hvx_payload) == 1U, "HAP_power_hvx_payload size must be 1");
_Static_assert(sizeof(HAP_power_hmx_payload) == 1U, "HAP_power_hmx_payload size must be 1");

/* Macro & enum numeric values */
_Static_assert(HAP_COMPUTE_RES_API_VERSION == 0x0300U, "API version must be 0x0300");
_Static_assert((unsigned int)HAP_COMPUTE_RES_NOT_SUPPORTED == 0x80000404U,
               "HAP_COMPUTE_RES_NOT_SUPPORTED bit pattern must be 0x80000404");
_Static_assert(HAP_COMPUTE_RES_COOPERATIVE_PREEMPTION == 1U, "COOP mask");
_Static_assert(HAP_COMPUTE_RES_AUTONOMOUS_PREEMPTION == 2U, "AUTO mask");
_Static_assert(HAP_COMPUTE_RES_THREADS_FOR_AUTONOMOUS_PREEMPTION == 4U, "THREADS mask");
_Static_assert(HAP_COMPUTE_RES_AUTONOMOUS_DEFERRED_PREEMPTION == 8U, "DEFERRED mask");
_Static_assert(HAP_COMPUTE_RES_HMX_LOCK4 == 16U, "HMX_LOCK4 mask");
_Static_assert(HAP_power_set_HVX == 2, "HAP_power_set_HVX == 2");
_Static_assert(HAP_power_set_DCVS_v3 == 12, "HAP_power_set_DCVS_v3 == 12");
_Static_assert(HAP_power_set_HMX == 13, "HAP_power_set_HMX == 13");
_Static_assert(HAP_power_set_dd_dcvs == 16, "HAP_power_set_dd_dcvs == 16");
_Static_assert(HAP_DCVS_V2_PERFORMANCE_MODE == 0x10, "PERF_MODE == 0x10");
_Static_assert(HAP_DCVS_VCORNER_DISABLE == 0, "VCORNER_DISABLE == 0");
_Static_assert(HAP_DCVS_VCORNER_MAX == 255, "VCORNER_MAX == 255");

#if defined(__hexagon__) || defined(TF_HAP_SHORT_ENUMS_TEST)
_Static_assert(sizeof(HAP_Power_request_type) == 1U,
               "HAP_Power_request_type must be 1 byte under -fshort-enums");
_Static_assert(sizeof(HAP_power_dcvs_v2_payload_option) == 1U,
               "HAP_power_dcvs_v2_payload_option must be 1 byte under -fshort-enums");
_Static_assert(sizeof(HAP_dcvs_voltage_corner_t) == 1U,
               "HAP_dcvs_voltage_corner_t must be 1 byte under -fshort-enums");
_Static_assert(sizeof(compute_res_capability_id) == 1U,
               "compute_res_capability_id must be 1 byte under -fshort-enums");
_Static_assert(sizeof(compute_res_hmx_type_t) == 1U,
               "compute_res_hmx_type_t must be 1 byte under -fshort-enums");

_Static_assert(sizeof(HAP_core_params_t) == 16U, "HAP_core_params_t size must be 16");
_Static_assert(_Alignof(HAP_core_params_t) == 4U, "HAP_core_params_t align must be 4");
_Static_assert(sizeof(HAP_bus_params_t) == 16U, "HAP_bus_params_t size must be 16");
_Static_assert(sizeof(HAP_dcvs_params_t) == 16U, "HAP_dcvs_params_t size must be 16");
_Static_assert(offsetof(HAP_core_params_t, target_corner) == 0U, "target_corner offset == 0");
_Static_assert(offsetof(HAP_core_params_t, min_corner) == 1U, "min_corner offset == 1");
_Static_assert(offsetof(HAP_core_params_t, max_corner) == 2U, "max_corner offset == 2");
_Static_assert(offsetof(HAP_core_params_t, param1) == 4U, "param1 offset == 4");
_Static_assert(offsetof(HAP_core_params_t, param2) == 8U, "param2 offset == 8");
_Static_assert(offsetof(HAP_core_params_t, param3) == 12U, "param3 offset == 12");

_Static_assert(sizeof(HAP_power_dcvs_v3_payload) == 80U,
               "HAP_power_dcvs_v3_payload size must be 80");
_Static_assert(_Alignof(HAP_power_dcvs_v3_payload) == 4U,
               "HAP_power_dcvs_v3_payload align must be 4");
_Static_assert(offsetof(HAP_power_dcvs_v3_payload, set_dcvs_enable) == 0U, "set_dcvs_enable == 0");
_Static_assert(offsetof(HAP_power_dcvs_v3_payload, dcvs_enable) == 1U, "dcvs_enable == 1");
_Static_assert(offsetof(HAP_power_dcvs_v3_payload, dcvs_option) == 2U, "dcvs_option == 2");
_Static_assert(offsetof(HAP_power_dcvs_v3_payload, set_latency) == 3U, "set_latency == 3");
_Static_assert(offsetof(HAP_power_dcvs_v3_payload, latency) == 4U, "latency == 4");
_Static_assert(offsetof(HAP_power_dcvs_v3_payload, set_core_params) == 8U, "set_core_params == 8");
_Static_assert(offsetof(HAP_power_dcvs_v3_payload, core_params) == 12U, "core_params == 12");
_Static_assert(offsetof(HAP_power_dcvs_v3_payload, set_bus_params) == 28U, "set_bus_params == 28");
_Static_assert(offsetof(HAP_power_dcvs_v3_payload, bus_params) == 32U, "bus_params == 32");
_Static_assert(offsetof(HAP_power_dcvs_v3_payload, set_dcvs_v3_params) == 48U,
               "set_dcvs_v3_params == 48");
_Static_assert(offsetof(HAP_power_dcvs_v3_payload, dcvs_v3_params) == 52U, "dcvs_v3_params == 52");
_Static_assert(offsetof(HAP_power_dcvs_v3_payload, set_sleep_disable) == 76U,
               "set_sleep_disable == 76");
_Static_assert(offsetof(HAP_power_dcvs_v3_payload, sleep_disable) == 77U, "sleep_disable == 77");

_Static_assert(sizeof(HAP_power_request_t) == 120U, "HAP_power_request_t size must be 120");
_Static_assert(_Alignof(HAP_power_request_t) == 8U, "HAP_power_request_t align must be 8");
_Static_assert(offsetof(HAP_power_request_t, type) == 0U, "type offset == 0");
_Static_assert(offsetof(HAP_power_request_t, dcvs_v3) == 8U, "dcvs_v3 offset == 8");
_Static_assert(offsetof(HAP_power_request_t, hvx) == 8U, "hvx offset == 8");
_Static_assert(offsetof(HAP_power_request_t, hmx) == 8U, "hmx offset == 8");
_Static_assert(offsetof(HAP_power_request_t, dcvs_v3.latency) == 12U,
               "dcvs_v3.latency offset == 12");
_Static_assert(offsetof(HAP_power_request_t, dcvs_v3.core_params) == 20U,
               "dcvs_v3.core_params offset == 20");
_Static_assert(offsetof(HAP_power_request_t, dcvs_v3.bus_params) == 40U,
               "dcvs_v3.bus_params offset == 40");
_Static_assert(offsetof(HAP_power_request_t, dcvs_v3.sleep_disable) == 85U,
               "dcvs_v3.sleep_disable offset == 85");
#endif

#if defined(__hexagon__)
_Static_assert(sizeof(compute_res_hmx_mutex_t) == 12U,
               "compute_res_hmx_mutex_t size must be 12 on ILP32 Hexagon");
_Static_assert(_Alignof(compute_res_hmx_mutex_t) == 4U,
               "compute_res_hmx_mutex_t align must be 4 on ILP32 Hexagon");
_Static_assert(offsetof(compute_res_hmx_mutex_t, mutex) == 0U, "mutex offset == 0");
_Static_assert(offsetof(compute_res_hmx_mutex_t, lock) == 4U, "lock offset == 4");
_Static_assert(offsetof(compute_res_hmx_mutex_t, unlock) == 8U, "unlock offset == 8");

/*
 * Emit references to HAP_power_set and all 14 weak DSP runtime symbols so
 * llvm-readelf -s on the freestanding Hexagon .o verifies their ELF bindings
 * (WEAK DEFAULT UND for compute-res symbols, GLOBAL DEFAULT UND for HAP_power_set).
 */
int tf_hap_abi_hexagon_smoke_refs(void *ctx, HAP_power_request_t *req)
{
    compute_res_attr_t attr;
    compute_res_hmx_mutex_t mtx;
    unsigned int cap = 0U;
    unsigned int *busy = NULL;
    unsigned int cid = 0U;
    void *vtcm = NULL;
    int rc = 0;

    mtx.mutex = NULL;
    mtx.lock = NULL;
    mtx.unlock = NULL;

    rc |= HAP_power_set(ctx, req);
    rc |= HAP_compute_res_query_capability(HAP_COMPUTE_RES_PREEMPTION_CAPABILITY, &cap);
    rc |= HAP_compute_res_attr_init(&attr);
    rc |= HAP_compute_res_attr_set_vtcm_param(&attr, 4096U, 1U);
    rc |= HAP_compute_res_attr_set_hmx_param(&attr, 1U);
    cid = HAP_compute_res_acquire(&attr, 100000U);
    vtcm = HAP_compute_res_attr_get_vtcm_ptr(&attr);
    rc |= HAP_compute_res_hmx_lock4(cid, &busy, 100000U);
    rc |= HAP_compute_res_hmx_unlock4(cid, busy);
    rc |= HAP_compute_res_hmx_lock3(cid, HAP_COMPUTE_RES_HMX_NON_SHARED, &mtx, 100000U);
    rc |= HAP_compute_res_hmx_unlock3(cid, HAP_COMPUTE_RES_HMX_NON_SHARED, &mtx);
    rc |= HAP_compute_res_hmx_lock(cid);
    rc |= HAP_compute_res_hmx_unlock(cid);
    rc |= HAP_compute_res_release(cid);

    return rc ^ (vtcm != NULL ? 1 : 0);
}

#else /* Host runtime tests */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;

#define EXPECT_TRUE(cond)                                                            \
    do {                                                                             \
        if (!(cond)) {                                                               \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
            g_failures++;                                                            \
        }                                                                            \
    } while (0)

#define EXPECT_EQ_INT(actual, expected)                                              \
    do {                                                                             \
        int a_ = (actual);                                                           \
        int e_ = (expected);                                                         \
        if (a_ != e_) {                                                              \
            fprintf(stderr, "FAIL %s:%d: %s == %d (0x%x), expected %d (0x%x)\n",     \
                    __FILE__, __LINE__, #actual, a_, (unsigned)a_, e_, (unsigned)e_);\
            g_failures++;                                                            \
        }                                                                            \
    } while (0)

#define EXPECT_EQ_UINT(actual, expected)                                             \
    do {                                                                             \
        unsigned int a_ = (actual);                                                  \
        unsigned int e_ = (expected);                                                \
        if (a_ != e_) {                                                              \
            fprintf(stderr, "FAIL %s:%d: %s == %u (0x%x), expected %u (0x%x)\n",     \
                    __FILE__, __LINE__, #actual, a_, a_, e_, e_);                    \
            g_failures++;                                                            \
        }                                                                            \
    } while (0)

#define EXPECT_EQ_PTR(actual, expected)                                              \
    do {                                                                             \
        const void *a_ = (const void *)(actual);                                     \
        const void *e_ = (const void *)(expected);                                   \
        if (a_ != e_) {                                                              \
            fprintf(stderr, "FAIL %s:%d: %s == %p, expected %p\n",                   \
                    __FILE__, __LINE__, #actual, a_, e_);                            \
            g_failures++;                                                            \
        }                                                                            \
    } while (0)

#ifndef TF_HAP_TEST_WITH_MOCKS
#define TF_HAP_TEST_WITH_MOCKS 0
#endif

static void test_power_request_wire_bytes(void)
{
    HAP_power_request_t req;
    const unsigned char *bytes = (const unsigned char *)&req;

    memset(&req, 0, sizeof(req));
    req.type = HAP_power_set_DCVS_v3;
    req.dcvs_v3.set_dcvs_enable = TRUE;
    req.dcvs_v3.dcvs_enable = TRUE;
    req.dcvs_v3.dcvs_option = HAP_DCVS_V2_PERFORMANCE_MODE;
    req.dcvs_v3.set_latency = TRUE;
    req.dcvs_v3.latency = 0x11223344U;
    req.dcvs_v3.set_core_params = TRUE;
    req.dcvs_v3.core_params.target_corner = HAP_DCVS_VCORNER_MAX;
    req.dcvs_v3.core_params.min_corner = HAP_DCVS_VCORNER_DISABLE;
    req.dcvs_v3.core_params.max_corner = HAP_DCVS_VCORNER_TURBO_PLUS;
    req.dcvs_v3.set_bus_params = TRUE;
    req.dcvs_v3.bus_params.target_corner = HAP_DCVS_VCORNER_MAX;
    req.dcvs_v3.bus_params.min_corner = HAP_DCVS_VCORNER_SVS2;
    req.dcvs_v3.bus_params.max_corner = HAP_DCVS_VCORNER_MAX;
    req.dcvs_v3.set_sleep_disable = TRUE;
    req.dcvs_v3.sleep_disable = 7U;

    EXPECT_EQ_UINT(bytes[0], (unsigned char)HAP_power_set_DCVS_v3);
    EXPECT_EQ_UINT(bytes[8], 1U);     /* set_dcvs_enable */
    EXPECT_EQ_UINT(bytes[9], 1U);     /* dcvs_enable */
    EXPECT_EQ_UINT(bytes[10], 0x10U); /* dcvs_option */
    EXPECT_EQ_UINT(bytes[11], 1U);    /* set_latency */
    /* latency at offset 12 (little-endian host) */
    EXPECT_EQ_UINT(bytes[12], 0x44U);
    EXPECT_EQ_UINT(bytes[13], 0x33U);
    EXPECT_EQ_UINT(bytes[14], 0x22U);
    EXPECT_EQ_UINT(bytes[15], 0x11U);
    EXPECT_EQ_UINT(bytes[16], 1U);    /* set_core_params */
    EXPECT_EQ_UINT(bytes[20], 255U);  /* core_params.target_corner */
    EXPECT_EQ_UINT(bytes[21], 0U);    /* core_params.min_corner */
    EXPECT_EQ_UINT(bytes[22], 7U);    /* core_params.max_corner */
    EXPECT_EQ_UINT(bytes[36], 1U);    /* set_bus_params (8 + 28) */
    EXPECT_EQ_UINT(bytes[40], 255U);  /* bus_params.target_corner (8 + 32) */
    EXPECT_EQ_UINT(bytes[41], 1U);    /* bus_params.min_corner */
    EXPECT_EQ_UINT(bytes[42], 255U);  /* bus_params.max_corner */
    EXPECT_EQ_UINT(bytes[84], 1U);    /* set_sleep_disable (8 + 76) */
    EXPECT_EQ_UINT(bytes[85], 7U);    /* sleep_disable (8 + 77) */
}

#if !TF_HAP_TEST_WITH_MOCKS

static void test_weak_symbols_absent(void)
{
    compute_res_attr_t attr;
    compute_res_hmx_mutex_t mtx;
    unsigned int cap = 0xDEADBEEFU;
    unsigned int *busy = (unsigned int *)(uintptr_t)0x1234U;

    memset(&attr, 0, sizeof(attr));
    memset(&mtx, 0, sizeof(mtx));

    EXPECT_EQ_INT(HAP_compute_res_query_capability(HAP_COMPUTE_RES_PREEMPTION_CAPABILITY, &cap),
                  HAP_COMPUTE_RES_NOT_SUPPORTED);
    EXPECT_EQ_UINT(cap, 0xDEADBEEFU);

    EXPECT_EQ_INT(HAP_compute_res_attr_init(&attr), HAP_COMPUTE_RES_NOT_SUPPORTED);
    EXPECT_EQ_INT(HAP_compute_res_attr_set_vtcm_param(&attr, 4U * 1024U * 1024U, 1U),
                  HAP_COMPUTE_RES_NOT_SUPPORTED);
    EXPECT_EQ_INT(HAP_compute_res_attr_set_hmx_param(&attr, 1U),
                  HAP_COMPUTE_RES_NOT_SUPPORTED);
    EXPECT_EQ_UINT(HAP_compute_res_acquire(&attr, 100000U), 0U);
    EXPECT_EQ_PTR(HAP_compute_res_attr_get_vtcm_ptr(&attr), NULL);
    EXPECT_EQ_INT(HAP_compute_res_release(42U), HAP_COMPUTE_RES_NOT_SUPPORTED);

    EXPECT_EQ_INT(HAP_compute_res_hmx_lock4(42U, &busy, 100000U), HAP_COMPUTE_RES_NOT_SUPPORTED);
    EXPECT_EQ_INT(HAP_compute_res_hmx_unlock4(42U, busy), HAP_COMPUTE_RES_NOT_SUPPORTED);
    EXPECT_EQ_INT(HAP_compute_res_hmx_lock3(42U, HAP_COMPUTE_RES_HMX_NON_SHARED, &mtx, 100000U),
                  HAP_COMPUTE_RES_NOT_SUPPORTED);
    EXPECT_EQ_INT(HAP_compute_res_hmx_unlock3(42U, HAP_COMPUTE_RES_HMX_NON_SHARED, &mtx),
                  HAP_COMPUTE_RES_NOT_SUPPORTED);
    EXPECT_EQ_INT(HAP_compute_res_hmx_lock(42U), HAP_COMPUTE_RES_NOT_SUPPORTED);
    EXPECT_EQ_INT(HAP_compute_res_hmx_unlock(42U), HAP_COMPUTE_RES_NOT_SUPPORTED);
}

#else /* TF_HAP_TEST_WITH_MOCKS == 1 */

static struct {
    int power_set_calls;
    void *power_ctx;
    HAP_Power_request_type power_type;
    boolean power_up_seen;
    uint32_t dcvs_latency_seen;

    int query_cap_calls;
    compute_res_capability_id query_cap_id;

    int init_v2_calls;
    compute_res_attr_t *init_v2_attr;
    unsigned int init_v2_size;
    unsigned int init_v2_version;
    int init_v2_return;

    int init_v1_calls;
    compute_res_attr_t *init_v1_attr;
    int init_v1_return;

    int set_vtcm_calls;
    compute_res_attr_t *set_vtcm_attr;
    unsigned int set_vtcm_size;
    unsigned char set_vtcm_single_page;

    int set_hmx_calls;
    compute_res_attr_t *set_hmx_attr;
    unsigned char set_hmx_param;

    int acquire_calls;
    compute_res_attr_t *acquire_attr;
    unsigned int acquire_timeout;

    int get_vtcm_calls;
    compute_res_attr_t *get_vtcm_attr;

    int release_calls;
    unsigned int release_ctx;

    int lock4_calls;
    unsigned int lock4_ctx;
    unsigned int lock4_timeout;

    int unlock4_calls;
    unsigned int unlock4_ctx;
    unsigned int *unlock4_busy;

    int lock3_calls;
    unsigned int lock3_ctx;
    compute_res_hmx_type_t lock3_type;
    unsigned int lock3_timeout;

    int unlock3_calls;
    unsigned int unlock3_ctx;
    compute_res_hmx_type_t unlock3_type;
    compute_res_hmx_mutex_t *unlock3_mutex;

    int lock_legacy_calls;
    unsigned int lock_legacy_ctx;

    int unlock_legacy_calls;
    unsigned int unlock_legacy_ctx;
} g_mock;

static unsigned int g_mock_hmx_busy_word = 0U;
static unsigned char g_mock_vtcm_buf[64];
static int g_mock_mutex_state = 0;

static void mock_mutex_lock(void *m)
{
    int *p = (int *)m;
    *p += 1;
}

static void mock_mutex_unlock(void *m)
{
    int *p = (int *)m;
    *p -= 1;
}

int HAP_power_set(void *context, HAP_power_request_t *request)
{
    g_mock.power_set_calls++;
    g_mock.power_ctx = context;
    g_mock.power_type = request->type;
    if (request->type == HAP_power_set_HVX) {
        g_mock.power_up_seen = request->hvx.power_up;
    } else if (request->type == HAP_power_set_HMX) {
        g_mock.power_up_seen = request->hmx.power_up;
    } else if (request->type == HAP_power_set_DCVS_v3) {
        g_mock.dcvs_latency_seen = request->dcvs_v3.latency;
    }
    return AEE_SUCCESS;
}

int crm_query_capability(compute_res_capability_id capability_id, unsigned int *capability)
{
    g_mock.query_cap_calls++;
    g_mock.query_cap_id = capability_id;
    if (capability) {
        *capability = HAP_COMPUTE_RES_AUTONOMOUS_PREEMPTION | HAP_COMPUTE_RES_HMX_LOCK4;
    }
    return AEE_SUCCESS;
}

int compute_resource_attr_init_v2(compute_res_attr_t *attr, unsigned int size, unsigned int version)
{
    g_mock.init_v2_calls++;
    g_mock.init_v2_attr = attr;
    g_mock.init_v2_size = size;
    g_mock.init_v2_version = version;
    return g_mock.init_v2_return;
}

int compute_resource_attr_init(compute_res_attr_t *attr)
{
    g_mock.init_v1_calls++;
    g_mock.init_v1_attr = attr;
    return g_mock.init_v1_return;
}

int compute_resource_attr_set_vtcm_param(compute_res_attr_t *attr,
                                         unsigned int vtcm_size,
                                         unsigned char single_page_flag)
{
    g_mock.set_vtcm_calls++;
    g_mock.set_vtcm_attr = attr;
    g_mock.set_vtcm_size = vtcm_size;
    g_mock.set_vtcm_single_page = single_page_flag;
    return 101;
}

int compute_resource_attr_set_hmx_param(compute_res_attr_t *attr, unsigned char hmx_param)
{
    g_mock.set_hmx_calls++;
    g_mock.set_hmx_attr = attr;
    g_mock.set_hmx_param = hmx_param;
    return 102;
}

unsigned int compute_resource_acquire(compute_res_attr_t *attr, unsigned int timeout)
{
    g_mock.acquire_calls++;
    g_mock.acquire_attr = attr;
    g_mock.acquire_timeout = timeout;
    return 0xCAFE1234U;
}

void *compute_resource_attr_get_vtcm_ptr(compute_res_attr_t *attr)
{
    g_mock.get_vtcm_calls++;
    g_mock.get_vtcm_attr = attr;
    return (void *)g_mock_vtcm_buf;
}

int compute_resource_release(unsigned int context_id)
{
    g_mock.release_calls++;
    g_mock.release_ctx = context_id;
    return 103;
}

int crm_hmx_lock4(unsigned int context_id, unsigned int **hmx_busy, unsigned int timeout)
{
    g_mock.lock4_calls++;
    g_mock.lock4_ctx = context_id;
    g_mock.lock4_timeout = timeout;
    if (hmx_busy) {
        *hmx_busy = &g_mock_hmx_busy_word;
    }
    return 104;
}

int crm_hmx_unlock4(unsigned int context_id, unsigned int *hmx_busy)
{
    g_mock.unlock4_calls++;
    g_mock.unlock4_ctx = context_id;
    g_mock.unlock4_busy = hmx_busy;
    return 105;
}

int crm_hmx_lock3(unsigned int context_id,
                  compute_res_hmx_type_t type,
                  compute_res_hmx_mutex_t *hmx_mutex,
                  unsigned int timeout)
{
    g_mock.lock3_calls++;
    g_mock.lock3_ctx = context_id;
    g_mock.lock3_type = type;
    g_mock.lock3_timeout = timeout;
    if (hmx_mutex) {
        hmx_mutex->mutex = &g_mock_mutex_state;
        hmx_mutex->lock = mock_mutex_lock;
        hmx_mutex->unlock = mock_mutex_unlock;
    }
    return 106;
}

int crm_hmx_unlock3(unsigned int context_id,
                    compute_res_hmx_type_t type,
                    compute_res_hmx_mutex_t *hmx_mutex)
{
    g_mock.unlock3_calls++;
    g_mock.unlock3_ctx = context_id;
    g_mock.unlock3_type = type;
    g_mock.unlock3_mutex = hmx_mutex;
    return 107;
}

int compute_resource_hmx_lock(unsigned int context_id)
{
    g_mock.lock_legacy_calls++;
    g_mock.lock_legacy_ctx = context_id;
    return 108;
}

int compute_resource_hmx_unlock(unsigned int context_id)
{
    g_mock.unlock_legacy_calls++;
    g_mock.unlock_legacy_ctx = context_id;
    return 109;
}

static void test_weak_symbols_present_and_forwarding(void)
{
    compute_res_attr_t attr;
    compute_res_hmx_mutex_t mtx;
    unsigned int cap = 0U;
    unsigned int *busy = NULL;
    unsigned int ctx = 0U;
    int pstate = 0;
    HAP_power_request_t req;

    memset(&g_mock, 0, sizeof(g_mock));
    memset(&attr, 0, sizeof(attr));
    memset(&mtx, 0, sizeof(mtx));

    /* 1. query_capability */
    EXPECT_EQ_INT(HAP_compute_res_query_capability(HAP_COMPUTE_RES_PREEMPTION_CAPABILITY, &cap),
                  AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.query_cap_calls, 1);
    EXPECT_EQ_INT((int)g_mock.query_cap_id, (int)HAP_COMPUTE_RES_PREEMPTION_CAPABILITY);
    EXPECT_EQ_UINT(cap, HAP_COMPUTE_RES_AUTONOMOUS_PREEMPTION | HAP_COMPUTE_RES_HMX_LOCK4);

    /* 2a. attr_init: v2 succeeds -> must pass (attr, 160, 0x0300) and NOT call v1 */
    g_mock.init_v2_return = AEE_SUCCESS;
    g_mock.init_v1_return = 777;
    EXPECT_EQ_INT(HAP_compute_res_attr_init(&attr), AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.init_v2_calls, 1);
    EXPECT_EQ_PTR(g_mock.init_v2_attr, &attr);
    EXPECT_EQ_UINT(g_mock.init_v2_size, 160U);
    EXPECT_EQ_UINT(g_mock.init_v2_version, 0x0300U);
    EXPECT_EQ_INT(g_mock.init_v1_calls, 0);

    /* 2b. attr_init: v2 returns non-zero -> must fall back to v1(attr) */
    g_mock.init_v2_return = HAP_COMPUTE_RES_NOT_SUPPORTED;
    g_mock.init_v1_return = 55;
    EXPECT_EQ_INT(HAP_compute_res_attr_init(&attr), 55);
    EXPECT_EQ_INT(g_mock.init_v2_calls, 2);
    EXPECT_EQ_PTR(g_mock.init_v2_attr, &attr);
    EXPECT_EQ_UINT(g_mock.init_v2_size, 160U);
    EXPECT_EQ_UINT(g_mock.init_v2_version, 0x0300U);
    EXPECT_EQ_INT(g_mock.init_v1_calls, 1);
    EXPECT_EQ_PTR(g_mock.init_v1_attr, &attr);

    /* 3. set_vtcm_param */
    EXPECT_EQ_INT(HAP_compute_res_attr_set_vtcm_param(&attr, 8U * 1024U * 1024U, 1U), 101);
    EXPECT_EQ_INT(g_mock.set_vtcm_calls, 1);
    EXPECT_EQ_PTR(g_mock.set_vtcm_attr, &attr);
    EXPECT_EQ_UINT(g_mock.set_vtcm_size, 8U * 1024U * 1024U);
    EXPECT_EQ_UINT(g_mock.set_vtcm_single_page, 1U);

    /* 4. set_hmx_param */
    EXPECT_EQ_INT(HAP_compute_res_attr_set_hmx_param(&attr, 1U), 102);
    EXPECT_EQ_INT(g_mock.set_hmx_calls, 1);
    EXPECT_EQ_PTR(g_mock.set_hmx_attr, &attr);
    EXPECT_EQ_UINT(g_mock.set_hmx_param, 1U);

    /* 5. acquire */
    ctx = HAP_compute_res_acquire(&attr, 100000U);
    EXPECT_EQ_UINT(ctx, 0xCAFE1234U);
    EXPECT_EQ_INT(g_mock.acquire_calls, 1);
    EXPECT_EQ_PTR(g_mock.acquire_attr, &attr);
    EXPECT_EQ_UINT(g_mock.acquire_timeout, 100000U);

    /* 6. attr_get_vtcm_ptr */
    EXPECT_EQ_PTR(HAP_compute_res_attr_get_vtcm_ptr(&attr), g_mock_vtcm_buf);
    EXPECT_EQ_INT(g_mock.get_vtcm_calls, 1);
    EXPECT_EQ_PTR(g_mock.get_vtcm_attr, &attr);

    /* 7. release */
    EXPECT_EQ_INT(HAP_compute_res_release(ctx), 103);
    EXPECT_EQ_INT(g_mock.release_calls, 1);
    EXPECT_EQ_UINT(g_mock.release_ctx, ctx);

    /* 8. hmx_lock4 / hmx_unlock4 */
    EXPECT_EQ_INT(HAP_compute_res_hmx_lock4(ctx, &busy, 250000U), 104);
    EXPECT_EQ_INT(g_mock.lock4_calls, 1);
    EXPECT_EQ_UINT(g_mock.lock4_ctx, ctx);
    EXPECT_EQ_UINT(g_mock.lock4_timeout, 250000U);
    EXPECT_EQ_PTR(busy, &g_mock_hmx_busy_word);

    EXPECT_EQ_INT(HAP_compute_res_hmx_unlock4(ctx, busy), 105);
    EXPECT_EQ_INT(g_mock.unlock4_calls, 1);
    EXPECT_EQ_UINT(g_mock.unlock4_ctx, ctx);
    EXPECT_EQ_PTR(g_mock.unlock4_busy, &g_mock_hmx_busy_word);

    /* 9. hmx_lock3 / hmx_unlock3 */
    EXPECT_EQ_INT(HAP_compute_res_hmx_lock3(ctx, HAP_COMPUTE_RES_HMX_NON_SHARED, &mtx, 300000U),
                  106);
    EXPECT_EQ_INT(g_mock.lock3_calls, 1);
    EXPECT_EQ_UINT(g_mock.lock3_ctx, ctx);
    EXPECT_EQ_INT((int)g_mock.lock3_type, (int)HAP_COMPUTE_RES_HMX_NON_SHARED);
    EXPECT_EQ_UINT(g_mock.lock3_timeout, 300000U);
    EXPECT_EQ_PTR(mtx.mutex, &g_mock_mutex_state);
    EXPECT_TRUE(mtx.lock != NULL && mtx.unlock != NULL);
    mtx.lock(mtx.mutex);
    EXPECT_EQ_INT(g_mock_mutex_state, 1);
    mtx.unlock(mtx.mutex);
    EXPECT_EQ_INT(g_mock_mutex_state, 0);

    EXPECT_EQ_INT(HAP_compute_res_hmx_unlock3(ctx, HAP_COMPUTE_RES_HMX_SHARED, &mtx), 107);
    EXPECT_EQ_INT(g_mock.unlock3_calls, 1);
    EXPECT_EQ_UINT(g_mock.unlock3_ctx, ctx);
    EXPECT_EQ_INT((int)g_mock.unlock3_type, (int)HAP_COMPUTE_RES_HMX_SHARED);
    EXPECT_EQ_PTR(g_mock.unlock3_mutex, &mtx);

    /* 10. legacy hmx_lock / hmx_unlock */
    EXPECT_EQ_INT(HAP_compute_res_hmx_lock(ctx), 108);
    EXPECT_EQ_INT(g_mock.lock_legacy_calls, 1);
    EXPECT_EQ_UINT(g_mock.lock_legacy_ctx, ctx);

    EXPECT_EQ_INT(HAP_compute_res_hmx_unlock(ctx), 109);
    EXPECT_EQ_INT(g_mock.unlock_legacy_calls, 1);
    EXPECT_EQ_UINT(g_mock.unlock_legacy_ctx, ctx);

    /* 11. HAP_power_set with DCVS_v3, HVX, HMX */
    memset(&req, 0, sizeof(req));
    req.type = HAP_power_set_DCVS_v3;
    req.dcvs_v3.latency = 100U;
    EXPECT_EQ_INT(HAP_power_set(&pstate, &req), AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.power_set_calls, 1);
    EXPECT_EQ_PTR(g_mock.power_ctx, &pstate);
    EXPECT_EQ_INT((int)g_mock.power_type, (int)HAP_power_set_DCVS_v3);
    EXPECT_EQ_UINT(g_mock.dcvs_latency_seen, 100U);

    memset(&req, 0, sizeof(req));
    req.type = HAP_power_set_HVX;
    req.hvx.power_up = TRUE;
    EXPECT_EQ_INT(HAP_power_set(&pstate, &req), AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.power_set_calls, 2);
    EXPECT_EQ_INT((int)g_mock.power_type, (int)HAP_power_set_HVX);
    EXPECT_EQ_UINT(g_mock.power_up_seen, TRUE);

    memset(&req, 0, sizeof(req));
    req.type = HAP_power_set_HMX;
    req.hmx.power_up = TRUE;
    EXPECT_EQ_INT(HAP_power_set(&pstate, &req), AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.power_set_calls, 3);
    EXPECT_EQ_INT((int)g_mock.power_type, (int)HAP_power_set_HMX);
    EXPECT_EQ_UINT(g_mock.power_up_seen, TRUE);
}

#endif /* TF_HAP_TEST_WITH_MOCKS */

int main(void)
{
    test_power_request_wire_bytes();
#if !TF_HAP_TEST_WITH_MOCKS
    test_weak_symbols_absent();
    if (g_failures == 0) {
        printf("PASS test_hap_abi (weak-missing mode, -fshort-enums ABI checks)\n");
    }
#else
    test_weak_symbols_present_and_forwarding();
    if (g_failures == 0) {
        printf("PASS test_hap_abi (weak-present mock mode, -fshort-enums ABI checks)\n");
    }
#endif
    return g_failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

#endif /* defined(__hexagon__) */
