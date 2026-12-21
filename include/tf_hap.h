/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Clean-room Hexagon Application Processor (HAP) power and compute-resource
 * ABI declarations for Qualcomm Hexagon DSP/cDSP targets.
 *
 * Clean-room provenance:
 *   Authored from scratch using only public unauthenticated sources:
 *   - Public Qualcomm Hexagon SDK 6.7.0 documentation (published Dec 02, 2026):
 *       https://docs.qualcomm.com/doc/80-77512-1/
 *       (HAP_power.h and HAP_compute_res.h API references)
 *   - Upstream LLVM Hexagon target ABI specification (ILP32, -fshort-enums)
 *   - BSD-3-Clause quic/fastrpc AEEStdDef.h / AEEStdErr.h in include/fastrpc/
 */

#ifndef TF_HAP_H
#define TF_HAP_H

#include <stddef.h>
#include <stdint.h>

#include "AEEStdDef.h"
#include "AEEStdErr.h"

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Compile-time assertion helper
 * ------------------------------------------------------------------------- */
#if defined(__cplusplus)
#define TF_HAP_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#elif defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
#define TF_HAP_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#else
#define TF_HAP_STATIC_ASSERT_CAT_(a, b) a##b
#define TF_HAP_STATIC_ASSERT_CAT(a, b) TF_HAP_STATIC_ASSERT_CAT_(a, b)
#define TF_HAP_STATIC_ASSERT(cond, msg) \
    typedef char TF_HAP_STATIC_ASSERT_CAT(tf_hap_static_assert_, __LINE__)[(cond) ? 1 : -1]
#endif

/* -------------------------------------------------------------------------
 * Symbol import attributes for DSP runtime symbols
 * ------------------------------------------------------------------------- */
#if defined(__GNUC__) || defined(__clang__)
#define TF_HAP_IMPORT      __attribute__((visibility("default")))
#define TF_HAP_WEAK_IMPORT __attribute__((weak, visibility("default")))
#else
#define TF_HAP_IMPORT
#define TF_HAP_WEAK_IMPORT
#endif

/* -------------------------------------------------------------------------
 * Basic HAP compatibility scalar types (not defined in quic/fastrpc AEEStdDef.h)
 * ------------------------------------------------------------------------- */
#ifndef _BOOLEAN_DEFINED
typedef unsigned char boolean;
#define _BOOLEAN_DEFINED
#endif

#ifndef TRUE
#define TRUE 1
#endif

#ifndef FALSE
#define FALSE 0
#endif

#ifndef _UINT32_DEFINED
typedef uint32_t uint32;
#define _UINT32_DEFINED
#endif

#ifndef _UINT64_DEFINED
typedef uint64_t uint64;
#define _UINT64_DEFINED
#endif

/* =========================================================================
 * HAP Power API subset (HAP_power.h)
 * ========================================================================= */

typedef enum {
    HAP_power_set_mips_bw = 1,
    HAP_power_set_HVX = 2,
    HAP_power_set_apptype = 3,
    HAP_power_set_linelock = 4,
    HAP_power_set_DCVS = 5,
    HAP_power_set_linelock_nothrottle = 6,
    HAP_power_set_DCVS_v2 = 7,
    HAP_power_set_vapss = 8,
    HAP_power_set_vapss_v2 = 9,
    HAP_power_set_dcvs_v2_update = 10,
    HAP_power_set_streamer = 11,
    HAP_power_set_DCVS_v3 = 12,
    HAP_power_set_HMX = 13,
    HAP_power_set_HMX_v2 = 14,
    HAP_power_set_CENG_bus = 15,
    HAP_power_set_dd_dcvs = 16
} HAP_Power_request_type;

typedef enum {
    HAP_DCVS_V2_ADJUST_UP_DOWN = 0x1,
    HAP_DCVS_V2_ADJUST_ONLY_UP = 0x2,
    HAP_DCVS_V2_POWER_SAVER_MODE = 0x4,
    HAP_DCVS_V2_POWER_SAVER_AGGRESSIVE_MODE = 0x8,
    HAP_DCVS_V2_PERFORMANCE_MODE = 0x10,
    HAP_DCVS_V2_DUTY_CYCLE_MODE = 0x20
} HAP_power_dcvs_v2_payload_option;

