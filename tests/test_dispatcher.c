/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Host-side unit tests for the clean-room hmx_prefill FastRPC dispatcher
 * (dispatcher/hmx_prefill_skel.c and dispatcher/fastrpc_dispatch.h).
 */

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "hmx_prefill.h"
#include "fastrpc_dispatch.h"

/* ---- Minimal test harness ---- */

static int g_tests_run = 0;
static int g_tests_failed = 0;

#define EXPECT_TRUE(cond)                                                          \
    do {                                                                           \
        if (!(cond)) {                                                             \
            fprintf(stderr, "FAIL %s:%d: expected true: %s\n", __FILE__, __LINE__, \
                    #cond);                                                        \
            g_tests_failed++;                                                      \
            return;                                                                \
        }                                                                          \
    } while (0)

#define EXPECT_EQ_INT(actual, expected)                                              \
    do {                                                                             \
        int _act = (actual);                                                         \
        int _exp = (expected);                                                       \
        if (_act != _exp) {                                                          \
            fprintf(stderr, "FAIL %s:%d: %s == %d (0x%x), expected %d (0x%x)\n",     \
                    __FILE__, __LINE__, #actual, _act, (unsigned)_act, _exp,         \
                    (unsigned)_exp);                                                 \
            g_tests_failed++;                                                        \
            return;                                                                  \
        }                                                                            \
    } while (0)

#define EXPECT_EQ_U32(actual, expected)                                              \
    do {                                                                             \
        uint32_t _act = (actual);                                                    \
        uint32_t _exp = (expected);                                                  \
        if (_act != _exp) {                                                          \
            fprintf(stderr, "FAIL %s:%d: %s == 0x%08x, expected 0x%08x\n",           \
                    __FILE__, __LINE__, #actual, _act, _exp);                        \
            g_tests_failed++;                                                        \
            return;                                                                  \
        }                                                                            \
    } while (0)

#define EXPECT_EQ_SIZE(actual, expected)                                             \
    do {                                                                             \
        size_t _act = (actual);                                                      \
        size_t _exp = (expected);                                                    \
        if (_act != _exp) {                                                          \
            fprintf(stderr, "FAIL %s:%d: %s == %zu, expected %zu\n",                 \
                    __FILE__, __LINE__, #actual, _act, _exp);                        \
            g_tests_failed++;                                                        \
            return;                                                                  \
        }                                                                            \
    } while (0)

#define RUN_TEST(fn)                                    \
    do {                                                \
        int _before = g_tests_failed;                   \
        g_tests_run++;                                  \
        fn();                                           \
        if (g_tests_failed == _before) {                \
            printf("PASS %s\n", #fn);                   \
        }                                               \
    } while (0)

/* ---- Mock implementations for hmx_prefill_* ---- */

typedef struct {
    int open_calls;
    int open_ret;
    int open_lock_api_out;

    int gemm_calls;
    int gemm_ret;
    const unsigned short *last_a;
    int last_a_len;
    const unsigned char *last_b;
    int last_b_len;
    unsigned short *last_c;
    int last_c_len;
    int last_m;
    int last_k;
    int last_n;
    bool gemm_write_pattern;

    int close_calls;
    int close_ret;

    int bf16_calls;
    int bf16_ret;
    const unsigned short *last_bf16_a;
    int last_bf16_a_len;
    const unsigned char *last_bf16_b;
    int last_bf16_b_len;
    unsigned short *last_bf16_c;
    int last_bf16_c_len;
    int last_bf16_m;
    int last_bf16_k;
    int last_bf16_n;
    int last_bf16_a_stride;
    int last_bf16_c_stride;
    int last_bf16_c_col_off;
    bool bf16_write_pattern;

    int list_calls;
    int list_ret;
    const unsigned short *last_list_a;
    int last_list_a_len;
    const unsigned char *last_list_b0;
    int last_list_b0_len;
    const unsigned char *last_list_b1;
    int last_list_b1_len;
    const unsigned char *last_list_b2;
    int last_list_b2_len;
    unsigned short *last_list_c;
    int last_list_c_len;
    const int *last_list_ops;
    int last_list_ops_len;
    bool list_write_pattern;

    int ts_int8_calls;
    int ts_int8_ret;
    const unsigned char *last_ts_a;
    int last_ts_a_len;
    const float *last_ts_a_sc;
    int last_ts_a_sc_len;
    const unsigned char *last_ts_b;
    int last_ts_b_len;
    float *last_ts_c;
    int last_ts_c_len;
    int last_ts_m;
    int last_ts_k;
    int last_ts_n;
    int last_ts_planes;
    int last_ts_grain;
    int last_ts_pass_mode;
    bool ts_int8_write_pattern;
} mock_state_t;

static mock_state_t g_mock;

static void mock_reset(void)
{
    memset(&g_mock, 0, sizeof(g_mock));
    g_mock.open_ret = AEE_SUCCESS;
    g_mock.gemm_ret = AEE_SUCCESS;
    g_mock.close_ret = AEE_SUCCESS;
    g_mock.bf16_ret = AEE_SUCCESS;
    g_mock.list_ret = AEE_SUCCESS;
    g_mock.ts_int8_ret = AEE_SUCCESS;
}

AEEResult hmx_prefill_open_session(int *lock_api_used)
{
    g_mock.open_calls++;
    if (lock_api_used != NULL) {
        *lock_api_used = g_mock.open_lock_api_out;
    }
    return g_mock.open_ret;
}

AEEResult hmx_prefill_gemm_q4(
    const unsigned short *A_fp16, int A_fp16Len,
    const unsigned char *B_q4, int B_q4Len,
    unsigned short *C_fp16, int C_fp16Len,
    int M, int K, int N)
{
    g_mock.gemm_calls++;
    g_mock.last_a = A_fp16;
    g_mock.last_a_len = A_fp16Len;
    g_mock.last_b = B_q4;
    g_mock.last_b_len = B_q4Len;
    g_mock.last_c = C_fp16;
    g_mock.last_c_len = C_fp16Len;
    g_mock.last_m = M;
    g_mock.last_k = K;
    g_mock.last_n = N;

    if (g_mock.gemm_ret == AEE_SUCCESS && g_mock.gemm_write_pattern &&
        C_fp16 != NULL && C_fp16Len > 0) {
        unsigned short a0 = (A_fp16 != NULL && A_fp16Len > 0) ? A_fp16[0] : 0u;
        unsigned short b0 = (B_q4 != NULL && B_q4Len > 0) ? (unsigned short)B_q4[0] : 0u;
        for (int i = 0; i < C_fp16Len; i++) {
            C_fp16[i] = (unsigned short)(a0 ^ b0 ^ (unsigned short)i);
        }
    }
    return g_mock.gemm_ret;
}

AEEResult hmx_prefill_close_session(void)
{
    g_mock.close_calls++;
    return g_mock.close_ret;
}

AEEResult hmx_prefill_gemm_q4_bf16(
    const unsigned short *A_bf16, int A_bf16Len,
    const unsigned char *B_q4, int B_q4Len,
    unsigned short *C_bf16, int C_bf16Len,
    int M, int K, int N,
    int a_stride, int c_stride, int c_col_off)
{
    g_mock.bf16_calls++;
    g_mock.last_bf16_a = A_bf16;
    g_mock.last_bf16_a_len = A_bf16Len;
    g_mock.last_bf16_b = B_q4;
    g_mock.last_bf16_b_len = B_q4Len;
    g_mock.last_bf16_c = C_bf16;
    g_mock.last_bf16_c_len = C_bf16Len;
    g_mock.last_bf16_m = M;
    g_mock.last_bf16_k = K;
    g_mock.last_bf16_n = N;
    g_mock.last_bf16_a_stride = a_stride;
    g_mock.last_bf16_c_stride = c_stride;
    g_mock.last_bf16_c_col_off = c_col_off;

    if (g_mock.bf16_ret == AEE_SUCCESS && g_mock.bf16_write_pattern &&
        C_bf16 != NULL && C_bf16Len > 0) {
        unsigned short a0 = (A_bf16 != NULL && A_bf16Len > 0) ? A_bf16[0] : 0u;
        unsigned short b0 = (B_q4 != NULL && B_q4Len > 0) ? (unsigned short)B_q4[0] : 0u;
        unsigned short off = (unsigned short)(c_col_off & 0xFFFF);
        for (int i = 0; i < C_bf16Len; i++) {
            C_bf16[i] = (unsigned short)(a0 ^ b0 ^ off ^ (unsigned short)i);
        }
    }
    return g_mock.bf16_ret;
}

AEEResult hmx_prefill_gemm_q4_bf16_list(
    const unsigned short *A_bf16, int A_bf16Len,
    const unsigned char *B0_q4, int B0_q4Len,
    const unsigned char *B1_q4, int B1_q4Len,
    const unsigned char *B2_q4, int B2_q4Len,
    unsigned short *C_bf16, int C_bf16Len,
    const int *ops, int opsLen)
{
    g_mock.list_calls++;
    g_mock.last_list_a = A_bf16;
    g_mock.last_list_a_len = A_bf16Len;
    g_mock.last_list_b0 = B0_q4;
    g_mock.last_list_b0_len = B0_q4Len;
    g_mock.last_list_b1 = B1_q4;
    g_mock.last_list_b1_len = B1_q4Len;
    g_mock.last_list_b2 = B2_q4;
    g_mock.last_list_b2_len = B2_q4Len;
    g_mock.last_list_c = C_bf16;
    g_mock.last_list_c_len = C_bf16Len;
    g_mock.last_list_ops = ops;
    g_mock.last_list_ops_len = opsLen;

    if (g_mock.list_ret == AEE_SUCCESS && g_mock.list_write_pattern &&
        C_bf16 != NULL && C_bf16Len > 0) {
        unsigned short a0 = (A_bf16 != NULL && A_bf16Len > 0) ? A_bf16[0] : 0u;
        unsigned short b0 = (B0_q4 != NULL && B0_q4Len > 0) ? (unsigned short)B0_q4[0] : 0u;
        unsigned short b1 = (B1_q4 != NULL && B1_q4Len > 0) ? (unsigned short)B1_q4[0] : 0u;
        unsigned short b2 = (B2_q4 != NULL && B2_q4Len > 0) ? (unsigned short)B2_q4[0] : 0u;
        unsigned short op0 = (ops != NULL && opsLen > 0) ? (unsigned short)(ops[0] & 0xFFFF) : 0u;
        for (int i = 0; i < C_bf16Len; i++) {
            C_bf16[i] = (unsigned short)(a0 ^ b0 ^ b1 ^ b2 ^ op0 ^ (unsigned short)i);
        }
    }
    return g_mock.list_ret;
}

AEEResult hmx_prefill_gemm_ts_int8(
    const unsigned char *A_i8, int A_i8Len,
    const float *A_sc, int A_scLen,
    const unsigned char *B_ptq, int B_ptqLen,
    float *C_f32, int C_f32Len,
    int M, int K, int N,
    int planes, int grain, int pass_mode)
{
    g_mock.ts_int8_calls++;
    g_mock.last_ts_a = A_i8;
    g_mock.last_ts_a_len = A_i8Len;
    g_mock.last_ts_a_sc = A_sc;
    g_mock.last_ts_a_sc_len = A_scLen;
    g_mock.last_ts_b = B_ptq;
    g_mock.last_ts_b_len = B_ptqLen;
    g_mock.last_ts_c = C_f32;
    g_mock.last_ts_c_len = C_f32Len;
    g_mock.last_ts_m = M;
    g_mock.last_ts_k = K;
    g_mock.last_ts_n = N;
    g_mock.last_ts_planes = planes;
    g_mock.last_ts_grain = grain;
    g_mock.last_ts_pass_mode = pass_mode;

    if (g_mock.ts_int8_ret == AEE_SUCCESS && g_mock.ts_int8_write_pattern &&
        C_f32 != NULL && C_f32Len > 0) {
        float a0 = (A_i8 != NULL && A_i8Len > 0) ? (float)A_i8[0] : 0.0f;
        float sc0 = (A_sc != NULL && A_scLen > 0) ? A_sc[0] : 0.0f;
        float b0 = (B_ptq != NULL && B_ptqLen > 0) ? (float)B_ptq[0] : 0.0f;
        float tag = (float)(planes * 100 + grain * 10 + pass_mode);
        for (int i = 0; i < C_f32Len; i++) {
            C_f32[i] = a0 * sc0 + b0 + tag + (float)i;
        }
    }
    return g_mock.ts_int8_ret;
}

static void fill_gemm_prim_in(
    uint8_t *dst,
    uint32_t a_len, uint32_t b_len, uint32_t c_len,
    int32_t m, int32_t k, int32_t n)
{
    fastrpc_store_u32_le(dst, 0u, a_len);
    fastrpc_store_u32_le(dst, 4u, b_len);
    fastrpc_store_u32_le(dst, 8u, c_len);
    fastrpc_store_i32_le(dst, 12u, m);
    fastrpc_store_i32_le(dst, 16u, k);
    fastrpc_store_i32_le(dst, 20u, n);
}

static void fill_gemm_bf16_prim_in(
    uint8_t *dst,
    uint32_t a_len, uint32_t b_len, uint32_t c_len,
    int32_t m, int32_t k, int32_t n,
    int32_t a_stride, int32_t c_stride, int32_t c_col_off)
{
    fastrpc_store_u32_le(dst, 0u, a_len);
    fastrpc_store_u32_le(dst, 4u, b_len);
    fastrpc_store_u32_le(dst, 8u, c_len);
    fastrpc_store_i32_le(dst, 12u, m);
    fastrpc_store_i32_le(dst, 16u, k);
    fastrpc_store_i32_le(dst, 20u, n);
    fastrpc_store_i32_le(dst, 24u, a_stride);
    fastrpc_store_i32_le(dst, 28u, c_stride);
    fastrpc_store_i32_le(dst, 32u, c_col_off);
}

static void fill_gemm_bf16_list_prim_in(
    uint8_t *dst,
    uint32_t a_len,
    uint32_t b0_len, uint32_t b1_len, uint32_t b2_len,
    uint32_t c_len, uint32_t ops_len)
{
    fastrpc_store_u32_le(dst, 0u, a_len);
    fastrpc_store_u32_le(dst, 4u, b0_len);
    fastrpc_store_u32_le(dst, 8u, b1_len);
    fastrpc_store_u32_le(dst, 12u, b2_len);
    fastrpc_store_u32_le(dst, 16u, c_len);
    fastrpc_store_u32_le(dst, 20u, ops_len);
}

static void fill_gemm_ts_int8_prim_in(
    uint8_t *dst,
    uint32_t a_len, uint32_t a_sc_len, uint32_t b_len, uint32_t c_len,
    int32_t m, int32_t k, int32_t n,
    int32_t planes, int32_t grain, int32_t pass_mode)
{
    fastrpc_store_u32_le(dst, 0u, a_len);
    fastrpc_store_u32_le(dst, 4u, a_sc_len);
    fastrpc_store_u32_le(dst, 8u, b_len);
    fastrpc_store_u32_le(dst, 12u, c_len);
    fastrpc_store_i32_le(dst, 16u, m);
    fastrpc_store_i32_le(dst, 20u, k);
    fastrpc_store_i32_le(dst, 24u, n);
    fastrpc_store_i32_le(dst, 28u, planes);
    fastrpc_store_i32_le(dst, 32u, grain);
    fastrpc_store_i32_le(dst, 36u, pass_mode);
}

/* ---- Tests ---- */

static void test_scalar_words_match_bridge(void)
{
    /* Exact scalar words sent by tritspeed-android engine/vulkan_m1/vk_hmx_bridge.c */
    uint32_t sc_open      = REMOTE_SCALARS_MAKEX(0, 0, 0, 1, 0, 0);
    uint32_t sc_gemm      = REMOTE_SCALARS_MAKEX(0, 1, 3, 1, 0, 0);
    uint32_t sc_close     = REMOTE_SCALARS_MAKEX(0, 2, 0, 0, 0, 0);
    uint32_t sc_bf16      = REMOTE_SCALARS_MAKEX(0, 3, 3, 1, 0, 0);
    uint32_t sc_bf16_list = REMOTE_SCALARS_MAKEX(0, 4, 6, 1, 0, 0);
    uint32_t sc_ts_int8   = REMOTE_SCALARS_MAKEX(0, 5, 4, 1, 0, 0); /* combined method 5; PR #33 standalone uses 3 */

    EXPECT_EQ_U32(sc_open,      0x00000100u);
    EXPECT_EQ_U32(sc_gemm,      0x01030100u);
    EXPECT_EQ_U32(sc_close,     0x02000000u);
    EXPECT_EQ_U32(sc_bf16,      0x03030100u);
    EXPECT_EQ_U32(sc_bf16_list, 0x04060100u);
    EXPECT_EQ_U32(sc_ts_int8,   0x05040100u);
}

static void test_struct_sizes(void)
{
#if defined(__hexagon__)
    EXPECT_EQ_SIZE(sizeof(remote_buf), 8u);
    EXPECT_EQ_SIZE(sizeof(remote_arg), 8u);
#elif defined(__LP64__) || defined(_LP64)
    EXPECT_EQ_SIZE(sizeof(remote_buf), 16u);
    EXPECT_EQ_SIZE(sizeof(remote_arg), 16u);
#else
    EXPECT_EQ_SIZE(sizeof(remote_buf), 2u * sizeof(void *));
    EXPECT_TRUE(sizeof(remote_arg) >= sizeof(remote_buf));
#endif
}

static void test_le_pack_unpack_helpers(void)
{
    uint8_t buf[16];
    memset(buf, 0xAA, sizeof(buf));

    /* Test at an odd byte offset to ensure alignment safety */
    fastrpc_store_u32_le(buf, 1u, 0x12345678u);
    EXPECT_EQ_U32(buf[1], 0x78u);
    EXPECT_EQ_U32(buf[2], 0x56u);
    EXPECT_EQ_U32(buf[3], 0x34u);
    EXPECT_EQ_U32(buf[4], 0x12u);
    EXPECT_EQ_U32(fastrpc_load_u32_le(buf, 1u), 0x12345678u);

    fastrpc_store_i32_le(buf, 5u, INT32_MIN);
    EXPECT_EQ_INT(fastrpc_load_i32_le(buf, 5u), INT32_MIN);

    fastrpc_store_i32_le(buf, 9u, -42);
    EXPECT_EQ_INT(fastrpc_load_i32_le(buf, 9u), -42);

    /* Guard bytes untouched */
    EXPECT_EQ_U32(buf[0], 0xAAu);
    EXPECT_EQ_U32(buf[13], 0xAAu);
}

static void test_open_session_happy_path(void)
{
    mock_reset();
    g_mock.open_lock_api_out = 0x01020304;

    uint8_t rout[8] = {0xCC, 0xCC, 0xCC, 0xCC, 0x55, 0x66, 0x77, 0x88};
    remote_arg pra[1];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = rout;
    pra[0].buf.nLen = sizeof(rout);

    int rc = hmx_prefill_skel_invoke(0x00000100u, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.open_calls, 1);

    /* Little-endian encoding of 0x01020304 */
    EXPECT_EQ_U32(rout[0], 0x04u);
    EXPECT_EQ_U32(rout[1], 0x03u);
    EXPECT_EQ_U32(rout[2], 0x02u);
    EXPECT_EQ_U32(rout[3], 0x01u);
    /* Trailing bytes beyond byte 4 must remain untouched */
    EXPECT_EQ_U32(rout[4], 0x55u);
    EXPECT_EQ_U32(rout[5], 0x66u);
    EXPECT_EQ_U32(rout[6], 0x77u);
    EXPECT_EQ_U32(rout[7], 0x88u);

    /* Exact 4-byte buffer at unaligned address */
    mock_reset();
    g_mock.open_lock_api_out = 3;
    pra[0].buf.pv = rout + 1;
    pra[0].buf.nLen = 4u;
    rc = hmx_prefill_skel_invoke(0x00000100u, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(fastrpc_load_i32_le(rout, 1u), 3);
}

static void test_open_session_error_does_not_clobber_rout(void)
{
    mock_reset();
    g_mock.open_ret = AEE_ENOMEMORY;
    g_mock.open_lock_api_out = 99; /* Mock writes *lock_api_used before failing */

    uint8_t rout[4] = {0xDE, 0xAD, 0xBE, 0xEF};
    remote_arg pra[1];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = rout;
    pra[0].buf.nLen = sizeof(rout);

    int rc = hmx_prefill_skel_invoke(0x00000100u, pra);
    EXPECT_EQ_INT(rc, AEE_ENOMEMORY);
    EXPECT_EQ_INT(g_mock.open_calls, 1);
    EXPECT_EQ_U32(rout[0], 0xDEu);
    EXPECT_EQ_U32(rout[1], 0xADu);
    EXPECT_EQ_U32(rout[2], 0xBEu);
    EXPECT_EQ_U32(rout[3], 0xEFu);
}

static void test_gemm_q4_happy_path(void)
{
    mock_reset();
    g_mock.gemm_write_pattern = true;

    uint8_t prim_raw[32];
    memset(prim_raw, 0, sizeof(prim_raw));
    /* Place primIn at odd offset 1 to prove memcpy-based LE unpacking has no alignment UB */
    uint8_t *prim_in = prim_raw + 1;
    fill_gemm_prim_in(prim_in, 16u, 32u, 8u, 32, 512, 64);

    uint16_t a_buf[16];
    uint8_t b_buf[33];
    uint16_t c_buf[8];
    memset(a_buf, 0, sizeof(a_buf));
    memset(b_buf, 0, sizeof(b_buf));
    memset(c_buf, 0, sizeof(c_buf));
    a_buf[0] = 0x3C00u;
    b_buf[1] = 0x5Au; /* Placed at odd offset to verify byte sequence accepts align=1 */

    remote_arg pra[4];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = prim_in;
    pra[0].buf.nLen = 24u;
    pra[1].buf.pv = a_buf;
    pra[1].buf.nLen = sizeof(a_buf);
    pra[2].buf.pv = b_buf + 1;
    pra[2].buf.nLen = 32u;
    pra[3].buf.pv = c_buf;
    pra[3].buf.nLen = sizeof(c_buf);

    int rc = hmx_prefill_skel_invoke(0x01030100u, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.gemm_calls, 1);
    EXPECT_TRUE(g_mock.last_a == a_buf);
    EXPECT_EQ_INT(g_mock.last_a_len, 16);
    EXPECT_TRUE(g_mock.last_b == b_buf + 1);
    EXPECT_EQ_INT(g_mock.last_b_len, 32);
    EXPECT_TRUE(g_mock.last_c == c_buf);
    EXPECT_EQ_INT(g_mock.last_c_len, 8);
    EXPECT_EQ_INT(g_mock.last_m, 32);
    EXPECT_EQ_INT(g_mock.last_k, 512);
    EXPECT_EQ_INT(g_mock.last_n, 64);

    for (int i = 0; i < 8; i++) {
        unsigned short expected = (unsigned short)(0x3C00u ^ 0x5Au ^ (unsigned short)i);
        EXPECT_EQ_U32(c_buf[i], expected);
    }

    /* Zero-length sequences with NULL pointers and oversized primIn should pass validation */
    mock_reset();
    fill_gemm_prim_in(prim_raw, 0u, 0u, 0u, 0, 0, 0);
    pra[0].buf.pv = prim_raw;
    pra[0].buf.nLen = sizeof(prim_raw);
    pra[1].buf.pv = NULL;
    pra[1].buf.nLen = 0u;
    pra[2].buf.pv = NULL;
    pra[2].buf.nLen = 0u;
    pra[3].buf.pv = NULL;
    pra[3].buf.nLen = 0u;

    rc = hmx_prefill_skel_invoke(0x01030100u, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.gemm_calls, 1);
    EXPECT_TRUE(g_mock.last_a == NULL);
    EXPECT_TRUE(g_mock.last_b == NULL);
    EXPECT_TRUE(g_mock.last_c == NULL);
}

static void test_close_session_happy_path_and_null_pra(void)
{
    mock_reset();
    int rc = hmx_prefill_skel_invoke(0x02000000u, NULL);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.close_calls, 1);

    remote_arg dummy[1];
    memset(dummy, 0, sizeof(dummy));
    rc = hmx_prefill_skel_invoke(0x02000000u, dummy);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.close_calls, 2);
}

static void test_modver_probe_safe(void)
{
    mock_reset();
    /* FastRPC loader _modver=1.0 probe: sc = 0, pra = NULL */
    int rc = hmx_prefill_skel_invoke(0u, NULL);
    EXPECT_EQ_INT(rc, AEE_EBADPARM);
    EXPECT_EQ_INT(g_mock.open_calls, 0);
    EXPECT_EQ_INT(g_mock.gemm_calls, 0);
    EXPECT_EQ_INT(g_mock.close_calls, 0);
    EXPECT_EQ_INT(g_mock.bf16_calls, 0);
    EXPECT_EQ_INT(g_mock.list_calls, 0);
    EXPECT_EQ_INT(g_mock.ts_int8_calls, 0);

    /* Valid scalars for open_session, gemm_q4, gemm_q4_bf16, gemm_q4_bf16_list, and gemm_ts_int8 with NULL pra */
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x00000100u, NULL), AEE_EBADPARM);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, NULL), AEE_EBADPARM);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, NULL), AEE_EBADPARM);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, NULL), AEE_EBADPARM);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, NULL), AEE_EBADPARM);
    EXPECT_EQ_INT(g_mock.open_calls, 0);
    EXPECT_EQ_INT(g_mock.gemm_calls, 0);
    EXPECT_EQ_INT(g_mock.bf16_calls, 0);
    EXPECT_EQ_INT(g_mock.list_calls, 0);
    EXPECT_EQ_INT(g_mock.ts_int8_calls, 0);
}

