/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Clean-room provenance: authored from scratch from our own interface
 * definition and host caller in hilather/tritspeed-android:
 *   - methods 0..2: origin/neon/npu-reserve-release
 *     (commit f58a82f343a9852f36273d9c146f73b34f8a01fe)
 *   - methods 3..4 (PR #25): origin/neon/npu-exact-opts
 *     (commit 965f50739a392b6d000309e213515f357f639570)
 *   Files:
 *     - engine/vulkan_m1/hmx/hmx_prefill.idl
 *     - engine/vulkan_m1/hmx/hmx_prefill_dsp.c
 *     - engine/vulkan_m1/vk_hmx_bridge.c
 */

#ifndef HMX_PREFILL_H
#define HMX_PREFILL_H

#include "AEEStdDef.h"
#include "AEEStdErr.h"
#include "remote.h"

#ifndef TRUE
#define TRUE 1
#endif

#ifndef FALSE
#define FALSE 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum {
    HMX_PREFILL_METHOD_OPEN_SESSION      = 0,
    HMX_PREFILL_METHOD_GEMM_Q4           = 1,
    HMX_PREFILL_METHOD_CLOSE_SESSION     = 2,
    HMX_PREFILL_METHOD_GEMM_Q4_BF16      = 3,
    HMX_PREFILL_METHOD_GEMM_Q4_BF16_LIST = 4
};

/*
 * Implementation entry points provided by the DSP kernel library
 * (e.g., tritspeed-android engine/vulkan_m1/hmx/hmx_prefill_dsp.c).
 */
AEEResult hmx_prefill_open_session(int *lock_api_used);

AEEResult hmx_prefill_gemm_q4(
    const unsigned short *A_fp16, int A_fp16Len,
    const unsigned char *B_q4, int B_q4Len,
    unsigned short *C_fp16, int C_fp16Len,
    int M, int K, int N);

AEEResult hmx_prefill_close_session(void);

AEEResult hmx_prefill_gemm_q4_bf16(
    const unsigned short *A_bf16, int A_bf16Len,
    const unsigned char *B_q4, int B_q4Len,
    unsigned short *C_bf16, int C_bf16Len,
    int M, int K, int N,
    int a_stride, int c_stride, int c_col_off);

AEEResult hmx_prefill_gemm_q4_bf16_list(
    const unsigned short *A_bf16, int A_bf16Len,
    const unsigned char *B0_q4, int B0_q4Len,
    const unsigned char *B1_q4, int B1_q4Len,
    const unsigned char *B2_q4, int B2_q4Len,
    unsigned short *C_bf16, int C_bf16Len,
    const int *ops, int opsLen);

/*
 * FastRPC skeleton dispatcher entry point invoked by the CDSP FastRPC
 * transport for module "hmx_prefill".
 */
int hmx_prefill_skel_invoke(uint32_t _sc, remote_arg *_pra);

#ifdef __cplusplus
}
#endif

#endif /* HMX_PREFILL_H */
