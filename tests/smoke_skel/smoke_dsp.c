/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Minimal self-contained Hexagon v81 + HVX + HMX smoke kernel for verifying:
 *   1. HAP_power_set (DCVS v3 turbo + HVX + HMX power up)
 *   2. HAP_compute_res_* capability query, VTCM acquire, and HMX lock/unlock
 *   3. Single 32x32 FP16 HMX tile multiply in VTCM
 *
 * Provenance:
 * - HAP Power & Compute Resources: tf_hap.h (docs.qualcomm.com/doc/80-77512-1)
 * - HMX mnemonics: public Hexagon V81 HMX PRM (80-N2040-62) & upstream LLVM
 *   llvm/test/MC/Hexagon/HexagonTestWriter/v68_hmx.s (Apache-2.0)
 */

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <hexagon_types.h>
#include <hvx_hexagon_protos.h>

#include "tf_hap.h"
#include "smoke_skel.h"

#define SMOKE_VTCM_BYTES (2U * 1024U * 1024U)
#define SMOKE_TILE_ELMS  1024U
#define SMOKE_TILE_BYTES 2048U

typedef enum {
    SMOKE_LOCK_NONE = 0,
    SMOKE_LOCK_LEGACY = 1,
    SMOKE_LOCK_3 = 2,
    SMOKE_LOCK_4 = 3
} smoke_lock_kind_t;

static int g_pstate = 0;
static unsigned int g_ctx_id = 0;
static uint8_t *g_vtcm = NULL;
static unsigned int g_vtcm_size = 0;
static smoke_lock_kind_t g_lkind = SMOKE_LOCK_NONE;

static smoke_lock_kind_t smoke_pick_lock(void) {
    unsigned int cap = 0;
    if (HAP_compute_res_query_capability(HAP_COMPUTE_RES_PREEMPTION_CAPABILITY, &cap) != AEE_SUCCESS) {
        return SMOKE_LOCK_LEGACY;
    }
    if (cap & HAP_COMPUTE_RES_HMX_LOCK4) return SMOKE_LOCK_4;
    if (cap & HAP_COMPUTE_RES_AUTONOMOUS_PREEMPTION) return SMOKE_LOCK_3;
    return SMOKE_LOCK_LEGACY;
}

static void smoke_power_up(void) {
    {
        HAP_power_request_t req = {0};
        req.type = HAP_power_set_DCVS_v3;
        req.dcvs_v3.set_dcvs_enable = TRUE;
        req.dcvs_v3.dcvs_enable = TRUE;
        req.dcvs_v3.dcvs_option = HAP_DCVS_V2_PERFORMANCE_MODE;
        req.dcvs_v3.set_bus_params = TRUE;
        req.dcvs_v3.bus_params.min_corner = HAP_DCVS_VCORNER_DISABLE;
        req.dcvs_v3.bus_params.max_corner = HAP_DCVS_VCORNER_MAX;
        req.dcvs_v3.bus_params.target_corner = HAP_DCVS_VCORNER_MAX;
        req.dcvs_v3.set_core_params = TRUE;
        req.dcvs_v3.core_params.min_corner = HAP_DCVS_VCORNER_DISABLE;
        req.dcvs_v3.core_params.max_corner = HAP_DCVS_VCORNER_MAX;
        req.dcvs_v3.core_params.target_corner = HAP_DCVS_VCORNER_MAX;
        req.dcvs_v3.set_latency = TRUE;
        req.dcvs_v3.latency = 100U;
        (void)HAP_power_set((void *)&g_pstate, &req);
    }

    {
        HAP_power_request_t req = {0};
        req.type = HAP_power_set_HVX;
        req.hvx.power_up = TRUE;
        (void)HAP_power_set((void *)&g_pstate, &req);
    }

    {
        HAP_power_request_t req = {0};
        req.type = HAP_power_set_HMX;
        req.hmx.power_up = TRUE;
        (void)HAP_power_set((void *)&g_pstate, &req);
    }
}

int npu_smoke_open(int *lock_api_used, unsigned int *vtcm_bytes) {
    if (!lock_api_used || !vtcm_bytes) return AEE_EBADPARM;
    *lock_api_used = 0;
    *vtcm_bytes = 0U;

    if (g_ctx_id != 0U && g_vtcm != NULL) {
        *lock_api_used = (int)g_lkind;
        *vtcm_bytes = g_vtcm_size;
        return AEE_SUCCESS;
    }

    smoke_power_up();
    g_lkind = smoke_pick_lock();

    compute_res_attr_t attr;
    int rc = HAP_compute_res_attr_init(&attr);
    if (rc != AEE_SUCCESS) return rc;

    rc = HAP_compute_res_attr_set_vtcm_param(&attr, SMOKE_VTCM_BYTES, 1);
    if (rc != AEE_SUCCESS) {
        rc = HAP_compute_res_attr_set_vtcm_param(&attr, SMOKE_VTCM_BYTES, 0);
        if (rc != AEE_SUCCESS) return rc;
    }
    if (g_lkind == SMOKE_LOCK_LEGACY) {
        rc = HAP_compute_res_attr_set_hmx_param(&attr, 1);
        if (rc != AEE_SUCCESS) return rc;
    }

    g_ctx_id = HAP_compute_res_acquire(&attr, 100000U);
    if (g_ctx_id == 0U) return AEE_ERESOURCENOTFOUND;

    g_vtcm = (uint8_t *)HAP_compute_res_attr_get_vtcm_ptr(&attr);
    if (!g_vtcm) {
        HAP_compute_res_release(g_ctx_id);
        g_ctx_id = 0U;
        return AEE_ERESOURCENOTFOUND;
    }

    g_vtcm_size = SMOKE_VTCM_BYTES;
    *lock_api_used = (int)g_lkind;
    *vtcm_bytes = g_vtcm_size;
    return AEE_SUCCESS;
}