static void test_error_propagation(void)
{
    mock_reset();
    g_mock.gemm_ret = AEE_EFAILED;

    uint8_t prim_in[24];
    fill_gemm_prim_in(prim_in, 2u, 4u, 2u, 32, 512, 64);
    uint16_t a_buf[2] = {1, 2};
    uint8_t b_buf[4] = {3, 4, 5, 6};
    uint16_t c_buf[2] = {0, 0};

    remote_arg pra[4];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = prim_in;
    pra[0].buf.nLen = sizeof(prim_in);
    pra[1].buf.pv = a_buf;
    pra[1].buf.nLen = sizeof(a_buf);
    pra[2].buf.pv = b_buf;
    pra[2].buf.nLen = sizeof(b_buf);
    pra[3].buf.pv = c_buf;
    pra[3].buf.nLen = sizeof(c_buf);

    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EFAILED);
    EXPECT_EQ_INT(g_mock.gemm_calls, 1);

    mock_reset();
    g_mock.close_ret = AEE_EBADSTATE;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x02000000u, NULL), AEE_EBADSTATE);
    EXPECT_EQ_INT(g_mock.close_calls, 1);

    mock_reset();
    g_mock.bf16_ret = AEE_ENOMEMORY;
    uint8_t prim_bf16[36];
    fill_gemm_bf16_prim_in(prim_bf16, 2u, 4u, 2u, 32, 512, 64, 512, 128, 64);
    pra[0].buf.pv = prim_bf16;
    pra[0].buf.nLen = sizeof(prim_bf16);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_ENOMEMORY);
    EXPECT_EQ_INT(g_mock.bf16_calls, 1);

    mock_reset();
    g_mock.list_ret = AEE_EFAILED;
    uint8_t prim_list[24];
    int32_t ops[11] = {1, 32, 512, 512, 64, 64, 0, 0, 0, 0, 0};
    fill_gemm_bf16_list_prim_in(prim_list, 2u, 4u, 0u, 0u, 2u, 11u);
    remote_arg pra_list[7];
    memset(pra_list, 0, sizeof(pra_list));
    pra_list[0].buf.pv = prim_list;
    pra_list[0].buf.nLen = sizeof(prim_list);
    pra_list[1].buf.pv = a_buf;
    pra_list[1].buf.nLen = sizeof(a_buf);
    pra_list[2].buf.pv = b_buf;
    pra_list[2].buf.nLen = sizeof(b_buf);
    pra_list[3].buf.pv = NULL;
    pra_list[3].buf.nLen = 0u;
    pra_list[4].buf.pv = NULL;
    pra_list[4].buf.nLen = 0u;
    pra_list[5].buf.pv = ops;
    pra_list[5].buf.nLen = sizeof(ops);
    pra_list[6].buf.pv = c_buf;
    pra_list[6].buf.nLen = sizeof(c_buf);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra_list), AEE_EFAILED);
    EXPECT_EQ_INT(g_mock.list_calls, 1);

    mock_reset();
    g_mock.ts_int8_ret = AEE_EBADSTATE;
    uint8_t prim_ts[40];
    uint8_t a_i8[128] = {0};
    float a_sc[1] = {1.0f};
    uint8_t b_ptq[28] = {0};
    float c_f32[1] = {0.0f};
    fill_gemm_ts_int8_prim_in(prim_ts, 128u, 1u, 28u, 1u, 1, 128, 1, 1, 0, 0);
    remote_arg pra_ts[5];
    memset(pra_ts, 0, sizeof(pra_ts));
    pra_ts[0].buf.pv = prim_ts;
    pra_ts[0].buf.nLen = sizeof(prim_ts);
    pra_ts[1].buf.pv = a_i8;
    pra_ts[1].buf.nLen = sizeof(a_i8);
    pra_ts[2].buf.pv = a_sc;
    pra_ts[2].buf.nLen = sizeof(a_sc);
    pra_ts[3].buf.pv = b_ptq;
    pra_ts[3].buf.nLen = sizeof(b_ptq);
    pra_ts[4].buf.pv = c_f32;
    pra_ts[4].buf.nLen = sizeof(c_f32);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra_ts), AEE_EBADSTATE);
    EXPECT_EQ_INT(g_mock.ts_int8_calls, 1);
}

