/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 npu-cleanroom-kit contributors
 *
 * Host-side unit tests for the clean-room smoke FastRPC skeleton dispatcher
 * (tests/smoke_skel/smoke_skel.c).
 */

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fastrpc_dispatch.h"
#include "smoke_skel.h"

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

#define RUN_TEST(fn)                                    \
    do {                                                \
        int _before = g_tests_failed;                   \
        g_tests_run++;                                  \
        fn();                                           \
        if (g_tests_failed == _before) {                \
            printf("PASS %s\n", #fn);                   \
        }                                               \
    } while (0)

/* ---- Mock implementations for npu_smoke_* ---- */

typedef struct {
    int open_calls;
    int open_ret;
    int open_lock_api_out;
    unsigned int open_vtcm_bytes_out;

    int tile_calls;
    int tile_ret;
    const unsigned short *last_act;
    int last_act_len;
    const unsigned short *last_wgt;
    int last_wgt_len;
    unsigned short *last_out;
    int last_out_len;
    bool tile_write_pattern;

    int close_calls;
    int close_ret;
} smoke_mock_t;

static smoke_mock_t g_mock;

static void mock_reset(void)
{
    memset(&g_mock, 0, sizeof(g_mock));
    g_mock.open_ret = AEE_SUCCESS;
    g_mock.tile_ret = AEE_SUCCESS;
    g_mock.close_ret = AEE_SUCCESS;
}

int npu_smoke_open(int *lock_api_used, unsigned int *vtcm_bytes)
{
    g_mock.open_calls++;
    if (lock_api_used != NULL) {
        *lock_api_used = g_mock.open_lock_api_out;
    }
    if (vtcm_bytes != NULL) {
        *vtcm_bytes = g_mock.open_vtcm_bytes_out;
    }
    return g_mock.open_ret;
}

int npu_smoke_hmx_tile(
    const unsigned short *act_tile, int act_len,
    const unsigned short *wgt_tile, int wgt_len,
    unsigned short *out_tile, int out_len)
{
    g_mock.tile_calls++;
    g_mock.last_act = act_tile;
    g_mock.last_act_len = act_len;
    g_mock.last_wgt = wgt_tile;
    g_mock.last_wgt_len = wgt_len;
    g_mock.last_out = out_tile;
    g_mock.last_out_len = out_len;

    if (g_mock.tile_ret == AEE_SUCCESS && g_mock.tile_write_pattern &&
        out_tile != NULL && out_len > 0) {
        unsigned short a0 = (act_tile != NULL && act_len > 0) ? act_tile[0] : 0u;
        unsigned short w0 = (wgt_tile != NULL && wgt_len > 0) ? wgt_tile[0] : 0u;
        for (int i = 0; i < out_len; i++) {
            out_tile[i] = (unsigned short)(a0 ^ w0 ^ (unsigned short)i);
        }
    }
    return g_mock.tile_ret;
}

int npu_smoke_close(void)
{
    g_mock.close_calls++;
    return g_mock.close_ret;
}

static void fill_tile_prim_in(
    uint8_t *dst,
    uint32_t act_len,
    uint32_t wgt_len,
    uint32_t out_len)
{
    fastrpc_store_u32_le(dst, 0u, act_len);
    fastrpc_store_u32_le(dst, 4u, wgt_len);
    fastrpc_store_u32_le(dst, 8u, out_len);
}

/* ---- Tests ---- */

static void test_open_happy_path(void)
{
    mock_reset();
    g_mock.open_lock_api_out = 3;
    g_mock.open_vtcm_bytes_out = 2u * 1024u * 1024u; /* 0x00200000 */

    uint8_t rout[12];
    memset(rout, 0xCC, sizeof(rout));
    rout[8] = 0x55u;
    rout[9] = 0x66u;
    rout[10] = 0x77u;
    rout[11] = 0x88u;

    remote_arg pra[1];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = rout;
    pra[0].buf.nLen = sizeof(rout);

    uint32_t sc_open = REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_OPEN, 0, 1, 0, 0);
    int rc = npu_smoke_skel_invoke(sc_open, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.open_calls, 1);

    EXPECT_EQ_INT(fastrpc_load_i32_le(rout, 0u), 3);
    EXPECT_EQ_U32(fastrpc_load_u32_le(rout, 4u), 0x00200000u);
    /* Trailing bytes beyond byte 8 must remain untouched */
    EXPECT_EQ_U32(rout[8], 0x55u);
    EXPECT_EQ_U32(rout[9], 0x66u);
    EXPECT_EQ_U32(rout[10], 0x77u);
    EXPECT_EQ_U32(rout[11], 0x88u);

    /* Exact 8-byte buffer at unaligned odd address */
    mock_reset();
    g_mock.open_lock_api_out = -7;
    g_mock.open_vtcm_bytes_out = 0x12345678u;
    pra[0].buf.pv = rout + 1;
    pra[0].buf.nLen = 8u;
    rc = npu_smoke_skel_invoke(sc_open, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(fastrpc_load_i32_le(rout, 1u), -7);
    EXPECT_EQ_U32(fastrpc_load_u32_le(rout, 5u), 0x12345678u);
}

static void test_open_error_does_not_clobber_rout(void)
{
    mock_reset();
    g_mock.open_ret = AEE_ERESOURCENOTFOUND;
    g_mock.open_lock_api_out = 2;
    g_mock.open_vtcm_bytes_out = 0x00100000u;

    uint8_t rout[8] = {0xDE, 0xAD, 0xBE, 0xEF, 0xCA, 0xFE, 0xBA, 0xBE};
    remote_arg pra[1];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = rout;
    pra[0].buf.nLen = sizeof(rout);

    uint32_t sc_open = REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_OPEN, 0, 1, 0, 0);
    int rc = npu_smoke_skel_invoke(sc_open, pra);
    EXPECT_EQ_INT(rc, AEE_ERESOURCENOTFOUND);
    EXPECT_EQ_INT(g_mock.open_calls, 1);

    EXPECT_EQ_U32(rout[0], 0xDEu);
    EXPECT_EQ_U32(rout[1], 0xADu);
    EXPECT_EQ_U32(rout[2], 0xBEu);
    EXPECT_EQ_U32(rout[3], 0xEFu);
    EXPECT_EQ_U32(rout[4], 0xCAu);
    EXPECT_EQ_U32(rout[5], 0xFEu);
    EXPECT_EQ_U32(rout[6], 0xBAu);
    EXPECT_EQ_U32(rout[7], 0xBEu);
}