int npu_smoke_close(void) {
    if (g_ctx_id != 0U) {
        HAP_compute_res_release(g_ctx_id);
        g_ctx_id = 0U;
        g_vtcm = NULL;
        g_vtcm_size = 0U;
    }
    return AEE_SUCCESS;
}

int npu_smoke_hmx_tile(
    const unsigned short *act_tile, int act_len,
    const unsigned short *wgt_tile, int wgt_len,
    unsigned short *out_tile, int out_len
) {
    if (act_len < (int)SMOKE_TILE_ELMS ||
        wgt_len < (int)SMOKE_TILE_ELMS ||
        out_len < (int)SMOKE_TILE_ELMS) {
        return AEE_EBADPARM;
    }
    if (!act_tile || !wgt_tile || !out_tile) {
        return AEE_EBADPARM;
    }
    if (g_ctx_id == 0U || !g_vtcm) {
        int l = 0;
        unsigned int v = 0U;
        int orc = npu_smoke_open(&l, &v);
        if (orc != AEE_SUCCESS) return orc;
    }

    unsigned int *hmx_busy = NULL;
    compute_res_hmx_mutex_t hmx_mutex = {0};
    int rc = AEE_SUCCESS;
    int locked = 0;

    if (g_lkind == SMOKE_LOCK_4) {
        rc = HAP_compute_res_hmx_lock4(g_ctx_id, &hmx_busy, 100000U);
        if (rc == AEE_SUCCESS) {
            if (hmx_busy) {
                *(volatile unsigned int *)hmx_busy = 1U;
                __atomic_thread_fence(__ATOMIC_SEQ_CST);
                locked = 1;
            } else {
                HAP_compute_res_hmx_unlock4(g_ctx_id, NULL);
                return AEE_EFAILED;
            }
        }
    } else if (g_lkind == SMOKE_LOCK_3) {
        rc = HAP_compute_res_hmx_lock3(g_ctx_id, HAP_COMPUTE_RES_HMX_NON_SHARED, &hmx_mutex, 100000U);
        if (rc == AEE_SUCCESS) {
            if (hmx_mutex.lock) {
                hmx_mutex.lock(hmx_mutex.mutex);
                locked = 1;
            } else {
                HAP_compute_res_hmx_unlock3(g_ctx_id, HAP_COMPUTE_RES_HMX_NON_SHARED, &hmx_mutex);
                return AEE_EFAILED;
            }
        }
    } else {
        rc = HAP_compute_res_hmx_lock(g_ctx_id);
        if (rc == AEE_SUCCESS) locked = 1;
    }
    if (!locked) return rc != AEE_SUCCESS ? rc : AEE_EFAILED;

    uint8_t *vtcm_act    = g_vtcm + 0U;
    uint8_t *vtcm_wgt    = g_vtcm + 4096U;
    uint8_t *vtcm_out    = g_vtcm + 8192U;
    uint8_t *vtcm_scales = g_vtcm + 12288U;

    memcpy(vtcm_act, act_tile, SMOKE_TILE_BYTES);
    memcpy(vtcm_wgt, wgt_tile, SMOKE_TILE_BYTES);

    volatile HVX_Vector *ps = (volatile HVX_Vector *)vtcm_scales;
    ps[0] = Q6_V_vsplat_R(0x00003C00U); /* 1.0 fp16 scale, 0 bias */
    ps[1] = Q6_V_vzero();

    asm volatile("bias = mxmem2(%0)\n" :: "r"(vtcm_scales) : "memory");
    asm volatile("mxclracc.hf\n" ::: "memory");
    asm volatile(
        "{\n"
        "    activation.hf = mxmem(%1, %0):deep\n"
        "    weight.hf = mxmem(%2, %0)\n"
        "}\n"
        :: "r"(SMOKE_TILE_BYTES - 1U), "r"(vtcm_act), "r"(vtcm_wgt)
        : "memory"
    );
    asm volatile("mxmem(%0, %1):after.hf = acc\n" :: "r"(vtcm_out), "r"(0) : "memory");

    memcpy(out_tile, vtcm_out, SMOKE_TILE_BYTES);

    if (g_lkind == SMOKE_LOCK_4) {
        if (hmx_busy) {
            __atomic_thread_fence(__ATOMIC_SEQ_CST);
            *(volatile unsigned int *)hmx_busy = 0U;
        }
        HAP_compute_res_hmx_unlock4(g_ctx_id, hmx_busy);
    } else if (g_lkind == SMOKE_LOCK_3) {
        if (hmx_mutex.unlock) hmx_mutex.unlock(hmx_mutex.mutex);
        HAP_compute_res_hmx_unlock3(g_ctx_id, HAP_COMPUTE_RES_HMX_NON_SHARED, &hmx_mutex);
    } else {
        HAP_compute_res_hmx_unlock(g_ctx_id);
    }
    return AEE_SUCCESS;
}
