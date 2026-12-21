/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Clean-room provenance: hand-written FastRPC skeleton dispatcher authored
 * from scratch from:
 *   - public BSD-3-Clause quic/fastrpc inc/remote.h
 *     (commit cee3789f0dad7238908acf3c6fded7d17a71ba6a)
 *   - hilather/tritspeed-android engine/vulkan_m1/vk_hmx_bridge.c and
 *     engine/vulkan_m1/hmx/hmx_prefill.{idl,dsp.c}
 *     (commit f58a82f343a9852f36273d9c146f73b34f8a01fe)
 */

#include "hmx_prefill.h"
#include "fastrpc_dispatch.h"

FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(unsigned short) == 2u, "unsigned short must be 16-bit");
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(unsigned char) == 1u, "unsigned char must be 8-bit");
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(int) == 4u, "int must be 32-bit");

static int dispatch_open_session(uint32_t sc, remote_arg *pra)
{
    /*
     * Scalar validation happens before dereferencing pra so the FastRPC
     * loader's _modver=1.0 probe (sc = 0, pra = NULL) safely returns
     * AEE_EBADPARM.
     */
    if (!fastrpc_check_scalars(sc, 0u, 1u, 0u, 0u)) {
        return AEE_EBADPARM;
    }
    if (pra == NULL || !fastrpc_check_buf(&pra[0], 4u)) {
        return AEE_EBADPARM;
    }

    int lock_api_used = 0;
    int rc = hmx_prefill_open_session(&lock_api_used);
    if (rc == AEE_SUCCESS) {
        fastrpc_store_i32_le(pra[0].buf.pv, 0u, (int32_t)lock_api_used);
    }
    return rc;
}

static int dispatch_gemm_q4(uint32_t sc, remote_arg *pra)
{
    if (!fastrpc_check_scalars(sc, 3u, 1u, 0u, 0u)) {
        return AEE_EBADPARM;
    }
    if (pra == NULL || !fastrpc_check_buf(&pra[0], 24u)) {
        return AEE_EBADPARM;
    }

    const void *prim_in = pra[0].buf.pv;
    uint32_t a_len = fastrpc_load_u32_le(prim_in, 0u);
    uint32_t b_len = fastrpc_load_u32_le(prim_in, 4u);
    uint32_t c_len = fastrpc_load_u32_le(prim_in, 8u);
    int32_t m = fastrpc_load_i32_le(prim_in, 12u);
    int32_t k = fastrpc_load_i32_le(prim_in, 16u);
    int32_t n = fastrpc_load_i32_le(prim_in, 20u);

    if (!fastrpc_check_seq(&pra[1], a_len, sizeof(unsigned short), sizeof(unsigned short))) {
        return AEE_EBADPARM;
    }
    if (!fastrpc_check_seq(&pra[2], b_len, sizeof(unsigned char), 1u)) {
        return AEE_EBADPARM;
    }
    if (!fastrpc_check_seq(&pra[3], c_len, sizeof(unsigned short), sizeof(unsigned short))) {
        return AEE_EBADPARM;
    }

    const unsigned short *a_fp16 = (a_len > 0u) ? (const unsigned short *)pra[1].buf.pv : NULL;
    const unsigned char *b_q4 = (b_len > 0u) ? (const unsigned char *)pra[2].buf.pv : NULL;
    unsigned short *c_fp16 = (c_len > 0u) ? (unsigned short *)pra[3].buf.pv : NULL;

    return hmx_prefill_gemm_q4(
        a_fp16, (int)a_len,
        b_q4, (int)b_len,
        c_fp16, (int)c_len,
        (int)m, (int)k, (int)n);
}

static int dispatch_close_session(uint32_t sc, remote_arg *pra)
{
    (void)pra;
    if (!fastrpc_check_scalars(sc, 0u, 0u, 0u, 0u)) {
        return AEE_EBADPARM;
    }
    return hmx_prefill_close_session();
}

__attribute__((visibility("default")))
int hmx_prefill_skel_invoke(uint32_t _sc, remote_arg *_pra)
{
    switch (REMOTE_SCALARS_METHOD(_sc)) {
        case HMX_PREFILL_METHOD_OPEN_SESSION:
            return dispatch_open_session(_sc, _pra);
        case HMX_PREFILL_METHOD_GEMM_Q4:
            return dispatch_gemm_q4(_sc, _pra);
        case HMX_PREFILL_METHOD_CLOSE_SESSION:
            return dispatch_close_session(_sc, _pra);
        default:
            return AEE_EUNSUPPORTED;
    }
}

#if defined(NPU_KIT_EXPORT_QAIC_VERSION) && NPU_KIT_EXPORT_QAIC_VERSION
#ifndef NPU_KIT_QAIC_VERSION
#define NPU_KIT_QAIC_VERSION 0U
#endif
__attribute__((visibility("default")))
uint32_t hmx_prefill_skel_invoke_qaic_version = (uint32_t)(NPU_KIT_QAIC_VERSION);
#endif