typedef enum {
    HAP_DCVS_VCORNER_DISABLE = 0,
    HAP_DCVS_VCORNER_SVS2 = 1,
    HAP_DCVS_VCORNER_SVS = 2,
    HAP_DCVS_VCORNER_SVS_PLUS = 3,
    HAP_DCVS_VCORNER_NOM = 4,
    HAP_DCVS_VCORNER_NOM_PLUS = 5,
    HAP_DCVS_VCORNER_TURBO = 6,
    HAP_DCVS_VCORNER_TURBO_PLUS = 7,
    HAP_DCVS_VCORNER_TURBO_L2 = 8,
    HAP_DCVS_VCORNER_TURBO_L3 = 9,
    HAP_DCVS_VCORNER_TURBO_L4 = 10,
    HAP_DCVS_VCORNER_TURBO_L5 = 11,
    HAP_DCVS_VCORNER_MAX = 255
} HAP_dcvs_voltage_corner_t;

typedef struct {
    HAP_dcvs_voltage_corner_t target_corner;
    HAP_dcvs_voltage_corner_t min_corner;
    HAP_dcvs_voltage_corner_t max_corner;
    uint32_t param1;
    uint32_t param2;
    uint32_t param3;
} HAP_dcvs_params_t;

typedef HAP_dcvs_params_t HAP_core_params_t;
typedef HAP_dcvs_params_t HAP_bus_params_t;

typedef struct {
    uint32_t param1;
    uint32_t param2;
    uint32_t param3;
    uint32_t param4;
    uint32_t param5;
    uint32_t param6;
} HAP_dcvs_v3_params_t;

typedef struct {
    boolean set_dcvs_enable;
    boolean dcvs_enable;
    HAP_power_dcvs_v2_payload_option dcvs_option;
    boolean set_latency;
    uint32_t latency;
    boolean set_core_params;
    HAP_core_params_t core_params;
    boolean set_bus_params;
    HAP_bus_params_t bus_params;
    boolean set_dcvs_v3_params;
    HAP_dcvs_v3_params_t dcvs_v3_params;
    boolean set_sleep_disable;
    unsigned char sleep_disable;
} HAP_power_dcvs_v3_payload;

typedef struct {
    boolean power_up;
} HAP_power_hvx_payload;

typedef struct {
    boolean power_up;
} HAP_power_hmx_payload;

typedef struct {
    HAP_Power_request_type type;
    union {
        HAP_power_hvx_payload hvx;
        HAP_power_dcvs_v3_payload dcvs_v3;
        HAP_power_hmx_payload hmx;
        uint64_t _abi_pad[14]; /* matches 112-byte 8-byte-aligned union size/alignment */
    };
} HAP_power_request_t;

extern int HAP_power_set(void *context, HAP_power_request_t *request) TF_HAP_IMPORT;

/* =========================================================================
 * HAP Compute Resource Manager API subset (HAP_compute_res.h)
 * ========================================================================= */

#define HAP_COMPUTE_RES_API_VERSION                       0x0300U
#define HAP_COMPUTE_RES_NOT_SUPPORTED                     ((int)0x80000404U)

#define HAP_COMPUTE_RES_COOPERATIVE_PREEMPTION            1U
#define HAP_COMPUTE_RES_AUTONOMOUS_PREEMPTION             2U
#define HAP_COMPUTE_RES_THREADS_FOR_AUTONOMOUS_PREEMPTION 4U
#define HAP_COMPUTE_RES_AUTONOMOUS_DEFERRED_PREEMPTION    8U
#define HAP_COMPUTE_RES_HMX_LOCK4                         16U

typedef enum {
    HAP_COMPUTE_RES_PREEMPTION_CAPABILITY = 1,
    HAP_COMPUTE_RES_MULTICAST_CAPABILITY = 2
} compute_res_capability_id;

typedef enum {
    HAP_COMPUTE_RES_HMX_NON_SHARED = 0,
    HAP_COMPUTE_RES_HMX_SHARED = 1
} compute_res_hmx_type_t;

typedef struct {
    unsigned long long attributes[20];
} compute_res_attr_t;

typedef struct {
    void *mutex;
    void (*lock)(void *mutex);
    void (*unlock)(void *mutex);
} compute_res_hmx_mutex_t;

