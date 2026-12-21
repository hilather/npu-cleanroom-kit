/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Clean-room provenance: hand-written FastRPC skeleton dispatcher authored
 * from scratch from:
 *   - public BSD-3-Clause quic/fastrpc inc/remote.h
 *     (commit cee3789f0dad7238908acf3c6fded7d17a71ba6a)
 *   - hilather/tritspeed-android engine/vulkan_m1/vk_hmx_bridge.c and
 *     engine/vulkan_m1/hmx/hmx_prefill.{idl,dsp.c}:
 *       * methods 0..2: origin/neon/npu-reserve-release
 *         (commit f58a82f343a9852f36273d9c146f73b34f8a01fe)
 *       * methods 3..4 (PR #25): origin/neon/npu-exact-opts
 *         (commit 965f50739a392b6d000309e213515f357f639570)
 *       * method 5 (PR #33): origin/neon/int8-experts-p2-hmx-int8
 *         (commit 0385e72c047bb21c6719c50e44e6f5b29f23ab13; remapped from
 *          standalone method 3 to combined method 5)
 */

#include "hmx_prefill.h"
#include "fastrpc_dispatch.h"

FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(unsigned short) == 2u, "unsigned short must be 16-bit");
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(unsigned char) == 1u, "unsigned char must be 8-bit");
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(int) == 4u, "int must be 32-bit");
FASTRPC_DISPATCH_STATIC_ASSERT(sizeof(float) == 4u, "float must be 32-bit");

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

static int dispatch_gemm_q4_bf16(uint32_t sc, remote_arg *pra)
{
    if (!fastrpc_check_scalars(sc, 3u, 1u, 0u, 0u)) {
        return AEE_EBADPARM;
    }
    if (pra == NULL || !fastrpc_check_buf(&pra[0], 36u)) {
        return AEE_EBADPARM;
    }

    const void *prim_in = pra[0].buf.pv;
    uint32_t a_len    = fastrpc_load_u32_le(prim_in, 0u);
    uint32_t b_len    = fastrpc_load_u32_le(prim_in, 4u);
    uint32_t c_len    = fastrpc_load_u32_le(prim_in, 8u);
    int32_t m         = fastrpc_load_i32_le(prim_in, 12u);
    int32_t k         = fastrpc_load_i32_le(prim_in, 16u);
    int32_t n         = fastrpc_load_i32_le(prim_in, 20u);
    int32_t a_stride  = fastrpc_load_i32_le(prim_in, 24u);
    int32_t c_stride  = fastrpc_load_i32_le(prim_in, 28u);
    int32_t c_col_off = fastrpc_load_i32_le(prim_in, 32u);

    if (!fastrpc_check_seq(&pra[1], a_len, sizeof(unsigned short), sizeof(unsigned short))) {
        return AEE_EBADPARM;
    }
    if (!fastrpc_check_seq(&pra[2], b_len, sizeof(unsigned char), 1u)) {
        return AEE_EBADPARM;
    }
    if (!fastrpc_check_seq(&pra[3], c_len, sizeof(unsigned short), sizeof(unsigned short))) {
        return AEE_EBADPARM;
    }

    const unsigned short *a_bf16 = (a_len > 0u) ? (const unsigned short *)pra[1].buf.pv : NULL;
    const unsigned char *b_q4    = (b_len > 0u) ? (const unsigned char *)pra[2].buf.pv : NULL;
    unsigned short *c_bf16       = (c_len > 0u) ? (unsigned short *)pra[3].buf.pv : NULL;

    return hmx_prefill_gemm_q4_bf16(
        a_bf16, (int)a_len,
        b_q4, (int)b_len,
        c_bf16, (int)c_len,
        (int)m, (int)k, (int)n,
        (int)a_stride, (int)c_stride, (int)c_col_off);
}