static void test_wrong_scalars_all_methods(void)
{
    mock_reset();

    uint8_t prim_in[36];
    memset(prim_in, 0, sizeof(prim_in));
    fill_gemm_prim_in(prim_in, 1u, 1u, 1u, 32, 512, 64);
    uint16_t a_buf[1] = {0};
    uint8_t b_buf[1] = {0};
    int32_t ops_buf[1] = {0};
    uint16_t c_buf[1] = {0};

    remote_arg pra[7];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = prim_in;
    pra[0].buf.nLen = sizeof(prim_in);
    pra[1].buf.pv = a_buf;
    pra[1].buf.nLen = sizeof(a_buf);
    pra[2].buf.pv = b_buf;
    pra[2].buf.nLen = sizeof(b_buf);
    pra[3].buf.pv = c_buf;
    pra[3].buf.nLen = sizeof(c_buf);
    pra[4].buf.pv = b_buf;
    pra[4].buf.nLen = sizeof(b_buf);
    pra[5].buf.pv = ops_buf;
    pra[5].buf.nLen = sizeof(ops_buf);
    pra[6].buf.pv = c_buf;
    pra[6].buf.nLen = sizeof(c_buf);

    /* Method 0 expects (0, 1, 0, 0) */
    const uint32_t bad_open[] = {
        REMOTE_SCALARS_MAKEX(0, 0, 1, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 0, 0, 0, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 0, 0, 2, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 0, 0, 1, 1, 0),
        REMOTE_SCALARS_MAKEX(0, 0, 0, 1, 0, 1),
        REMOTE_SCALARS_MAKEX(0, 0, 255, 1, 0, 0),
    };
    for (size_t i = 0; i < sizeof(bad_open) / sizeof(bad_open[0]); i++) {
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(bad_open[i], pra), AEE_EBADPARM);
    }

    /* Method 1 expects (3, 1, 0, 0) */
    const uint32_t bad_gemm[] = {
        REMOTE_SCALARS_MAKEX(0, 1, 2, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 1, 4, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 1, 3, 0, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 1, 3, 2, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 1, 3, 1, 1, 0),
        REMOTE_SCALARS_MAKEX(0, 1, 3, 1, 0, 1),
    };
    for (size_t i = 0; i < sizeof(bad_gemm) / sizeof(bad_gemm[0]); i++) {
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(bad_gemm[i], pra), AEE_EBADPARM);
    }

    /* Method 2 expects (0, 0, 0, 0) */
    const uint32_t bad_close[] = {
        REMOTE_SCALARS_MAKEX(0, 2, 1, 0, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 2, 0, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 2, 0, 0, 1, 0),
        REMOTE_SCALARS_MAKEX(0, 2, 0, 0, 0, 1),
    };
    for (size_t i = 0; i < sizeof(bad_close) / sizeof(bad_close[0]); i++) {
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(bad_close[i], pra), AEE_EBADPARM);
    }

    /* Method 3 expects (3, 1, 0, 0) */
    const uint32_t bad_bf16[] = {
        REMOTE_SCALARS_MAKEX(0, 3, 2, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 3, 4, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 3, 3, 0, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 3, 3, 2, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 3, 3, 1, 1, 0),
        REMOTE_SCALARS_MAKEX(0, 3, 3, 1, 0, 1),
    };
    for (size_t i = 0; i < sizeof(bad_bf16) / sizeof(bad_bf16[0]); i++) {
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(bad_bf16[i], pra), AEE_EBADPARM);
    }

    /* Method 4 expects (6, 1, 0, 0) */
    const uint32_t bad_list[] = {
        REMOTE_SCALARS_MAKEX(0, 4, 5, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 4, 7, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 4, 6, 0, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 4, 6, 2, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 4, 6, 1, 1, 0),
        REMOTE_SCALARS_MAKEX(0, 4, 6, 1, 0, 1),
        REMOTE_SCALARS_MAKEX(0, 4, 3, 1, 0, 0),
    };
    for (size_t i = 0; i < sizeof(bad_list) / sizeof(bad_list[0]); i++) {
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(bad_list[i], pra), AEE_EBADPARM);
    }

    /* Method 5 expects (4, 1, 0, 0) */
    const uint32_t bad_ts_int8[] = {
        REMOTE_SCALARS_MAKEX(0, 5, 3, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 5, 5, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 5, 4, 0, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 5, 4, 2, 0, 0),
        REMOTE_SCALARS_MAKEX(0, 5, 4, 1, 1, 0),
        REMOTE_SCALARS_MAKEX(0, 5, 4, 1, 0, 1),
        REMOTE_SCALARS_MAKEX(0, 5, 6, 1, 0, 0),
    };
    for (size_t i = 0; i < sizeof(bad_ts_int8) / sizeof(bad_ts_int8[0]); i++) {
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(bad_ts_int8[i], pra), AEE_EBADPARM);
    }

    EXPECT_EQ_INT(g_mock.open_calls, 0);
    EXPECT_EQ_INT(g_mock.gemm_calls, 0);
    EXPECT_EQ_INT(g_mock.close_calls, 0);
    EXPECT_EQ_INT(g_mock.bf16_calls, 0);
    EXPECT_EQ_INT(g_mock.list_calls, 0);
    EXPECT_EQ_INT(g_mock.ts_int8_calls, 0);
}

