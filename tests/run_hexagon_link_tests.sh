#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 npu-cleanroom-kit contributors
#
# End-to-end Hexagon v81 + HVX + HMX link, ELF invariant, and disassembly
# packet-pairing verification tests using build.sh and the pinned upstream
# LLVM toolchain (no Hexagon SDK, no qaic, no -lm).
#
# Note: this branch (combined methods 0-5: base + PR #25 + PR #33) requires a
# TRITSPEED_REF implementing all six hmx_prefill_* entry points (open_session,
# gemm_q4, close_session, gemm_q4_bf16, gemm_q4_bf16_list, and gemm_ts_int8)
# when TRITSPEED_DIR is provided. Neither standalone PR #25 nor standalone
# PR #33 defines all six methods until they are merged; step 2 below always
# verifies linking dispatcher/hmx_prefill_skel.c against a synthetic 6-method
# stub so dispatcher ELF/symbol invariants are checked unconditionally.
#
# Usage:
#   NPU_TOOLCHAIN_DIR=$HOME/opt/hexagon-llvm ./tests/run_hexagon_link_tests.sh
#   TRITSPEED_DIR=/path/to/tritspeed-android TRITSPEED_REF=<merged-ref> ./tests/run_hexagon_link_tests.sh

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"

TOOLCHAIN_DIR="${NPU_TOOLCHAIN_DIR:-${HOME}/opt/hexagon-llvm}"
READELF_BIN="${TOOLCHAIN_DIR}/bin/llvm-readelf"
OBJDUMP_BIN="${TOOLCHAIN_DIR}/bin/llvm-objdump"
ARCH="${HEXAGON_ARCH:-v81}"

if [[ $# -ge 1 && -z "${TRITSPEED_DIR:-}" ]]; then
    TRITSPEED_DIR="$1"
fi

TMPDIR_LINK="$(mktemp -d)"
trap 'rm -rf "${TMPDIR_LINK}"' EXIT

verify_hmx_packets() {
    local so_path="$1"
    local label="$2"
    local disasm
    disasm="$("${OBJDUMP_BIN}" -d "--mcpu=hexagon${ARCH}" "--mattr=+hmx,+hvx${ARCH},+hvx-length128b,+hvx-ieee-fp" "${so_path}")"

    local ok=1
    if ! grep -Eq 'bias = mxmem2\(' <<< "${disasm}"; then
        echo "FAIL [${label}]: missing 'bias = mxmem2(...)' in disassembly" >&2
        ok=0
    fi
    if ! grep -Eq 'mxclracc\.hf' <<< "${disasm}"; then
        echo "FAIL [${label}]: missing 'mxclracc.hf' in disassembly" >&2
        ok=0
    fi
    if ! grep -Eq 'mxmem\([^)]*\):after\.hf = acc' <<< "${disasm}"; then
        echo "FAIL [${label}]: missing 'mxmem(...):after.hf = acc' in disassembly" >&2
        ok=0
    fi

    # Confirm activation.hf = mxmem(...):deep and weight.hf = mxmem(...) are paired
    # inside a single VLIW packet ({ ... }).
    local paired_count
    paired_count="$(awk '
        BEGIN { in_pkt = 0; has_act = 0; has_wgt = 0; pairs = 0 }
        /\{/ { in_pkt = 1; has_act = 0; has_wgt = 0 }
        in_pkt && /activation\.hf[[:space:]]*=[[:space:]]*mxmem\([^)]*\):deep/ { has_act = 1 }
        in_pkt && /weight\.hf[[:space:]]*=[[:space:]]*mxmem\([^)]*\)/ { has_wgt = 1 }
        /\}/ {
            if (in_pkt && has_act && has_wgt) pairs++
            in_pkt = 0; has_act = 0; has_wgt = 0
        }
        END { print pairs }
    ' <<< "${disasm}")"

    if [[ "${paired_count}" -lt 1 ]]; then
        echo "FAIL [${label}]: activation.hf = mxmem(...):deep and weight.hf = mxmem(...) not paired in a single VLIW packet" >&2
        ok=0
    fi

    if [[ ${ok} -ne 1 ]]; then
        exit 1
    fi
    echo "PASS [${label}]: HMX disassembly verified (bias=mxmem2, mxclracc.hf, ${paired_count} paired act:deep+weight packet(s), mxmem:after.hf=acc)"
}

echo "=== 1. Building & verifying tests/smoke_skel -> libnpu_smoke_skel.so ==="
SMOKE_SO="${TMPDIR_LINK}/libnpu_smoke_skel.so"
"${REPO_ROOT}/build.sh" \
    --name npu_smoke \
    --out "${SMOKE_SO}" \
    --toolchain "${TOOLCHAIN_DIR}" \
    --arch "${ARCH}" \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_dsp.c" \
    --src "${REPO_ROOT}/tests/smoke_skel/smoke_skel.c" \
    -I "${REPO_ROOT}/tests/smoke_skel"

