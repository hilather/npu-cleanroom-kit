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
} mock_state_t;

static mock_state_t g_mock;

static void mock_reset(void)
{
    memset(&g_mock, 0, sizeof(g_mock));
    g_mock.open_ret = AEE_SUCCESS;
    g_mock.gemm_ret = AEE_SUCCESS;
    g_mock.close_ret = AEE_SUCCESS;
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

/* ---- Tests ---- */

static void test_scalar_words_match_bridge(void)
{
    /* Exact scalar words sent by tritspeed-android engine/vulkan_m1/vk_hmx_bridge.c */
    uint32_t sc_open  = REMOTE_SCALARS_MAKEX(0, 0, 0, 1, 0, 0);
    uint32_t sc_gemm  = REMOTE_SCALARS_MAKEX(0, 1, 3, 1, 0, 0);
    uint32_t sc_close = REMOTE_SCALARS_MAKEX(0, 2, 0, 0, 0, 0);

    EXPECT_EQ_U32(sc_open,  0x00000100u);
    EXPECT_EQ_U32(sc_gemm,  0x01030100u);
    EXPECT_EQ_U32(sc_close, 0x02000000u);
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

    /* Valid scalars for open_session and gemm_q4 but NULL pra */
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x00000100u, NULL), AEE_EBADPARM);
    EXPECT_EQ_INT(hmx_prefill_skel_invoke(0x01030100u, NULL), AEE_EBADPARM);
    EXPECT_EQ_INT(g_mock.open_calls, 0);
    EXPECT_EQ_INT(g_mock.gemm_calls, 0);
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
}

static void test_wrong_scalars_all_methods(void)
{
    mock_reset();

    uint8_t prim_in[24];
    fill_gemm_prim_in(prim_in, 1u, 1u, 1u, 32, 512, 64);
    uint16_t a_buf[1] = {0};
    uint8_t b_buf[1] = {0};
    uint16_t c_buf[1] = {0};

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

    EXPECT_EQ_INT(g_mock.open_calls, 0);
    EXPECT_EQ_INT(g_mock.gemm_calls, 0);
    EXPECT_EQ_INT(g_mock.close_calls, 0);
}

static void test_unknown_methods_3_to_31(void)
{
    mock_reset();
    for (uint32_t method = 3u; method <= 31u; method++) {
        uint32_t sc0 = REMOTE_SCALARS_MAKEX(0, method, 0, 0, 0, 0);
        uint32_t sc1 = REMOTE_SCALARS_MAKEX(5, method, 3, 1, 2, 1);
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(sc0, NULL), AEE_EUNSUPPORTED);
        EXPECT_EQ_INT(hmx_prefill_skel_invoke(sc1, NULL), AEE_EUNSUPPORTED);
    }
    EXPECT_EQ_INT(g_mock.open_calls, 0);
    EXPECT_EQ_INT(g_mock.gemm_calls, 0);
    EXPECT_EQ_INT(g_mock.close_calls, 0);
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

static void test_nonzero_method_attr_dispatches(void)
{
    uint8_t rout[4] = {0};
    uint8_t prim_in[24];
    fill_gemm_prim_in(prim_in, 2u, 4u, 2u, 32, 512, 64);
    uint16_t a_buf[2] = {1, 2};
    uint8_t b_buf[4] = {3, 4, 5, 6};
    uint16_t c_buf[2] = {0, 0};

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

    for (uint32_t attr = 1u; attr <= 7u; attr++) {
        mock_reset();
        g_mock.open_lock_api_out = (int)attr;

        uint32_t sc_open  = REMOTE_SCALARS_MAKEX(attr, 0, 0, 1, 0, 0);
        uint32_t sc_gemm  = REMOTE_SCALARS_MAKEX(attr, 1, 3, 1, 0, 0);
        uint32_t sc_close = REMOTE_SCALARS_MAKEX(attr, 2, 0, 0, 0, 0);

        EXPECT_EQ_INT(hmx_prefill_skel_invoke(sc_open, pra_open), AEE_SUCCESS);
        EXPECT_EQ_INT(fastrpc_load_i32_le(rout, 0u), (int)attr);
        EXPECT_EQ_INT(g_mock.open_calls, 1);

        EXPECT_EQ_INT(hmx_prefill_skel_invoke(sc_gemm, pra_gemm), AEE_SUCCESS);
        EXPECT_EQ_INT(g_mock.gemm_calls, 1);

        EXPECT_EQ_INT(hmx_prefill_skel_invoke(sc_close, NULL), AEE_SUCCESS);
        EXPECT_EQ_INT(g_mock.close_calls, 1);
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
    RUN_TEST(test_unknown_methods_3_to_31);
    RUN_TEST(test_open_session_bad_rout);
    RUN_TEST(test_gemm_bad_prim_in_and_lengths);
    RUN_TEST(test_size_t_overflow_and_short_buffers);
    RUN_TEST(test_null_and_misaligned_sequence_buffers);
    RUN_TEST(test_nonzero_method_attr_dispatches);

    printf("\nDispatcher tests: %d run, %d failed\n", g_tests_run, g_tests_failed);
    return (g_tests_failed == 0) ? 0 : 1;
}