/*
 * Hexagon ABI guard: Hexagon uses -fshort-enums by default. Fail immediately
 * if a build ever passes -fno-short-enums, which would silently misalign
 * HAP_core_params_t, HAP_power_dcvs_v3_payload, and HAP_power_request_t.
 */
#if defined(__hexagon__)
TF_HAP_STATIC_ASSERT(sizeof(HAP_Power_request_type) == 1U,
                     "Hexagon ABI requires -fshort-enums (HAP_Power_request_type must be 1 byte)");
TF_HAP_STATIC_ASSERT(sizeof(HAP_power_dcvs_v2_payload_option) == 1U,
                     "Hexagon ABI requires -fshort-enums (HAP_power_dcvs_v2_payload_option must be 1 byte)");
TF_HAP_STATIC_ASSERT(sizeof(HAP_dcvs_voltage_corner_t) == 1U,
                     "Hexagon ABI requires -fshort-enums (HAP_dcvs_voltage_corner_t must be 1 byte)");
TF_HAP_STATIC_ASSERT(sizeof(HAP_power_request_t) == 120U,
                     "HAP_power_request_t must be 120 bytes on Hexagon");
TF_HAP_STATIC_ASSERT(sizeof(compute_res_attr_t) == 160U,
                     "compute_res_attr_t must be 160 bytes");
TF_HAP_STATIC_ASSERT(sizeof(compute_res_hmx_mutex_t) == 12U,
                     "compute_res_hmx_mutex_t must be 12 bytes on ILP32 Hexagon");
#endif

/* Weak external DSP runtime symbols (resolved at load time by the cDSP image) */
extern int crm_query_capability(compute_res_capability_id capability_id,
                                unsigned int *capability) TF_HAP_WEAK_IMPORT;
extern int compute_resource_attr_init_v2(compute_res_attr_t *attr,
                                         unsigned int size,
                                         unsigned int version) TF_HAP_WEAK_IMPORT;
extern int compute_resource_attr_init(compute_res_attr_t *attr) TF_HAP_WEAK_IMPORT;
extern int compute_resource_attr_set_vtcm_param(compute_res_attr_t *attr,
                                                unsigned int vtcm_size,
                                                unsigned char single_page_flag) TF_HAP_WEAK_IMPORT;
extern int compute_resource_attr_set_hmx_param(compute_res_attr_t *attr,
                                               unsigned char hmx_param) TF_HAP_WEAK_IMPORT;
extern unsigned int compute_resource_acquire(compute_res_attr_t *attr,
                                             unsigned int timeout) TF_HAP_WEAK_IMPORT;
extern void *compute_resource_attr_get_vtcm_ptr(compute_res_attr_t *attr) TF_HAP_WEAK_IMPORT;
extern int compute_resource_release(unsigned int context_id) TF_HAP_WEAK_IMPORT;
extern int crm_hmx_lock4(unsigned int context_id,
                         unsigned int **hmx_busy,
                         unsigned int timeout) TF_HAP_WEAK_IMPORT;
extern int crm_hmx_unlock4(unsigned int context_id,
                           unsigned int *hmx_busy) TF_HAP_WEAK_IMPORT;
extern int crm_hmx_lock3(unsigned int context_id,
                         compute_res_hmx_type_t type,
                         compute_res_hmx_mutex_t *hmx_mutex,
                         unsigned int timeout) TF_HAP_WEAK_IMPORT;
extern int crm_hmx_unlock3(unsigned int context_id,
                           compute_res_hmx_type_t type,
                           compute_res_hmx_mutex_t *hmx_mutex) TF_HAP_WEAK_IMPORT;
extern int compute_resource_hmx_lock(unsigned int context_id) TF_HAP_WEAK_IMPORT;
extern int compute_resource_hmx_unlock(unsigned int context_id) TF_HAP_WEAK_IMPORT;

/* Static inline HAP compute-resource dispatch wrappers */

static inline int HAP_compute_res_query_capability(compute_res_capability_id capability_id,
                                                   unsigned int *capability)
{
    if (crm_query_capability) {
        return crm_query_capability(capability_id, capability);
    }
    return HAP_COMPUTE_RES_NOT_SUPPORTED;
}

