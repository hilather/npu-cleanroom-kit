#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 npu-cleanroom-kit contributors
#
# End-to-end Hexagon v81 + HVX + HMX link, ELF invariant, and disassembly
# packet-pairing verification tests using build.sh and the pinned upstream
# LLVM toolchain (no Hexagon SDK, no qaic, no -lm).
#
# Note: this branch (PR #25 methods 0-4) requires a TRITSPEED_REF implementing
# gemm_q4_bf16 and gemm_q4_bf16_list (default: origin/neon/npu-exact-opts).
#
# Usage:
#   NPU_TOOLCHAIN_DIR=$HOME/opt/hexagon-llvm ./tests/run_hexagon_link_tests.sh
#   TRITSPEED_DIR=/path/to/tritspeed-android ./tests/run_hexagon_link_tests.sh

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

if [[ -n "${TRITSPEED_DIR:-}" ]]; then
    echo ""
    echo "=== 2. Building & verifying tritspeed hmx_prefill -> libhmx_prefill_skel.so ==="
    HMX_SRC_DIR="${TMPDIR_LINK}/hmx_src"
    mkdir -p "${HMX_SRC_DIR}"

    if git -C "${TRITSPEED_DIR}" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
        REF="${TRITSPEED_REF:-}"
        if [[ -z "${REF}" ]]; then
            if git -C "${TRITSPEED_DIR}" rev-parse --verify origin/neon/npu-exact-opts >/dev/null 2>&1; then
                REF="origin/neon/npu-exact-opts"
            else
                REF="HEAD"
            fi
        fi
        echo "Extracting tracked HMX sources from ${TRITSPEED_DIR} (${REF})"
        git -C "${TRITSPEED_DIR}" show "${REF}:engine/vulkan_m1/hmx/hmx_prefill_dsp.c" > "${HMX_SRC_DIR}/hmx_prefill_dsp.c"
        git -C "${TRITSPEED_DIR}" show "${REF}:engine/vulkan_m1/hmx/hmx_mit_kernels.h" > "${HMX_SRC_DIR}/hmx_mit_kernels.h"
    else
        echo "Using HMX sources from ${TRITSPEED_DIR}/engine/vulkan_m1/hmx"
        cp "${TRITSPEED_DIR}/engine/vulkan_m1/hmx/hmx_prefill_dsp.c" "${HMX_SRC_DIR}/hmx_prefill_dsp.c"
        cp "${TRITSPEED_DIR}/engine/vulkan_m1/hmx/hmx_mit_kernels.h" "${HMX_SRC_DIR}/hmx_mit_kernels.h"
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