static void test_unknown_methods_6_to_31(void)
{
    mock_reset();
    for (uint32_t method = 6u; method <= 31u; method++) {
        uint32_t sc0 = REMOTE_SCALARS_MAKEX(0, method, 0, 0, 0, 0);
        uint32_t sc1 = REMOTE_SCALARS_MAKEX(5, method, 6, 1, 2, 1);
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(sc0, NULL), AEE_EUNSUPPORTED);
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(sc1, NULL), AEE_EUNSUPPORTED);
    }
    EXPECT_EQ_INT(g_mock.open_calls, 0);
    EXPECT_EQ_INT(g_mock.gemm_calls, 0);
    EXPECT_EQ_INT(g_mock.close_calls, 0);
    EXPECT_EQ_INT(g_mock.bf16_calls, 0);
    EXPECT_EQ_INT(g_mock.list_calls, 0);
    EXPECT_EQ_INT(g_mock.ts_int8_calls, 0);
}

static void test_open_session_bad_rout(void)
{
    mock_reset();
    uint8_t buf[4] = {0};
    remote_arg pra[1];
    memset(pra, 0, sizeof(pra));

    /* Truncated nLen = 3 */
    pra[0].buf.pv = buf;
    pra[0].buf.nLen = 3u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x00000100u, pra), AEE_EBADPARM);

    /* Zero nLen */
    pra[0].buf.nLen = 0u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x00000100u, pra), AEE_EBADPARM);

    /* NULL pv with valid nLen */
    pra[0].buf.pv = NULL;
    pra[0].buf.nLen = 4u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x00000100u, pra), AEE_EBADPARM);

    EXPECT_EQ_INT(g_mock.open_calls, 0);
}

static void test_gemm_bad_prim_in_and_lengths(void)
{
    mock_reset();

    uint8_t prim_in[24];
    uint16_t a_buf[8] = {0};
    uint8_t b_buf[16] = {0};
    uint16_t c_buf[8] = {0};

    remote_arg pra[4];
    memset(pra, 0, sizeof(pra));
    fill_gemm_prim_in(prim_in, 8u, 16u, 8u, 32, 512, 64);
    pra[0].buf.pv = prim_in;
    pra[0].buf.nLen = 24u;
    pra[1].buf.pv = a_buf;
    pra[1].buf.nLen = sizeof(a_buf);
    pra[2].buf.pv = b_buf;
    pra[2].buf.nLen = sizeof(b_buf);
    pra[3].buf.pv = c_buf;
    pra[3].buf.nLen = sizeof(c_buf);

    /* Truncated primIn: nLen = 23 */
    pra[0].buf.nLen = 23u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);

    /* NULL primIn with nLen = 24 */
    pra[0].buf.pv = NULL;
    pra[0].buf.nLen = 24u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);
    pra[0].buf.pv = prim_in;

    /* a_len / b_len / c_len > INT32_MAX (even with huge nLen) */
    pra[1].buf.nLen = SIZE_MAX;
    pra[2].buf.nLen = SIZE_MAX;
    pra[3].buf.nLen = SIZE_MAX;

    fill_gemm_prim_in(prim_in, 0x80000000u, 16u, 8u, 32, 512, 64);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);

    fill_gemm_prim_in(prim_in, 0xFFFFFFFFu, 16u, 8u, 32, 512, 64);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);

    fill_gemm_prim_in(prim_in, 8u, 0x80000000u, 8u, 32, 512, 64);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);

    fill_gemm_prim_in(prim_in, 8u, 16u, 0x80000000u, 32, 512, 64);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);

    EXPECT_EQ_INT(g_mock.gemm_calls, 0);
}

static void test_size_t_overflow_and_short_buffers(void)
{
    mock_reset();

    uint8_t prim_in[24];
    uint16_t a_buf[8] = {0};
    uint8_t b_buf[16] = {0};
    uint16_t c_buf[8] = {0};

    remote_arg pra[4];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = prim_in;
    pra[0].buf.nLen = 24u;
    pra[1].buf.pv = a_buf;
    pra[1].buf.nLen = sizeof(a_buf);
    pra[2].buf.pv = b_buf;
    pra[2].buf.nLen = sizeof(b_buf);
    pra[3].buf.pv = c_buf;
    pra[3].buf.nLen = sizeof(c_buf);

    /* Overflow test: a_len = 0x7FFFFFFFu with small buffer */
    fill_gemm_prim_in(prim_in, 0x7FFFFFFFu, 16u, 8u, 32, 512, 64);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);

    /* Overflow test: b_len = 0x7FFFFFFFu with small buffer */
    fill_gemm_prim_in(prim_in, 8u, 0x7FFFFFFFu, 8u, 32, 512, 64);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);

    /* Overflow test: c_len = 0x7FFFFFFFu with small buffer */
    fill_gemm_prim_in(prim_in, 8u, 16u, 0x7FFFFFFFu, 32, 512, 64);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);

    /* Direct fastrpc_check_seq overflow / edge cases (including 32-bit wraparound value 0x40000001 * 4) */
    remote_arg seq_arg;
    memset(&seq_arg, 0, sizeof(seq_arg));
    seq_arg.buf.pv = a_buf;
    seq_arg.buf.nLen = 16u;
    EXPECT_TRUE(!fastrpc_check_seq(&seq_arg, 0x40000001u, 4u, 4u));
    EXPECT_TRUE(!fastrpc_check_seq(&seq_arg, 0x7FFFFFFFu, 2u, 2u));
    EXPECT_TRUE(!fastrpc_check_seq(&seq_arg, 1u, 0u, 1u));
    EXPECT_TRUE(!fastrpc_check_seq(NULL, 1u, 2u, 2u));

    /* Buffer shorter by 1 byte than a_len * 2 */
    fill_gemm_prim_in(prim_in, 8u, 16u, 8u, 32, 512, 64);
    pra[1].buf.nLen = 15u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);
    pra[1].buf.nLen = 16u;

    /* Buffer shorter by 1 byte than b_len */
    pra[2].buf.nLen = 15u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);
    pra[2].buf.nLen = 16u;

    /* Buffer shorter by 1 byte than c_len * 2 */
    pra[3].buf.nLen = 15u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);
    pra[3].buf.nLen = 16u;

    EXPECT_EQ_INT(g_mock.gemm_calls, 0);

    /* Exact match now succeeds */
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.gemm_calls, 1);
}

static void test_null_and_misaligned_sequence_buffers(void)
{
    mock_reset();

    uint8_t prim_in[24];
    fill_gemm_prim_in(prim_in, 4u, 8u, 4u, 32, 512, 64);

    uint8_t raw_a[16] = {0};
    uint8_t raw_b[16] = {0};
    uint8_t raw_c[16] = {0};

    /* Ensure base pointers are even so base+1 is guaranteed odd */
    uint8_t *even_a = ((uintptr_t)raw_a & 1u) ? (raw_a + 1) : raw_a;
    uint8_t *even_c = ((uintptr_t)raw_c & 1u) ? (raw_c + 1) : raw_c;

    remote_arg pra[4];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = prim_in;
    pra[0].buf.nLen = 24u;
    pra[1].buf.pv = even_a;
    pra[1].buf.nLen = 8u;
    pra[2].buf.pv = raw_b;
    pra[2].buf.nLen = 8u;
    pra[3].buf.pv = even_c;
    pra[3].buf.nLen = 8u;

    /* NULL A_fp16 with a_len > 0 */
    pra[1].buf.pv = NULL;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);
    pra[1].buf.pv = even_a;

    /* NULL B_q4 with b_len > 0 */
    pra[2].buf.pv = NULL;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);
    pra[2].buf.pv = raw_b;

    /* NULL C_fp16 with c_len > 0 */
    pra[3].buf.pv = NULL;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);
    pra[3].buf.pv = even_c;

    /* Odd-byte misaligned A_fp16 */
    pra[1].buf.pv = even_a + 1;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);
    pra[1].buf.pv = even_a;

    /* Odd-byte misaligned C_fp16 */
    pra[3].buf.pv = even_c + 1;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_EBADPARM);
    pra[3].buf.pv = even_c;

    EXPECT_EQ_INT(g_mock.gemm_calls, 0);

    /* Aligned A_fp16 and C_fp16 succeed */
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, pra), AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.gemm_calls, 1);
}

