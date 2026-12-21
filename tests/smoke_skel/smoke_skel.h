/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Interface header for the minimal clean-room on-device Hexagon v81 HMX smoke
 * skeleton (libnpu_smoke_skel.so).
 */

#ifndef NPU_SMOKE_SKEL_H
#define NPU_SMOKE_SKEL_H

#include "AEEStdDef.h"
#include "AEEStdErr.h"
#include "remote.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NPU_SMOKE_METHOD_OPEN     0U
#define NPU_SMOKE_METHOD_HMX_TILE 1U
#define NPU_SMOKE_METHOD_CLOSE    2U

int npu_smoke_open(int *lock_api_used, unsigned int *vtcm_bytes);
int npu_smoke_hmx_tile(
    const unsigned short *act_tile, int act_len,
    const unsigned short *wgt_tile, int wgt_len,
    unsigned short *out_tile, int out_len
);
int npu_smoke_close(void);

int npu_smoke_skel_invoke(uint32_t _sc, remote_arg *_pra);

#ifdef __cplusplus
}
#endif

#endif /* NPU_SMOKE_SKEL_H */