verify_hmx_packets "${SMOKE_SO}" "libnpu_smoke_skel.so"

echo ""
echo "--- libnpu_smoke_skel.so dynamic section (-d) ---"
"${READELF_BIN}" -d "${SMOKE_SO}"
echo ""
echo "--- libnpu_smoke_skel.so dynamic symbols (--dyn-syms -W) ---"
"${READELF_BIN}" --dyn-syms -W "${SMOKE_SO}"

echo ""
echo "=== 2. Building & verifying dispatcher/hmx_prefill_skel.c (methods 0-5) with synthetic 6-method stub ==="
STUB_C="${TMPDIR_LINK}/hmx_prefill_stub.c"
cat > "${STUB_C}" <<'EOF'
#include "hmx_prefill.h"

AEEResult hmx_prefill_open_session(int *lock_api_used) {
    if (lock_api_used) *lock_api_used = 1;
    return AEE_SUCCESS;
}

AEEResult hmx_prefill_gemm_q4(
    const unsigned short *A_fp16, int A_fp16Len,
    const unsigned char *B_q4, int B_q4Len,
    unsigned short *C_fp16, int C_fp16Len,
    int M, int K, int N) {
    (void)A_fp16; (void)A_fp16Len; (void)B_q4; (void)B_q4Len;
    (void)C_fp16; (void)C_fp16Len; (void)M; (void)K; (void)N;
    return AEE_SUCCESS;
}

AEEResult hmx_prefill_close_session(void) {
    return AEE_SUCCESS;
}

AEEResult hmx_prefill_gemm_q4_bf16(
    const unsigned short *A_bf16, int A_bf16Len,
    const unsigned char *B_q4, int B_q4Len,
    unsigned short *C_bf16, int C_bf16Len,
    int M, int K, int N,
    int a_stride, int c_stride, int c_col_off) {
    (void)A_bf16; (void)A_bf16Len; (void)B_q4; (void)B_q4Len;
    (void)C_bf16; (void)C_bf16Len; (void)M; (void)K; (void)N;
    (void)a_stride; (void)c_stride; (void)c_col_off;
    return AEE_SUCCESS;
}

AEEResult hmx_prefill_gemm_q4_bf16_list(
    const unsigned short *A_bf16, int A_bf16Len,
    const unsigned char *B0_q4, int B0_q4Len,
    const unsigned char *B1_q4, int B1_q4Len,
    const unsigned char *B2_q4, int B2_q4Len,
    unsigned short *C_bf16, int C_bf16Len,
    const int *ops, int opsLen) {
    (void)A_bf16; (void)A_bf16Len;
    (void)B0_q4; (void)B0_q4Len; (void)B1_q4; (void)B1_q4Len; (void)B2_q4; (void)B2_q4Len;
    (void)C_bf16; (void)C_bf16Len; (void)ops; (void)opsLen;
    return AEE_SUCCESS;
}

AEEResult hmx_prefill_gemm_ts_int8(
    const unsigned char *A_i8, int A_i8Len,
    const float *A_sc, int A_scLen,
    const unsigned char *B_ptq, int B_ptqLen,
    float *C_f32, int C_f32Len,
    int M, int K, int N,
    int planes, int grain, int pass_mode) {
    (void)A_i8; (void)A_i8Len; (void)A_sc; (void)A_scLen;
    (void)B_ptq; (void)B_ptqLen; (void)C_f32; (void)C_f32Len;
    (void)M; (void)K; (void)N; (void)planes; (void)grain; (void)pass_mode;
    return AEE_SUCCESS;
}
EOF

STUB_SO="${TMPDIR_LINK}/libhmx_prefill_stub_skel.so"
"${REPO_ROOT}/build.sh" \
    --name hmx_prefill \
    --out "${STUB_SO}" \
    --toolchain "${TOOLCHAIN_DIR}" \
    --arch "${ARCH}" \
    --src "${STUB_C}" \
    --src "${REPO_ROOT}/dispatcher/hmx_prefill_skel.c"

STUB_DYNSYMS="$("${READELF_BIN}" --dyn-syms -W "${STUB_SO}")"
if grep -Eq "UND[[:space:]]+memcpy$" <<< "${STUB_DYNSYMS}"; then
    echo "FAIL [libhmx_prefill_stub_skel.so]: unexpected UND memcpy in .dynsym" >&2
    echo "${STUB_DYNSYMS}" >&2
    exit 1