static void test_gemm_q4_bf16_happy_path_and_strides(void)
{
    mock_reset();
    g_mock.bf16_write_pattern = true;

    uint8_t prim_raw[44];
    memset(prim_raw, 0, sizeof(prim_raw));
    /* Place primIn at odd offset 1 to verify alignment-safe LE unpacking */
    uint8_t *prim_in = prim_raw + 1;
    fill_gemm_bf16_prim_in(prim_in, 16u, 32u, 12u, 64, 512, 128, 1024, 256, 64);

    uint16_t a_buf[16];
    uint8_t b_buf[33];
    uint16_t c_buf[12];
    memset(a_buf, 0, sizeof(a_buf));
    memset(b_buf, 0, sizeof(b_buf));
    memset(c_buf, 0, sizeof(c_buf));
    a_buf[0] = 0x3F80u;
    b_buf[1] = 0xA5u; /* Placed at odd offset to verify byte sequence accepts align=1 */

    remote_arg pra[4];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = prim_in;
    pra[0].buf.nLen = 36u;
    pra[1].buf.pv = a_buf;
    pra[1].buf.nLen = sizeof(a_buf);
    pra[2].buf.pv = b_buf + 1;
    pra[2].buf.nLen = 32u;
    pra[3].buf.pv = c_buf;
    pra[3].buf.nLen = sizeof(c_buf);

    int rc = hmx_prefill_skel_invoke(0x03030100u, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.bf16_calls, 1);
    EXPECT_TRUE(g_mock.last_bf16_a == a_buf);
    EXPECT_EQ_INT(g_mock.last_bf16_a_len, 16);
    EXPECT_TRUE(g_mock.last_bf16_b == b_buf + 1);
    EXPECT_EQ_INT(g_mock.last_bf16_b_len, 32);
    EXPECT_TRUE(g_mock.last_bf16_c == c_buf);
    EXPECT_EQ_INT(g_mock.last_bf16_c_len, 12);
    EXPECT_EQ_INT(g_mock.last_bf16_m, 64);
    EXPECT_EQ_INT(g_mock.last_bf16_k, 512);
    EXPECT_EQ_INT(g_mock.last_bf16_n, 128);
    EXPECT_EQ_INT(g_mock.last_bf16_a_stride, 1024);
    EXPECT_EQ_INT(g_mock.last_bf16_c_stride, 256);
    EXPECT_EQ_INT(g_mock.last_bf16_c_col_off, 64);

    for (int i = 0; i < 12; i++) {
        unsigned short expected = (unsigned short)(0x3F80u ^ 0xA5u ^ 64u ^ (unsigned short)i);
        EXPECT_EQ_U32(c_buf[i], expected);
    }

    /* Negative signed scalars (M/K/N/a_stride/c_stride/c_col_off) propagate intact */
    mock_reset();
    fill_gemm_bf16_prim_in(prim_raw, 16u, 32u, 12u, -1, INT32_MIN, -64, -128, -256, -512);
    pra[0].buf.pv = prim_raw;
    pra[0].buf.nLen = sizeof(prim_raw); /* Oversized primIn accepted */
    rc = hmx_prefill_skel_invoke(0x03030100u, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.bf16_calls, 1);
    EXPECT_EQ_INT(g_mock.last_bf16_m, -1);
    EXPECT_EQ_INT(g_mock.last_bf16_k, INT32_MIN);
    EXPECT_EQ_INT(g_mock.last_bf16_n, -64);
    EXPECT_EQ_INT(g_mock.last_bf16_a_stride, -128);
    EXPECT_EQ_INT(g_mock.last_bf16_c_stride, -256);
    EXPECT_EQ_INT(g_mock.last_bf16_c_col_off, -512);

    /* Zero-length sequences with misaligned non-NULL pointers are safely gated to NULL */
    mock_reset();
    uint8_t raw_misaligned[8] = {0};
    uint8_t *odd_ptr = ((uintptr_t)raw_misaligned & 1u) ? raw_misaligned : (raw_misaligned + 1);
    fill_gemm_bf16_prim_in(prim_raw, 0u, 0u, 0u, 0, 0, 0, 0, 0, 0);
    pra[0].buf.pv = prim_raw;
    pra[0].buf.nLen = 36u;
    pra[1].buf.pv = odd_ptr;
    pra[1].buf.nLen = 0u;
    pra[2].buf.pv = odd_ptr;
    pra[2].buf.nLen = 0u;
    pra[3].buf.pv = odd_ptr;
    pra[3].buf.nLen = 0u;
    rc = hmx_prefill_skel_invoke(0x03030100u, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.bf16_calls, 1);
    EXPECT_TRUE(g_mock.last_bf16_a == NULL);
    EXPECT_EQ_INT(g_mock.last_bf16_a_len, 0);
    EXPECT_TRUE(g_mock.last_bf16_b == NULL);
    EXPECT_EQ_INT(g_mock.last_bf16_b_len, 0);
    EXPECT_TRUE(g_mock.last_bf16_c == NULL);
    EXPECT_EQ_INT(g_mock.last_bf16_c_len, 0);
}

static void test_gemm_q4_bf16_list_happy_paths(void)
{
    uint8_t prim_raw[32];
    memset(prim_raw, 0, sizeof(prim_raw));
    uint8_t *prim_in = prim_raw + 1; /* Unaligned primIn */

    uint16_t a_buf[16];
    uint8_t b0_buf[33];
    uint8_t b1_buf[25];
    uint8_t b2_buf[17];
    int32_t ops[11] = {3, 32, 512, 1024, 384, 128, 0, 128, 128, 128, 256};
    uint16_t c_buf[20];
    memset(a_buf, 0, sizeof(a_buf));
    memset(b0_buf, 0, sizeof(b0_buf));
    memset(b1_buf, 0, sizeof(b1_buf));
    memset(b2_buf, 0, sizeof(b2_buf));
    memset(c_buf, 0, sizeof(c_buf));
    a_buf[0] = 0x3F80u;
    b0_buf[1] = 0x11u;
    b1_buf[1] = 0x22u;
    b2_buf[1] = 0x44u;

    /* 3-op happy path: verify exact pra[5]=ops (in), pra[6]=C_bf16 (rout) mapping */
    mock_reset();
    g_mock.list_write_pattern = true;
    fill_gemm_bf16_list_prim_in(prim_in, 16u, 32u, 24u, 16u, 20u, 11u);

    remote_arg pra[7];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = prim_in;
    pra[0].buf.nLen = 24u;
    pra[1].buf.pv = a_buf;
    pra[1].buf.nLen = sizeof(a_buf);
    pra[2].buf.pv = b0_buf + 1;
    pra[2].buf.nLen = 32u;
    pra[3].buf.pv = b1_buf + 1;
    pra[3].buf.nLen = 24u;
    pra[4].buf.pv = b2_buf + 1;
    pra[4].buf.nLen = 16u;
    pra[5].buf.pv = ops;
    pra[5].buf.nLen = sizeof(ops);
    pra[6].buf.pv = c_buf;
    pra[6].buf.nLen = sizeof(c_buf);

    int rc = hmx_prefill_skel_invoke(0x04060100u, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.list_calls, 1);
    EXPECT_TRUE(g_mock.last_list_a == a_buf);
    EXPECT_EQ_INT(g_mock.last_list_a_len, 16);
    EXPECT_TRUE(g_mock.last_list_b0 == b0_buf + 1);
    EXPECT_EQ_INT(g_mock.last_list_b0_len, 32);
    EXPECT_TRUE(g_mock.last_list_b1 == b1_buf + 1);
    EXPECT_EQ_INT(g_mock.last_list_b1_len, 24);
    EXPECT_TRUE(g_mock.last_list_b2 == b2_buf + 1);
    EXPECT_EQ_INT(g_mock.last_list_b2_len, 16);
    EXPECT_TRUE(g_mock.last_list_c == c_buf);
    EXPECT_EQ_INT(g_mock.last_list_c_len, 20);
    EXPECT_TRUE(g_mock.last_list_ops == ops);
    EXPECT_EQ_INT(g_mock.last_list_ops_len, 11);

    for (int i = 0; i < 20; i++) {
        unsigned short expected = (unsigned short)(0x3F80u ^ 0x11u ^ 0x22u ^ 0x44u ^ 3u ^ (unsigned short)i);
        EXPECT_EQ_U32(c_buf[i], expected);
    }

    /* 2-op happy path (matches vk_hmx_bridge.c: B2_q4Len=0 with placeholder B0 pointer & nLen=0) */
    mock_reset();
    ops[0] = 2;
    fill_gemm_bf16_list_prim_in(prim_in, 16u, 32u, 24u, 0u, 20u, 11u);
    pra[4].buf.pv = b0_buf + 1; /* Non-NULL placeholder as sent by vk_hmx_bridge.c */
    pra[4].buf.nLen = 0u;
    rc = hmx_prefill_skel_invoke(0x04060100u, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.list_calls, 1);
    EXPECT_TRUE(g_mock.last_list_b0 == b0_buf + 1);
    EXPECT_EQ_INT(g_mock.last_list_b0_len, 32);
    EXPECT_TRUE(g_mock.last_list_b1 == b1_buf + 1);
    EXPECT_EQ_INT(g_mock.last_list_b1_len, 24);
    EXPECT_TRUE(g_mock.last_list_b2 == NULL);
    EXPECT_EQ_INT(g_mock.last_list_b2_len, 0);

    /* 1-op happy path (B1_q4=NULL/0, B2_q4=placeholder/0) */
    mock_reset();
    ops[0] = 1;
    fill_gemm_bf16_list_prim_in(prim_in, 16u, 32u, 0u, 0u, 20u, 11u);
    pra[3].buf.pv = NULL;
    pra[3].buf.nLen = 0u;
    pra[4].buf.pv = b0_buf + 1;
    pra[4].buf.nLen = 0u;
    rc = hmx_prefill_skel_invoke(0x04060100u, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.list_calls, 1);
    EXPECT_TRUE(g_mock.last_list_b0 == b0_buf + 1);
    EXPECT_EQ_INT(g_mock.last_list_b0_len, 32);
    EXPECT_TRUE(g_mock.last_list_b1 == NULL);
    EXPECT_EQ_INT(g_mock.last_list_b1_len, 0);
    EXPECT_TRUE(g_mock.last_list_b2 == NULL);
    EXPECT_EQ_INT(g_mock.last_list_b2_len, 0);

    /* Zero-length on ALL sequences with misaligned non-NULL pointers safely gated to NULL */
    mock_reset();
    uint8_t raw_misaligned[16] = {0};
    uint8_t *aligned4 = raw_misaligned + ((4u - ((uintptr_t)raw_misaligned & 3u)) & 3u);
    uint8_t *odd_ptr = aligned4 + 1; /* Misaligned for both align=2 and align=4 */
    fill_gemm_bf16_list_prim_in(prim_raw, 0u, 0u, 0u, 0u, 0u, 0u);
    pra[0].buf.pv = prim_raw;
    pra[0].buf.nLen = sizeof(prim_raw); /* Oversized primIn accepted */
    for (int i = 1; i <= 6; i++) {
        pra[i].buf.pv = odd_ptr;
        pra[i].buf.nLen = 0u;
    }
    rc = hmx_prefill_skel_invoke(0x04060100u, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.list_calls, 1);
    EXPECT_TRUE(g_mock.last_list_a == NULL);
    EXPECT_EQ_INT(g_mock.last_list_a_len, 0);
    EXPECT_TRUE(g_mock.last_list_b0 == NULL);
    EXPECT_EQ_INT(g_mock.last_list_b0_len, 0);
    EXPECT_TRUE(g_mock.last_list_b1 == NULL);
    EXPECT_EQ_INT(g_mock.last_list_b1_len, 0);
    EXPECT_TRUE(g_mock.last_list_b2 == NULL);
    EXPECT_EQ_INT(g_mock.last_list_b2_len, 0);
    EXPECT_TRUE(g_mock.last_list_c == NULL);
    EXPECT_EQ_INT(g_mock.last_list_c_len, 0);
    EXPECT_TRUE(g_mock.last_list_ops == NULL);
    EXPECT_EQ_INT(g_mock.last_list_ops_len, 0);
}