static void test_open_bad_rout_and_scalars(void)
{
    mock_reset();
    uint8_t rout[8] = {0};
    remote_arg pra[1];
    memset(pra, 0, sizeof(pra));

    uint32_t sc_open = REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_OPEN, 0, 1, 0, 0);

    /* Short buffer (7 bytes) */
    pra[0].buf.pv = rout;
    pra[0].buf.nLen = 7u;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_open, pra), AEE_EBADPARM);

    /* Zero-length buffer */
    pra[0].buf.nLen = 0u;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_open, pra), AEE_EBADPARM);

    /* NULL pv with valid nLen */
    pra[0].buf.pv = NULL;
    pra[0].buf.nLen = 8u;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_open, pra), AEE_EBADPARM);

    /* Wrong scalar counts */
    pra[0].buf.pv = rout;
    pra[0].buf.nLen = 8u;
    const uint32_t bad_open[] = {
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_OPEN, 1, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_OPEN, 0, 0, 0, 0),
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_OPEN, 0, 2, 0, 0),
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_OPEN, 0, 1, 1, 0),
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_OPEN, 0, 1, 0, 1),
    };
    for (size_t i = 0; i < sizeof(bad_open) / sizeof(bad_open[0]); i++) {
        EXPECT_EQ_INT(npu_smoke_skel_invoke(bad_open[i], pra), AEE_EBADPARM);
    }

    EXPECT_EQ_INT(g_mock.open_calls, 0);
}