static int dispatch_gemm_q4_bf16_list(uint32_t sc, remote_arg *pra)
{
    if (!fastrpc_check_scalars(sc, 6u, 1u, 0u, 0u)) {
        return AEE_EBADPARM;
    }
    if (pra == NULL || !fastrpc_check_buf(&pra[0], 24u)) {
        return AEE_EBADPARM;
    }

    const void *prim_in = pra[0].buf.pv;
    uint32_t a_len   = fastrpc_load_u32_le(prim_in, 0u);
    uint32_t b0_len  = fastrpc_load_u32_le(prim_in, 4u);
    uint32_t b1_len  = fastrpc_load_u32_le(prim_in, 8u);
    uint32_t b2_len  = fastrpc_load_u32_le(prim_in, 12u);
    uint32_t c_len   = fastrpc_load_u32_le(prim_in, 16u);
    uint32_t ops_len = fastrpc_load_u32_le(prim_in, 20u);

    /*
     * FastRPC pra[] places all 'in' buffers before 'rout' buffers, while
     * primIn stores sequence lengths in IDL parameter order:
     *   pra[1] = A_bf16 (in), pra[2] = B0_q4 (in), pra[3] = B1_q4 (in),
     *   pra[4] = B2_q4 (in), pra[5] = ops (in), pra[6] = C_bf16 (rout).
     */
    if (!fastrpc_check_seq(&pra[1], a_len, sizeof(unsigned short), sizeof(unsigned short))) {
        return AEE_EBADPARM;
    }
    if (!fastrpc_check_seq(&pra[2], b0_len, sizeof(unsigned char), 1u)) {
        return AEE_EBADPARM;
    }
    if (!fastrpc_check_seq(&pra[3], b1_len, sizeof(unsigned char), 1u)) {
        return AEE_EBADPARM;
    }
    if (!fastrpc_check_seq(&pra[4], b2_len, sizeof(unsigned char), 1u)) {
        return AEE_EBADPARM;
    }
    if (!fastrpc_check_seq(&pra[5], ops_len, sizeof(int), sizeof(int))) {
        return AEE_EBADPARM;
    }
    if (!fastrpc_check_seq(&pra[6], c_len, sizeof(unsigned short), sizeof(unsigned short))) {
        return AEE_EBADPARM;
    }

    const unsigned short *a_bf16 = (a_len > 0u)   ? (const unsigned short *)pra[1].buf.pv : NULL;
    const unsigned char *b0_q4   = (b0_len > 0u)  ? (const unsigned char *)pra[2].buf.pv  : NULL;
    const unsigned char *b1_q4   = (b1_len > 0u)  ? (const unsigned char *)pra[3].buf.pv  : NULL;
    const unsigned char *b2_q4   = (b2_len > 0u)  ? (const unsigned char *)pra[4].buf.pv  : NULL;
    const int *ops               = (ops_len > 0u) ? (const int *)pra[5].buf.pv            : NULL;
    unsigned short *c_bf16       = (c_len > 0u)   ? (unsigned short *)pra[6].buf.pv       : NULL;

    return hmx_prefill_gemm_q4_bf16_list(
        a_bf16, (int)a_len,
        b0_q4, (int)b0_len,
        b1_q4, (int)b1_len,
        b2_q4, (int)b2_len,
        c_bf16, (int)c_len,
        ops, (int)ops_len);
}

static int dispatch_gemm_ts_int8(uint32_t sc, remote_arg *pra)
{
    if (!fastrpc_check_scalars(sc, 4u, 1u, 0u, 0u)) {
        return AEE_EBADPARM;
    }
    if (pra == NULL || !fastrpc_check_buf(&pra[0], 40u)) {
        return AEE_EBADPARM;
    }

    const void *prim_in = pra[0].buf.pv;
    uint32_t a_len     = fastrpc_load_u32_le(prim_in, 0u);
    uint32_t a_sc_len  = fastrpc_load_u32_le(prim_in, 4u);
    uint32_t b_len     = fastrpc_load_u32_le(prim_in, 8u);
    uint32_t c_len     = fastrpc_load_u32_le(prim_in, 12u);
    int32_t m          = fastrpc_load_i32_le(prim_in, 16u);
    int32_t k          = fastrpc_load_i32_le(prim_in, 20u);
    int32_t n          = fastrpc_load_i32_le(prim_in, 24u);
    int32_t planes     = fastrpc_load_i32_le(prim_in, 28u);
    int32_t grain      = fastrpc_load_i32_le(prim_in, 32u);
    int32_t pass_mode  = fastrpc_load_i32_le(prim_in, 36u);

    if (!fastrpc_check_seq(&pra[1], a_len, sizeof(unsigned char), 1u)) {
        return AEE_EBADPARM;
    }
    if (!fastrpc_check_seq(&pra[2], a_sc_len, sizeof(float), sizeof(float))) {
        return AEE_EBADPARM;
    }
    if (!fastrpc_check_seq(&pra[3], b_len, sizeof(unsigned char), 1u)) {
        return AEE_EBADPARM;
    }
    if (!fastrpc_check_seq(&pra[4], c_len, sizeof(float), sizeof(float))) {
        return AEE_EBADPARM;
    }

    const unsigned char *a_i8  = (a_len > 0u)    ? (const unsigned char *)pra[1].buf.pv : NULL;
    const float *a_sc          = (a_sc_len > 0u) ? (const float *)pra[2].buf.pv         : NULL;
    const unsigned char *b_ptq = (b_len > 0u)    ? (const unsigned char *)pra[3].buf.pv : NULL;
    float *c_f32               = (c_len > 0u)    ? (float *)pra[4].buf.pv               : NULL;

    return hmx_prefill_gemm_ts_int8(
        a_i8, (int)a_len,
        a_sc, (int)a_sc_len,
        b_ptq, (int)b_len,
        c_f32, (int)c_len,
        (int)m, (int)k, (int)n,
        (int)planes, (int)grain, (int)pass_mode);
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
        case HMX_PREFILL_METHOD_GEMM_Q4_BF16:
            return dispatch_gemm_q4_bf16(_sc, _pra);
        case HMX_PREFILL_METHOD_GEMM_Q4_BF16_LIST:
            return dispatch_gemm_q4_bf16_list(_sc, _pra);
        case HMX_PREFILL_METHOD_GEMM_TS_INT8:
            return dispatch_gemm_ts_int8(_sc, _pra);
        default:
            return AEE_EUNSUPPORTED;
    }
}