static void test_gemm_bf16_validation_and_alignment(void)
{
    mock_reset();

    uint8_t prim_in[36];
    uint8_t raw_a[20] = {0};
    uint8_t raw_b[20] = {0};
    uint8_t raw_c[20] = {0};
    uint8_t *even_a = ((uintptr_t)raw_a & 1u) ? (raw_a + 1) : raw_a;
    uint8_t *even_c = ((uintptr_t)raw_c & 1u) ? (raw_c + 1) : raw_c;

    remote_arg pra[4];
    memset(pra, 0, sizeof(pra));
    fill_gemm_bf16_prim_in(prim_in, 8u, 16u, 8u, 32, 512, 64, 512, 64, 0);
    pra[0].buf.pv = prim_in;
    pra[0].buf.nLen = 36u;
    pra[1].buf.pv = even_a;
    pra[1].buf.nLen = 16u;
    pra[2].buf.pv = raw_b;
    pra[2].buf.nLen = 16u;
    pra[3].buf.pv = even_c;
    pra[3].buf.nLen = 16u;

    /* Truncated primIn: 35 bytes (24 bytes from method 1 must also be rejected!) */
    pra[0].buf.nLen = 35u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    pra[0].buf.nLen = 24u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);

    /* NULL primIn with nLen = 36 */
    pra[0].buf.pv = NULL;
    pra[0].buf.nLen = 36u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    pra[0].buf.pv = prim_in;

    /* > INT32_MAX sequence lengths even with SIZE_MAX buffer nLen */
    pra[1].buf.nLen = SIZE_MAX;
    pra[2].buf.nLen = SIZE_MAX;
    pra[3].buf.nLen = SIZE_MAX;
    fill_gemm_bf16_prim_in(prim_in, 0x80000000u, 16u, 8u, 32, 512, 64, 512, 64, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_prim_in(prim_in, 0xFFFFFFFFu, 16u, 8u, 32, 512, 64, 512, 64, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_prim_in(prim_in, 8u, 0x80000000u, 8u, 32, 512, 64, 512, 64, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_prim_in(prim_in, 8u, 16u, 0x80000000u, 32, 512, 64, 512, 64, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);

    /* size_t multiplication overflow with small buffers */
    pra[1].buf.nLen = 16u;
    pra[2].buf.nLen = 16u;
    pra[3].buf.nLen = 16u;
    fill_gemm_bf16_prim_in(prim_in, 0x7FFFFFFFu, 16u, 8u, 32, 512, 64, 512, 64, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_prim_in(prim_in, 8u, 0x7FFFFFFFu, 8u, 32, 512, 64, 512, 64, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_prim_in(prim_in, 8u, 16u, 0x7FFFFFFFu, 32, 512, 64, 512, 64, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);

    /* Short by 1 byte on every buffer */
    fill_gemm_bf16_prim_in(prim_in, 8u, 16u, 8u, 32, 512, 64, 512, 64, 0);
    pra[1].buf.nLen = 15u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    pra[1].buf.nLen = 16u;

    pra[2].buf.nLen = 15u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    pra[2].buf.nLen = 16u;

    pra[3].buf.nLen = 15u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    pra[3].buf.nLen = 16u;

    /* NULL buffers with len > 0 */
    pra[1].buf.pv = NULL;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    pra[1].buf.pv = even_a;

    pra[2].buf.pv = NULL;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    pra[2].buf.pv = raw_b;

    pra[3].buf.pv = NULL;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    pra[3].buf.pv = even_c;

    /* Odd-byte misalignment on A_bf16 and C_bf16 */
    pra[1].buf.pv = even_a + 1;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    pra[1].buf.pv = even_a;

    pra[3].buf.pv = even_c + 1;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_EBADPARM);
    pra[3].buf.pv = even_c;

    EXPECT_EQ_INT(g_mock.bf16_calls, 0);

    /* Exact valid call now succeeds */
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x03030100u, pra), AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.bf16_calls, 1);
}

static void test_gemm_bf16_list_validation_and_alignment(void)
{
    mock_reset();

    uint8_t prim_in[24];
    uint8_t raw_a[20] = {0};
    uint8_t raw_b0[20] = {0};
    uint8_t raw_b1[20] = {0};
    uint8_t raw_b2[20] = {0};
    uint8_t raw_ops[64] = {0};
    uint8_t raw_c[20] = {0};

    uint8_t *even_a = ((uintptr_t)raw_a & 1u) ? (raw_a + 1) : raw_a;
    uint8_t *even_c = ((uintptr_t)raw_c & 1u) ? (raw_c + 1) : raw_c;
    uint8_t *align4_ops = raw_ops + ((4u - ((uintptr_t)raw_ops & 3u)) & 3u);

    remote_arg pra[7];
    memset(pra, 0, sizeof(pra));
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 16u, 12u, 10u, 8u, 11u);
    pra[0].buf.pv = prim_in;
    pra[0].buf.nLen = 24u;
    pra[1].buf.pv = even_a;
    pra[1].buf.nLen = 16u; /* 8 * 2 */
    pra[2].buf.pv = raw_b0;
    pra[2].buf.nLen = 16u;
    pra[3].buf.pv = raw_b1;
    pra[3].buf.nLen = 12u;
    pra[4].buf.pv = raw_b2;
    pra[4].buf.nLen = 10u;
    pra[5].buf.pv = align4_ops;
    pra[5].buf.nLen = 44u; /* 11 * 4 */
    pra[6].buf.pv = even_c;
    pra[6].buf.nLen = 16u; /* 8 * 2 */

    /* Truncated primIn: 23 bytes */
    pra[0].buf.nLen = 23u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);

    /* NULL primIn with nLen = 24 */
    pra[0].buf.pv = NULL;
    pra[0].buf.nLen = 24u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    pra[0].buf.pv = prim_in;

    /* > INT32_MAX sequence lengths on EVERY sequence (even with SIZE_MAX nLen) */
    for (int i = 1; i <= 6; i++) {
        pra[i].buf.nLen = SIZE_MAX;
    }
    fill_gemm_bf16_list_prim_in(prim_in, 0x80000000u, 16u, 12u, 10u, 8u, 11u);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 0x80000000u, 12u, 10u, 8u, 11u);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 16u, 0x80000000u, 10u, 8u, 11u);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 16u, 12u, 0x80000000u, 8u, 11u);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 16u, 12u, 10u, 0x80000000u, 11u);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 16u, 12u, 10u, 8u, 0x80000000u);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 16u, 12u, 10u, 8u, 0xFFFFFFFFu);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);

    /* Restore exact buffer lengths */
    pra[1].buf.nLen = 16u;
    pra[2].buf.nLen = 16u;
    pra[3].buf.nLen = 12u;
    pra[4].buf.nLen = 10u;
    pra[5].buf.nLen = 44u;
    pra[6].buf.nLen = 16u;

    /* size_t multiplication overflow (including 0x40000001u * 4 wraparound on 32-bit size_t for ops) */
    fill_gemm_bf16_list_prim_in(prim_in, 0x7FFFFFFFu, 16u, 12u, 10u, 8u, 11u);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 0x7FFFFFFFu, 12u, 10u, 8u, 11u);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 16u, 0x7FFFFFFFu, 10u, 8u, 11u);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 16u, 12u, 0x7FFFFFFFu, 8u, 11u);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 16u, 12u, 10u, 0x7FFFFFFFu, 11u);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 16u, 12u, 10u, 8u, 0x40000001u);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 16u, 12u, 10u, 8u, 0x7FFFFFFFu);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);

    /* Short by 1 byte on EVERY sequence buffer (pra[1..6]) */
    fill_gemm_bf16_list_prim_in(prim_in, 8u, 16u, 12u, 10u, 8u, 11u);
    const size_t exact_lens[7] = {24u, 16u, 16u, 12u, 10u, 44u, 16u};
    for (int i = 1; i <= 6; i++) {
        pra[i].buf.nLen = exact_lens[i] - 1u;
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
        pra[i].buf.nLen = exact_lens[i];
    }

    /* NULL pointer on EVERY sequence buffer when length > 0 */
    for (int i = 1; i <= 6; i++) {
        void *saved = pra[i].buf.pv;
        pra[i].buf.pv = NULL;
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
        pra[i].buf.pv = saved;
    }

    /* Odd-byte misalignment on A_bf16 (pra[1]) and C_bf16 (pra[6]) */
    pra[1].buf.pv = even_a + 1;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    pra[1].buf.pv = even_a;

    pra[6].buf.pv = even_c + 1;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    pra[6].buf.pv = even_c;

    /* Non-4-byte alignment on ops (pra[5]): offsets +1, +2, +3 must all fail */
    for (size_t off = 1u; off <= 3u; off++) {
        pra[5].buf.pv = align4_ops + off;
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_EBADPARM);
    }
    pra[5].buf.pv = align4_ops;

    EXPECT_EQ_INT(g_mock.list_calls, 0);

    /* Exact aligned call now succeeds */
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x04060100u, pra), AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.list_calls, 1);
}