static void test_hmx_tile_happy_path_and_zero_len(void)
{
    mock_reset();
    g_mock.tile_write_pattern = true;

    uint8_t prim_raw[16];
    memset(prim_raw, 0, sizeof(prim_raw));
    uint8_t *prim_in = prim_raw + 1; /* Odd offset to verify unaligned LE load */
    fill_tile_prim_in(prim_in, 8u, 16u, 8u);

    uint16_t act_buf[8];
    uint16_t wgt_buf[16];
    uint16_t out_buf[8];
    memset(act_buf, 0, sizeof(act_buf));
    memset(wgt_buf, 0, sizeof(wgt_buf));
    memset(out_buf, 0, sizeof(out_buf));
    act_buf[0] = 0x3C00u;
    wgt_buf[0] = 0x4000u;

    remote_arg pra[4];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = prim_in;
    pra[0].buf.nLen = 12u;
    pra[1].buf.pv = act_buf;
    pra[1].buf.nLen = sizeof(act_buf);
    pra[2].buf.pv = wgt_buf;
    pra[2].buf.nLen = sizeof(wgt_buf);
    pra[3].buf.pv = out_buf;
    pra[3].buf.nLen = sizeof(out_buf);

    uint32_t sc_tile = REMOTE_SCALARS_MAKEX(3, NPU_SMOKE_METHOD_HMX_TILE, 3, 1, 0, 0);
    int rc = npu_smoke_skel_invoke(sc_tile, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.tile_calls, 1);
    EXPECT_TRUE(g_mock.last_act == act_buf);
    EXPECT_EQ_INT(g_mock.last_act_len, 8);
    EXPECT_TRUE(g_mock.last_wgt == wgt_buf);
    EXPECT_EQ_INT(g_mock.last_wgt_len, 16);
    EXPECT_TRUE(g_mock.last_out == out_buf);
    EXPECT_EQ_INT(g_mock.last_out_len, 8);

    for (int i = 0; i < 8; i++) {
        unsigned short expected = (unsigned short)(0x3C00u ^ 0x4000u ^ (unsigned short)i);
        EXPECT_EQ_U32(out_buf[i], expected);
    }

    /* Zero-length sequences with NULL pointers */
    mock_reset();
    fill_tile_prim_in(prim_raw, 0u, 0u, 0u);
    pra[0].buf.pv = prim_raw;
    pra[0].buf.nLen = sizeof(prim_raw);
    pra[1].buf.pv = NULL;
    pra[1].buf.nLen = 0u;
    pra[2].buf.pv = NULL;
    pra[2].buf.nLen = 0u;
    pra[3].buf.pv = NULL;
    pra[3].buf.nLen = 0u;

    rc = npu_smoke_skel_invoke(sc_tile, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.tile_calls, 1);
    EXPECT_TRUE(g_mock.last_act == NULL);
    EXPECT_EQ_INT(g_mock.last_act_len, 0);
    EXPECT_TRUE(g_mock.last_wgt == NULL);
    EXPECT_EQ_INT(g_mock.last_wgt_len, 0);
    EXPECT_TRUE(g_mock.last_out == NULL);
    EXPECT_EQ_INT(g_mock.last_out_len, 0);

    /* Zero-length sequences with non-NULL misaligned pointers must gate cast to NULL */
    mock_reset();
    uint8_t dummy[4] = {0};
    pra[1].buf.pv = dummy + 1;
    pra[1].buf.nLen = 0u;
    pra[2].buf.pv = dummy + 1;
    pra[2].buf.nLen = 0u;
    pra[3].buf.pv = dummy + 1;
    pra[3].buf.nLen = 0u;

    rc = npu_smoke_skel_invoke(sc_tile, pra);
    EXPECT_EQ_INT(rc, AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.tile_calls, 1);
    EXPECT_TRUE(g_mock.last_act == NULL);
    EXPECT_TRUE(g_mock.last_wgt == NULL);
    EXPECT_TRUE(g_mock.last_out == NULL);
}