static inline int HAP_compute_res_attr_init(compute_res_attr_t *attr)
{
    int res = HAP_COMPUTE_RES_NOT_SUPPORTED;
    if (compute_resource_attr_init_v2) {
        res = compute_resource_attr_init_v2(attr,
                                            (unsigned int)sizeof(compute_res_attr_t),
                                            HAP_COMPUTE_RES_API_VERSION);
        if (res == 0) {
            return 0;
        }
    }
    if (compute_resource_attr_init) {
        return compute_resource_attr_init(attr);
    }
    return res;
}

static inline int HAP_compute_res_attr_set_vtcm_param(compute_res_attr_t *attr,
                                                      unsigned int vtcm_size,
                                                      unsigned char single_page_flag)
{
    if (compute_resource_attr_set_vtcm_param) {
        return compute_resource_attr_set_vtcm_param(attr, vtcm_size, single_page_flag);
    }
    return HAP_COMPUTE_RES_NOT_SUPPORTED;
}

static inline int HAP_compute_res_attr_set_hmx_param(compute_res_attr_t *attr,
                                                     unsigned char hmx_param)
{
    if (compute_resource_attr_set_hmx_param) {
        return compute_resource_attr_set_hmx_param(attr, hmx_param);
    }
    return HAP_COMPUTE_RES_NOT_SUPPORTED;
}

static inline unsigned int HAP_compute_res_acquire(compute_res_attr_t *attr,
                                                   unsigned int timeout)
{
    if (compute_resource_acquire) {
        return compute_resource_acquire(attr, timeout);
    }
    return 0U;
}

static inline void *HAP_compute_res_attr_get_vtcm_ptr(compute_res_attr_t *attr)
{
    if (compute_resource_attr_get_vtcm_ptr) {
        return compute_resource_attr_get_vtcm_ptr(attr);
    }
    return NULL;
}

static inline int HAP_compute_res_release(unsigned int context_id)
{
    if (compute_resource_release) {
        return compute_resource_release(context_id);
    }
    return HAP_COMPUTE_RES_NOT_SUPPORTED;
}

static inline int HAP_compute_res_hmx_lock4(unsigned int context_id,
                                            unsigned int **hmx_busy,
                                            unsigned int timeout)
{
    if (crm_hmx_lock4) {
        return crm_hmx_lock4(context_id, hmx_busy, timeout);
    }
    return HAP_COMPUTE_RES_NOT_SUPPORTED;
}

static inline int HAP_compute_res_hmx_unlock4(unsigned int context_id,
                                              unsigned int *hmx_busy)
{
    if (crm_hmx_unlock4) {
        return crm_hmx_unlock4(context_id, hmx_busy);
    }
    return HAP_COMPUTE_RES_NOT_SUPPORTED;
}

static inline int HAP_compute_res_hmx_lock3(unsigned int context_id,
                                            compute_res_hmx_type_t type,
                                            compute_res_hmx_mutex_t *hmx_mutex,
                                            unsigned int timeout)
{
    if (crm_hmx_lock3) {
        return crm_hmx_lock3(context_id, type, hmx_mutex, timeout);
    }
    return HAP_COMPUTE_RES_NOT_SUPPORTED;
}

static inline int HAP_compute_res_hmx_unlock3(unsigned int context_id,
                                              compute_res_hmx_type_t type,
                                              compute_res_hmx_mutex_t *hmx_mutex)
{
    if (crm_hmx_unlock3) {
        return crm_hmx_unlock3(context_id, type, hmx_mutex);
    }
    return HAP_COMPUTE_RES_NOT_SUPPORTED;
}

static inline int HAP_compute_res_hmx_lock(unsigned int context_id)
{
    if (compute_resource_hmx_lock) {
        return compute_resource_hmx_lock(context_id);
    }
    return HAP_COMPUTE_RES_NOT_SUPPORTED;
}

static inline int HAP_compute_res_hmx_unlock(unsigned int context_id)
{
    if (compute_resource_hmx_unlock) {
        return compute_resource_hmx_unlock(context_id);
    }
    return HAP_COMPUTE_RES_NOT_SUPPORTED;
}

#ifdef __cplusplus
}
#endif

#endif /* TF_HAP_H */