static void test_gemm_ts_int8_happy_paths(void)
{
    uint8_t prim_raw[48];
    memset(prim_raw, 0, sizeof(prim_raw));
    uint8_t *prim_in = prim_raw + 1; /* Unaligned primIn to verify bytewise LE load */

    /* Dimensions: M=4, K=256 (nb=2 blocks of 128), N=3 */
    uint8_t a_i8_raw[4u * 256u + 2u];
    float a_sc_buf[4u * 8u]; /* Max across all 4 grains: grain=2 needs M*(nb*4) = 32 */
    uint8_t b_ptq_raw[3u * 2u * 2u * 28u + 2u]; /* Max planes=2: N*nb*2*28 = 336 bytes */
    float c_f32_buf[4u * 3u];

    memset(a_i8_raw, 0, sizeof(a_i8_raw));
    memset(b_ptq_raw, 0, sizeof(b_ptq_raw));
    for (size_t i = 0; i < sizeof(a_sc_buf) / sizeof(a_sc_buf[0]); i++) {
        a_sc_buf[i] = 0.25f * (float)(i + 1u);
    }
    /* Odd offsets for byte sequences A_i8 and B_ptq to verify align=1 acceptance */
    uint8_t *a_i8 = a_i8_raw + 1;
    uint8_t *b_ptq = b_ptq_raw + 1;
    a_i8[0] = 12u;
    b_ptq[0] = 7u;

    /* Test all 4 grain modes (0=per_token, 1=per_128, 2=per_32, 3=per_expert_call) and planes=1,2 */
    const uint32_t grain_sc_lens[4] = {4u, 8u, 32u, 1u};
    for (int planes = 1; planes <= 2; planes++) {
        for (int grain = 0; grain <= 3; grain++) {
            int pass_mode = (planes - 1) * 4 + grain;
            uint32_t a_len = 4u * 256u;
            uint32_t sc_len = grain_sc_lens[grain];
            uint32_t b_len = (uint32_t)(3 * 2 * planes * 28);
            uint32_t c_len = 4u * 3u;

            mock_reset();
            g_mock.ts_int8_write_pattern = true;
            memset(c_f32_buf, 0, sizeof(c_f32_buf));

            fill_gemm_ts_int8_prim_in(
                prim_in, a_len, sc_len, b_len, c_len,
                4, 256, 3, planes, grain, pass_mode);

            remote_arg pra[5];
            memset(pra, 0, sizeof(pra));
            pra[0].buf.pv = prim_in;
            pra[0].buf.nLen = 40u;
            pra[1].buf.pv = a_i8;
            pra[1].buf.nLen = a_len;
            pra[2].buf.pv = a_sc_buf;
            pra[2].buf.nLen = (size_t)sc_len * sizeof(float);
            pra[3].buf.pv = b_ptq;
            pra[3].buf.nLen = b_len;
            pra[4].buf.pv = c_f32_buf;
            pra[4].buf.nLen = (size_t)c_len * sizeof(float);

            int rc = hmx_prefill_skel_invoke(0x05040100u, pra);
            EXPECT_EQ_INT(rc, AEE_SUCCESS);
            EXPECT_EQ_INT(g_mock.ts_int8_calls, 1);
            EXPECT_TRUE(g_mock.last_ts_a == a_i8);
            EXPECT_EQ_INT(g_mock.last_ts_a_len, (int)a_len);
            EXPECT_TRUE(g_mock.last_ts_a_sc == a_sc_buf);
            EXPECT_EQ_INT(g_mock.last_ts_a_sc_len, (int)sc_len);
            EXPECT_TRUE(g_mock.last_ts_b == b_ptq);
            EXPECT_EQ_INT(g_mock.last_ts_b_len, (int)b_len);
            EXPECT_TRUE(g_mock.last_ts_c == c_f32_buf);
            EXPECT_EQ_INT(g_mock.last_ts_c_len, (int)c_len);
            EXPECT_EQ_INT(g_mock.last_ts_m, 4);
            EXPECT_EQ_INT(g_mock.last_ts_k, 256);
            EXPECT_EQ_INT(g_mock.last_ts_n, 3);
            EXPECT_EQ_INT(g_mock.last_ts_planes, planes);
            EXPECT_EQ_INT(g_mock.last_ts_grain, grain);
            EXPECT_EQ_INT(g_mock.last_ts_pass_mode, pass_mode);

            float expected_base = 12.0f * 0.25f + 7.0f + (float)(planes * 100 + grain * 10 + pass_mode);
            for (int i = 0; i < (int)c_len; i++) {
                EXPECT_TRUE(c_f32_buf[i] == (expected_base + (float)i));
            }
        }
    }

    /* Negative signed scalars propagate intact and oversized primIn is accepted */
    mock_reset();
    fill_gemm_ts_int8_prim_in(
        prim_raw, 16u, 2u, 28u, 2u,
        -1, INT32_MIN, -3, -2, -4, -99);
    remote_arg pra[5];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = prim_raw;
    pra[0].buf.nLen = sizeof(prim_raw);
    pra[1].buf.pv = a_i8;
    pra[1].buf.nLen = 16u;
    pra[2].buf.pv = a_sc_buf;
    pra[2].buf.nLen = 2u * sizeof(float);
    pra[3].buf.pv = b_ptq;
    pra[3].buf.nLen = 28u;
    pra[4].buf.pv = c_f32_buf;
    pra[4].buf.nLen = 2u * sizeof(float);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.ts_int8_calls, 1);
    EXPECT_EQ_INT(g_mock.last_ts_m, -1);
    EXPECT_EQ_INT(g_mock.last_ts_k, INT32_MIN);
    EXPECT_EQ_INT(g_mock.last_ts_n, -3);
    EXPECT_EQ_INT(g_mock.last_ts_planes, -2);
    EXPECT_EQ_INT(g_mock.last_ts_grain, -4);
    EXPECT_EQ_INT(g_mock.last_ts_pass_mode, -99);

    /* Zero-length on ALL sequences with misaligned non-NULL pointers safely gated to NULL */
    mock_reset();
    uint8_t raw_misaligned[16] = {0};
    uint8_t *aligned4 = raw_misaligned + ((4u - ((uintptr_t)raw_misaligned & 3u)) & 3u);
    uint8_t *odd_ptr = aligned4 + 1;
    fill_gemm_ts_int8_prim_in(prim_raw, 0u, 0u, 0u, 0u, 0, 0, 0, 0, 0, 0);
    pra[0].buf.pv = prim_raw;
    pra[0].buf.nLen = 40u;
    for (int i = 1; i <= 4; i++) {
        pra[i].buf.pv = odd_ptr;
        pra[i].buf.nLen = 0u;
    }
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.ts_int8_calls, 1);
    EXPECT_TRUE(g_mock.last_ts_a == NULL);
    EXPECT_EQ_INT(g_mock.last_ts_a_len, 0);
    EXPECT_TRUE(g_mock.last_ts_a_sc == NULL);
    EXPECT_EQ_INT(g_mock.last_ts_a_sc_len, 0);
    EXPECT_TRUE(g_mock.last_ts_b == NULL);
    EXPECT_EQ_INT(g_mock.last_ts_b_len, 0);
    EXPECT_TRUE(g_mock.last_ts_c == NULL);
    EXPECT_EQ_INT(g_mock.last_ts_c_len, 0);

    /* Zero-length on ALL sequences with NULL pointers and nLen == 0 */
    mock_reset();
    for (int i = 1; i <= 4; i++) {
        pra[i].buf.pv = NULL;
        pra[i].buf.nLen = 0u;
    }
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.ts_int8_calls, 1);
    EXPECT_TRUE(g_mock.last_ts_a == NULL);
    EXPECT_TRUE(g_mock.last_ts_a_sc == NULL);
    EXPECT_TRUE(g_mock.last_ts_b == NULL);
    EXPECT_TRUE(g_mock.last_ts_c == NULL);
}