static void test_hmx_tile_invalid_inputs(void)
{
    mock_reset();

    uint8_t prim_in[12];
    uint8_t raw_act[16] = {0};
    uint8_t raw_wgt[16] = {0};
    uint8_t raw_out[16] = {0};

    uint8_t *even_act = ((uintptr_t)raw_act & 1u) ? (raw_act + 1) : raw_act;
    uint8_t *even_wgt = ((uintptr_t)raw_wgt & 1u) ? (raw_wgt + 1) : raw_wgt;
    uint8_t *even_out = ((uintptr_t)raw_out & 1u) ? (raw_out + 1) : raw_out;

    fill_tile_prim_in(prim_in, 4u, 4u, 4u);

    remote_arg pra[4];
    memset(pra, 0, sizeof(pra));
    pra[0].buf.pv = prim_in;
    pra[0].buf.nLen = 12u;
    pra[1].buf.pv = even_act;
    pra[1].buf.nLen = 8u;
    pra[2].buf.pv = even_wgt;
    pra[2].buf.nLen = 8u;
    pra[3].buf.pv = even_out;
    pra[3].buf.nLen = 8u;

    uint32_t sc_tile = REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_HMX_TILE, 3, 1, 0, 0);

    /* Short or NULL primIn */
    pra[0].buf.nLen = 11u;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    pra[0].buf.nLen = 12u;
    pra[0].buf.pv = NULL;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    pra[0].buf.pv = prim_in;

    /* NULL sequence buffers with len > 0 */
    pra[1].buf.pv = NULL;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    pra[1].buf.pv = even_act;

    pra[2].buf.pv = NULL;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    pra[2].buf.pv = even_wgt;

    pra[3].buf.pv = NULL;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    pra[3].buf.pv = even_out;

    /* Misaligned odd sequence buffers */
    pra[1].buf.pv = even_act + 1;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    pra[1].buf.pv = even_act;

    pra[2].buf.pv = even_wgt + 1;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    pra[2].buf.pv = even_wgt;

    pra[3].buf.pv = even_out + 1;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    pra[3].buf.pv = even_out;

    /* Short sequence buffers (1 byte short) */
    pra[1].buf.nLen = 7u;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    pra[1].buf.nLen = 8u;

    pra[2].buf.nLen = 7u;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    pra[2].buf.nLen = 8u;

    pra[3].buf.nLen = 7u;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    pra[3].buf.nLen = 8u;

    /* Overflow / > INT32_MAX lengths */
    fill_tile_prim_in(prim_in, 0x7FFFFFFFu, 4u, 4u);
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    fill_tile_prim_in(prim_in, 4u, 0x7FFFFFFFu, 4u);
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    fill_tile_prim_in(prim_in, 4u, 4u, 0x7FFFFFFFu);
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);

    pra[1].buf.nLen = SIZE_MAX;
    pra[2].buf.nLen = SIZE_MAX;
    pra[3].buf.nLen = SIZE_MAX;
    fill_tile_prim_in(prim_in, 0x80000000u, 4u, 4u);
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    fill_tile_prim_in(prim_in, 4u, 0xFFFFFFFFu, 4u);
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);
    fill_tile_prim_in(prim_in, 4u, 4u, 0x80000000u);
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EBADPARM);

    /* Wrong scalar counts */
    fill_tile_prim_in(prim_in, 4u, 4u, 4u);
    pra[1].buf.nLen = 8u;
    pra[2].buf.nLen = 8u;
    pra[3].buf.nLen = 8u;
    const uint32_t bad_tile[] = {
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_HMX_TILE, 2, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_HMX_TILE, 4, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_HMX_TILE, 3, 0, 0, 0),
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_HMX_TILE, 3, 2, 0, 0),
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_HMX_TILE, 3, 1, 1, 0),
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_HMX_TILE, 3, 1, 0, 1),
    };
    for (size_t i = 0; i < sizeof(bad_tile) / sizeof(bad_tile[0]); i++) {
        EXPECT_EQ_INT(npu_smoke_skel_invoke(bad_tile[i], pra), AEE_EBADPARM);
    }

    EXPECT_EQ_INT(g_mock.tile_calls, 0);

    /* Error propagation from npu_smoke_hmx_tile */
    g_mock.tile_ret = AEE_EFAILED;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_tile, pra), AEE_EFAILED);
    EXPECT_EQ_INT(g_mock.tile_calls, 1);
}