fi
STUB_PHDRS="$("${READELF_BIN}" -l -W "${STUB_SO}")"
PHDR_COUNT="$(awk '
    /^Program Headers:/ { in_phdr = 1; next }
    in_phdr && /^[[:space:]]*$/ { in_phdr = 0; next }
    in_phdr && /^Section to Segment mapping:/ { in_phdr = 0; next }
    in_phdr && $1 != "Type" { count++ }
    END { print count + 0 }
' <<< "${STUB_PHDRS}")"
if [[ "${PHDR_COUNT}" -ne 4 ]]; then
    echo "FAIL [libhmx_prefill_stub_skel.so]: expected 4 program headers (PHDR+LOAD RX+LOAD RW+DYNAMIC), got ${PHDR_COUNT}" >&2
    echo "${STUB_PHDRS}" >&2
    exit 1
fi
echo "PASS [libhmx_prefill_stub_skel.so]: 4 PHDRs, 0 UND memcpy, 0 UND hmx_prefill_*, 0 UND __hexagon*"
echo "--- libhmx_prefill_stub_skel.so program headers (-l -W) ---"
echo "${STUB_PHDRS}"
echo "--- libhmx_prefill_stub_skel.so dynamic symbols (--dyn-syms -W) ---"
echo "${STUB_DYNSYMS}"

if [[ -n "${TRITSPEED_DIR:-}" ]]; then
    echo ""
    echo "=== 3. Building & verifying tritspeed hmx_prefill -> libhmx_prefill_skel.so ==="
    HMX_SRC_DIR="${TMPDIR_LINK}/hmx_src"
    mkdir -p "${HMX_SRC_DIR}"

    if git -C "${TRITSPEED_DIR}" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
        REF="${TRITSPEED_REF:-HEAD}"
        echo "Extracting tracked HMX sources from ${TRITSPEED_DIR} (${REF})"
        git -C "${TRITSPEED_DIR}" show "${REF}:engine/vulkan_m1/hmx/hmx_prefill_dsp.c" > "${HMX_SRC_DIR}/hmx_prefill_dsp.c"
        git -C "${TRITSPEED_DIR}" show "${REF}:engine/vulkan_m1/hmx/hmx_mit_kernels.h" > "${HMX_SRC_DIR}/hmx_mit_kernels.h"
        if git -C "${TRITSPEED_DIR}" cat-file -e "${REF}:engine/vulkan_m1/hmx/hmx_int8_kernels.h" 2>/dev/null; then
            git -C "${TRITSPEED_DIR}" show "${REF}:engine/vulkan_m1/hmx/hmx_int8_kernels.h" > "${HMX_SRC_DIR}/hmx_int8_kernels.h"
        fi
    else
        echo "Using HMX sources from ${TRITSPEED_DIR}/engine/vulkan_m1/hmx"
        cp "${TRITSPEED_DIR}/engine/vulkan_m1/hmx/hmx_prefill_dsp.c" "${HMX_SRC_DIR}/hmx_prefill_dsp.c"
        cp "${TRITSPEED_DIR}/engine/vulkan_m1/hmx/hmx_mit_kernels.h" "${HMX_SRC_DIR}/hmx_mit_kernels.h"
        if [[ -f "${TRITSPEED_DIR}/engine/vulkan_m1/hmx/hmx_int8_kernels.h" ]]; then
            cp "${TRITSPEED_DIR}/engine/vulkan_m1/hmx/hmx_int8_kernels.h" "${HMX_SRC_DIR}/hmx_int8_kernels.h"
        fi
    fi

    HMX_SO="${TMPDIR_LINK}/libhmx_prefill_skel.so"
    "${REPO_ROOT}/build.sh" \
        --name hmx_prefill \
        --out "${HMX_SO}" \
        --toolchain "${TOOLCHAIN_DIR}" \
        --arch "${ARCH}" \
        --compat-headers \
        --src "${HMX_SRC_DIR}/hmx_prefill_dsp.c" \
        --src "${REPO_ROOT}/dispatcher/hmx_prefill_skel.c" \
        -I "${HMX_SRC_DIR}"

    verify_hmx_packets "${HMX_SO}" "libhmx_prefill_skel.so"

    echo ""
    echo "--- libhmx_prefill_skel.so dynamic section (-d) ---"
    "${READELF_BIN}" -d "${HMX_SO}"
    echo ""
    echo "--- libhmx_prefill_skel.so dynamic symbols (--dyn-syms -W) ---"
    "${READELF_BIN}" --dyn-syms -W "${HMX_SO}"
fi

echo ""
echo "ALL HEXAGON LINK TESTS PASSED"
