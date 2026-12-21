/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Clean-room FastRPC skeleton dispatcher for libnpu_smoke_skel.so.
 */

#include <stdint.h>

#include "fastrpc_dispatch.h"
#include "smoke_skel.h"

static int dispatch_open(uint32_t sc, remote_arg *pra) {
    if (!fastrpc_check_scalars(sc, 0U, 1U, 0U, 0U)) return AEE_EBADPARM;
    if (!pra || !fastrpc_check_buf(&pra[0], 8U)) return AEE_EBADPARM;

    int lock_api = 0;
    unsigned int vtcm_bytes = 0U;
    int rc = npu_smoke_open(&lock_api, &vtcm_bytes);
    if (rc == AEE_SUCCESS) {
        uint8_t *dst = (uint8_t *)pra[0].buf.pv;
        fastrpc_store_i32_le(dst, 0U, (int32_t)lock_api);
        fastrpc_store_u32_le(dst, 4U, (uint32_t)vtcm_bytes);
    }
    return rc;
}

static int dispatch_hmx_tile(uint32_t sc, remote_arg *pra) {
    if (!fastrpc_check_scalars(sc, 3U, 1U, 0U, 0U)) return AEE_EBADPARM;
    if (!pra || !fastrpc_check_buf(&pra[0], 12U)) return AEE_EBADPARM;

    const uint8_t *prim = (const uint8_t *)pra[0].buf.pv;
    uint32_t act_len = fastrpc_load_u32_le(prim, 0U);
    uint32_t wgt_len = fastrpc_load_u32_le(prim, 4U);
    uint32_t out_len = fastrpc_load_u32_le(prim, 8U);

    if (!fastrpc_check_seq(&pra[1], act_len, sizeof(unsigned short), 2U)) return AEE_EBADPARM;
    if (!fastrpc_check_seq(&pra[2], wgt_len, sizeof(unsigned short), 2U)) return AEE_EBADPARM;
    if (!fastrpc_check_seq(&pra[3], out_len, sizeof(unsigned short), 2U)) return AEE_EBADPARM;

    const unsigned short *act_tile = (act_len > 0U) ? (const unsigned short *)pra[1].buf.pv : NULL;
    const unsigned short *wgt_tile = (wgt_len > 0U) ? (const unsigned short *)pra[2].buf.pv : NULL;
    unsigned short *out_tile = (out_len > 0U) ? (unsigned short *)pra[3].buf.pv : NULL;

    return npu_smoke_hmx_tile(
        act_tile, (int)act_len,
        wgt_tile, (int)wgt_len,
        out_tile, (int)out_len
    );
}

static int dispatch_close(uint32_t sc) {
    if (!fastrpc_check_scalars(sc, 0U, 0U, 0U, 0U)) return AEE_EBADPARM;
    return npu_smoke_close();
}

__attribute__((visibility("default")))
int npu_smoke_skel_invoke(uint32_t _sc, remote_arg *_pra) {
    switch (REMOTE_SCALARS_METHOD(_sc)) {
        case NPU_SMOKE_METHOD_OPEN:
            return dispatch_open(_sc, _pra);
        case NPU_SMOKE_METHOD_HMX_TILE:
            return dispatch_hmx_tile(_sc, _pra);
        case NPU_SMOKE_METHOD_CLOSE:
            return dispatch_close(_sc);
        default:
            return AEE_EUNSUPPORTED;
    }
}

#if defined(NPU_KIT_EXPORT_QAIC_VERSION) && NPU_KIT_EXPORT_QAIC_VERSION
#ifndef NPU_KIT_QAIC_VERSION
#define NPU_KIT_QAIC_VERSION 0U
#endif
__attribute__((visibility("default")))
uint32_t npu_smoke_skel_invoke_qaic_version = (uint32_t)(NPU_KIT_QAIC_VERSION);
#endif