static void test_close_and_modver_probe_and_unknown_methods(void)
{
    mock_reset();
    uint32_t sc_close = REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_CLOSE, 0, 0, 0, 0);

    /* close with NULL _pra */
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_close, NULL), AEE_SUCCESS);
    EXPECT_EQ_INT(g_mock.close_calls, 1);

    /* close with non-NULL _pra and error propagation */
    remote_arg dummy[1];
    memset(dummy, 0, sizeof(dummy));
    g_mock.close_ret = AEE_EBADSTATE;
    EXPECT_EQ_INT(npu_smoke_skel_invoke(sc_close, dummy), AEE_EBADSTATE);
    EXPECT_EQ_INT(g_mock.close_calls, 2);

    /* close with bad scalars */
    const uint32_t bad_close[] = {
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_CLOSE, 1, 0, 0, 0),
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_CLOSE, 0, 1, 0, 0),
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_CLOSE, 0, 0, 1, 0),
        REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_CLOSE, 0, 0, 0, 1),
    };
    for (size_t i = 0; i < sizeof(bad_close) / sizeof(bad_close[0]); i++) {
        EXPECT_EQ_INT(npu_smoke_skel_invoke(bad_close[i], NULL), AEE_EBADPARM);
    }
    EXPECT_EQ_INT(g_mock.close_calls, 2);

    /* FastRPC loader _modver=1.0 probe (sc = 0, _pra = NULL) and NULL _pra for open/hmx_tile */
    mock_reset();
    EXPECT_EQ_INT(npu_smoke_skel_invoke(0u, NULL), AEE_EBADPARM);
    EXPECT_EQ_INT(
        npu_smoke_skel_invoke(REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_OPEN, 0, 1, 0, 0), NULL),
        AEE_EBADPARM);
    EXPECT_EQ_INT(
        npu_smoke_skel_invoke(REMOTE_SCALARS_MAKEX(0, NPU_SMOKE_METHOD_HMX_TILE, 3, 1, 0, 0), NULL),
        AEE_EBADPARM);

    /* Unknown methods 3..31 */
    for (uint32_t method = 3u; method <= 31u; method++) {
        uint32_t sc0 = REMOTE_SCALARS_MAKEX(0, method, 0, 0, 0, 0);
        uint32_t sc1 = REMOTE_SCALARS_MAKEX(5, method, 3, 1, 2, 1);
        EXPECT_EQ_INT(npu_smoke_skel_invoke(sc0, NULL), AEE_EUNSUPPORTED);
        EXPECT_EQ_INT(npu_smoke_skel_invoke(sc1, NULL), AEE_EUNSUPPORTED);
    }

    EXPECT_EQ_INT(g_mock.open_calls, 0);
    EXPECT_EQ_INT(g_mock.tile_calls, 0);
    EXPECT_EQ_INT(g_mock.close_calls, 0);
}

int main(void)
{
    RUN_TEST(test_open_happy_path);
    RUN_TEST(test_open_error_does_not_clobber_rout);
    RUN_TEST(test_open_bad_rout_and_scalars);
    RUN_TEST(test_hmx_tile_happy_path_and_zero_len);
    RUN_TEST(test_hmx_tile_invalid_inputs);
    RUN_TEST(test_close_and_modver_probe_and_unknown_methods);

    printf("\nSmoke skeleton dispatcher tests: %d run, %d failed\n", g_tests_run, g_tests_failed);
    return (g_tests_failed == 0) ? 0 : 1;
}