static void test_gemm_ts_int8_validation_and_alignment(void)
{
    mock_reset();

    uint8_t prim_in[40];
    uint8_t raw_a[20] = {0};
    uint8_t raw_sc[32] = {0};
    uint8_t raw_b[32] = {0};
    uint8_t raw_c[32] = {0};

    uint8_t *align4_sc = raw_sc + ((4u - ((uintptr_t)raw_sc & 3u)) & 3u);
    uint8_t *align4_c  = raw_c  + ((4u - ((uintptr_t)raw_c  & 3u)) & 3u);

    remote_arg pra[5];
    memset(pra, 0, sizeof(pra));
    fill_gemm_ts_int8_prim_in(prim_in, 16u, 4u, 28u, 4u, 1, 128, 1, 1, 0, 0);
    pra[0].buf.pv = prim_in;
    pra[0].buf.nLen = 40u;
    pra[1].buf.pv = raw_a;
    pra[1].buf.nLen = 16u; /* 16 * 1 */
    pra[2].buf.pv = align4_sc;
    pra[2].buf.nLen = 16u; /* 4 * 4 */
    pra[3].buf.pv = raw_b;
    pra[3].buf.nLen = 28u; /* 28 * 1 */
    pra[4].buf.pv = align4_c;
    pra[4].buf.nLen = 16u; /* 4 * 4 */

    /* Truncated primIn: 39 bytes (plus 36 bytes from method 3 and 24 bytes from method 1) */
    pra[0].buf.nLen = 39u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    pra[0].buf.nLen = 36u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    pra[0].buf.nLen = 24u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);

    /* NULL primIn with nLen = 40 */
    pra[0].buf.pv = NULL;
    pra[0].buf.nLen = 40u;
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    pra[0].buf.pv = prim_in;

    /* > INT32_MAX sequence lengths on EVERY sequence (even with SIZE_MAX nLen) */
    for (int i = 1; i <= 4; i++) {
        pra[i].buf.nLen = SIZE_MAX;
    }
    fill_gemm_ts_int8_prim_in(prim_in, 0x80000000u, 4u, 28u, 4u, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    fill_gemm_ts_int8_prim_in(prim_in, 0xFFFFFFFFu, 4u, 28u, 4u, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    fill_gemm_ts_int8_prim_in(prim_in, 16u, 0x80000000u, 28u, 4u, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    fill_gemm_ts_int8_prim_in(prim_in, 16u, 4u, 0x80000000u, 4u, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    fill_gemm_ts_int8_prim_in(prim_in, 16u, 4u, 28u, 0x80000000u, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    fill_gemm_ts_int8_prim_in(prim_in, 16u, 4u, 28u, 0xFFFFFFFFu, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);

    /* Restore exact buffer lengths */
    const size_t exact_lens[5] = {40u, 16u, 16u, 28u, 16u};
    for (int i = 1; i <= 4; i++) {
        pra[i].buf.nLen = exact_lens[i];
    }

    /* size_t multiplication overflow (0x40000000u / 0x40000001u * sizeof(float) wraparound on 32-bit size_t) */
    fill_gemm_ts_int8_prim_in(prim_in, 0x7FFFFFFFu, 4u, 28u, 4u, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    fill_gemm_ts_int8_prim_in(prim_in, 16u, 0x40000000u, 28u, 4u, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    fill_gemm_ts_int8_prim_in(prim_in, 16u, 0x40000001u, 28u, 4u, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    fill_gemm_ts_int8_prim_in(prim_in, 16u, 0x7FFFFFFFu, 28u, 4u, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    fill_gemm_ts_int8_prim_in(prim_in, 16u, 4u, 0x7FFFFFFFu, 4u, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    fill_gemm_ts_int8_prim_in(prim_in, 16u, 4u, 28u, 0x40000000u, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    fill_gemm_ts_int8_prim_in(prim_in, 16u, 4u, 28u, 0x40000001u, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    fill_gemm_ts_int8_prim_in(prim_in, 16u, 4u, 28u, 0x7FFFFFFFu, 1, 128, 1, 1, 0, 0);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);

    /* Short by 1 byte on EVERY sequence buffer (pra[1..4]) */
    fill_gemm_ts_int8_prim_in(prim_in, 16u, 4u, 28u, 4u, 1, 128, 1, 1, 0, 0);
    for (int i = 1; i <= 4; i++) {
        pra[i].buf.nLen = exact_lens[i] - 1u;
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
        pra[i].buf.nLen = exact_lens[i];
    }

    /* NULL pointer on EVERY sequence buffer when length > 0 */
    for (int i = 1; i <= 4; i++) {
        void *saved = pra[i].buf.pv;
        pra[i].buf.pv = NULL;
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
        pra[i].buf.pv = saved;
    }

    /* Non-4-byte alignment on A_sc (pra[2]): offsets +1, +2, +3 must all fail */
    for (size_t off = 1u; off <= 3u; off++) {
        pra[2].buf.pv = align4_sc + off;
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    }
    pra[2].buf.pv = align4_sc;

    /* Non-4-byte alignment on C_f32 (pra[4]): offsets +1, +2, +3 must all fail */
    for (size_t off = 1u; off <= 3u; off++) {
        pra[4].buf.pv = align4_c + off;
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_EBADPARM);
    }
    pra[4].buf.pv = align4_c;

    EXPECT_EQ_INT(g_mock.ts_int8_calls, 0);

    /* Exact aligned call now succeeds */
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x05040100u, pra), AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.ts_int8_calls, 1);
}

static void test_nonzero_method_attr_dispatches(void)
{
    uint8_t rout[4] = {0};
    uint8_t prim_in[24];
    uint8_t prim_bf16[36];
    uint8_t prim_list[24];
    uint8_t prim_ts[40];
    fill_gemm_prim_in(prim_in, 2u, 4u, 2u, 32, 512, 64);
    fill_gemm_bf16_prim_in(prim_bf16, 2u, 4u, 2u, 32, 512, 64, 512, 64, 0);
    fill_gemm_bf16_list_prim_in(prim_list, 2u, 4u, 0u, 0u, 2u, 11u);
    fill_gemm_ts_int8_prim_in(prim_ts, 4u, 2u, 4u, 2u, 1, 128, 1, 1, 0, 0);
    uint16_t a_buf[2] = {1, 2};
    uint8_t b_buf[4] = {3, 4, 5, 6};
    int32_t ops_buf[11] = {1, 32, 512, 512, 64, 64, 0, 0, 0, 0, 0};
    uint16_t c_buf[2] = {0, 0};
    float a_sc_buf[2] = {1.0f, 2.0f};
    float c_f32_buf[2] = {0.0f, 0.0f};

    remote_arg pra_open[1];
    memset(pra_open, 0, sizeof(pra_open));
    pra_open[0].buf.pv = rout;
    pra_open[0].buf.nLen = sizeof(rout);

    remote_arg pra_gemm[4];
    memset(pra_gemm, 0, sizeof(pra_gemm));
    pra_gemm[0].buf.pv = prim_in;
    pra_gemm[0].buf.nLen = sizeof(prim_in);
    pra_gemm[1].buf.pv = a_buf;
    pra_gemm[1].buf.nLen = sizeof(a_buf);
    pra_gemm[2].buf.pv = b_buf;
    pra_gemm[2].buf.nLen = sizeof(b_buf);
    pra_gemm[3].buf.pv = c_buf;
    pra_gemm[3].buf.nLen = sizeof(c_buf);

    remote_arg pra_bf16[4];
    memset(pra_bf16, 0, sizeof(pra_bf16));
    pra_bf16[0].buf.pv = prim_bf16;
    pra_bf16[0].buf.nLen = sizeof(prim_bf16);
    pra_bf16[1].buf.pv = a_buf;
    pra_bf16[1].buf.nLen = sizeof(a_buf);
    pra_bf16[2].buf.pv = b_buf;
    pra_bf16[2].buf.nLen = sizeof(b_buf);
    pra_bf16[3].buf.pv = c_buf;
    pra_bf16[3].buf.nLen = sizeof(c_buf);

    remote_arg pra_list[7];
    memset(pra_list, 0, sizeof(pra_list));
    pra_list[0].buf.pv = prim_list;
    pra_list[0].buf.nLen = sizeof(prim_list);
    pra_list[1].buf.pv = a_buf;
    pra_list[1].buf.nLen = sizeof(a_buf);
    pra_list[2].buf.pv = b_buf;
    pra_list[2].buf.nLen = sizeof(b_buf);
    pra_list[3].buf.pv = NULL;
    pra_list[3].buf.nLen = 0u;
    pra_list[4].buf.pv = NULL;
    pra_list[4].buf.nLen = 0u;
    pra_list[5].buf.pv = ops_buf;
    pra_list[5].buf.nLen = sizeof(ops_buf);
    pra_list[6].buf.pv = c_buf;
    pra_list[6].buf.nLen = sizeof(c_buf);

    remote_arg pra_ts[5];
    memset(pra_ts, 0, sizeof(pra_ts));
    pra_ts[0].buf.pv = prim_ts;
    pra_ts[0].buf.nLen = sizeof(prim_ts);
    pra_ts[1].buf.pv = b_buf;
    pra_ts[1].buf.nLen = sizeof(b_buf);
    pra_ts[2].buf.pv = a_sc_buf;
    pra_ts[2].buf.nLen = sizeof(a_sc_buf);
    pra_ts[3].buf.pv = b_buf;
    pra_ts[3].buf.nLen = sizeof(b_buf);
    pra_ts[4].buf.pv = c_f32_buf;
    pra_ts[4].buf.nLen = sizeof(c_f32_buf);

    for (uint32_t attr = 1u; attr <= 7u; attr++) {
        mock_reset();
        g_mock.open_lock_api_out = (int)attr;

        uint32_t sc_open    = REMOTE_SCALARS_MAKEX(attr, 0, 0, 1, 0, 0);
        uint32_t sc_gemm    = REMOTE_SCALARS_MAKEX(attr, 1, 3, 1, 0, 0);
        uint32_t sc_close   = REMOTE_SCALARS_MAKEX(attr, 2, 0, 0, 0, 0);
        uint32_t sc_bf16    = REMOTE_SCALARS_MAKEX(attr, 3, 3, 1, 0, 0);
        uint32_t sc_list    = REMOTE_SCALARS_MAKEX(attr, 4, 6, 1, 0, 0);
        uint32_t sc_ts_int8 = REMOTE_SCALARS_MAKEX(attr, 5, 4, 1, 0, 0);

        EXPECT_EQ_INT(hmx_prefill_skel_invoke(sc_open, pra_open), AEE_SUCCESS);
        EXPECT_EQ_INT(fastrpc_load_i32_le(rout, 0u), (int)attr);
        EXPECT_EQ_INT(g_mock.open_calls, 1);

        EXPECT_EQ_INT(hmx_prefill_skel_invoke(sc_gemm, pra_gemm), AEE_SUCCESS);
        EXPECT_EQ_INT(g_mock.gemm_calls, 1);

        EXPECT_EQ_INT(hmx_prefill_skel_invoke(sc_close, NULL), AEE_SUCCESS);
        EXPECT_EQ_INT(g_mock.close_calls, 1);

        EXPECT_EQ_INT(hmx_prefill_skel_invoke(sc_bf16, pra_bf16), AEE_SUCCESS);
        EXPECT_EQ_INT(g_mock.bf16_calls, 1);

        EXPECT_EQ_INT(hmx_prefill_skel_invoke(sc_list, pra_list), AEE_SUCCESS);
        EXPECT_EQ_INT(g_mock.list_calls, 1);

        EXPECT_EQ_INT(hmx_prefill_skel_invoke(sc_ts_int8, pra_ts), AEE_SUCCESS);
        EXPECT_EQ_INT(g_mock.ts_int8_calls, 1);
    }
}

int main(void)
{
    RUN_TEST(test_scalar_words_match_bridge);
    RUN_TEST(test_struct_sizes);
    RUN_TEST(test_le_pack_unpack_helpers);
    RUN_TEST(test_open_session_happy_path);
    RUN_TEST(test_open_session_error_does_not_clobber_rout);
    RUN_TEST(test_gemm_q4_happy_path);
    RUN_TEST(test_close_session_happy_path_and_null_pra);
    RUN_TEST(test_modver_probe_safe);
    RUN_TEST(test_error_propagation);
    RUN_TEST(test_wrong_scalars_all_methods);
    RUN_TEST(test_unknown_methods_6_to_31);
    RUN_TEST(test_open_session_bad_rout);
    RUN_TEST(test_gemm_bad_prim_in_and_lengths);
    RUN_TEST(test_size_t_overflow_and_short_buffers);
    RUN_TEST(test_null_and_misaligned_sequence_buffers);
    RUN_TEST(test_gemm_q4_bf16_happy_path_and_strides);
    RUN_TEST(test_gemm_q4_bf16_list_happy_paths);
    RUN_TEST(test_gemm_bf16_validation_and_alignment);
    RUN_TEST(test_gemm_bf16_list_validation_and_alignment);
    RUN_TEST(test_gemm_ts_int8_happy_paths);
    RUN_TEST(test_gemm_ts_int8_validation_and_alignment);
    RUN_TEST(test_nonzero_method_attr_dispatches);

    printf("\nDispatcher tests: %d run, %d failed\n", g_tests_run, g_tests_failed);
    return (g_tests_failed == 0) ? 0 : 1;
}
